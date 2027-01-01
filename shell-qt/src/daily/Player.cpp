#include "Player.h"

#include <QCollator>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QSettings>
#include <QSet>
#include <QStandardPaths>
#include <clocale>
#include <cmath>

static QString s(const char *t) { return QString::fromLatin1(t); }
static QSettings keeps() { return QSettings(QDir::homePath() + s("/.config/symbiote/player.conf"), QSettings::IniFormat); }

static const QSet<QString> VIDEO{s("mp4"), s("m4v"), s("mkv"), s("webm"), s("mov"), s("avi"), s("mpg"), s("mpeg"), s("m2ts"), s("mts"), s("ts"), s("vob"),
                                 s("wmv"), s("asf"), s("flv"), s("f4v"), s("3gp"), s("3g2"), s("ogv"), s("divx"), s("mxf"), s("rm"), s("rmvb"), s("dv")};
static const QSet<QString> AUDIO{s("mp3"), s("flac"), s("wav"), s("ogg"), s("oga"), s("opus"), s("m4a"), s("m4b"), s("aac"), s("wma"), s("aiff"), s("aif"),
                                 s("ape"), s("wv"), s("mka"), s("ac3"), s("dts"), s("amr"), s("mpc"), s("tta"), s("caf"), s("au"), s("mid"), s("weba")};
static const QSet<QString> SUBTITLE{s("srt"), s("ass"), s("ssa"), s("vtt"), s("sub"), s("sup"), s("smi")};
static QString ending(const QString &p) { return QFileInfo(p).suffix().toLower(); }

bool Player::isVideo(const QString &p) { return VIDEO.contains(ending(p)); }
bool Player::isAudio(const QString &p) { return AUDIO.contains(ending(p)); }
bool Player::isSubtitle(const QString &p) { return SUBTITLE.contains(ending(p)); }
QStringList Player::endings() const { return (VIDEO | AUDIO).values(); }

/** "2 Two" before "10 Ten". */
static void inOrder(QStringList &l)
{
    // With no language set there is no telling numbers from letters.
    QCollator c(QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale());
    c.setNumericMode(true);
    c.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(l.begin(), l.end(), [&c](const QString &a, const QString &b) { return c.compare(a, b) < 0; });
}

QStringList Player::playable(const QStringList &paths)
{
    QStringList out;
    for (const QString &p : paths) {
        if (!QFileInfo(p).isDir()) {
            out << p;           // somebody chose it: it is tried, whatever it is called
            continue;
        }
        QStringList in;
        for (const QFileInfo &f : QDir(p).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
            if (f.isDir()) {    // an album of two discs, and no deeper
                QStringList disc;
                for (const QFileInfo &g : QDir(f.filePath()).entryInfoList(QDir::Files))
                    if (isVideo(g.filePath()) || isAudio(g.filePath())) disc << g.filePath();
                in << disc;
            } else if (isVideo(f.filePath()) || isAudio(f.filePath())) {
                in << f.filePath();
            }
        }
        inOrder(in);
        out << in;
    }
    return out;
}

QString Player::clock(double t)
{
    const qint64 n = std::isfinite(t) && t > 0 ? qint64(t) : 0;
    const QString ms = s("%1:%2").arg(n / 60 % 60).arg(n % 60, 2, 10, QChar(u'0'));
    return n < 3600 ? ms : s("%1:%2:%3").arg(n / 3600).arg(n / 60 % 60, 2, 10, QChar(u'0')).arg(n % 60, 2, 10, QChar(u'0'));
}

static QVariant value(const Mpv::NodeValue &n)
{
    switch (n.format) {
    case Mpv::String: return QString::fromUtf8(n.u.string);
    case Mpv::Flag: return bool(n.u.flag);
    case Mpv::Int64: return qlonglong(n.u.int64);
    case Mpv::Double: return n.u.real;
    case Mpv::NodeArray: {
        QVariantList l;
        for (int i = 0; i < n.u.list->num; ++i) l << value(n.u.list->values[i]);
        return l;
    }
    case Mpv::NodeMap: {
        QVariantMap m;
        for (int i = 0; i < n.u.list->num; ++i) m.insert(QString::fromUtf8(n.u.list->keys[i]), value(n.u.list->values[i]));
        return m;
    }
    default: return {};
    }
}

Player::Player(QObject *parent) : QObject(parent), m_core(std::make_shared<Core>())
{
    const Mpv::Api *api = Mpv::Api::get();
    if (!api) {
        m_broken = s("The part that plays is not installed (libmpv2).");
        return;
    }
    std::setlocale(LC_NUMERIC, "C");        // it reads its numbers with a point, and refuses to start otherwise
    m_core->api = api;
    m_core->mpv = api->create();
    if (!m_core->mpv) {
        m_broken = s("What plays could not be started.");
        return;
    }
    QSettings k = keeps();
    m_volume = qBound(0, k.value(s("volume"), 100).toInt(), 100);
    const QString state = qEnvironmentVariable("XDG_STATE_HOME", QDir::homePath() + s("/.local/state")) + s("/symbiote/player");
    QDir().mkpath(state);
    const QByteArray where = QFile::encodeName(state), loud = QByteArray::number(m_volume);
    const QByteArray out = qgetenv("SYMBIOTE_AUDIO");
    /* The ways of making a picture larger or smaller are those that need no
       table worked out beforehand. They are the quickest ones, and the table was
       seen to come out empty, which is a black film, in seven starts of sixteen
       where there is no card. */
    const std::pair<const char *, const char *> options[] = {
        {"scale", "bicubic_fast"}, {"dscale", "bilinear"}, {"cscale", "bilinear"},
        {"vo", "libmpv"}, {"config", "no"}, {"terminal", "no"}, {"load-scripts", "no"}, {"load-stats-overlay", "no"}, {"load-osd-console", "no"}, {"load-console", "no"}, {"load-auto-profiles", "no"}, {"load-select", "no"}, {"load-positioning", "no"}, {"load-commands", "no"}, {"ytdl", "no"}, {"osc", "no"}, {"osd-level", "0"},
        {"input-default-bindings", "no"}, {"input-vo-keyboard", "no"}, {"idle", "yes"}, {"keep-open", "no"}, {"hwdec", "auto-safe"},
        {"audio-client-name", "Player"}, {"audio-display", "embedded-first"}, {"cover-art-auto", "fuzzy"}, {"sub-auto", "fuzzy"},
        {"volume", loud.constData()}, {"volume-max", "100"}, {"gapless-audio", "weak"}, {"replaygain", "album"}, {"resume-playback", "yes"},
        {"watch-later-dir", where.constData()}, {"watch-later-directory", where.constData()}, {"watch-later-options", "start,aid,sid"},
        {"sub-font", "Inter"}, {"sub-font-size", "44"}, {"sub-border-size", "2.2"}, {"screenshot-format", "png"}, {"background", "#000000"},
        {out.isEmpty() ? nullptr : "ao", out.constData()}};
    for (const auto &[name, v] : options)
        if (name) api->option(m_core->mpv, name, v);    // one it does not know is no harm
    if (api->initialize(m_core->mpv) < 0) {
        m_broken = s("What plays could not be started.");
        return;
    }
    const std::pair<const char *, int> watched[] = {
        {"pause", Mpv::Flag}, {"time-pos", Mpv::Double}, {"duration", Mpv::Double}, {"media-title", Mpv::String}, {"metadata", Mpv::Node}, {"path", Mpv::String},
        {"track-list", Mpv::Node}, {"playlist", Mpv::Node}, {"chapter-list", Mpv::Node}, {"dwidth", Mpv::Int64}, {"dheight", Mpv::Int64},
        {"volume", Mpv::Double}, {"mute", Mpv::Flag}, {"speed", Mpv::Double}, {"paused-for-cache", Mpv::Flag}, {"idle-active", Mpv::Flag}};
    for (const auto &[name, f] : watched)
        api->observe(m_core->mpv, 0, name, f);
    api->onWakeup(m_core->mpv, [](void *me) { QMetaObject::invokeMethod(static_cast<Player *>(me), &Player::drain, Qt::QueuedConnection); }, this);
}

Player::~Player()
{
    if (m_core->mpv) {
        leave();
        m_core->api->onWakeup(m_core->mpv, nullptr, nullptr);
    }
}

void Player::run(const QStringList &command)
{
    if (!m_core->mpv || !m_broken.isEmpty())
        return;
    QList<QByteArray> bytes;
    for (const QString &c : command) bytes << c.toUtf8();
    QVarLengthArray<const char *, 8> args;
    for (const QByteArray &b : bytes) args.append(b.constData());
    args.append(nullptr);
    m_core->api->command(m_core->mpv, 0, args.data());
}

void Player::set(const char *name, const QString &v) { run({s("set"), s(name), v}); }

void Player::drain()
{
    for (;;) {
        const Mpv::Event *e = m_core->api->wait(m_core->mpv, 0);
        if (!e || e->id == Mpv::EvNone)
            return;
        if (e->id == Mpv::EvPropertyChange) {
            const auto *p = static_cast<Mpv::Property *>(e->data);
            QVariant v;
            switch (p->format) {
            case Mpv::String: v = QString::fromUtf8(*static_cast<char **>(p->data)); break;
            case Mpv::Flag: v = bool(*static_cast<int *>(p->data)); break;
            case Mpv::Int64: v = qlonglong(*static_cast<int64_t *>(p->data)); break;
            case Mpv::Double: v = *static_cast<double *>(p->data); break;
            case Mpv::Node: v = value(*static_cast<Mpv::NodeValue *>(p->data)); break;
            default: break;
            }
            heard(p->name, v);
        } else if (e->id == Mpv::EvFileLoaded) {
            m_loaded = true;
            m_failed = 0;
            emit stateChanged();
        } else if (e->id == Mpv::EvEndFile) {
            const auto *end = static_cast<Mpv::EndFile *>(e->data);
            if (end->reason == Mpv::EndError) {
                const QString name = m_path.isEmpty() ? s("That") : QFileInfo(m_path).fileName();
                // -14 is that there is nowhere for the sound to go: it is not the file.
                if (end->error == -14) { emit said(s("No speakers answer. Settings, Sound says what there is.")); run({s("stop"), s("keep-playlist")}); continue; }
                emit said(s("%1 could not be played").arg(name));
                // A list of things that are not music is not gone through for ever.
                if (++m_failed > 20 && !m_again.isEmpty()) setAgain({});
            }
        }
    }
}

void Player::heard(const QByteArray &name, const QVariant &v)
{
    if (name == "time-pos") {
        m_time = v.toDouble();
        emit timeChanged();
    } else if (name == "pause") {
        m_paused = v.toBool();
        emit stateChanged();
    } else if (name == "paused-for-cache") {
        m_waiting = v.toBool();
        emit stateChanged();
    } else if (name == "idle-active") {
        if (v.toBool() && m_loaded) {
            m_loaded = false;
            m_time = 0;
            emit stateChanged();
            emit timeChanged();
        }
    } else if (name == "duration") {
        m_length = v.toDouble();
        emit lengthChanged();
    } else if (name == "chapter-list") {
        m_chapters = v.toList();
        emit lengthChanged();
    } else if (name == "media-title") {
        m_mediaTitle = v.toString();
        emit aboutChanged();
    } else if (name == "path") {
        m_path = v.toString();
        emit aboutChanged();
    } else if (name == "metadata") {
        m_tags.clear();
        const QVariantMap in = v.toMap();
        for (auto i = in.begin(); i != in.end(); ++i) m_tags.insert(i.key().toLower(), i.value());
        emit aboutChanged();
    } else if (name == "dwidth" || name == "dheight") {
        (name == "dwidth" ? m_w : m_h) = v.toInt();
        emit shapeChanged();
    } else if (name == "volume") {
        m_volume = qRound(v.toDouble());
        emit soundChanged();
    } else if (name == "mute") {
        m_muted = v.toBool();
        emit soundChanged();
    } else if (name == "speed") {
        m_speed = v.toDouble();
        emit soundChanged();
    } else if (name == "playlist") {
        m_list.clear();
        m_at = -1;
        for (const QVariant &x : v.toList()) {
            const QVariantMap m = x.toMap();
            const QString p = m.value(s("filename")).toString(), t = m.value(s("title")).toString();
            const bool now = m.value(s("current")).toBool();
            if (now) m_at = int(m_list.size());
            m_list << QVariantMap{{s("key"), m.value(s("id")).toString()}, {s("path"), p}, {s("title"), t.isEmpty() ? QFileInfo(p).completeBaseName() : t}, {s("now"), now}};
        }
        emit listChanged();
    } else if (name == "track-list") {
        m_sounds.clear();
        m_subtitles.clear();
        m_video = m_cover = false;
        for (const QVariant &x : v.toList()) {
            const QVariantMap t = x.toMap();
            const QString kind = t.value(s("type")).toString();
            const bool now = t.value(s("selected")).toBool();
            if (kind == QLatin1String("video")) {
                if (!now) continue;
                const bool art = t.value(s("albumart")).toBool() || t.value(s("image")).toBool();
                (art ? m_cover : m_video) = true;
                continue;
            }
            QVariantList &to = kind == QLatin1String("audio") ? m_sounds : m_subtitles;
            const QString lang = t.value(s("lang")).toString();
            QString label = t.value(s("title")).toString();
            if (!lang.isEmpty() && lang != QLatin1String("und")) {
                const QLocale l(lang);
                const QString long_ = l.language() == QLocale::C ? lang : QLocale::languageToString(l.language());
                label = label.isEmpty() ? long_ : label.contains(long_, Qt::CaseInsensitive) ? label : long_ + s(", ") + label;
            }
            if (label.isEmpty()) label = s("%1 %2").arg(kind == QLatin1String("audio") ? s("Sound") : s("Subtitles")).arg(to.size() + 1);
            to << QVariantMap{{s("id"), t.value(s("id"))}, {s("label"), label}, {s("now"), now}};
        }
        set("panscan", m_cover && !m_video ? s("1") : s("0"));      // a record's picture to its edges
        emit tracksChanged();
    }
}

QString Player::tag(const QString &name) const { return m_tags.value(name).toString().simplified(); }

QString Player::title() const
{
    const QString t = tag(s("title"));
    // A film's own title is as often as not the name of who copied it.
    if (!t.isEmpty() && !isVideo(m_path)) return t;
    return m_path.isEmpty() ? QString() : m_path.contains(QLatin1String("://")) ? m_mediaTitle : QFileInfo(m_path).completeBaseName();
}

void Player::open(const QStringList &paths)
{
    QStringList all = playable(paths);
    int at = 0;
    if (all.size() == 1 && paths.size() == 1 && !QFileInfo(paths[0]).isDir() && !all[0].contains(QLatin1String("://"))) {
        const QString one = all[0];
        if (isSubtitle(one) && m_loaded) return addSubtitles(one);
        const bool film = isVideo(one), song = isAudio(one);
        QStringList beside;
        for (const QFileInfo &f : QDir(QFileInfo(one).absolutePath()).entryInfoList(QDir::Files))
            if (f.absoluteFilePath() == QFileInfo(one).absoluteFilePath() || (film && isVideo(f.fileName())) || (song && isAudio(f.fileName())))
                beside << f.absoluteFilePath();
        inOrder(beside);
        if ((film || song) && beside.size() > 1 && beside.size() < 5000) {
            all = beside;
            at = int(qMax<qsizetype>(0, all.indexOf(QFileInfo(one).absoluteFilePath())));
        }
    }
    if (all.isEmpty()) {
        if (!paths.isEmpty()) emit said(s("There is nothing to play in there"));
        return;
    }
    m_held = all;
    m_heldAt = at;
    if (m_ready) screenReady();
}

void Player::screenReady()
{
    const bool again = m_ready;
    m_ready = true;
    if (m_held.isEmpty()) {
        // The screen was taken away and is back: the picture was put out with it.
        if (again && m_loaded) {
            set("vid", s("no"));
            set("vid", s("auto"));
        }
        return;
    }
    leave();
    run({s("stop")});
    run({s("playlist-clear")});
    for (const QString &p : std::as_const(m_held)) run({s("loadfile"), p, s("append")});
    set("playlist-pos", QString::number(m_heldAt));
    if (m_mixed) run({s("playlist-shuffle")});
    set("pause", s("no"));
    m_held.clear();
}

void Player::add(const QStringList &paths)
{
    if (!m_loaded) return open(paths);
    const QStringList all = playable(paths);
    if (all.size() == 1 && isSubtitle(all[0])) return addSubtitles(all[0]);
    for (const QString &p : all) run({s("loadfile"), p, s("append")});
    if (!all.isEmpty()) emit said(all.size() == 1 ? s("Added to the list") : s("%1 added to the list").arg(all.size()));
}

void Player::toggle()
{
    if (!m_loaded && m_list.size()) return pick(0);      // it came to the end
    set("pause", m_paused ? s("no") : s("yes"));
}
void Player::play() { if (!playing()) toggle(); }
void Player::pause() { if (playing()) set("pause", s("yes")); }

void Player::seek(double t, bool exact)
{
    if (!m_loaded) return;
    t = qBound(0.0, t, m_length > 0 ? qMax(0.0, m_length - 0.05) : t);
    run({s("seek"), QString::number(t, 'f', 3), exact ? s("absolute+exact") : s("absolute+keyframes")});
    m_time = t;
    emit timeChanged();
    emit sought(t);
}
void Player::by(double d) { seek(m_time + d); }
void Player::step(int n) { run({n > 0 ? s("frame-step") : s("frame-back-step")}); }

void Player::next()
{
    leave();
    if (m_at + 1 < m_list.size() || m_again == QLatin1String("all")) run({s("playlist-next"), s("force")});
    else emit said(s("That was the last one"));
}

void Player::back()
{
    // Pressed once it starts again, and pressed at the start it is the one before.
    if (m_time > 4 || m_at <= 0) return seek(0);
    leave();
    run({s("playlist-prev")});
}

void Player::pick(int i)
{
    leave();
    set("playlist-pos", QString::number(i));
    set("pause", s("no"));
}
void Player::leaveOut(int i) { run({s("playlist-remove"), QString::number(i)}); }
void Player::move(int from, int to) { run({s("playlist-move"), QString::number(from), QString::number(to > from ? to + 1 : to)}); }

void Player::track(const QString &kind, int id) { set(kind == QLatin1String("sound") ? "aid" : "sid", id > 0 ? QString::number(id) : s("no")); }

void Player::addSubtitles(const QString &path)
{
    run({s("sub-add"), path, s("select")});
    emit said(s("With the subtitles in %1").arg(QFileInfo(path).fileName()));
}

QString Player::picture()
{
    if (!m_video) return {};
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    QDir().mkpath(dir);
    QString name = QFileInfo(m_path).completeBaseName().left(80) + s(" ") + clock(m_time).replace(u':', u'.');
    QString to = dir + u'/' + name + s(".png");
    for (int i = 2; QFileInfo::exists(to); ++i) to = dir + u'/' + name + s(" %1.png").arg(i);
    run({s("screenshot-to-file"), to, s("subtitles")});
    return to;
}

void Player::leave()
{
    // A song starts at its start, and so does a film that was seen to the end.
    if (m_loaded && m_length > 600 && m_time > 30 && m_time < m_length * 0.96) {
        const char *args[] = {"write-watch-later-config", nullptr};
        m_core->api->commandNow(m_core->mpv, args);
    }
}

void Player::setVolume(int v)
{
    v = qBound(0, v, 100);
    set("volume", QString::number(v));
    if (m_muted && v > 0) setMuted(false);
    keeps().setValue(s("volume"), v);
}
void Player::setMuted(bool on) { set("mute", on ? s("yes") : s("no")); }
void Player::setLift(double l)
{
    if (l == m_lift) return;
    m_lift = l;
    set("sub-pos", QString::number(qBound(50, qRound(100 - l * 100), 100)));
}
void Player::setSpeed(double v) { set("speed", QString::number(qBound(0.25, v, 4.0))); }

void Player::setAgain(const QString &how)
{
    m_again = how;
    set("loop-file", how == QLatin1String("one") ? s("inf") : s("no"));
    set("loop-playlist", how == QLatin1String("all") ? s("inf") : s("no"));
    emit listChanged();
}

void Player::setMixed(bool on)
{
    if (on == m_mixed) return;
    m_mixed = on;
    run({on ? s("playlist-shuffle") : s("playlist-unshuffle")});
    emit listChanged();
}
