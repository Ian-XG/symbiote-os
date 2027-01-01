#pragma once

#include "Mpv.h"

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <memory>
#include <mutex>

/* What plays. One of it is shared by the player, which tells it what to do,
 * and by the screen, which draws with it on another thread: the last of them
 * to let go ends it. */
struct Core {
    const Mpv::Api *api = nullptr;
    Mpv::Handle *mpv = nullptr;
    /* A frame is announced from a thread of the library's, and may be while the
       window is being closed. */
    std::mutex lock;
    QObject *screen = nullptr;
    void frame()
    {
        const std::lock_guard<std::mutex> held(lock);
        if (screen) QMetaObject::invokeMethod(screen, "update", Qt::QueuedConnection);
    }
    void show(QObject *on)
    {
        const std::lock_guard<std::mutex> held(lock);
        screen = on;
    }
    ~Core() { if (mpv) api->destroy(mpv); }
};

/* Video and music. The library decodes; everything seen is ours. */
class Player : public QObject
{
    Q_OBJECT
    /** Why nothing can be played at all, or nothing. */
    Q_PROPERTY(QString broken READ broken CONSTANT)
    Q_PROPERTY(bool playing READ playing NOTIFY stateChanged)
    /** There is something open. */
    Q_PROPERTY(bool loaded READ loaded NOTIFY stateChanged)
    Q_PROPERTY(bool waiting READ waiting NOTIFY stateChanged)
    Q_PROPERTY(double time READ time NOTIFY timeChanged)
    Q_PROPERTY(double length READ length NOTIFY lengthChanged)
    Q_PROPERTY(QString title READ title NOTIFY aboutChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY aboutChanged)
    Q_PROPERTY(QString album READ album NOTIFY aboutChanged)
    /** It moves, and is not the picture on a record. */
    Q_PROPERTY(bool video READ video NOTIFY tracksChanged)
    Q_PROPERTY(bool cover READ cover NOTIFY tracksChanged)
    Q_PROPERTY(double shape READ shape NOTIFY shapeChanged)
    /** [{ id, label, now }] */
    Q_PROPERTY(QVariantList sounds READ sounds NOTIFY tracksChanged)
    Q_PROPERTY(QVariantList subtitles READ subtitles NOTIFY tracksChanged)
    /** [{ key, title, path, now }] */
    Q_PROPERTY(QVariantList list READ list NOTIFY listChanged)
    Q_PROPERTY(int at READ at NOTIFY listChanged)
    Q_PROPERTY(QVariantList chapters READ chapters NOTIFY lengthChanged)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY soundChanged)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY soundChanged)
    Q_PROPERTY(double speed READ speed WRITE setSpeed NOTIFY soundChanged)
    /** How far from the foot the subtitles are, of the height. */
    Q_PROPERTY(double lift MEMBER m_lift WRITE setLift NOTIFY soundChanged)
    /** "", "all" or "one". */
    Q_PROPERTY(QString again READ again WRITE setAgain NOTIFY listChanged)
    Q_PROPERTY(bool mixed READ mixed WRITE setMixed NOTIFY listChanged)

public:
    explicit Player(QObject *parent = nullptr);
    ~Player() override;

    std::shared_ptr<Core> core() const { return m_core; }
    /** There is somewhere to draw; until then nothing is opened. */
    void screenReady();

    QString broken() const { return m_broken; }
    bool playing() const { return m_loaded && !m_paused; }
    bool loaded() const { return m_loaded; }
    bool waiting() const { return m_waiting; }
    double time() const { return m_time; }
    double length() const { return m_length; }
    QString title() const;
    QString artist() const { return tag(QStringLiteral("artist")); }
    QString album() const { return tag(QStringLiteral("album")); }
    bool video() const { return m_video; }
    bool cover() const { return m_cover; }
    double shape() const { return m_w > 0 && m_h > 0 ? double(m_w) / m_h : 16.0 / 9; }
    QVariantList sounds() const { return m_sounds; }
    QVariantList subtitles() const { return m_subtitles; }
    QVariantList list() const { return m_list; }
    int at() const { return m_at; }
    QVariantList chapters() const { return m_chapters; }
    int volume() const { return m_volume; }
    void setVolume(int v);
    bool muted() const { return m_muted; }
    void setMuted(bool on);
    void setLift(double l);
    double speed() const { return m_speed; }
    void setSpeed(double v);
    QString again() const { return m_again; }
    void setAgain(const QString &how);
    bool mixed() const { return m_mixed; }
    void setMixed(bool on);

    /** One file brings the others of its kind in its folder after it. */
    Q_INVOKABLE void open(const QStringList &paths);
    Q_INVOKABLE void add(const QStringList &paths);
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void seek(double t, bool exact = true);
    Q_INVOKABLE void by(double seconds);
    Q_INVOKABLE void step(int frames);
    Q_INVOKABLE void next();
    Q_INVOKABLE void back();
    Q_INVOKABLE void pick(int i);
    Q_INVOKABLE void leaveOut(int i);
    Q_INVOKABLE void move(int from, int to);
    /** "sound" or "subtitle"; 0 for none. */
    Q_INVOKABLE void track(const QString &kind, int id);
    Q_INVOKABLE void addSubtitles(const QString &path);
    /** The frame that is seen, as a picture in Pictures; its path. */
    Q_INVOKABLE QString picture();
    /** Remember where it was left, if it is long. */
    Q_INVOKABLE void leave();

    /** What of these can be played, folders looked into, in order. */
    static QStringList playable(const QStringList &paths);
    static bool isVideo(const QString &path);
    static bool isAudio(const QString &path);
    static bool isSubtitle(const QString &path);
    Q_INVOKABLE QStringList endings() const;
    Q_INVOKABLE static QString clock(double seconds);

signals:
    void stateChanged();
    void timeChanged();
    void lengthChanged();
    void aboutChanged();
    void tracksChanged();
    void shapeChanged();
    void listChanged();
    void soundChanged();
    void sought(double t);
    void said(const QString &text);

private:
    void drain();
    void heard(const QByteArray &name, const QVariant &v);
    void run(const QStringList &command);
    void set(const char *name, const QString &v);
    QString tag(const QString &name) const;

    std::shared_ptr<Core> m_core;
    QString m_broken, m_mediaTitle, m_again, m_path;
    QVariantMap m_tags;
    QVariantList m_list, m_sounds, m_subtitles, m_chapters;
    QStringList m_held;
    int m_heldAt = 0, m_at = -1, m_volume = 100, m_w = 0, m_h = 0, m_failed = 0;
    double m_time = 0, m_length = 0, m_speed = 1, m_lift = 0;
    bool m_ready = false, m_loaded = false, m_paused = false, m_waiting = false, m_muted = false, m_mixed = false, m_video = false, m_cover = false;
};
