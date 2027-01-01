#include "Camera.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QMap>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSaveFile>
#include <QStandardPaths>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define s(x) QStringLiteral(x)

static int ask(int fd, unsigned long what, void *with)
{
    int r;
    do r = ::ioctl(fd, what, with); while (r < 0 && errno == EINTR);
    return r;
}

// ── from what cameras write to what is seen ────────────────────

static inline uchar held(int v) { return uchar(v < 0 ? 0 : v > 255 ? 255 : v); }
static inline QRgb colour(int y, int u, int v)
{
    const int c = 298 * (y - 16), d = u - 128, e = v - 128;
    return qRgb(held((c + 409 * e + 128) >> 8), held((c - 100 * d - 208 * e + 128) >> 8), held((c + 516 * d + 128) >> 8));
}

QImage Shot::image() const
{
    const int w = size.width(), h = size.height();
    if (format == V4L2_PIX_FMT_MJPEG || format == V4L2_PIX_FMT_JPEG) return QImage::fromData(data, "JPG");
    if (w <= 0 || h <= 0) return {};
    const auto *d = reinterpret_cast<const uchar *>(data.constData());
    const bool two = format == V4L2_PIX_FMT_YUYV || format == V4L2_PIX_FMT_UYVY;
    const bool three = format == V4L2_PIX_FMT_RGB24 || format == V4L2_PIX_FMT_BGR24;
    const bool planes = format == V4L2_PIX_FMT_NV12 || format == V4L2_PIX_FMT_YUV420;
    const int line = stride > 0 ? stride : two ? w * 2 : three ? w * 3 : w;
    // One that came short is not read past its end.
    if (qint64(line) * h * (planes ? 3 : 2) / 2 > data.size() || line < (two ? w * 2 : three ? w * 3 : w)) return {};
    if (three) return QImage(d, w, h, line, format == V4L2_PIX_FMT_RGB24 ? QImage::Format_RGB888 : QImage::Format_BGR888).copy();
    if (format == V4L2_PIX_FMT_GREY) return QImage(d, w, h, line, QImage::Format_Grayscale8).copy();
    if (!two && !planes) return {};
    QImage out(w, h, QImage::Format_RGB32);
    for (int y = 0; y < h; ++y) {
        auto *to = reinterpret_cast<QRgb *>(out.scanLine(y));
        const uchar *p = d + qsizetype(y) * line;
        if (two) {
            const int l = format == V4L2_PIX_FMT_YUYV ? 0 : 1, c = 1 - l;
            for (int x = 0; x + 1 < w; x += 2, p += 4) { to[x] = colour(p[l], p[c], p[c + 2]); to[x + 1] = colour(p[l + 2], p[c], p[c + 2]); }
            if (w & 1) to[w - 1] = colour(p[l], 128, 128);
        } else if (format == V4L2_PIX_FMT_NV12) {
            const uchar *uv = d + qsizetype(line) * h + qsizetype(y / 2) * line;
            for (int x = 0; x < w; ++x) to[x] = colour(p[x], uv[x & ~1], uv[(x & ~1) + 1 < line ? (x & ~1) + 1 : x & ~1]);
        } else {
            const uchar *u = d + qsizetype(line) * h + qsizetype(y / 2) * (line / 2), *v = u + qsizetype(line / 2) * (h / 2);
            for (int x = 0; x < w; ++x) to[x] = colour(p[x], u[x / 2], v[x / 2]);
        }
    }
    return out;
}

static bool packed(quint32 f) { return f == V4L2_PIX_FMT_MJPEG || f == V4L2_PIX_FMT_JPEG; }
/** What ffmpeg calls it. */
static QString called(quint32 f)
{
    return f == V4L2_PIX_FMT_YUYV ? s("yuyv422") : f == V4L2_PIX_FMT_UYVY ? s("uyvy422") : f == V4L2_PIX_FMT_NV12 ? s("nv12") : f == V4L2_PIX_FMT_YUV420 ? s("yuv420p")
         : f == V4L2_PIX_FMT_RGB24 ? s("rgb24") : f == V4L2_PIX_FMT_BGR24 ? s("bgr24") : f == V4L2_PIX_FMT_GREY ? s("gray") : QString();
}

// ── which there are, and what they can do ──────────────────────

QList<CameraMode> Camera::modesOf(const QString &device)
{
    QList<CameraMode> out;
    const int fd = ::open(QFile::encodeName(device).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return out;
    v4l2_capability cap{};
    const quint32 can = ask(fd, VIDIOC_QUERYCAP, &cap) < 0 ? 0 : cap.capabilities & V4L2_CAP_DEVICE_CAPS ? cap.device_caps : cap.capabilities;
    if ((can & V4L2_CAP_VIDEO_CAPTURE) && (can & V4L2_CAP_STREAMING)) for (v4l2_fmtdesc f{}; ; ++f.index) {
        f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (ask(fd, VIDIOC_ENUM_FMT, &f) < 0) break;
        if (!packed(f.pixelformat) && called(f.pixelformat).isEmpty()) continue;
        const auto add = [&](quint32 w, quint32 h) {
            v4l2_frmivalenum i{};
            i.pixel_format = f.pixelformat; i.width = w; i.height = h;
            double best = 0;
            for (; i.index < 64 && ask(fd, VIDIOC_ENUM_FRAMEINTERVALS, &i) == 0; ++i.index) {
                const v4l2_fract &t = i.type == V4L2_FRMIVAL_TYPE_DISCRETE ? i.discrete : i.stepwise.min;
                if (t.numerator) best = qMax(best, double(t.denominator) / t.numerator);
                if (i.type != V4L2_FRMIVAL_TYPE_DISCRETE) break;
            }
            out << CameraMode{f.pixelformat, QSize(int(w), int(h)), best > 0 ? best : 30};
        };
        v4l2_frmsizeenum z{};
        z.pixel_format = f.pixelformat;
        for (; z.index < 128 && ask(fd, VIDIOC_ENUM_FRAMESIZES, &z) == 0; ++z.index) {
            if (z.type == V4L2_FRMSIZE_TYPE_DISCRETE) { add(z.discrete.width, z.discrete.height); continue; }
            // Any that it is asked for: the usual ones.
            for (const QSize &q : {QSize(1920, 1080), QSize(1280, 720), QSize(960, 540), QSize(640, 480), QSize(640, 360)})
                if (quint32(q.width()) >= z.stepwise.min_width && quint32(q.width()) <= z.stepwise.max_width && quint32(q.height()) >= z.stepwise.min_height && quint32(q.height()) <= z.stepwise.max_height) add(quint32(q.width()), quint32(q.height()));
            break;
        }
    }
    ::close(fd);
    return out;
}

CameraMode Camera::choose(const QList<CameraMode> &modes, const QSize &want)
{
    const auto worth = [&](const CameraMode &m) {
        const double area = double(m.size.width()) * m.size.height();
        double v = 0;
        if (want.isValid()) v = m.size == want ? 1e9 : 0;
        // Above Full HD there is more to carry than to see.
        v += (area <= 1920 * 1080 ? area : 1920 * 1080 - area / 1000) * (m.rate >= 24 ? 1 : m.rate / 48);
        // As it is, before packed, when it comes as quickly.
        v += packed(m.format) ? 0 : 50;
        return v + qMin(m.rate, 30.0);
    };
    CameraMode best;
    for (const CameraMode &m : modes) if (!best.format || worth(m) > worth(best)) best = m;
    return best;
}

Camera::Camera(QObject *parent) : QObject(parent)
{
    auto *dev = new QFileSystemWatcher({s("/dev")}, this);
    m_watch.setSingleShot(true);
    m_watch.setInterval(600);       // a moment for its rights to be set
    connect(dev, &QFileSystemWatcher::directoryChanged, &m_watch, qOverload<>(&QTimer::start));
    connect(&m_watch, &QTimer::timeout, this, &Camera::look);
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, &Camera::filmChanged);
}

Camera::~Camera()
{
    delete m_tap;
    if (m_maker) {
        m_maker->disconnect(this);
        m_maker->closeWriteChannel();
        if (m_maker->processId() > 0) ::kill(pid_t(m_maker->processId()), SIGINT);
        m_maker->waitForFinished(5000);
    }
}

void Camera::look()
{
#ifdef SYMBIOTE_TESTING
    // A picture in place of a camera, for a machine that has none.
    if (const QString file = qEnvironmentVariable("SYMBIOTE_CAMERA"); !file.isEmpty()) {
        QFile f(file);
        if (!m_cameras.isEmpty() || !f.open(QIODevice::ReadOnly)) return;
        const Shot shot{f.readAll(), V4L2_PIX_FMT_MJPEG, QImage(file).size(), 0};
        m_cameras = {QVariantMap{{"v", file}, {"t", s("Made-up camera")}}};
        m_device = file;
        m_modes = {{V4L2_PIX_FMT_MJPEG, shot.size, 30}, {V4L2_PIX_FMT_MJPEG, {640, 480}, 30}};
        auto *t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this, shot] { if (m_wanted) arrived(shot); });
        t->start(33);
        emit camerasChanged();
        emit deviceChanged();
        return;
    }
#endif
    QVariantList now, grey;
    QStringList names = QDir(s("/dev")).entryList({s("video*")}, QDir::System);
    std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return a.mid(5).toInt() < b.mid(5).toInt(); });
    bool barred = false;
    for (const QString &n : std::as_const(names)) {
        const QString d = s("/dev/") + n;
        if (::access(QFile::encodeName(d).constData(), R_OK | W_OK) != 0) { barred = true; continue; }
        const QList<CameraMode> modes = modesOf(d);
        if (modes.isEmpty()) continue;      // most have a second one, for what they say about the picture
        QFile f(s("/sys/class/video4linux/") + n + s("/name"));
        QString name = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : n;
        // "HD WebCam: HD WebCam" is how many call themselves.
        const QStringList two = name.split(s(": "));
        if (two.size() == 2 && (two[0].startsWith(two[1]) || two[1].startsWith(two[0]))) name = two[0].size() > two[1].size() ? two[0] : two[1];
        // One that sees only heat and no colour is for signing in with the face.
        const bool dull = std::all_of(modes.begin(), modes.end(), [](const CameraMode &m) { return m.format == V4L2_PIX_FMT_GREY; });
        (dull ? grey : now) << QVariantMap{{"v", d}, {"t", name}};
    }
    now += grey;
    const bool gone = std::none_of(now.begin(), now.end(), [&](const QVariant &v) { return v.toMap()["v"] == m_device; });
    if (now != m_cameras) { m_cameras = now; emit camerasChanged(); }
    if (gone) {
        m_why = now.isEmpty() ? barred ? s("You are not allowed to use the camera") : s("There is no camera") : QString();
        setDevice(now.value(0).toMap()["v"].toString());
        emit stateChanged();
    } else if (!m_tap && m_wanted) start();
}

void Camera::setDevice(const QString &d)
{
    if (d == m_device) return;
    stop();
    m_device = d;
    m_modes = d.isEmpty() ? QList<CameraMode>() : modesOf(d);
    m_want = {};
    start();
    emit deviceChanged();
}

QVariantList Camera::sizes() const
{
    QList<QSize> z;
    for (const CameraMode &m : m_modes) if (!z.contains(m.size) && m.size.height() >= 240) z << m.size;
    std::sort(z.begin(), z.end(), [](const QSize &a, const QSize &b) { return a.width() * a.height() > b.width() * b.height(); });
    QVariantList out;
    for (const QSize &q : std::as_const(z)) out << QVariantMap{{"v", s("%1x%2").arg(q.width()).arg(q.height())}, {"t", s("%1 × %2").arg(q.width()).arg(q.height())}};
    return out;
}
QString Camera::size() const { const QSize z = choose(m_modes, m_want).size; return z.isValid() ? s("%1x%2").arg(z.width()).arg(z.height()) : QString(); }
void Camera::setSize(const QString &t)
{
    const QSize z(t.section(u'x', 0, 0).toInt(), t.section(u'x', 1, 1).toInt());
    if (t == size() || m_filming) return;
    m_want = z;
    start();
    emit deviceChanged();
}

void Camera::setWanted(bool on)
{
    if (on == m_wanted) return;
    m_wanted = on;
    if (!on && m_filming) stop();
    if (on && m_device.isEmpty()) look(); else start();
    emit stateChanged();
}

void Camera::start()
{
    delete m_tap;
    m_tap = nullptr;
    const bool was = m_live;
    m_live = false;
    const CameraMode m = choose(m_modes, m_want);
    if (m_wanted && m.format && m_device.startsWith(s("/dev/"))) {
        m_why.clear();
        m_tap = new CameraTap(m_device, m);
        connect(m_tap, &CameraTap::came, this, [this] { if (sender() == m_tap) arrived(m_tap->take()); });
        connect(m_tap, &CameraTap::ended, this, [this](const QString &why) {
            if (sender() != m_tap) return;
            m_tap->deleteLater();
            m_tap = nullptr;
            m_live = false;
            m_why = why;
            stop();
            emit stateChanged();
            m_watch.start();
        });
        m_tap->start();
    }
    if (was || m_wanted) emit stateChanged();
}

// ── taking pictures out of it ──────────────────────────────────

Shot CameraTap::take()
{
    const QMutexLocker held(&m_lock);
    m_told = false;
    return std::move(m_last);
}

void CameraTap::run() { const QString why = work(); if (!m_stop) emit ended(why); }

QString CameraTap::work()
{
    struct Open { int fd; QList<std::pair<void *, size_t>> maps; ~Open() { for (const auto &m : maps) ::munmap(m.first, m.second); if (fd >= 0) ::close(fd); } } o{::open(QFile::encodeName(m_device).constData(), O_RDWR | O_NONBLOCK | O_CLOEXEC), {}};
    const QString busy = s("Another program is using the camera"), bad = s("The camera does not answer");
    if (o.fd < 0) return errno == EBUSY ? busy : errno == EACCES ? s("You are not allowed to use the camera") : bad;
    v4l2_format f{};
    f.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    f.fmt.pix.width = quint32(m_mode.size.width()); f.fmt.pix.height = quint32(m_mode.size.height());
    f.fmt.pix.pixelformat = m_mode.format; f.fmt.pix.field = V4L2_FIELD_ANY;
    if (ask(o.fd, VIDIOC_S_FMT, &f) < 0) return errno == EBUSY ? busy : bad;
    v4l2_streamparm p{};
    p.type = f.type;
    p.parm.capture.timeperframe = {1000, quint32(qBound(1.0, qMin(m_mode.rate, 30.0), 30.0) * 1000)};
    ask(o.fd, VIDIOC_S_PARM, &p);
    v4l2_requestbuffers r{};
    r.count = 4; r.type = f.type; r.memory = V4L2_MEMORY_MMAP;
    if (ask(o.fd, VIDIOC_REQBUFS, &r) < 0) return errno == EBUSY ? busy : bad;
    for (quint32 i = 0; i < r.count; ++i) {
        v4l2_buffer b{};
        b.type = f.type; b.memory = V4L2_MEMORY_MMAP; b.index = i;
        if (ask(o.fd, VIDIOC_QUERYBUF, &b) < 0) return bad;
        void *at = ::mmap(nullptr, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, o.fd, b.m.offset);
        if (at == MAP_FAILED) return bad;
        o.maps << std::pair<void *, size_t>(at, b.length);
        if (ask(o.fd, VIDIOC_QBUF, &b) < 0) return bad;
    }
    int type = int(f.type);
    if (ask(o.fd, VIDIOC_STREAMON, &type) < 0) return errno == EBUSY ? busy : errno == ENOSPC ? s("There is no room for it on this USB connection. Try another one") : bad;
    for (int quiet = 0; !m_stop;) {
        pollfd w{o.fd, POLLIN, 0};
        const int n = ::poll(&w, 1, 250);
        if (n < 0 && errno != EINTR) return bad;
        if (n <= 0) { if (++quiet > 40) return bad; continue; }
        if (w.revents & (POLLERR | POLLHUP)) return s("The camera was unplugged");
        v4l2_buffer b{};
        b.type = f.type; b.memory = V4L2_MEMORY_MMAP;
        if (ask(o.fd, VIDIOC_DQBUF, &b) < 0) { if (errno == EAGAIN || errno == EIO) continue; return errno == ENODEV ? s("The camera was unplugged") : bad; }
        quiet = 0;
        if (!(b.flags & V4L2_BUF_FLAG_ERROR) && b.index < quint32(o.maps.size())) {
            Shot shot{QByteArray(static_cast<const char *>(o.maps[b.index].first), qsizetype(qMin<size_t>(b.bytesused, o.maps[b.index].second))), f.fmt.pix.pixelformat, QSize(int(f.fmt.pix.width), int(f.fmt.pix.height)), int(f.fmt.pix.bytesperline)};
            const QMutexLocker held(&m_lock);
            m_last = std::move(shot);
            if (!m_told) { m_told = true; emit came(); }
        }
        if (ask(o.fd, VIDIOC_QBUF, &b) < 0) return errno == ENODEV ? s("The camera was unplugged") : bad;
    }
    ask(o.fd, VIDIOC_STREAMOFF, &type);
    return {};
}

// ── what is kept ───────────────────────────────────────────────

QString Camera::placeFor(const QString &folder, const QString &ending)
{
    if (!QDir().mkpath(folder)) return {};
    const QString name = folder + u'/' + QDateTime::currentDateTime().toString(s("yyyy-MM-dd HH.mm.ss"));
    QString at = name + ending;
    for (int n = 2; QFile::exists(at); ++n) at = name + s(" (%1)").arg(n) + ending;
    return at;
}

void Camera::arrived(const Shot &shot)
{
    if (shot.data.isEmpty()) return;
    const QImage i = shot.image();
    if (i.isNull()) return;      // the first ones of many cameras are broken
    m_seen = i;
    const double shape = double(i.width()) / i.height();
    if (qAbs(shape - m_shape) > 0.001) { m_shape = shape; emit shapeChanged(); }
    if (!m_live) { m_live = true; m_why.clear(); emit stateChanged(); }
    emit frame();
    if (m_due) {
        m_due = false;
        const QString at = placeFor(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + s("/Camera"), s(".jpg"));
        QSaveFile f(at);
        bool ok = !at.isEmpty() && f.open(QIODevice::WriteOnly);
        // One that came as a picture is kept as it came, and loses nothing.
        if (ok && packed(shot.format)) ok = f.write(shot.data) == shot.data.size(); else if (ok) ok = i.save(&f, "JPG", 95);
        if (ok && f.commit()) emit taken(at); else emit failed(s("The picture could not be kept. Is there room?"));
    }
    if (!m_filming) return;
    if (!m_maker) startFilm(shot);
    if (!m_maker || shot.format != m_filmFormat || shot.size != m_filmSize) return;
    // Rather a picture less than all the memory there is.
    if (m_maker->bytesToWrite() > 48 << 20) return;
    if (packed(shot.format)) { m_maker->write(shot.data); return; }
    const int w = shot.size.width(), h = shot.size.height(), line = called(shot.format).contains(s("422")) ? w * 2 : called(shot.format).contains(s("24")) ? w * 3 : w;
    if (shot.stride <= line) { m_maker->write(shot.data); return; }
    for (int y = 0; y < h; ++y) m_maker->write(shot.data.constData() + qsizetype(y) * shot.stride, line);
    if (shot.format == V4L2_PIX_FMT_NV12) for (int y = 0; y < h / 2; ++y) m_maker->write(shot.data.constData() + qsizetype(h + y) * shot.stride, line);
    if (shot.format == V4L2_PIX_FMT_YUV420) for (int y = 0; y < h; ++y) m_maker->write(shot.data.constData() + qsizetype(h) * shot.stride + qsizetype(y) * (shot.stride / 2), line / 2);
}

void Camera::film(bool sound)
{
    if (m_filming || m_finishing || !m_live) return;
    m_sound = sound;
    m_again = false;
    m_filming = true;
    m_since.start();
    m_tick.start();
    emit filmChanged();
}

/* It is made as .mkv, which can be seen however it ends, and put in an .mp4,
 * which everything plays, once it is whole. */
void Camera::startFilm(const Shot &shot)
{
    m_film = placeFor(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + s("/Camera"), s(".mkv"));
    m_filmFormat = shot.format;
    m_filmSize = shot.size;
    QStringList a{s("-hide_banner"), s("-loglevel"), s("error"), s("-nostats"), s("-thread_queue_size"), s("64"), s("-use_wallclock_as_timestamps"), s("1")};
    if (packed(shot.format)) a << s("-f") << s("mjpeg");
    else a << s("-f") << s("rawvideo") << s("-pixel_format") << called(shot.format) << s("-video_size") << s("%1x%2").arg(shot.size.width()).arg(shot.size.height());
    a << s("-i") << s("pipe:0");
    if (m_sound) a << s("-thread_queue_size") << s("2048") << s("-f") << s("pulse") << s("-i") << s("default") << s("-c:a") << s("aac") << s("-b:a") << s("160k") << s("-af") << s("aresample=async=1");
    a << s("-vf") << s("fps=30,scale=trunc(iw/2)*2:trunc(ih/2)*2,format=yuv420p") << s("-c:v") << s("libx264") << s("-preset") << s("veryfast") << s("-crf") << s("21") << s("-f") << s("matroska") << m_film;
    m_heard.clear();
    m_maker = new QProcess(this);
    m_maker->setStandardOutputFile(QProcess::nullDevice());
    connect(m_maker, &QProcess::readyReadStandardError, this, [this] { m_heard = (m_heard + QString::fromUtf8(m_maker->readAllStandardError())).right(2000); });
    connect(m_maker, &QProcess::finished, this, [this](int code) { endFilm(code); });
    connect(m_maker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { m_heard = s("nothing"); endFilm(-1); } });
    m_maker->start(s("ffmpeg"), a);
}

void Camera::stop()
{
    if (!m_filming) return;
    m_filming = false;
    m_tick.stop();
    if (m_maker) {
        m_finishing = true;
        // The sound has no end of its own: this is how it is told to stop.
        m_maker->closeWriteChannel();
        QTimer::singleShot(150, m_maker, [m = m_maker] { if (m->processId() > 0) ::kill(pid_t(m->processId()), SIGINT); });
    }
    emit filmChanged();
}

void Camera::endFilm(int code)
{
    m_maker->deleteLater();
    m_maker = nullptr;
    const QString at = m_film;
    if (m_filming) {
        // It ended by itself. With no microphone there is a film with no sound.
        if (QFileInfo(at).size() < 4096) QFile::remove(at);
        if (m_sound && !m_again && m_since.elapsed() < 8000 && code != -1) {
            m_again = true;
            m_sound = false;
            m_since.restart();
            emit failed(s("No microphone answers, so the film has no sound"));
            return;
        }
        m_filming = false;
        m_tick.stop();
        emit filmChanged();
        emit failed(m_heard.contains(s("No space")) ? s("There is no room left. What there is of the film is in Videos") : s("The film could not be made"));
        return;
    }
    if (QFileInfo(at).size() < 1000) {
        QFile::remove(at);
        m_finishing = false;
        emit filmChanged();
        emit failed(s("The film was too short to keep"));
        return;
    }
    const QString good = at.chopped(4) + s(".mp4");
    auto *p = new QProcess(this);
    const auto end = [this, p, at, good](bool ok) {
        p->deleteLater();
        if (ok) QFile::remove(at); else QFile::remove(good);
        m_finishing = false;
        emit filmChanged();
        emit filmed(ok ? good : at);
    };
    connect(p, &QProcess::finished, this, [end, good](int c, QProcess::ExitStatus how) { end(c == 0 && how == QProcess::NormalExit && QFileInfo(good).size() > 1000); });
    p->start(s("ffmpeg"), {s("-hide_banner"), s("-loglevel"), s("error"), s("-n"), s("-i"), at, s("-c"), s("copy"), s("-movflags"), s("+faststart"), good});
}

// ── where it is seen ───────────────────────────────────────────

void CameraView::setCamera(Camera *c)
{
    if (c == m_camera) return;
    if (m_camera) m_camera->disconnect(this);
    m_camera = c;
    if (c) connect(c, &Camera::frame, this, &QQuickItem::update);
    emit cameraChanged();
    update();
}

QSGNode *CameraView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *node = static_cast<QSGImageNode *>(old);
    if (!m_camera || m_camera->seen().isNull() || width() < 1) { delete node; return nullptr; }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        node->setFiltering(QSGTexture::Linear);
    }
    node->setTexture(window()->createTextureFromImage(m_camera->seen(), QQuickWindow::TextureIsOpaque));
    node->setRect(boundingRect());
    node->setSourceRect(QRectF(QPointF(0, 0), QSizeF(m_camera->seen().size())));
    node->setTextureCoordinatesTransform(m_mirrored ? QSGImageNode::MirrorHorizontally : QSGImageNode::NoTransform);
    return node;
}
