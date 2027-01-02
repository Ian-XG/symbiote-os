#include <gio/gio.h>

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
#include <sys/vfs.h>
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
    if (errors.size() < (policy == Gather ? 2000 : 40))
        errors.append(QStringLiteral("%1: %2").arg(policy == Gather ? path : baseOf(path), why));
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

bool FileJob::residue(const QString &name)
{
    const QString n = name.toLower();
    return n == QLatin1String("desktop.ini") || n == QLatin1String("thumbs.db") || n == QLatin1String("ehthumbs.db")
           || n.startsWith(QLatin1String("~$")) || n.startsWith(QLatin1String("ntuser.")) || n.startsWith(QLatin1String("$recycle"))
           || n == QLatin1String("system volume information") || n == QLatin1String(".ds_store") || n == QLatin1String(".localized") || n == QLatin1String("icon\r")
           || n.startsWith(QLatin1String("._")) || n == QLatin1String(".fseventsd") || n.startsWith(QLatin1String(".spotlight-")) || n.startsWith(QLatin1String(".documentrevisions-"));
}

/** The same of iCloud: a small file that stands for it, or one that is as large
 *  as it should be and holds nothing. The second can only be seen by reading. */
static bool inCloud(const QString &path, const struct stat &st, bool sure)
{
    if (!S_ISREG(st.st_mode))
        return false;
    if (const QString n = path.section(QLatin1Char('/'), -1); n.startsWith(QLatin1Char('.')) && n.endsWith(QLatin1String(".icloud")))
        return true;
    if (!sure || st.st_size < 4096)
        return false;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    for (int i = 0; i < 16; ++i) {
        f.seek(st.st_size / 16 * i);
        const QByteArray b = f.read(4096);
        if (b.isEmpty() || b.count('\0') != b.size())
            return false;
    }
    return true;
}

/** Its name and size are on the disk and what it holds is not: OneDrive keeps
 *  it and fetches it when asked. Read from here it would be all zeros. */
static bool elsewhere(const QString &path, const struct stat &st, bool mac, bool sure = false)
{
    if (mac)
        return inCloud(path, st, sure);
    if (S_ISLNK(st.st_mode))
        return QFile::symLinkTarget(path).contains(QLatin1String("unsupported reparse"));
    return S_ISREG(st.st_mode) && st.st_size >= 4096 && st.st_blocks == 0;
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
    if (const QString a = away(p); !a.isEmpty() && p.endsWith(QLatin1String("/gvfs/") + a))
        return QStringLiteral("it is a whole phone, camera or computer. Close it instead");
    if (p == QLatin1String("/") || p == QDir::homePath())
        return QStringLiteral("that is where everything else is");
    struct stat a, b;
    if (look(p, &a) && S_ISDIR(a.st_mode) && ::stat(raw(parentOf(p)).constData(), &b) == 0
        && a.st_dev != b.st_dev)
        return QStringLiteral("a drive is mounted there. Eject it instead");
    return {};
}

QString FileJob::away(const QString &path)
{
    static const QString top = qEnvironmentVariable("XDG_RUNTIME_DIR", QStringLiteral("/run/user/%1").arg(::getuid())) + QStringLiteral("/gvfs/");
    return path.startsWith(top) ? path.mid(top.size()).section(QLatin1Char('/'), 0, 0) : QString();
}

/** What something new may be used for. */
static mode_t usual(mode_t m)
{
    static const mode_t mask = [] { const mode_t was = ::umask(022); ::umask(was); return was; }();
    return m & ~mask;
}

/** From a drive that keeps no permissions, where every file says the same of
 *  itself: that it is a program. */
static bool plain(int fd, mode_t mode)
{
    struct statfs fs;
    if ((mode & 0111) != 0111 || ::fstatfs(fd, &fs) != 0)
        return false;
    switch (static_cast<unsigned long>(fs.f_type)) {
    case 0x4d44: case 0x2011BAB0: case 0x7366746e: case 0x5346544e: return true;    // fat, exfat, ntfs3, ntfs
    case 0x65735546: return (mode & 0777) == 0777;      // fuse: a drive, or another computer that does keep them
    default: return false;
    }
}

/** Something that is handed whole files and asked for whole files. */
static bool gadget(const QString &path)
{
    const QString a = FileJob::away(path);
    return a.startsWith(QLatin1String("mtp:")) || a.startsWith(QLatin1String("gphoto2:")) || a.startsWith(QLatin1String("afc:"));
}

// ── how much there is ──────────────────────────────────────────

void FileJob::measure(const QString &path, int depth)
{
    struct stat st;
    if (stop || (weighing && *weighing) || depth > DEEPEST || !look(path, &st))
        return;
    if (policy == Gather && ((depth && residue(baseOf(path))) || S_ISLNK(st.st_mode) || elsewhere(path, st, mac)))
        return;
    ++items;
    if (S_ISREG(st.st_mode)) {
        ++files;
        total += st.st_size;
    }
    QStringList in;
    if (S_ISDIR(st.st_mode) && names(path, &in))
        for (const QString &n : std::as_const(in))
            measure(path + QLatin1Char('/') + n, depth + 1);
}

// ── copying ────────────────────────────────────────────────────

/* To and from a phone or a camera. Through the folder GVfs shows them in, a
 * file is asked for and given in pieces, which many of them cannot do. */
bool FileJob::carry(const QString &src, const QString &dst, bool replace)
{
    const bool there_ = gadget(dst);
    QByteArray temp = raw(parentOf(dst)) + "/.symbiote-XXXXXX";
    if (!there_) {
        const int fd = ::mkostemp(temp.data(), O_CLOEXEC);
        if (fd < 0) {
            fail(dst, errno);
            return false;
        }
        ::close(fd);
    }
    const bool had = there(dst);
    struct Going { FileJob *job; GCancellable *off; qint64 from; } going{this, g_cancellable_new(), done};
    GFile *a = g_file_new_for_path(raw(src).constData());
    GFile *b = g_file_new_for_path(there_ ? raw(dst).constData() : temp.constData());
    GError *e = nullptr;
    const bool ok = g_file_copy(a, b, GFileCopyFlags(G_FILE_COPY_NOFOLLOW_SYMLINKS | G_FILE_COPY_TARGET_DEFAULT_PERMS | (!there_ || replace ? G_FILE_COPY_OVERWRITE : 0)), going.off,
        +[](goffset now, goffset, void *data) {
            auto *g = static_cast<Going *>(data);
            g->job->done = g->from + now;
            if (g->job->stop)
                g_cancellable_cancel(g->off);
        }, &going, &e);
    const bool taken = g_error_matches(e, G_IO_ERROR, G_IO_ERROR_EXISTS);
    int err = 0;
    if (!ok && !stop)
        fail(src, taken ? QStringLiteral("something has that name already")
                  : g_error_matches(e, G_IO_ERROR, G_IO_ERROR_NO_SPACE) ? QStringLiteral("it is full")
                  : g_error_matches(e, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED) ? QStringLiteral("it does not let files be put there")
                  : QString::fromUtf8(e->message));
    if (ok && !there_ && !stop) {
        // What a phone says of who may do what is made up, and differs.
        (void)!::chmod(temp.constData(), usual(0666));
        err = replace ? (::rename(temp.constData(), raw(dst).constData()) == 0 ? 0 : errno) : renameKeeping(QFile::decodeName(temp), dst);
        if (err)
            fail(src, err);
    }
    if (!there_ && (!ok || stop || err))
        ::unlink(temp.constData());
    else if (there_ && !ok && !had && !taken)
        g_file_delete(b, nullptr, nullptr);
    g_clear_error(&e);
    g_object_unref(a);
    g_object_unref(b);
    g_object_unref(going.off);
    return ok && !err && !(stop && !there_);
}

bool FileJob::copyFile(const QString &src, const QString &dst, bool replace)
{
    if (gadget(src) || gadget(dst))
        return carry(src, dst, replace);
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
        (void)!::fchmod(out, plain(in, st.st_mode) ? usual(0666) : st.st_mode & 0777);
        const timespec times[2] = {st.st_atim, st.st_mtim};
        (void)!::futimens(out, times);
    }
    ::close(in);
    if (::close(out) != 0 && !err)
        err = errno;
    // Asked once: a file that is in its place is there, whoever says stop after.
    const bool whole = !err && !stop;
    if (whole) {
        if (replace)
            err = ::rename(temp.constData(), raw(dst).constData()) == 0 ? 0 : errno;
        else
            err = renameKeeping(QFile::decodeName(temp), dst);
    }
    if (err || !whole)
        ::unlink(temp.constData());
    if (err)
        fail(src, err);
    wrote += whole && !err;
    return whole && !err;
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

bool FileJob::copyTree(const QString &src, QString dst, bool replace, int depth)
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
    if (policy == Gather) {
        if (elsewhere(src, st, mac, true)) {
            ++online;
            fail(src, mac ? QStringLiteral("it is only in iCloud, and not on this disk") : QStringLiteral("it is only in OneDrive, and not on this disk"));
            return false;
        }
        // Windows keeps the old names of its folders as links to the new ones.
        if (S_ISLNK(st.st_mode) || (depth && residue(baseOf(src))))
            return true;
        if (!S_ISDIR(st.st_mode) || (look(dst, &old) && !S_ISDIR(old.st_mode))) {
            const QString wanted = dst;
            const qsizetype dot = [&] { const QString n = baseOf(dst); const qsizetype d = n.lastIndexOf(QLatin1Char('.')); return dst.size() - n.size() + (d > 0 && S_ISREG(st.st_mode) ? d : n.size()); }();
            for (int n = 2; look(dst, &old); ++n) {
                if (S_ISREG(old.st_mode) && S_ISREG(st.st_mode) && old.st_size == st.st_size && qAbs(old.st_mtim.tv_sec - st.st_mtim.tv_sec) <= 2) {
                    ++same;
                    done += st.st_size;
                    return true;
                }
                if (S_ISDIR(old.st_mode) && S_ISDIR(st.st_mode))
                    break;
                dst = QStringLiteral("%1 (%2)%3").arg(wanted.left(dot)).arg(n).arg(wanted.mid(dot));
            }
            if (dst != wanted)
                ++renamed;
        }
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
        (void)!::chmod(raw(dst).constData(), gadget(src) || policy == Gather ? usual(0777) : st.st_mode & 0777);
        const timespec times[2] = {st.st_atim, st.st_mtim};
        if (st.st_mtim.tv_sec > 0)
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
    // From one of those that GVfs shows to another: to the system all are one drive.
    const bool apart = err == EXDEV || ((err == EOPNOTSUPP || err == ENOSYS || err == EINVAL || err == EIO) && away(src) != away(dst))
                       || (err == EOPNOTSUPP && gadget(src));
    if (!apart) {
        fail(src, err);
        return false;
    }
    const int before = failed;
    if (!copyTree(src, dst, replace) || failed != before)
        return false;
    if (!settle(parentOf(dst)) && away(dst).isEmpty()) {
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

void FileJob::weigh()
{
    for (const QString &p : from)
        measure(p);
}

void FileJob::run()
{
    if (kind == Copy || kind == Move) {
        if (!items)
            weigh();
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
            if (!away(p).isEmpty())
                fail(p, QStringLiteral("there is no trash there. It can only be deleted for good"));
            else if (QFile::moveToTrash(p, &now))
                moved.append({p, now});
            else
                fail(p, QStringLiteral("this drive has no trash. It can only be deleted for good"));
        }
    }
}
