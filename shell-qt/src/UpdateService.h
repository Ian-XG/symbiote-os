#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QVariantList>

/*
 * System updates, for Settings.
 *
 * symbiote-update does the work as root, in a systemd unit of its own, and
 * writes down how it is going; this starts it and reads that. An update goes on
 * if Settings is closed, and if the whole desktop is.
 */
class UpdateService : public QObject
{
    Q_OBJECT
    /** "idle", "checking", "ready", "installing", "done" or "failed". */
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int security READ security NOTIFY changed)
    /** How much there is to download, as "84 MB". */
    Q_PROPERTY(QString size READ size NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    /** How many the last install brought. */
    Q_PROPERTY(int installed READ installed NOTIFY changed)
    /** Something that only a restart puts into use was updated. */
    Q_PROPERTY(bool restart READ restart NOTIFY changed)
    /** Seconds since 1970, 0 when nobody has looked since the start. */
    Q_PROPERTY(double checked READ checked NOTIFY changed)
    /** A Symbiote OS newer than this one, or "". */
    Q_PROPERTY(QString release READ release NOTIFY changed)
    /** That one can be installed from here, and not only downloaded. */
    Q_PROPERTY(bool reachable READ reachable NOTIFY changed)
    /** The Symbiote OS that was just installed, or "". */
    Q_PROPERTY(QString desktop READ desktop NOTIFY changed)
    /** Running from the medium: there is nothing to update. */
    Q_PROPERTY(bool live READ live CONSTANT)
    /** [{ name, here, there, security }] */
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)

public:
    explicit UpdateService(QObject *parent = nullptr);

    QString state() const;
    bool busy() const { return m_asked || state() == QLatin1String("checking") || state() == QLatin1String("installing"); }
    int count() const { return m_said.value(QStringLiteral("count")).toInt(); }
    int security() const { return m_said.value(QStringLiteral("security")).toInt(); }
    QString size() const;
    int percent() const { return m_said.value(QStringLiteral("percent")).toInt(); }
    QString step() const { return m_said.value(QStringLiteral("step")); }
    QString error() const { return m_error.isEmpty() ? m_said.value(QStringLiteral("error")) : m_error; }
    int installed() const { return m_said.value(QStringLiteral("installed")).toInt(); }
    bool restart() const { return m_said.value(QStringLiteral("restart")) == QLatin1String("yes"); }
    double checked() const { return m_said.value(QStringLiteral("checked")).toDouble(); }
    QString release() const;
    bool reachable() const { return !m_live && m_said.value(QStringLiteral("reachable")) == QLatin1String("yes"); }
    QString desktop() const { return m_said.value(QStringLiteral("desktop")); }
    bool live() const { return m_live; }
    QVariantList list() const { return m_list; }

    Q_INVOKABLE void check() { start(QStringLiteral("check")); }
    Q_INVOKABLE void install() { start(QStringLiteral("install")); }
    Q_INVOKABLE void installDesktop() { start(QStringLiteral("desktop")); }

    /** Whether version a comes after version b: "2.10" after "2.9". */
    static bool newer(const QString &a, const QString &b);

signals:
    void changed();
    /** An install ended, one way or the other. */
    void finished(bool well);

private:
    void start(const QString &what);
    void read();

    QString m_dir;
    QString m_version;
    QMap<QString, QString> m_said;
    QVariantList m_list;
    QString m_error;
    bool m_asked = false;
    bool m_live = false;
    QFileSystemWatcher m_watch;
};
