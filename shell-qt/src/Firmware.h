#pragma once

#include <QFileSystemWatcher>
#include <QMap>
#include <QObject>
#include <QVariantList>

/*
 * Newer firmware for the computer, its drives and what is plugged into it.
 *
 * symbiote-firmware asks fwupd as root, in a unit of its own, and writes down
 * how it is going; this starts it and reads that.
 */
class Firmware : public QObject
{
    Q_OBJECT
    /** "", "checking", "ready", "installing", "done", "restart", "shutdown" or "failed" */
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    /** Seconds since 1970, 0 when nobody has looked yet */
    Q_PROPERTY(double checked READ checked NOTIFY changed)
    /** The parts that can get firmware this way: [{ name, version }] */
    Q_PROPERTY(QVariantList parts MEMBER m_parts NOTIFY changed)
    /** [{ id, name, vendor, here, there, what, notes, urgency, size, plug, restart, locks }] */
    Q_PROPERTY(QVariantList news MEMBER m_news NOTIFY changed)

public:
    explicit Firmware(QObject *parent = nullptr);

    QString state() const;
    bool busy() const { return m_asked || state() == QLatin1String("checking") || state() == QLatin1String("installing"); }
    int percent() const { return m_said.value(QStringLiteral("percent")).toInt(); }
    QString step() const { return m_said.value(QStringLiteral("step")); }
    QString error() const { return m_error.isEmpty() ? m_said.value(QStringLiteral("error")) : m_error; }
    double checked() const { return m_said.value(QStringLiteral("checked")).toDouble(); }

    Q_INVOKABLE void check() { start(QStringLiteral("check")); }
    Q_INVOKABLE void install(const QString &id);

signals:
    void changed();

private:
    void start(const QString &what);
    void readState();

    const QString m_dir;
    bool m_asked = false;
    QString m_error;
    QMap<QString, QString> m_said;
    QVariantList m_parts, m_news;
    QFileSystemWatcher m_watch;
};
