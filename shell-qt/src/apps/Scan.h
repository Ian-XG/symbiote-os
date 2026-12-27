#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QVariantList>
#include <QXmlStreamReader>

/* nmap, with its answers in a list instead of a page.
 *
 * It is nmap that scans: the command is shown before and after, word for word,
 * to be learned from and used again. What is typed as a target can only be a
 * target. Nothing goes through a shell, and nothing that starts with a dash is
 * passed on, so a pasted "address" cannot be an option that writes files. */
class Scan : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool running READ running NOTIFY changed)
    Q_PROPERTY(qreal portion MEMBER m_portion NOTIFY changed)
    Q_PROPERTY(QString doing MEMBER m_doing NOTIFY changed)
    Q_PROPERTY(QString error MEMBER m_error NOTIFY changed)
    /** [{ address, name, vendor, os, state, ports: [{ port, proto, state, service, version, notes }] }] */
    Q_PROPERTY(QVariantList hosts MEMBER m_hosts NOTIFY hostsChanged)
    Q_PROPERTY(QString summary MEMBER m_summary NOTIFY changed)
    Q_PROPERTY(bool installed READ installed CONSTANT)

public:
    explicit Scan(QObject *parent = nullptr) : QObject(parent) {}
    ~Scan() override;

    bool running() const { return !m_nmap.isNull(); }
    bool installed() const;

    Q_INVOKABLE QStringList arguments(const QString &targets, const QString &kind, const QString &ports) const;
    Q_INVOKABLE QString command(const QString &targets, const QString &kind, const QString &ports) const;
    /** Why these cannot be scanned, or nothing. */
    Q_INVOKABLE QString wrong(const QString &targets, const QString &ports) const;
    Q_INVOKABLE void start(const QString &targets, const QString &kind, const QString &ports);
    Q_INVOKABLE void stop();
    /** The network this machine is in, as 192.168.1.0/24. */
    Q_INVOKABLE QString ownNetwork() const;
    /** What nmap wrote, for whatever else reads it. */
    Q_INVOKABLE QString save(const QString &path) const;
    Q_INVOKABLE bool canSave() const { return !m_raw.isEmpty() && !running(); }

    void feed(const QByteArray &xml);       // also for the tests

signals:
    void changed();
    void hostsChanged();

private:
    QPointer<QProcess> m_nmap;
    QXmlStreamReader m_xml;
    QByteArray m_raw;
    QString m_doing, m_error, m_summary;
    qreal m_portion = 0;
    bool m_stopped = false;
    QVariantList m_hosts;
    QVariantMap m_host, m_port;
    QVariantList m_ports;
    bool m_inPort = false;
};
