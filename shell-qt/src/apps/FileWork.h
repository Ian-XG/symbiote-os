#pragma once

#include "FileJob.h"

#include <QObject>
#include <QQueue>
#include <QThreadPool>
#include <QTimer>
#include <QVariantMap>
#include <memory>

/* What Files does to files: one job after another, with how far it has got,
 * a way to stop and a way back. */
class FileWork : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    /** { title, name, portion (-1: not known) } of what is being done. */
    Q_PROPERTY(QVariantMap now READ now NOTIFY changed)
    Q_PROPERTY(QString undoText READ undoText NOTIFY changed)

public:
    explicit FileWork(QObject *parent = nullptr);
    ~FileWork() override;

    bool busy() const { return m_job != nullptr; }
    QVariantMap now() const { return m_now; }
    QString undoText() const { return m_undoText; }

    /** Names in `from` that are taken in `into`. */
    Q_INVOKABLE QStringList clashes(const QStringList &from, const QString &into) const;
    /** `policy` is "both", "replace" or "skip". */
    Q_INVOKABLE void copy(const QStringList &from, const QString &into, const QString &policy);
    Q_INVOKABLE void move(const QStringList &from, const QString &into, const QString &policy);
    Q_INVOKABLE void trash(const QStringList &paths);
    Q_INVOKABLE void erase(const QStringList &paths);
    Q_INVOKABLE void restore(const QStringList &paths);
    Q_INVOKABLE void emptyTrash();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void undo();

    // These are over at once. They return why not, or nothing.
    Q_INVOKABLE QString rename(const QString &path, const QString &name);
    Q_INVOKABLE QString makeFolder(const QString &into, const QString &name);
    Q_INVOKABLE QString makeFile(const QString &into, const QString &name);
    static QString badName(const QString &name);

signals:
    void changed();
    /** `made` is what there is now that was not there before. */
    void finished(const QString &summary, const QStringList &errors, const QStringList &made);

private:
    using Job = std::shared_ptr<FileJob>;
    void add(FileJob::Kind kind, const QStringList &from, const QString &into = {},
             const QString &policy = {}, bool undoing = false);
    void next();
    void over(const Job &job, bool undoing);
    void report();

    QThreadPool m_pool;
    QQueue<QPair<Job, bool>> m_queue;
    Job m_job;
    QTimer m_tick;
    QVariantMap m_now;
    QString m_undoText;
    FileJob::Kind m_undoKind = FileJob::Copy;
    QList<QPair<QString, QString>> m_undo;
};
