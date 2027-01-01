// Camera: what cameras write made into pictures, which way of working is
// chosen, and pictures and films that are kept. The camera is made up.
#include "../src/daily/Camera.h"

#include <QBuffer>
#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QProcess>
#include <QStandardPaths>
#include <cstdio>
#include <functional>
#include <linux/videodev2.h>

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", what, qPrintable(got), qPrintable(want));
}
static void yes(bool b, const char *what) { is(b ? "yes" : "no", "yes", what); }
static bool near(QColor a, QColor b, int by) { return qAbs(a.red() - b.red()) <= by && qAbs(a.green() - b.green()) <= by && qAbs(a.blue() - b.blue()) <= by; }

/** Red on the left and blue on the right, written as such a camera would. */
static Shot made(quint32 f, int w, int h, int extra = 0)
{
    const int Y[] = {81, 41}, U[] = {90, 240}, V[] = {240, 110};
    Shot s; s.format = f; s.size = QSize(w, h);
    const auto at = [&](int x) { return x * 2 < w ? 0 : 1; };
    if (f == V4L2_PIX_FMT_MJPEG) { QImage i(w, h, QImage::Format_RGB32); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) i.setPixelColor(x, y, at(x) ? Qt::blue : Qt::red); QBuffer b(&s.data); b.open(QIODevice::WriteOnly); i.save(&b, "JPG", 95); return s; }
    const bool two = f == V4L2_PIX_FMT_YUYV || f == V4L2_PIX_FMT_UYVY, three = f == V4L2_PIX_FMT_RGB24 || f == V4L2_PIX_FMT_BGR24;
    s.stride = (two ? w * 2 : three ? w * 3 : w) + extra;
    const auto pad = [&](int n) { s.data.append(QByteArray(n, char(0x77))); };
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const int k = at(x), c = x & 1 ? V[k] : U[k];
            if (f == V4L2_PIX_FMT_YUYV) { s.data += char(Y[k]); s.data += char(c); } else if (f == V4L2_PIX_FMT_UYVY) { s.data += char(c); s.data += char(Y[k]); }
            else if (three) { const bool r = f == V4L2_PIX_FMT_RGB24; s.data += char(k == 0 && r ? 255 : k == 1 && !r ? 255 : 0); s.data += char(0); s.data += char(k == 0 && !r ? 255 : k == 1 && r ? 255 : 0); }
            else s.data += char(Y[k]);
        }
        pad(extra);
    }
    if (f == V4L2_PIX_FMT_NV12) for (int y = 0; y < h / 2; ++y) { for (int x = 0; x < w; x += 2) { s.data += char(U[at(x)]); s.data += char(V[at(x)]); } pad(extra); }
    if (f == V4L2_PIX_FMT_YUV420) for (const int *c : {U, V}) for (int y = 0; y < h / 2; ++y) { for (int x = 0; x < w; x += 2) s.data += char(c[at(x)]); pad(extra / 2); }
    return s;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    for (const auto &[f, name] : {std::pair<quint32, const char *>(V4L2_PIX_FMT_YUYV, "YUYV"), {V4L2_PIX_FMT_UYVY, "UYVY"}, {V4L2_PIX_FMT_NV12, "NV12"}, {V4L2_PIX_FMT_YUV420, "YU12"}, {V4L2_PIX_FMT_RGB24, "RGB3"}, {V4L2_PIX_FMT_BGR24, "BGR3"}, {V4L2_PIX_FMT_MJPEG, "MJPG"}})
        for (int extra : {0, 32}) {
            const QImage i = made(f, 64, 48, extra).image();
            yes(i.size() == QSize(64, 48) && near(i.pixelColor(8, 40), Qt::red, 4) && near(i.pixelColor(56, 47), Qt::blue, 4), name);
            Shot s = made(f, 64, 48, extra); s.data.chop(s.data.size() / 2);
            if (f != V4L2_PIX_FMT_MJPEG) yes(s.image().isNull(), "half of one is not read past its end"); else s.image();
        }
    { Shot s = made(V4L2_PIX_FMT_NV12, 64, 48); s.size = QSize(65, 48); s.stride = 65; s.image(); s.size = QSize(64, 49); s.stride = 64; s.image(); s.stride = 3; yes(s.image().isNull(), "a line shorter than the picture"); s.format = 1; yes(s.image().isNull(), "one that nobody knows"); }

    const quint32 M = V4L2_PIX_FMT_MJPEG, Y = V4L2_PIX_FMT_YUYV;
    const auto pick = [](const QList<CameraMode> &l, QSize w = {}) { const CameraMode m = Camera::choose(l, w); return QString("%1 %2x%3 %4").arg(m.format == V4L2_PIX_FMT_MJPEG ? "packed" : m.format ? "plain" : "none").arg(m.size.width()).arg(m.size.height()).arg(m.rate); };
    const QList<CameraMode> usual{{Y, {640, 480}, 30}, {Y, {1280, 720}, 10}, {Y, {1920, 1080}, 5}, {M, {640, 480}, 30}, {M, {1280, 720}, 30}, {M, {1920, 1080}, 30}, {M, {3840, 2160}, 30}};
    is(pick(usual), "packed 1920x1080 30", "the best that moves as it should"); is(pick(usual, {640, 480}), "plain 640x480 30", "as it is when that is as quick"); is(pick(usual, {1280, 720}), "packed 1280x720 30", "a size that was asked for");
    is(pick(usual, {3840, 2160}), "packed 3840x2160 30", "the largest when it is asked for"); is(pick({{Y, {640, 480}, 30}, {Y, {1280, 720}, 10}}), "plain 640x480 30", "an old one"); is(pick({}), "none -1x-1 0", "none at all");

    Camera c;
    QString heard; QObject::connect(&c, &Camera::taken, [&](const QString &p) { heard = "+" + p; }); QObject::connect(&c, &Camera::filmed, [&](const QString &p) { heard = "=" + p; }); QObject::connect(&c, &Camera::failed, [&](const QString &w) { heard += "-" + w; });
    const auto feed = [&](const Shot &s, int ms, const std::function<bool()> &until = [] { return false; }) { QElapsedTimer e; e.start(); while (e.elapsed() < ms && !until()) { c.arrived(s); QElapsedTimer f; f.start(); while (f.elapsed() < 33) app.processEvents(QEventLoop::AllEvents, 10); } };
    Camera::modesOf("/dev/null"); c.look(); is(c.why(), "There is no camera", "where there is none");
    const Shot packed = made(M, 320, 240);
    c.photo(); c.arrived(packed);
    yes(heard.startsWith("+") && heard.endsWith(".jpg") && heard.contains("/Camera/"), "a picture is kept"); { QFile f(heard.mid(1)); yes(f.open(QIODevice::ReadOnly) && f.readAll() == packed.data, "as it came"); }
    const QString first = heard; c.photo(); c.arrived(made(Y, 320, 240)); yes(heard != first && near(QImage(heard.mid(1)).pixelColor(20, 20), Qt::red, 12), "another, in the same second");
    if (QStandardPaths::findExecutable("ffmpeg").isEmpty()) { printf("  not tried: films, there is no ffmpeg\n"); }
    else for (const Shot &s : {packed, made(Y, 320, 240), made(V4L2_PIX_FMT_NV12, 320, 240, 64)}) {
        heard.clear(); c.arrived(s); c.film(s.format == Y);      // that one with sound, and there is no microphone here
        feed(s, s.format == Y ? 3500 : 1500); yes(c.filming(), "filming"); if (s.format == Y) is(heard, "-No microphone answers, so the film has no sound", "no microphone");
        heard.clear(); c.stop(); yes(c.finishing(), "it is being finished"); feed(s, 15000, [&] { return !c.finishing(); });
        yes(heard.startsWith("=") && heard.endsWith(".mp4"), "a film"); const QString film = heard.mid(1); yes(!QFile::exists(film.chopped(4) + ".mkv"), "and only that");
        QProcess p; p.start("ffmpeg", {"-v", "error", "-i", film, "-frames:v", "20", "-update", "1", "-y", film + ".png"}); p.waitForFinished(20000); const QImage i(film + ".png");
        yes(i.size() == QSize(320, 240) && near(i.pixelColor(20, 20), Qt::red, 16) && near(i.pixelColor(300, 220), Qt::blue, 16), "with what was seen in it");
    }
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
