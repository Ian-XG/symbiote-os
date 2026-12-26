#include "FileWork.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

FileWork::FileWork(QObject *parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
    m_tick.setInterval(120);
    connect(&m_tick, &QTimer::timeout, this, &FileWork::report);
}

FileWork::~FileWork()
{
    m_queue.clear();
    stop();
    m_pool.waitForDone();
}

static QString things(int n)
{
    return n == 1 ? QStringLiteral("1 item") : QStringLiteral("%1 items").arg(n);
}

QStringList FileWork::clashes(const QStringList &from, const QString &into) const
{
    QStringList out;
    for (const QString &p : from) {
        const QString src = QDir::cleanPath(p), name = src.section(QLatin1Char('/'), -1);
        const QString dst = QDir::cleanPath(into + QLatin1Char('/') + name);
        if (dst != src && FileJob::there(dst))
            out.append(name);
    }
    return out;
}

void FileWork::add(FileJob::Kind kind, const QStringList &from, const QString &into,
                   const QString &policy, bool undoing)
{
    if (from.isEmpty() && kind != FileJob::Empty)
        return;
    const auto p = policy == QLatin1String("replace") ? FileJob::Replace
                 : policy == QLatin1String("skip") ? FileJob::Skip : FileJob::KeepBoth;
    m_queue.enqueue({std::make_shared<FileJob>(kind, from, into, p), undoing});
    if (!m_job)
        next();
}

void FileWork::copy(const QStringList &f, const QString &i, const QString &p) { add(FileJob::Copy, f, i, p); }
void FileWork::move(const QStringList &f, const QString &i, const QString &p) { add(FileJob::Move, f, i, p); }
void FileWork::trash(const QStringList &p) { add(FileJob::Trash, p); }
void FileWork::erase(const QStringList &p) { add(FileJob::Erase, p); }
void FileWork::restore(const QStringList &p) { add(FileJob::Restore, p); }
void FileWork::emptyTrash() { add(FileJob::Empty, {}); }
void FileWork::stop() { if (m_job) m_job->stop = true; }

void FileWork::next()
{
    if (m_queue.isEmpty()) {
        m_job.reset();
        m_tick.stop();
        m_now.clear();
        emit changed();
        return;
    }
    const auto [job, undoing] = m_queue.dequeue();
    m_job = job;
    m_tick.start();
    report();
    m_pool.start([this, job = job, undoing = undoing] {
        job->run();
        // This outlives the pool: the destructor waits for it.
        QMetaObject::invokeMethod(this, [this, job, undoing] { over(job, undoing); }, Qt::QueuedConnection);
    });
}

void FileWork::report()
{
    if (!m_job)
        return;
    static const char *const doing[] = {"Copying", "Moving", "Deleting", "Moving to trash",
                                        "Putting back", "Emptying the trash"};
    const qint64 all = m_job->total;
    m_now = {{"title", QString::fromLatin1(doing[m_job->kind])},
             {"name", m_job->current()},
             {"portion", all > 0 ? qMin(1.0, double(m_job->done) / double(all)) : -1.0}};
    emit changed();
}

void FileWork::over(const Job &job, bool undoing)
{
    QStringList made;
    for (const auto &m : job->moved)
        if (job->kind != FileJob::Trash)
            made.append(m.second);

    QString said;
    const int n = int(job->moved.size());
    switch (job->kind) {
    case FileJob::Copy:    said = n ? things(n) + QStringLiteral(" copied") : QString(); break;
    case FileJob::Move:    said = n ? things(n) + QStringLiteral(" moved") : QString(); break;
    case FileJob::Trash:   said = n ? things(n) + QStringLiteral(" moved to trash") : QString(); break;
    case FileJob::Restore: said = n ? things(n) + QStringLiteral(" put back") : QString(); break;
    case FileJob::Erase:   said = job->failed ? QString() : things(int(job->from.size())) + QStringLiteral(" deleted"); break;
    case FileJob::Empty:   said = job->failed ? QString() : QStringLiteral("The trash is empty"); break;
    }
    if (job->stop)
        said = QStringLiteral("Stopped");

    if (undoing) {
        m_undo.clear();
        m_undoText.clear();
    } else if (n && (job->kind == FileJob::Move || job->kind == FileJob::Trash)) {
        // Merged into what was there, it cannot be told apart again.
        const bool merged = job->kind == FileJob::Move && job->policy == FileJob::Replace;
        m_undo = merged ? QList<QPair<QString, QString>>() : job->moved;
        m_undoKind = job->kind;
        m_undoText = merged ? QString() : job->kind == FileJob::Trash ? QStringLiteral("Undo delete")
                                                                      : QStringLiteral("Undo move");
    }
    emit finished(said, job->errors, made);
    next();
}

void FileWork::undo()
{
    if (m_undo.isEmpty() || m_job)
        return;
    const auto what = std::exchange(m_undo, {});
    const auto kind = m_undoKind;
    m_undoText.clear();
    emit changed();
    if (kind == FileJob::Trash) {
        QStringList in;
        for (const auto &m : what)
            in.append(m.second);
        return add(FileJob::Restore, in, {}, {}, true);
    }
    if (kind == FileJob::Copy) {                // a new name
        const int err = FileJob::renameKeeping(what.first().second, what.first().first);
        emit finished(err ? QString() : QStringLiteral("Name put back"),
                      err ? QStringList{QString::fromLocal8Bit(std::strerror(err))} : QStringList(),
                      {what.first().first});
        return;
    }
    /* Each goes back to its own folder and under its own name. One that was
       renamed on the way in, because its name was taken, is renamed first. */
    QHash<QString, QStringList> by;
    for (const auto &m : what) {
        QString at = m.second;
        const QString name = m.first.section(QLatin1Char('/'), -1);
        if (at.section(QLatin1Char('/'), -1) != name) {
            const QString plain = QFileInfo(m.first).path() + QLatin1Char('/') + name;
            if (FileJob::renameKeeping(at, plain) == 0)
                continue;
        }
        by[QFileInfo(m.first).path()].append(at);
    }
    for (auto it = by.cbegin(); it != by.cend(); ++it)
        add(FileJob::Move, it.value(), it.key(), QStringLiteral("both"), true);
    if (by.isEmpty())
        emit finished(QStringLiteral("Put back"), {}, {});
}

QString FileWork::badName(const QString &name)
{
    if (name.trimmed().isEmpty())
        return QStringLiteral("It needs a name");
    if (name == QLatin1String(".") || name == QLatin1String(".."))
        return QStringLiteral("That name means something else");
    if (name.contains(QLatin1Char('/')) || name.contains(QChar(0)))
        return QStringLiteral("A name cannot have a / in it");
    if (QFile::encodeName(name).size() > 255)
        return QStringLiteral("That name is too long");
    return {};
}

static QString whyNot(int err, const QString &name)
{
    if (err == EEXIST)
        return QStringLiteral("There is a %1 here already").arg(name);
    if (err == EACCES || err == EPERM)
        return QStringLiteral("You are not allowed to change this folder");
    if (err == EROFS)
        return QStringLiteral("This drive is read only");
    return QString::fromLocal8Bit(std::strerror(err));
}

QString FileWork::rename(const QString &path, const QString &name)
{
    const QString bad = badName(name);
    if (!bad.isEmpty())
        return bad;
    const QString why = FileJob::precious(path);
    if (!why.isEmpty())
        return QStringLiteral("It cannot be renamed: ") + why;
    const QString to = QDir::cleanPath(QFileInfo(path).path() + QLatin1Char('/') + name);
    if (to == path)
        return {};
    const int err = FileJob::renameKeeping(path, to);
    if (err) {
        // On a drive that does not tell a from A, "readme" is in the way of "README".
        struct stat a, b;
        if (err == EEXIST && ::lstat(QFile::encodeName(path).constData(), &a) == 0
            && ::lstat(QFile::encodeName(to).constData(), &b) == 0 && a.st_ino == b.st_ino
            && a.st_dev == b.st_dev && a.st_nlink == 1
            && ::rename(QFile::encodeName(path).constData(), QFile::encodeName(to).constData()) == 0)
            return {};
        return whyNot(err, name);
    }
    m_undo = {{path, to}};
    m_undoKind = FileJob::Copy;
    m_undoText = QStringLiteral("Undo rename");
    emit changed();
    return {};
}

QString FileWork::makeFolder(const QString &into, const QString &name)
{
    const QString bad = badName(name);
    if (!bad.isEmpty())
        return bad;
    return ::mkdir(QFile::encodeName(into + QLatin1Char('/') + name).constData(), 0755) == 0
               ? QString() : whyNot(errno, name);
}

QString FileWork::makeFile(const QString &into, const QString &name)
{
    const QString bad = badName(name);
    if (!bad.isEmpty())
        return bad;
    const int fd = ::open(QFile::encodeName(into + QLatin1Char('/') + name).constData(),
                          O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (fd < 0)
        return whyNot(errno, name);
    ::close(fd);
    return {};
}
