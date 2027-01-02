#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>

/* Large files, one after another, brought by curl.
 *
 * What has come stays when it is stopped, the network goes or the computer is
 * switched off, and the next time it goes on from there. A file gets its name
 * only when it is whole and is what its maker says it is. */
class Fetch : public QObject
{
    Q_OBJECT
    /** By id: { state: "waiting" | "coming" | "checking" | "stopped" | "failed", had, size, speed, left (s), error } */
    Q_PROPERTY(QVariantMap jobs READ jobs NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)

public:
    struct Job { QString id, url, to, sha; qint64 size = 0; };

    explicit Fetch(QObject *parent = nullptr);
    ~Fetch() override;

    QVariantMap jobs() const { return m_told; }
    bool busy() const { return m_at.size() > 0 || !m_queue.isEmpty(); }
    /** Nothing when it is taken on, and else why not. `sha` is a sha256 or an address where one is. */
    QString add(const Job &job);
    /** What has come is kept, unless it is not wanted any more. */
    void stop(const QString &id, bool forget = false);
    static QString part(const QString &to) { return to + QStringLiteral(".part"); }
    /** How much room there is where that goes. */
    static qint64 room(const QString &to);

signals:
    void changed();
    void done(const QString &id, const QString &file);

private:
    void next();
    void finished(int code);
    void start();
    void check();
    void compare(const QString &sha);
    void tell(const QString &id, const QVariantMap &what);
    void end(const QString &error);

    QList<Job> m_queue;
    Job m_now;
    QString m_at;
    QVariantMap m_told;
    QProcess m_curl, m_check;
    QTimer m_tick;
    QElapsedTimer m_since;
    qint64 m_from = 0;
    int m_again = 0;
    bool m_stopped = false, m_forget = false;
};
