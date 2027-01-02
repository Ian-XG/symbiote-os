#include "ProcessMonitor.h"

#include <QFile>
#include <QTimer>
#include <QCoreApplication>
#include <signal.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

#include <QDir>
#include <QFile>
#include <algorithm>
#include <unistd.h>

ProcessMonitor::ProcessMonitor(QObject *parent) : QObject(parent)
{
    m_clock.start();
    sample();
    connect(&m_timer, &QTimer::timeout, this, &ProcessMonitor::sample);
    m_timer.start(3000);
}

void ProcessMonitor::sample()
{
    const long hz = sysconf(_SC_CLK_TCK) > 0 ? sysconf(_SC_CLK_TCK) : 100;
    const qint64 elapsedMs = m_clock.restart();
    const double seconds = elapsedMs / 1000.0;

    struct Row { int pid; QString name; double cpu; int rssMb; };
    QList<Row> rows;
    QHash<int, qint64> current;

    QDir proc(QStringLiteral("/proc"));
    const auto entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);

    for (const QString &e : entries) {
        bool isPid = false;
        const int pid = e.toInt(&isPid);
        if (!isPid)
            continue;

        QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
        if (!f.open(QIODevice::ReadOnly))
            continue;                       // exited between listing and reading
        const QString stat = QString::fromUtf8(f.readAll());

        // comm can contain spaces and parentheses, so split around the LAST ')'
        const int close = stat.lastIndexOf(')');
        const int open = stat.indexOf('(');
        if (close < 0 || open < 0)
            continue;
        const QString comm = stat.mid(open + 1, close - open - 1);
        const QStringList rest = stat.mid(close + 2).split(' ', Qt::SkipEmptyParts);
        if (rest.size() < 22)
            continue;

        const qint64 ticks = rest[11].toLongLong() + rest[12].toLongLong();
        const qint64 rssPages = rest[21].toLongLong();
        current.insert(pid, ticks);

        double cpu = 0;
        if (m_prevTicks.contains(pid) && seconds > 0)
            cpu = double(ticks - m_prevTicks[pid]) / hz / seconds * 100.0;

        rows.append({pid, comm, qMax(0.0, cpu), int(rssPages * 4096 / 1048576)});
    }

    const bool haveCpu = std::any_of(rows.cbegin(), rows.cend(),
                                     [](const Row &r) { return r.cpu > 0; });
    std::sort(rows.begin(), rows.end(), [haveCpu](const Row &a, const Row &b) {
        return haveCpu ? a.cpu > b.cpu : a.rssMb > b.rssMb;
    });

    QVariantList out;
    for (int i = 0; i < qMin(m_limit, int(rows.size())); ++i) {
        QVariantMap m;
        m["pid"] = rows[i].pid;
        m["name"] = fullName(rows[i].pid, rows[i].name);
        m["cpu"] = QString::number(rows[i].cpu, 'f', 1).toDouble();
        m["rssMb"] = rows[i].rssMb;
        out.append(m);
    }

    m_prevTicks = current;
    m_top = out;
    emit changed();
}


/* The kernel's comm field is 15 characters and it does not say when it has
 * truncated. The panel therefore listed "symbiote-shell-" -- exactly fifteen
 * -- which reads as a rendering fault, and any two programs whose names agree
 * for fifteen characters were indistinguishable. QML's elide cannot help: by
 * the time the name reaches it the tail is already gone.
 *
 * cmdline has the whole thing. It is only read for a name that is at the
 * limit, and only for the rows actually shown, so the common case still costs
 * one file per process rather than two.
 */
QString ProcessMonitor::fullName(int pid, const QString &comm)
{
    if (comm.size() < 15)
        return comm;

    QFile f(QStringLiteral("/proc/%1/cmdline").arg(pid));
    if (!f.open(QIODevice::ReadOnly))
        return comm;

    // NUL-separated argv. argv[0] is the path the program was invoked with.
    const QByteArray raw = f.readAll();
    const QString argv0 = QString::fromUtf8(raw.left(raw.indexOf('\0')));
    if (argv0.isEmpty())
        return comm;                        // kernel thread: cmdline is empty

    const QString base = argv0.section('/', -1);
    // Only trust it if it agrees with what the kernel truncated, otherwise the
    // process has rewritten its own argv and comm is the more honest answer.
    return base.startsWith(comm) ? base : comm;
}


QString ProcessMonitor::terminate(int pid)
{
    if (pid <= 1)
        return QStringLiteral("PID %1 is the kernel or init and cannot be killed").arg(pid);

    if (pid == int(getpid()))
        return QStringLiteral("that is the shell itself");

    // symbiote-shell-run: without it a desktop that falls does not come back.
    if (pid == int(getppid()))
        return QStringLiteral("that is what brings the shell back if it stops");

    /* Killing the compositor takes the whole desktop with it, including every
       window the operator has open. Naming the reason is more use than a
       generic refusal. */
    QFile comm(QStringLiteral("/proc/%1/comm").arg(pid));
    QString name;
    if (comm.open(QIODevice::ReadOnly | QIODevice::Text))
        name = QString::fromUtf8(comm.readAll()).trimmed();

    if (name == QLatin1String("labwc"))
        return QStringLiteral("labwc is the compositor — killing it closes the desktop");
    if (name == QLatin1String("greetd") || name == QLatin1String("systemd"))
        return QStringLiteral("%1 runs the session and must not be killed").arg(name);

    if (name.isEmpty())
        return QStringLiteral("process %1 is already gone").arg(pid);

    if (::kill(pid_t(pid), SIGTERM) != 0) {
        return errno == EPERM
            ? QStringLiteral("%1 belongs to another user").arg(name)
            : QStringLiteral("could not signal %1: %2").arg(name, QString::fromLocal8Bit(strerror(errno)));
    }

    // If it has not gone in five seconds it is not going to.
    QTimer::singleShot(5000, this, [pid] {
        if (QFile::exists(QStringLiteral("/proc/%1").arg(pid)))
            ::kill(pid_t(pid), SIGKILL);
    });

    return QString();
}
