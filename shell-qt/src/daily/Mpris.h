#pragma once

#include "Player.h"

#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QUrl>

/* So that the keys on the keyboard and on a headset, and the card on the
 * taskbar, work on this player as they do on any other: MPRIS 2. */
class MprisRoot : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(bool CanQuit READ yes CONSTANT)
    Q_PROPERTY(bool CanRaise READ yes CONSTANT)
    Q_PROPERTY(bool HasTrackList READ no CONSTANT)
    Q_PROPERTY(QString Identity READ identity CONSTANT)
    Q_PROPERTY(QString DesktopEntry READ entry CONSTANT)
    Q_PROPERTY(QStringList SupportedUriSchemes READ schemes CONSTANT)
    Q_PROPERTY(QStringList SupportedMimeTypes READ types CONSTANT)
public:
    explicit MprisRoot(QObject *on) : QDBusAbstractAdaptor(on) {}
    bool yes() const { return true; }
    bool no() const { return false; }
    QString identity() const { return QStringLiteral("Player"); }
    QString entry() const { return QStringLiteral("symbiote.player"); }
    QStringList schemes() const { return {QStringLiteral("file")}; }
    QStringList types() const { return {}; }
public slots:
    void Raise() { emit raise(); }
    void Quit() { emit quit(); }
signals:
    void raise();
    void quit();
};

class MprisPlayer : public QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus READ status)
    Q_PROPERTY(QString LoopStatus READ loop WRITE setLoop)
    Q_PROPERTY(double Rate READ rate WRITE setRate)
    Q_PROPERTY(bool Shuffle READ shuffle WRITE setShuffle)
    Q_PROPERTY(QVariantMap Metadata READ metadata)
    Q_PROPERTY(double Volume READ volume WRITE setVolume)
    Q_PROPERTY(qlonglong Position READ position)
    Q_PROPERTY(double MinimumRate READ slowest CONSTANT)
    Q_PROPERTY(double MaximumRate READ fastest CONSTANT)
    Q_PROPERTY(bool CanGoNext READ hasNext)
    Q_PROPERTY(bool CanGoPrevious READ open)
    Q_PROPERTY(bool CanPlay READ open)
    Q_PROPERTY(bool CanPause READ open)
    Q_PROPERTY(bool CanSeek READ open)
    Q_PROPERTY(bool CanControl READ yes CONSTANT)
public:
    MprisPlayer(QObject *on, Player *p) : QDBusAbstractAdaptor(on), m_p(p)
    {
        connect(p, &Player::stateChanged, this, [this] { tell({{QStringLiteral("PlaybackStatus"), status()}, {QStringLiteral("CanPlay"), open()}, {QStringLiteral("CanGoPrevious"), open()}, {QStringLiteral("CanGoNext"), hasNext()}, {QStringLiteral("CanPause"), open()}, {QStringLiteral("CanSeek"), open()}}); });
        const auto about = [this] { tell({{QStringLiteral("Metadata"), metadata()}, {QStringLiteral("CanGoNext"), hasNext()}, {QStringLiteral("CanGoPrevious"), open()}}); };
        connect(p, &Player::aboutChanged, this, about);
        connect(p, &Player::lengthChanged, this, about);
        connect(p, &Player::listChanged, this, about);
        connect(p, &Player::sought, this, [this](double t) { emit Seeked(qlonglong(t * 1e6)); });
    }
    bool yes() const { return true; }
    bool open() const { return m_p->loaded() || !m_p->list().isEmpty(); }
    bool hasNext() const { return m_p->at() + 1 < m_p->list().size() || !m_p->again().isEmpty(); }
    double slowest() const { return 0.25; }
    double fastest() const { return 4; }
    QString status() const { return m_p->playing() ? QStringLiteral("Playing") : m_p->loaded() ? QStringLiteral("Paused") : QStringLiteral("Stopped"); }
    QString loop() const { return m_p->again() == QLatin1String("one") ? QStringLiteral("Track") : m_p->again() == QLatin1String("all") ? QStringLiteral("Playlist") : QStringLiteral("None"); }
    void setLoop(const QString &l) { m_p->setAgain(l == QLatin1String("Track") ? QStringLiteral("one") : l == QLatin1String("Playlist") ? QStringLiteral("all") : QString()); }
    double rate() const { return m_p->speed(); }
    void setRate(double r) { if (r > 0) m_p->setSpeed(r); else m_p->pause(); }
    bool shuffle() const { return m_p->mixed(); }
    void setShuffle(bool on) { m_p->setMixed(on); }
    double volume() const { return m_p->volume() / 100.0; }
    void setVolume(double v) { m_p->setVolume(qRound(v * 100)); }
    qlonglong position() const { return qlonglong(m_p->time() * 1e6); }
    QVariantMap metadata() const
    {
        if (!open()) return {};
        QVariantMap m{{QStringLiteral("mpris:trackid"), QVariant::fromValue(QDBusObjectPath(QStringLiteral("/org/symbiote/Player/%1").arg(qMax(0, m_p->at()))))},
                      {QStringLiteral("xesam:title"), m_p->title()}};
        if (m_p->length() > 0) m.insert(QStringLiteral("mpris:length"), qlonglong(m_p->length() * 1e6));
        if (!m_p->artist().isEmpty()) m.insert(QStringLiteral("xesam:artist"), QStringList{m_p->artist()});
        if (!m_p->album().isEmpty()) m.insert(QStringLiteral("xesam:album"), m_p->album());
        return m;
    }
public slots:
    void Next() { m_p->next(); }
    void Previous() { m_p->back(); }
    void Pause() { m_p->pause(); }
    void PlayPause() { m_p->toggle(); }
    void Stop() { m_p->pause(); }
    void Play() { m_p->play(); }
    void Seek(qlonglong by) { m_p->by(by / 1e6); }
    void SetPosition(const QDBusObjectPath &, qlonglong at) { m_p->seek(at / 1e6); }
    void OpenUri(const QString &uri)
    {
        const QUrl u(uri);
        if (u.isLocalFile()) m_p->open({u.toLocalFile()});
    }
signals:
    void Seeked(qlonglong Position);
private:
    void tell(const QVariantMap &what)
    {
        // Said once for each thing that is new: a position is not news.
        QVariantMap fresh;
        for (auto i = what.begin(); i != what.end(); ++i)
            if (m_told.value(i.key()) != i.value()) fresh.insert(i.key(), i.value());
        if (fresh.isEmpty()) return;
        m_told.insert(fresh);
        QDBusMessage m = QDBusMessage::createSignal(QStringLiteral("/org/mpris/MediaPlayer2"), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        m << QStringLiteral("org.mpris.MediaPlayer2.Player") << fresh << QStringList();
        QDBusConnection::sessionBus().send(m);
    }
    Player *m_p;
    QVariantMap m_told;
};

/** What the adaptors hang from; made by the window. */
class Mpris : public QObject
{
    Q_OBJECT
    Q_PROPERTY(Player *player READ player WRITE setPlayer NOTIFY playerChanged)
public:
    static QString service() { return QStringLiteral("org.mpris.MediaPlayer2.symbiote"); }
    using QObject::QObject;
    Player *player() const { return m_player; }
    void setPlayer(Player *p)
    {
        if (m_player || !p) return;
        m_player = p;
        auto *root = new MprisRoot(this);
        connect(root, &MprisRoot::raise, this, &Mpris::raise);
        connect(root, &MprisRoot::quit, this, &Mpris::quit);
        new MprisPlayer(this, p);
        QDBusConnection bus = QDBusConnection::sessionBus();
        bus.registerObject(QStringLiteral("/org/mpris/MediaPlayer2"), this, QDBusConnection::ExportAdaptors);
        // A second one has a name of its own.
        if (!bus.registerService(service()))
            bus.registerService(service() + QStringLiteral(".instance%1").arg(QCoreApplication::applicationPid()));
        emit playerChanged();
    }
signals:
    void raise();
    void quit();
    void playerChanged();
private:
    Player *m_player = nullptr;
};
