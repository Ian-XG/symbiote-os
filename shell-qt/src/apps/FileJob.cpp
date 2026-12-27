#include "FileJob.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

#include <cerrno>
#include <climits>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

static constexpr int DEEPEST = 200;

static QByteArray raw(const QString &p) { return QFile::encodeName(p); }
static QString parentOf(const QString &p) { return QFileInfo(p).path(); }
static QString baseOf(const QString &p) { return p.section(QLatin1Char('/'), -1); }

static bool look(const QString &p, struct stat *st) { return ::lstat(raw(p).constData(), st) == 0; }

/** Names in a folder, or false with errno set. */
static bool names(const QString &path, QStringList *out)
{
    DIR *d = ::opendir(raw(path).constData());
    if (!d)
        return false;
    errno = 0;
    while (const dirent *e = ::readdir(d))
        if (std::strcmp(e->d_name, ".") && std::strcmp(e->d_name, ".."))
            out->append(QFile::decodeName(e->d_name));
    const int err = errno;
    ::closedir(d);
    errno = err;
    return err == 0;
}

/** Until what was written to this folder's drive is really on it. */
static bool settle(const QString &folder)
{
    const int fd = ::open(raw(folder).constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0)
        return false;
    const bool ok = ::syncfs(fd) == 0;
    ::close(fd);
    return ok;
}

// ── telling ────────────────────────────────────────────────────

QString FileJob::current()
{
    QMutexLocker l(&m_lock);
    return m_name;
}
void FileJob::say(const QString &path)
{
    QMutexLocker l(&m_lock);
    m_name = baseOf(path);
}
void FileJob::fail(const QString &path, const QString &why)
{
    ++failed;
    if (errors.size() < 40)
        errors.append(QStringLiteral("%1: %2").arg(baseOf(path), why));
}
void FileJob::fail(const QString &path, int err)
{
    switch (err) {
    case ENOSPC: return fail(path, QStringLiteral("the drive is full"));
    case EDQUOT: return fail(path, QStringLiteral("your share of the drive is used up"));
    case EACCES:
    case EPERM:  return fail(path, QStringLiteral("you are not allowed to"));
    case EROFS:  return fail(path, QStringLiteral("the drive is read only"));
    case EFBIG:  return fail(path, QStringLiteral("too large for this drive's file system"));
    case EIO:    return fail(path, QStringLiteral("the drive could not read or write it"));
    case EEXIST: return fail(path, QStringLiteral("something has that name already"));
    case ENAMETOOLONG: return fail(path, QStringLiteral("the name is too long"));
    default:     return fail(path, QString::fromLocal8Bit(std::strerror(err)));
    }
}

// ── names ──────────────────────────────────────────────────────

bool FileJob::there(const QString &path)
{
    struct stat st;
    return look(path, &st);
}

QString FileJob::freeName(const QString &path)
{
    if (!there(path))
        return path;
    const QString dir = parentOf(path), name = baseOf(path);
    qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot > 4 && name.left(dot).endsWith(QLatin1String(".tar")))
        dot -= 4;
    struct stat st;
    if (dot <= 0 || (look(path, &st) && S_ISDIR(st.st_mode)))
        dot = name.size();
    for (int n = 2;; ++n) {
        const QString p = QStringLiteral("%1/%2 (%3)%4")
                              .arg(dir == QLatin1String("/") ? QString() : dir, name.left(dot))
                              .arg(n).arg(name.mid(dot));
        if (!there(p))
            return p;
    }
}

int FileJob::renameKeeping(const QString &from, const QString &to)
{
    const QByteArray a = raw(from), b = raw(to);
    if (::syscall(SYS_renameat2, AT_FDCWD, a.constData(), AT_FDCWD, b.constData(), RENAME_NOREPLACE) == 0)
        return 0;
    if (errno != EINVAL && errno != ENOSYS)
        return errno;
    // A file system that cannot promise it. Look, then leap.
    if (there(to))
        return EEXIST;
    return ::rename(a.constData(), b.constData()) == 0 ? 0 : errno;
}

QString FileJob::precious(const QString &path)
{
    const QString p = QDir::cleanPath(path);
    if (p == QLatin1String("/") || p == QDir::homePath())
        return QStringLiteral("that is where everything else is");
    struct stat a, b;
    if (look(p, &a) && S_ISDIR(a.st_mode) && ::stat(raw(parentOf(p)).constData(), &b) == 0
        && a.st_dev != b.st_dev)
        return QStringLiteral("a drive is mounted there. Eject it instead");
    return {};
}

// ── how much there is ──────────────────────────────────────────

void FileJob::measure(const QString &path, int depth)
{
    struct stat st;
    if (stop || depth > DEEPEST || !look(path, &st))
        return;
    ++items;
    if (S_ISREG(st.st_mode))
        total += st.st_size;
    QStringList in;
    if (S_ISDIR(st.st_mode) && names(path, &in))
        for (const QString &n : std::as_const(in))
            measure(path + QLatin1Char('/') + n, depth + 1);
}

// ── copying ────────────────────────────────────────────────────

bool FileJob::copyFile(const QString &src, const QString &dst, bool replace)
{
    // Not blocking: what was a file a moment ago may be a pipe by now.
    const int in = ::open(raw(src).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (in < 0) {
        fail(src, errno);
        return false;
    }
    struct stat st;
    if (::fstat(in, &st) != 0 || !S_ISREG(st.st_mode)) {
        ::close(in);
        fail(src, QStringLiteral("not a file any more"));
        return false;
    }
    QByteArray temp = raw(parentOf(dst)) + "/.symbiote-XXXXXX";
    const int out = ::mkostemp(temp.data(), O_CLOEXEC);
    if (out < 0) {
        const int err = errno;
        ::close(in);
        fail(dst, err);
        return false;
    }

    static thread_local std::vector<char> buffer(1 << 20);
    int err = 0;
    while (!err && !stop) {
        const ssize_t n = ::read(in, buffer.data(), buffer.size());
        if (n == 0)
            break;
        if (n < 0) {
            err = errno == EINTR ? 0 : errno;
            continue;
        }
        for (ssize_t at = 0; at < n && !err;) {
            const ssize_t w = ::write(out, buffer.data() + at, size_t(n - at));
            if (w > 0)
                at += w;
            else if (w == 0)
                err = EIO;
            else if (errno != EINTR)
                err = errno;
        }
        done += n;
    }
    if (!err && !stop) {
        // A drive without permissions refuses this, and that is no reason to stop.
        (void)!::fchmod(out, st.st_mode & 0777);
        const timespec times[2] = {st.st_atim, st.st_mtim};
        (void)!::futimens(out, times);
    }
    ::close(in);
    if (::close(out) != 0 && !err)
        err = errno;
    if (!err && !stop) {
        if (replace)
            err = ::rename(temp.constData(), raw(dst).constData()) == 0 ? 0 : errno;
        else
            err = renameKeeping(QFile::decodeName(temp), dst);
    }
    if (err || stop)
        ::unlink(temp.constData());
    if (err)
        fail(src, err);
    return !err && !stop;
}

bool FileJob::copyLink(const QString &src, const QString &dst, bool replace)
{
    QByteArray to(PATH_MAX, '\0');
    const ssize_t n = ::readlink(raw(src).constData(), to.data(), size_t(to.size() - 1));
    if (n < 0) {
        fail(src, errno);
        return false;
    }
    to.truncate(n);
    if (replace && there(dst)) {
        const QString temp = freeName(parentOf(dst) + QStringLiteral("/.symbiote-link"));
        if (::symlink(to.constData(), raw(temp).constData()) == 0) {
            if (::rename(raw(temp).constData(), raw(dst).constData()) == 0)
                return true;
            const int err = errno;
            ::unlink(raw(temp).constData());
            errno = err;
        }
    } else if (::symlink(to.constData(), raw(dst).constData()) == 0) {
        return true;
    }
    fail(src, errno == EPERM ? QStringLiteral("this drive cannot hold links")
                             : QString::fromLocal8Bit(std::strerror(errno)));
    return false;
}

bool FileJob::copyTree(const QString &src, const QString &dst, bool replace, int depth)
{
    if (stop)
        return false;
    say(src);
    struct stat st, old;
    if (!look(src, &st)) {
        fail(src, errno);
        return false;
    }
    if (depth > DEEPEST) {
        fail(src, QStringLiteral("too many folders inside folders"));
        return false;
    }
    const bool had = look(dst, &old);
    if (had && S_ISDIR(old.st_mode) != S_ISDIR(st.st_mode)) {
        fail(src, S_ISDIR(old.st_mode) ? QStringLiteral("a folder of that name is in the way")
                                       : QStringLiteral("a file of that name is in the way"));
        return false;
    }
    if (had && st.st_dev == old.st_dev && st.st_ino == old.st_ino)
        return true;                            // the very same file by another way
    if (S_ISLNK(st.st_mode))
        return copyLink(src, dst, replace);
    if (S_ISREG(st.st_mode))
        return copyFile(src, dst, replace);
    if (!S_ISDIR(st.st_mode)) {
        fail(src, QStringLiteral("a device or a pipe, which cannot be copied"));
        return false;
    }

    if (!had && ::mkdir(raw(dst).constData(), 0700) != 0) {
        fail(dst, errno);
        return false;
    }
    QStringList in;
    if (!names(src, &in)) {
        fail(src, errno);
        return false;
    }
    bool all = true;
    for (const QString &n : std::as_const(in))
        all = copyTree(src + QLatin1Char('/') + n, dst + QLatin1Char('/') + n, replace, depth + 1) && all;
    if (!had) {
        // Last, or a folder nobody may write to could not have been filled.
        (void)!::chmod(raw(dst).constData(), st.st_mode & 0777);
        const timespec times[2] = {st.st_atim, st.st_mtim};
        (void)!::utimensat(AT_FDCWD, raw(dst).constData(), times, 0);
    }
    return all && !stop;
}

// ── moving ─────────────────────────────────────────────────────

bool FileJob::shift(const QString &src, const QString &dst, bool replace)
{
    if (stop)
        return false;
    say(src);
    struct stat a, b;
    if (!look(src, &a)) {
        fail(src, errno);
        return false;
    }
    const bool had = look(dst, &b);
    if (had && a.st_dev == b.st_dev && a.st_ino == b.st_ino && !S_ISDIR(a.st_mode)) {
        // Two names for one file: rename() would do nothing and say it had.
        if (src != dst && a.st_nlink > 1)
            ::unlink(raw(src).constData());
        return true;
    }
    if (had && S_ISDIR(a.st_mode) != S_ISDIR(b.st_mode)) {
        fail(src, S_ISDIR(b.st_mode) ? QStringLiteral("a folder of that name is in the way")
                                     : QStringLiteral("a file of that name is in the way"));
        return false;
    }
    if (had && S_ISDIR(a.st_mode)) {
        QStringList in;
        if (!names(src, &in)) {
            fail(src, errno);
            return false;
        }
        bool all = true;
        for (const QString &n : std::as_const(in))
            all = shift(src + QLatin1Char('/') + n, dst + QLatin1Char('/') + n, replace) && all;
        if (all)
            ::rmdir(raw(src).constData());
        return all;
    }

    const int err = had && replace ? (::rename(raw(src).constData(), raw(dst).constData()) == 0 ? 0 : errno)
                                   : renameKeeping(src, dst);
    if (!err) {
        done += S_ISREG(a.st_mode) ? qint64(a.st_size) : 0;
        return true;
    }
    if (err != EXDEV) {
        fail(src, err);
        return false;
    }
    const int before = failed;
    if (!copyTree(src, dst, replace) || failed != before)
        return false;
    if (!settle(parentOf(dst))) {
        fail(src, QStringLiteral("copied, but the drive did not confirm it. The original was kept"));
        return false;
    }
    return remove(src, a.st_dev);
}

void FileJob::place(const QString &src, QString dst)
{
    struct stat st;
    if (!look(src, &st)) {
        fail(src, errno);
        return;
    }
    if (kind == Move) {
        if (src == dst)
            return;
        const QString why = precious(src);
        if (!why.isEmpty())
            return fail(src, why);
    }
    if (S_ISDIR(st.st_mode)) {
        const QString a = QFileInfo(src).canonicalFilePath(), b = QFileInfo(into).canonicalFilePath();
        if (b == a || b.startsWith(a + QLatin1Char('/')))
            return fail(src, QStringLiteral("a folder cannot go inside itself"));
    }
    Policy p = policy;
    if (src == dst)
        p = KeepBoth;                           // pasted where it was copied
    if (there(dst)) {
        if (p == Skip)
            return;
        if (p == KeepBoth)
            dst = freeName(dst);
    }
    const bool ok = kind == Move ? shift(src, dst, p == Replace) : copyTree(src, dst, p == Replace);
    if (ok)
        moved.append({src, dst});
}

// ── deleting ───────────────────────────────────────────────────

bool FileJob::remove(const QString &path, dev_t dev, int depth)
{
    if (stop)
        return false;
    say(path);
    struct stat st;
    if (!look(path, &st)) {
        if (errno == ENOENT)
            return true;
        fail(path, errno);
        return false;
    }
    if (!S_ISDIR(st.st_mode)) {
        if (::unlink(raw(path).constData()) == 0)
            return true;
        fail(path, errno);
        return false;
    }
    if (st.st_dev != dev) {
        fail(path, QStringLiteral("another drive is mounted there"));
        return false;
    }
    if (depth > DEEPEST) {
        fail(path, QStringLiteral("too many folders inside folders"));
        return false;
    }
    // One's own folder that one may not write to: nothing else would empty it.
    if (st.st_uid == ::geteuid() && (st.st_mode & 0700) != 0700)
        (void)!::chmod(raw(path).constData(), (st.st_mode & 0777) | 0700);
    QStringList in;
    if (!names(path, &in)) {
        fail(path, errno);
        return false;
    }
    bool all = true;
    for (const QString &n : std::as_const(in))
        all = remove(path + QLatin1Char('/') + n, dev, depth + 1) && all;
    if (!all)
        return false;
    if (::rmdir(raw(path).constData()) == 0)
        return true;
    fail(path, errno);
    return false;
}

// ── the trash ──────────────────────────────────────────────────

QStringList FileJob::trashes()
{
    QStringList out;
    const QString home = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                         + QStringLiteral("/Trash");
    if (QFileInfo(home + QStringLiteral("/files")).isDir())
        out.append(home);
    const QString uid = QString::number(::getuid());
    for (const QStorageInfo &v : QStorageInfo::mountedVolumes()) {
        for (const QString &t : {v.rootPath() + QStringLiteral("/.Trash-") + uid,
                                 v.rootPath() + QStringLiteral("/.Trash/") + uid}) {
            struct stat st;
            const QString clean = QDir::cleanPath(t);
            // Its owner's, or somebody else decides what is in it.
            if (look(clean, &st) && S_ISDIR(st.st_mode) && st.st_uid == ::getuid()
                && QFileInfo(clean + QStringLiteral("/files")).isDir() && !out.contains(clean))
                out.append(clean);
        }
    }
    return out;
}

static QString infoFor(const QString &trashed)
{
    return parentOf(parentOf(trashed)) + QStringLiteral("/info/") + baseOf(trashed)
           + QStringLiteral(".trashinfo");
}

QString FileJob::origin(const QString &trashed, qint64 *when)
{
    QFile f(infoFor(trashed));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    QString path;
    for (const QByteArray &line : f.read(16384).split('\n')) {
        if (line.startsWith("Path=") && path.isEmpty())
            path = QFile::decodeName(QByteArray::fromPercentEncoding(line.mid(5).trimmed()));
        else if (when && line.startsWith("DeletionDate="))
            *when = QDateTime::fromString(QString::fromLatin1(line.mid(13).trimmed()), Qt::ISODate)
                        .toMSecsSinceEpoch();
    }
    if (path.isEmpty())
        return {};
    if (!path.startsWith(QLatin1Char('/'))) {
        // From the top of the drive the trash is on.
        QString top = parentOf(parentOf(parentOf(trashed)));
        if (baseOf(top) == QLatin1String(".Trash"))
            top = parentOf(top);
        const QString full = QDir::cleanPath(top + QLatin1Char('/') + path);
        // The drive wrote that. It may only speak for itself.
        if (!full.startsWith(top == QLatin1String("/") ? top : top + QLatin1Char('/')))
            return {};
        path = full;
    }
    return QDir::cleanPath(path);
}

void FileJob::restore(const QString &path)
{
    say(path);
    const QString home = origin(path);
    if (home.isEmpty())
        return fail(path, QStringLiteral("nothing says where it came from. Drag it out instead"));
    if (!QDir().mkpath(parentOf(home)))
        return fail(path, QStringLiteral("%1 cannot be made again").arg(parentOf(home)));
    const QString to = freeName(home), info = infoFor(path);
    const int before = failed;
    if (shift(path, to, false) && failed == before) {
        ::unlink(raw(info).constData());
        moved.append({path, to});
    }
}

// ── all of it ──────────────────────────────────────────────────

void FileJob::run()
{
    if (kind == Copy || kind == Move) {
        for (const QString &p : from)
            measure(p);
        for (const QString &p : from) {
            if (stop)
                break;
            const QString src = QDir::cleanPath(p);
            place(src, (into == QLatin1String("/") ? QString() : into) + QLatin1Char('/') + baseOf(src));
        }
        // "Finished" is when it may be unplugged.
        if (!stop && !moved.isEmpty())
            settle(into);
        return;
    }
    if (kind == Empty) {
        for (const QString &t : trashes()) {
            struct stat st;
            if (!look(t, &st))
                continue;
            for (const QString &part : {QStringLiteral("/files"), QStringLiteral("/info")}) {
                QStringList in;
                names(t + part, &in);
                for (const QString &n : std::as_const(in)) {
                    if (stop)
                        return;
                    // The note goes only when what it is about has gone.
                    const QString about = t + QStringLiteral("/files/") + n.chopped(qMin<qsizetype>(n.size(), 10));
                    if (part == QLatin1String("/info") && n.endsWith(QLatin1String(".trashinfo")) && there(about))
                        continue;
                    remove(t + part + QLatin1Char('/') + n, st.st_dev);
                    ++items;
                }
            }
        }
        return;
    }
    // Nobody else makes the folder the trash goes in, and a new account has none.
    if (kind == Trash)
        QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation));
    for (const QString &raw_ : from) {
        if (stop)
            break;
        const QString p = QDir::cleanPath(raw_);
        ++items;
        if (kind == Restore) {
            restore(p);
            continue;
        }
        const QString why = precious(p);
        if (!why.isEmpty()) {
            fail(p, why);
            continue;
        }
        struct stat st;
        if (!look(p, &st)) {
            fail(p, errno);
            continue;
        }
        if (kind == Erase) {
            const QString info = infoFor(p);
            const bool binned = trashes().contains(parentOf(parentOf(p)));
            if (remove(p, st.st_dev) && binned)
                ::unlink(raw(info).constData());
        } else {
            say(p);
            QString now;
            if (QFile::moveToTrash(p, &now))
                moved.append({p, now});
            else
                fail(p, QStringLiteral("this drive has no trash. It can only be deleted for good"));
        }
    }
}
