#pragma once

#include <QList>
#include <QMutex>
#include <QPair>
#include <QString>
#include <QStringList>

#include <atomic>
#include <sys/types.h>

/* One piece of work on files, done away from the window's own thread.
 *
 * The rules it keeps, because a file manager is trusted with things nobody
 * has a second copy of:
 *  - a file appears under its name only when all of it is there. It is written
 *    beside it first and put in place in one step, so stopping, a full disk or
 *    a pulled cable leaves the old file or the new one and never half of one;
 *  - nothing is replaced unless replacing was asked for, not even if it turned
 *    up between looking and writing;
 *  - what is moved to another drive is taken away from here once the copy has
 *    been written out, and only if all of it was;
 *  - links are copied and deleted as links. What they point at is not touched;
 *  - deleting does not go into another drive mounted further down.
 *
 * A phone or a camera cannot keep the first one, as it has no names to change:
 * what was begun there and not finished is taken away again. */
class FileJob
{
public:
    enum Kind { Copy, Move, Erase, Trash, Restore, Empty };
    enum Policy { KeepBoth, Replace, Skip };

    FileJob(Kind kind, const QStringList &from, const QString &into = {}, Policy policy = KeepBoth)
        : kind(kind), from(from), into(into), policy(policy) {}

    void run();

    const Kind kind;
    const QStringList from;
    const QString into;
    const Policy policy;

    std::atomic<bool> stop{false};
    std::atomic<qint64> done{0}, total{0};
    std::atomic<int> items{0};
    QString current();

    // To be read once run() is back.
    QStringList errors;
    int failed = 0;
    QList<QPair<QString, QString>> moved;   // where it was, where it is

    static bool there(const QString &path);
    static QString freeName(const QString &path);
    /** Rename unless something has that name. 0, or errno. */
    static int renameKeeping(const QString &from, const QString &to);
    /** Every trash there is for this person: at home, and on each drive. */
    static QStringList trashes();
    /** Where something in a trash came from, or nothing. */
    static QString origin(const QString &trashed, qint64 *when = nullptr);
    /** Why this must not be deleted or moved, or nothing. */
    static QString precious(const QString &path);
    /** What GVfs calls the phone, camera or other computer this is on, or
     *  nothing when it is on a drive of this one. */
    static QString away(const QString &path);

private:
    void say(const QString &path);
    void fail(const QString &path, const QString &why);
    void fail(const QString &path, int err);
    void measure(const QString &path, int depth = 0);
    void place(const QString &src, QString dst);
    bool shift(const QString &src, const QString &dst, bool replace);
    bool copyTree(const QString &src, const QString &dst, bool replace, int depth = 0);
    bool copyFile(const QString &src, const QString &dst, bool replace);
    bool carry(const QString &src, const QString &dst, bool replace);
    bool copyLink(const QString &src, const QString &dst, bool replace);
    bool remove(const QString &path, dev_t dev, int depth = 0);
    void restore(const QString &path);

    QMutex m_lock;
    QString m_name;
};
