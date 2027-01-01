#pragma once

#include <QDateTime>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QVariantList>

/* What the clock keeps: alarms, timers, cities and the stopwatch.
 *
 * The window writes it and the desktop reads it (Ringer.h), so that an alarm
 * rings with the window closed. Nobody writes but the window: an alarm for once
 * says when it is for, and has gone by when that has gone by. */
namespace Hours {

QString file();
QVariantMap read();
bool write(const QVariantMap &all);

/** When `alarm` rings next after `now`, in ms, or 0. */
qint64 next(const QVariantMap &alarm, const QDateTime &now);
/** The next time the clock says h:m. */
qint64 once(int h, int m, const QDateTime &now);

} // namespace Hours

class Clock : public QObject
{
    Q_OBJECT
    /** [{ id, h, m, days: [1..7], name, tone, on, at }], by the hour */
    Q_PROPERTY(QVariantList alarms READ alarms NOTIFY changed)
    /** [{ id, name, length, ends, left, tone }]; `left` when it is held, in ms */
    Q_PROPERTY(QVariantList timers READ timers NOTIFY changed)
    /** The zones of the world that are kept in sight, as IANA names. */
    Q_PROPERTY(QStringList zones READ zones NOTIFY changed)
    /** { began, kept, laps: [ms] }; `began` is 0 while it stands. */
    Q_PROPERTY(QVariantMap watch READ watch NOTIFY changed)
    Q_PROPERTY(QStringList tones READ tones CONSTANT)
    Q_PROPERTY(QString here READ here CONSTANT)

public:
    explicit Clock(QObject *parent = nullptr);
    ~Clock() override { hush(); }

    QVariantList alarms() const { return m_all.value(QStringLiteral("alarms")).toList(); }
    QVariantList timers() const { return m_all.value(QStringLiteral("timers")).toList(); }
    QStringList zones() const { return m_all.value(QStringLiteral("zones")).toStringList(); }
    QVariantMap watch() const { return m_all.value(QStringLiteral("watch")).toMap(); }
    QStringList tones() const;
    QString here() const;

    /** A new one has no id. Setting one turns it on. */
    Q_INVOKABLE void setAlarm(const QVariantMap &alarm);
    Q_INVOKABLE void turn(const QString &id, bool on);
    Q_INVOKABLE void dropAlarm(const QString &id);
    /** ms, or 0 when it is off. */
    Q_INVOKABLE double rings(const QVariantMap &alarm) const;

    Q_INVOKABLE void startTimer(double ms, const QString &name, const QString &tone);
    /** Hold it, or let it go on. */
    Q_INVOKABLE void holdTimer(const QString &id);
    Q_INVOKABLE void again(const QString &id);
    Q_INVOKABLE void dropTimer(const QString &id);

    Q_INVOKABLE void addZone(const QString &zone);
    Q_INVOKABLE void dropZone(const QString &zone);
    /** { zone, city, land, offset (min from UTC), ahead (min from here) } at `ms`. */
    Q_INVOKABLE QVariantMap about(const QString &zone, double ms) const;
    /** Zones by city, country or name, the best first. */
    Q_INVOKABLE QVariantList find(const QString &text) const;

    Q_INVOKABLE void startWatch();
    Q_INVOKABLE void stopWatch();
    Q_INVOKABLE void lap();
    Q_INVOKABLE void clearWatch();

    Q_INVOKABLE void play(const QString &tone);
    Q_INVOKABLE void hush();

signals:
    void changed();
    void failed(const QString &why);

private:
    void put(const QString &key, const QVariant &v);
    int find(const QVariantList &in, const QString &id) const;

    QVariantMap m_all;
    QProcess m_player;
};
