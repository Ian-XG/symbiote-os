#include "Tasks.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSet>

#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

Tasks::Tasks(QObject *parent) : QAbstractListModel(parent)
{
    connect(&m_timer, &QTimer::timeout, this, &Tasks::sample);
}

QHash<int, QByteArray> Tasks::roleNames() const
{
    return {{Pid, "pid"}, {Name, "name"}, {User, "user"}, {Cpu, "cpu"}, {Memory, "memory"},
            {State, "doing"}, {Command, "command"}};
}

QVariant Tasks::data(const QModelIndex &i, int role) const
{
    if (i.row() < 0 || i.row() >= m_rows.size())
        return {};
    const Row &r = m_rows[i.row()];
    switch (role) {
    case Pid: return r.pid;
    case Name: return r.name;
    case User: return r.user;
    case Cpu: return r.cpu;
    case Memory: return r.memory;
    case State: return r.state;
    case Command: return r.command;
    }
    return {};
}

void Tasks::begin()
{
    if (m_timer.isActive())
        return;
    sample();
    // The first figures need two looks. Take the second soon.
    QTimer::singleShot(500, this, &Tasks::sample);
    m_timer.start(2000);
}

static bool readStat(int pid, QByteArray *comm, QList<QByteArray> *rest)
{
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray s = f.readAll();
    // A name may have spaces and brackets in it: from the first to the last.
    const auto a = s.indexOf('('), z = s.lastIndexOf(')');
    if (a < 0 || z < a)
        return false;
    *comm = s.mid(a + 1, z - a - 1);
    *rest = s.mid(z + 2).split(' ');
    return rest->size() > 21;
}

void Tasks::sample()
{
    const long hz = qMax(1L, ::sysconf(_SC_CLK_TCK)), page = ::sysconf(_SC_PAGESIZE);
    const long cores = qMax(1L, ::sysconf(_SC_NPROCESSORS_ONLN));
    const double seconds = m_clock.isValid() ? m_clock.nsecsElapsed() / 1e9 : 0;
    m_clock.start();
    QHash<int, QPair<quint64, qint64>> now;
    QList<Row> all;
    for (const QString &e : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        Row r;
        r.pid = e.toInt(&ok);
        QByteArray comm;
        QList<QByteArray> rest;
        if (!ok || !readStat(r.pid, &comm, &rest))
            continue;
        r.name = QString::fromUtf8(comm);
        r.ppid = rest[1].toInt();
        r.started = rest[19].toULongLong();
        const qint64 ticks = rest[11].toLongLong() + rest[12].toLongLong();
        now.insert(r.pid, {r.started, ticks});
        const auto had = m_before.constFind(r.pid);
        if (had != m_before.cend() && had->first == r.started && seconds > 0.05)
            r.cpu = qBound(0.0, double(ticks - had->second) / double(hz) / seconds * 100 / double(cores), 100.0);
        r.memory = rest[21].toLongLong() * page;
        switch (rest[0].isEmpty() ? ' ' : rest[0][0]) {
        case 'R': r.state = QStringLiteral("Running"); break;
        case 'D': r.state = QStringLiteral("Waiting for a drive"); break;
        case 'T': case 't': r.state = QStringLiteral("Paused"); break;
        case 'Z': r.state = QStringLiteral("Ended"); break;
        default: r.state = QStringLiteral("Idle");
        }
        struct stat st;
        if (::stat(QByteArray("/proc/" + e.toLatin1()).constData(), &st) == 0)
            r.uid = st.st_uid;
        auto u = m_users.constFind(r.uid);
        if (u == m_users.cend()) {
            const passwd *pw = ::getpwuid(r.uid);
            u = m_users.insert(r.uid, pw ? QString::fromLocal8Bit(pw->pw_name) : QString::number(r.uid));
        }
        r.user = *u;
        QFile c(QStringLiteral("/proc/%1/cmdline").arg(r.pid));
        if (c.open(QIODevice::ReadOnly)) {
            QByteArray line = c.read(4096);
            const QString first = QString::fromUtf8(line.left(line.indexOf('\0')));
            // The kernel keeps fifteen letters of a name.
            const QString base = first.section(QLatin1Char('/'), -1);
            if (r.name.size() == 15 && base.startsWith(r.name))
                r.name = base;
            r.command = QString::fromUtf8(line.replace('\0', ' ')).simplified();
        }
        // A thread of the kernel's own. There are hundreds, and nothing to be done about them.
        if (r.command.isEmpty() && (r.ppid == 2 || r.pid == 2))
            continue;
        all.append(r);
    }
    m_before = now;
    m_all = all;
    show();
    emit sampled();
}

void Tasks::show()
{
    QList<Row> rows;
    const uint me = ::getuid();
    for (const Row &r : std::as_const(m_all)) {
        if (m_mine && r.uid != me)
            continue;
        if (!m_filter.isEmpty() && !r.name.contains(m_filter, Qt::CaseInsensitive)
            && !r.command.contains(m_filter, Qt::CaseInsensitive) && QString::number(r.pid) != m_filter)
            continue;
        rows.append(r);
    }
    std::sort(rows.begin(), rows.end(), [this](const Row &a, const Row &b) {
        int c = 0;
        if (m_sort == QLatin1String("cpu")) c = a.cpu < b.cpu ? -1 : a.cpu > b.cpu;
        else if (m_sort == QLatin1String("memory")) c = a.memory < b.memory ? -1 : a.memory > b.memory;
        else if (m_sort == QLatin1String("pid")) c = a.pid - b.pid;
        else if (m_sort == QLatin1String("user")) c = a.user.compare(b.user);
        else c = a.name.compare(b.name, Qt::CaseInsensitive);
        if (c == 0)
            return a.memory != b.memory ? a.memory > b.memory : a.pid < b.pid;
        return m_down ? c > 0 : c < 0;
    });
    const int had = int(m_rows.size()), have = int(rows.size());
    if (have < had) {
        beginRemoveRows({}, have, had - 1);
        m_rows = rows;
        endRemoveRows();
    } else if (have > had) {
        beginInsertRows({}, had, have - 1);
        m_rows = rows;
        endInsertRows();
    } else {
        m_rows = rows;
    }
    if (have)
        emit dataChanged(index(0), index(have - 1));
    emit changed();
}

void Tasks::setFilter(const QString &f) { m_filter = f.trimmed(); show(); }
void Tasks::setMine(bool on) { m_mine = on; show(); }
void Tasks::sortBy(const QString &key, bool down) { m_sort = key; m_down = down; show(); }

QVariantMap Tasks::task(int pid) const
{
    for (const Row &r : m_all)
        if (r.pid == pid)
            return {{"pid", r.pid}, {"name", r.name}, {"user", r.user}, {"cpu", r.cpu}, {"memory", r.memory},
                    {"doing", r.state}, {"command", r.command}, {"parent", r.ppid}};
    return {};
}

QString Tasks::end(int pid, bool force)
{
    const auto it = std::find_if(m_all.cbegin(), m_all.cend(), [pid](const Row &r) { return r.pid == pid; });
    if (it == m_all.cend())
        return QStringLiteral("It has ended already");
    if (pid <= 1 || it->name == QLatin1String("systemd"))
        return QStringLiteral("Everything else runs on top of that one");
    if (pid == int(::getpid()))
        return QStringLiteral("That is this window. Close it instead");
    if (it->name == QLatin1String("labwc") || it->name == QLatin1String("greetd")
        || it->name == QLatin1String("symbiote-session"))
        return QStringLiteral("That is the desktop itself, with every window on it");

    /* A number is given to somebody else when its owner ends. Held first and
       checked after, it can only be the one that was looked at. */
    const int fd = int(::syscall(SYS_pidfd_open, pid, 0));
    if (fd < 0)
        return errno == ESRCH ? QStringLiteral("It has ended already") : QString::fromLocal8Bit(std::strerror(errno));
    QByteArray comm;
    QList<QByteArray> rest;
    if (!readStat(pid, &comm, &rest) || rest[19].toULongLong() != it->started) {
        ::close(fd);
        return QStringLiteral("It has ended already");
    }
    const int r = int(::syscall(SYS_pidfd_send_signal, fd, force ? SIGKILL : SIGTERM, nullptr, 0));
    const int err = errno;
    ::close(fd);
    if (r != 0)
        return err == EPERM ? QStringLiteral("It belongs to %1, not to you").arg(it->user)
                            : QString::fromLocal8Bit(std::strerror(err));
    QTimer::singleShot(400, this, &Tasks::sample);
    return {};
}
