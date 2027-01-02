#pragma once

#include <QDateTime>
#include <QObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantMap>

/* What Survival knows by itself, with nothing to ask anybody: how long the
 * battery lasts, when the sun goes down, and Morse. */
class Survive : public QObject
{
    Q_OBJECT
    /** { there, mains, percent, wh, full, watts, left (min), health } of all the batteries together */
    Q_PROPERTY(QVariantMap battery MEMBER m_battery NOTIFY batteryChanged)
    Q_PROPERTY(bool sounding READ sounding NOTIFY soundingChanged)

public:
    explicit Survive(QObject *parent = nullptr);
    ~Survive() override { hush(); }

    Q_INVOKABLE void look();
    bool sounding() const { return m_player.state() != QProcess::NotRunning; }

    /** What the sky does on the day of `when` there: { rise, set, dawn, dusk,
     *  noon } as ms or NaN when it does not happen, { up, high } for the sun
     *  now, { day, lit, moon } for the moon. */
    Q_INVOKABLE static QVariantMap sky(double lat, double lon, const QDateTime &when);
    /** ".... . .-.. .-.. ---", with " / " between words. Letters there are no signs for are left out. */
    Q_INVOKABLE static QString toMorse(const QString &text);
    Q_INVOKABLE static QString fromMorse(const QString &signs);
    /** On and off in units, beginning with on: what a light or a sound does. */
    Q_INVOKABLE static QVariantList beats(const QString &signs);
    /** Plays it, `unit` ms to a dot. */
    Q_INVOKABLE QString sound(const QString &signs, int unit, bool again);
    /** A beat of 110 a minute, to push a chest to. */
    Q_INVOKABLE QString beat();
    Q_INVOKABLE void hush();
    static QByteArray wav(const QVariantList &beats, int unit, int pause);

signals:
    void batteryChanged();
    void soundingChanged();

private:
    QString play(const QByteArray &wav, bool again);
    QVariantMap m_battery;
    QTimer m_tick;
    QProcess m_player;
    QTemporaryDir m_room;
    bool m_again = false;
};
