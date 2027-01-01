#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QMutex>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQuickItem>
#include <QSize>
#include <QThread>
#include <QTimer>
#include <QVariantList>

#include <atomic>

/* What a camera gives: as it came, and in which way it is written. */
struct Shot {
    QByteArray data;
    quint32 format = 0;     // V4L2_PIX_FMT_…
    QSize size;
    int stride = 0;
    QImage image() const;
};

/* One way in which a camera can work. */
struct CameraMode { quint32 format = 0; QSize size; double rate = 0; };

/* Takes pictures out of a camera, on a thread of its own, for as long as it
 * lives. The light of the camera is on for just as long. */
class CameraTap : public QThread
{
    Q_OBJECT
public:
    CameraTap(const QString &device, const CameraMode &mode) : m_device(device), m_mode(mode) {}
    ~CameraTap() override { m_stop = true; wait(); }
    /** The last one, once. */
    Shot take();
signals:
    void came();
    void ended(const QString &why);
protected:
    void run() override;
private:
    QString work();
    QString m_device;
    CameraMode m_mode;
    std::atomic<bool> m_stop{false};
    QMutex m_lock;
    Shot m_last;
    bool m_told = false;
};

/* The camera: what it sees, pictures of it, and films. */
class Camera : public QObject
{
    Q_OBJECT
    /** [{ v: device, t: name }] */
    Q_PROPERTY(QVariantList cameras READ cameras NOTIFY camerasChanged)
    Q_PROPERTY(QString device READ device WRITE setDevice NOTIFY deviceChanged)
    /** [{ v: "1280x720", t: "1280 × 720" }], the largest first. */
    Q_PROPERTY(QVariantList sizes READ sizes NOTIFY deviceChanged)
    Q_PROPERTY(QString size READ size WRITE setSize NOTIFY deviceChanged)
    /** Somebody is looking. */
    Q_PROPERTY(bool wanted READ wanted WRITE setWanted NOTIFY stateChanged)
    /** There is a picture. */
    Q_PROPERTY(bool live READ live NOTIFY stateChanged)
    Q_PROPERTY(QString why READ why NOTIFY stateChanged)
    Q_PROPERTY(double shape READ shape NOTIFY shapeChanged)
    Q_PROPERTY(bool filming READ filming NOTIFY filmChanged)
    Q_PROPERTY(bool finishing READ finishing NOTIFY filmChanged)
    Q_PROPERTY(int seconds READ seconds NOTIFY filmChanged)

public:
    explicit Camera(QObject *parent = nullptr);
    ~Camera() override;

    QVariantList cameras() const { return m_cameras; }
    QString device() const { return m_device; }
    void setDevice(const QString &d);
    QVariantList sizes() const;
    QString size() const;
    void setSize(const QString &s);
    bool wanted() const { return m_wanted; }
    void setWanted(bool on);
    bool live() const { return m_live; }
    QString why() const { return m_why; }
    double shape() const { return m_shape; }
    bool filming() const { return m_filming; }
    bool finishing() const { return m_finishing; }
    int seconds() const { return m_filming ? int(m_since.elapsed() / 1000) : 0; }
    const QImage &seen() const { return m_seen; }

    Q_INVOKABLE void look();
    /** The next picture that comes goes in Pictures/Camera. */
    Q_INVOKABLE void photo() { m_due = true; }
    Q_INVOKABLE void film(bool sound);
    Q_INVOKABLE void stop();

    void arrived(const Shot &s);
    /** The best way to get this size, or the best size there is. */
    static CameraMode choose(const QList<CameraMode> &modes, const QSize &want);
    static QList<CameraMode> modesOf(const QString &device);
    static QString placeFor(const QString &folder, const QString &ending);

signals:
    void camerasChanged();
    void deviceChanged();
    void stateChanged();
    void shapeChanged();
    void filmChanged();
    void frame();
    void taken(const QString &path);
    void filmed(const QString &path);
    void failed(const QString &why);

private:
    void start();
    void startFilm(const Shot &s);
    void endFilm();
    QByteArray sound(qint64 at);
    static constexpr int Rate = 48000;
public:
    /** How often an encoder that is ending is looked at, in thousandths, and how
     *  many times it may be found where it was. */
    static inline int Look = 10000, Patience = 12;
private:
    QVariantList m_cameras;
    QString m_device, m_why, m_film, m_heard;
    QList<CameraMode> m_modes;
    QSize m_want;
    CameraTap *m_tap = nullptr;
    QProcess *m_maker = nullptr;
    QProcess m_mic;
    QByteArray m_pcm;       // heard and not yet in the film
    qint64 m_told = 0;      // how much of it is, in samples
    QImage m_seen;
    QElapsedTimer m_since;
    QTimer m_tick, m_watch;
    double m_shape = 16.0 / 9;
    quint32 m_filmFormat = 0;
    QSize m_filmSize;
    bool m_wanted = false, m_live = false, m_due = false, m_filming = false, m_finishing = false, m_sound = true, m_deaf = true, m_warned = false;
};

/* Where it is seen. */
class CameraView : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(Camera *camera READ camera WRITE setCamera NOTIFY cameraChanged)
    /** As in a mirror. Only here: what is kept is as the others see it. */
    Q_PROPERTY(bool mirrored MEMBER m_mirrored WRITE setMirrored NOTIFY cameraChanged)
public:
    explicit CameraView(QQuickItem *parent = nullptr) : QQuickItem(parent) { setFlag(ItemHasContents); }
    Camera *camera() const { return m_camera; }
    void setCamera(Camera *c);
    void setMirrored(bool on) { if (on != m_mirrored) { m_mirrored = on; update(); emit cameraChanged(); } }
signals:
    void cameraChanged();
protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
private:
    QPointer<Camera> m_camera;
    bool m_mirrored = true;
};
