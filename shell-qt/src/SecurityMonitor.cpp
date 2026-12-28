#include "SecurityMonitor.h"

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDBusObjectPath>

#include <QProcess>
#include <QFile>
#include <QDir>
#include <QTextStream>
#include <QDateTime>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>

namespace {

QVariantMap row(const QString &label, const QString &value, const QString &state)
{
    QVariantMap m;
    m["label"] = label;
    m["value"] = value;
    m["state"] = state;
    return m;
}

/** Run a command with a hard deadline; empty result means it failed or hung. */
QString run(const QString &cmd, const QStringList &args, int timeoutMs = 4000)
{
    QProcess p;
    p.start(cmd, args);
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(500);
        return {};
    }
    if (p.exitStatus() != QProcess::NormalExit)
        return {};
    return QString::fromUtf8(p.readAllStandardOutput());
}

} // namespace

/* Health of the medium the system booted from.
 *
 * A failing USB stick does not announce itself. What it does is return read
 * errors for pages that are not already in memory — so the desktop keeps
 * running perfectly while every attempt to *start* something dies with
 * "execve: Input/output error", which reads like a bug in the shell and is
 * not one.
 *
 * The SCSI layer counts these per device and exposes the count without root.
 * Surfacing it turns an unexplainable failure into a diagnosis. */
QVariantMap SecurityMonitor::medium()
{
    qint64 total = 0;
    bool sawCounter = false;

    const QFileInfoList disks = QDir(QStringLiteral("/sys/block")).entryInfoList(
        QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &d : disks) {
        /* Optical devices are excluded. A CD-ROM — including the virtual one
           a VM presents — counts ordinary check conditions from enumeration
           as errors, so a healthy machine reports a handful and this row
           would sit permanently red. Which is how the first version of it
           behaved. */
        if (d.fileName().startsWith(QLatin1String("sr")))
            continue;

        QFile f(d.absoluteFilePath() + QStringLiteral("/device/ioerr_cnt"));
        if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
            continue;
        sawCounter = true;
        bool ok = false;
        // Hexadecimal, which is not obvious and reads as a suspiciously large
        // decimal if you assume otherwise.
        const qint64 n = QString::fromUtf8(f.readAll()).trimmed().toLongLong(&ok, 16);
        if (ok)
            total += n;
    }

    // Only SCSI and USB disks keep this count. A machine with none of them has
    // no such check, rather than one that never answers.
    if (!sawCounter)
        return {};

    /* Baselined at first sample. What matters is not how many errors a device
       has ever logged, but whether it is logging them now: a stick that is
       failing keeps producing them, and one that logged a few during boot and
       stopped is fine. */
    if (m_mediumBaseline < 0) {
        m_mediumBaseline = total;
        return row(QStringLiteral("Disk reads"), QStringLiteral("Healthy"),
                   QStringLiteral("ok"));
    }

    const qint64 since = total - m_mediumBaseline;
    if (since <= 0)
        return row(QStringLiteral("Disk reads"), QStringLiteral("Healthy"),
                   QStringLiteral("ok"));

    return row(QStringLiteral("Disk reads"),
               QStringLiteral("%1 read errors").arg(since),
               QStringLiteral("critical"));
}

SecurityMonitor::SecurityMonitor(QObject *parent) : QObject(parent)
{
    sample();
    connect(&m_timer, &QTimer::timeout, this, &SecurityMonitor::sample);
    m_timer.start(8000);
}

/* Ask systemd, not the kernel.
 *
 * This row reported "Not running" on every boot the shell has ever had, and it
 * was never looking at the firewall: reading the nftables ruleset needs
 * CAP_NET_ADMIN, and the shell runs as an ordinary user. `nft list ruleset`
 * returned "Operation not permitted", the code saw empty output, and printed
 * a red NOT RUNNING — a confident answer to a question it could not ask.
 *
 * systemd's unit state is readable by anyone on the system bus, so that is
 * what gets asked. It answers a slightly different question — is the firewall
 * service up — but it answers it truthfully, which the old check did not.
 */
QVariantMap SecurityMonitor::firewall()
{
    QDBusInterface systemd(QStringLiteral("org.freedesktop.systemd1"),
                           QStringLiteral("/org/freedesktop/systemd1"),
                           QStringLiteral("org.freedesktop.systemd1.Manager"),
                           QDBusConnection::systemBus());
    systemd.setTimeout(3000);

    const QStringList units = { QStringLiteral("nftables.service"),
                                QStringLiteral("ufw.service"),
                                QStringLiteral("firewalld.service") };

    bool reachedSystemd = false;
    for (const QString &unit : units) {
        QDBusReply<QString> state = systemd.call(QStringLiteral("GetUnitFileState"), unit);
        if (!state.isValid())
            continue;              // unit not installed
        reachedSystemd = true;

        QDBusReply<QDBusObjectPath> path = systemd.call(QStringLiteral("GetUnit"), unit);
        if (!path.isValid())
            continue;              // installed but never started

        QDBusInterface props(QStringLiteral("org.freedesktop.systemd1"), path.value().path(),
                             QStringLiteral("org.freedesktop.DBus.Properties"),
                             QDBusConnection::systemBus());
        props.setTimeout(3000);
        const QDBusReply<QVariant> active =
            props.call(QStringLiteral("Get"), QStringLiteral("org.freedesktop.systemd1.Unit"),
                       QStringLiteral("ActiveState"));
        if (!active.isValid())
            continue;

        const QString value = active.value().toString();
        const QString name = unit.section(QLatin1Char('.'), 0, 0);
        if (value == QLatin1String("active"))
            return row("Firewall", QStringLiteral("Active · %1").arg(name), "ok");
        if (value == QLatin1String("activating"))
            return row("Firewall", QStringLiteral("Starting · %1").arg(name), "attention");
        return row("Firewall", QStringLiteral("%1 · %2").arg(value, name), "critical");
    }

    /* Distinguish "no firewall" from "could not ask". Claiming the machine is
       exposed because the bus was unreachable is the mistake this replaced. */
    return reachedSystemd ? row("Firewall", "Not running", "critical")
                          : row("Firewall", "Unknown", "idle");
}

QVariantMap SecurityMonitor::vpn()
{
    QDir net(QStringLiteral("/sys/class/net"));
    const auto ifaces = net.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System);
    for (const QString &n : ifaces) {
        if (!QRegularExpression("^(tun|tap|wg|ppp)\\d*").match(n).hasMatch())
            continue;
        QFile f(net.filePath(n) + "/operstate");
        if (f.open(QIODevice::ReadOnly)) {
            const QString st = QString::fromUtf8(f.readAll()).trimmed();
            if (st == "up" || st == "unknown")
                return row("VPN", QString("Up (%1)").arg(n), "ok");
        }
    }
    return row("VPN", "Not connected", "idle");
}

/* Whether this device, or anything it is made of, is encrypted. The names are
 * the kernel's: dm-0, sda3. */
static bool encrypted(const QString &name, int depth = 0)
{
    if (name.isEmpty() || depth > 6)
        return false;
    const QString at = QStringLiteral("/sys/class/block/") + name;
    QFile f(at + QStringLiteral("/dm/uuid"));
    if (f.open(QIODevice::ReadOnly) && f.readAll().startsWith("CRYPT-"))
        return true;
    const QStringList under = QDir(at + QStringLiteral("/slaves")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    for (const QString &u : under)
        if (encrypted(u, depth + 1))
            return true;
    return false;
}

/* The disk this person's files are on. Any encrypted device used to do, so
 * opening somebody's encrypted stick, or installing onto another disk, turned
 * this on for a system that keeps everything in the clear. */
QVariantMap SecurityMonitor::encryption()
{
    const auto kernelName = [](const QByteArray &device) {
        return QFileInfo(QFileInfo(QString::fromUtf8(device)).canonicalFilePath()).fileName();
    };
    const QStorageInfo home(QDir::homePath());
    bool on = encrypted(kernelName(home.device()));
    // Live, the files are in memory, or on the partition that keeps them.
    if (!on && !home.device().startsWith("/dev/"))
        for (const QStorageInfo &v : QStorageInfo::mountedVolumes())
            if (v.rootPath().startsWith(QLatin1String("/run/live/persistence/")) && encrypted(kernelName(v.device())))
                on = true;
    return on ? row("Disk encryption", "On (LUKS)", "ok") : row("Disk encryption", "Off", "idle");
}

/* How stale apt's package lists are, in days, or -1 when there are none.
 *
 * The newest file wins: apt refreshes them together, so the most recent write
 * is when this machine last learnt what exists. */
int SecurityMonitor::listsAgeDays()
{
    QDateTime newest;
    const QFileInfoList files = QDir("/var/lib/apt/lists")
        .entryInfoList({"*_Packages", "*_InRelease", "*_Release"}, QDir::Files);
    for (const QFileInfo &fi : files)
        if (!newest.isValid() || fi.lastModified() > newest)
            newest = fi.lastModified();

    if (!newest.isValid())
        return -1;
    return int(newest.daysTo(QDateTime::currentDateTime()));
}

/* Whether AppArmor is confining anything, read from the kernel rather than
 * from systemd.
 *
 * Asking systemd only tells you whether a unit ran. On this image the unit was
 * enabled and skipped itself every boot -- Debian's apparmor.service refuses to
 * run on live media -- so it reported enabled, loaded no profiles, and confined
 * nothing. The number of profiles the kernel is actually enforcing is the only
 * answer that cannot be wrong in that direction.
 *
 * /sys/kernel/security/apparmor/profiles is one line per profile, each ending
 * in its mode: "(enforce)" or "(complain)". Complain-mode profiles log and
 * permit, so they are counted apart -- reporting them as protection would be
 * the same lie the panel exists to avoid. */
QVariantMap SecurityMonitor::apparmor()
{
    QFile f(QStringLiteral("/sys/kernel/security/apparmor/profiles"));
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        /* Cannot read the list -- which is the normal case, not an error.
         *
         * The profiles file in securityfs is readable only by root, and the
         * shell runs as the operator. The first version of this row treated a
         * failed open as "no AppArmor" and so reported NOT AVAILABLE on a
         * machine enforcing eleven profiles -- shipped in an image, and caught
         * by looking at the panel it had just been added to.
         *
         * The module's own parameter is world-readable, so it can still tell
         * whether AppArmor is on. What it cannot give is a count, and saying
         * so is better than implying either extreme. */
        /* The counts, taken by root at boot and left where anyone can read
           them -- see symbiote-aa-status. The kernel refuses the profiles file
           to anyone without CAP_MAC_ADMIN, and that is not a file mode: the
           file is already world-readable and a normal user still gets EACCES,
           so there is no permission to fix. A snapshot is the only way the
           desktop gets a number at all. */
        QFile snap(QStringLiteral("/run/symbiote/apparmor-status"));
        if (snap.open(QIODevice::ReadOnly | QIODevice::Text)) {
            int enf = -1, comp = -1;
            bool avail = false;
            QTextStream sin(&snap);
            while (!sin.atEnd()) {
                const QString line = sin.readLine();
                if (line == QLatin1String("available=yes")) avail = true;
                else if (line.startsWith(QLatin1String("enforce=")))
                    enf = line.mid(8).toInt();
                else if (line.startsWith(QLatin1String("complain=")))
                    comp = line.mid(9).toInt();
            }
            if (avail && enf >= 0) {
                if (enf > 0)
                    return row("AppArmor", QStringLiteral("%1 enforcing").arg(enf), "ok");
                if (comp > 0)
                    return row("AppArmor",
                               QStringLiteral("%1 complain only").arg(comp), "attention");
                return row("AppArmor", "No profiles", "attention");
            }
        }

        /* No snapshot. The module's own parameter is world-readable, so the
           panel can still say whether AppArmor is on -- just not how much of
           it is doing anything. */
        QFile en(QStringLiteral("/sys/module/apparmor/parameters/enabled"));
        if (en.open(QIODevice::ReadOnly | QIODevice::Text)) {
            const QString v = QString::fromLatin1(en.readAll()).trimmed();
            if (v.startsWith(QLatin1Char('Y')) || v.startsWith(QLatin1Char('1')))
                return row("AppArmor", "On · count needs root", "ok");
        }
        /* No AppArmor in this kernel, or securityfs is not mounted. Nothing is
           confined, and nobody turned it off, so this is not an alarm. */
        return row("AppArmor", "Not available", "idle");
    }

    int enforce = 0, complain = 0;
    QTextStream in(&f);
    while (!in.atEnd()) {
        const QString line = in.readLine();
        if (line.endsWith(QLatin1String("(enforce)")))
            ++enforce;
        else if (line.endsWith(QLatin1String("(complain)")))
            ++complain;
    }

    if (enforce == 0 && complain == 0)
        return row("AppArmor", "No profiles", "attention");
    if (enforce == 0)
        return row("AppArmor", QStringLiteral("%1 complain only").arg(complain), "attention");
    return row("AppArmor", QStringLiteral("%1 enforcing").arg(enforce), "ok");
}

QVariantMap SecurityMonitor::updates()
{
    // apt is slow and the answer barely moves, so it is cached for ten minutes.
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_updateCache.isEmpty() && now - m_updateCheckedAt < 600)
        return m_updateCache;

    const QString out = run("apt-get", {"-s", "-o", "Debug::NoLocking=1", "upgrade"}, 15000);
    if (out.isEmpty()) {
        m_updateCache = row("Updates", "Unknown", "idle");
    } else {
        const int n = out.count(QRegularExpression("^Inst ", QRegularExpression::MultilineOption));
        if (n > 0) {
            m_updateCache = row("Updates", QString("%1 pending").arg(n), "attention");
        } else {
            /* Zero pending is only as good as the catalogue it was measured
               against, and on a live image that catalogue is frozen at build
               time. apt compares what is installed against /var/lib/apt/lists,
               which is written once when the image is made and never again
               unless somebody runs apt update. So an image three months old
               says "Up to date" with total confidence while three months of
               security updates exist -- true on the day it was built and
               quietly false afterwards, which is the worst way for a security
               panel to be wrong.
               The age of the lists is the missing half of the answer. */
            const int days = listsAgeDays();
            if (days < 0) {
                /* No package lists at all, so apt had nothing to compare
                   against and its zero means nothing. Saying "up to date"
                   here was the same lie in the other direction -- the first
                   draft of this did exactly that, and the build container,
                   which ships no lists, is where it showed. */
                /* Named for what it is, rather than "unknown".
                 *
                 * The slim hook clears /var/lib/apt/lists to keep the image
                 * small, so a shipped image has none and apt's zero is
                 * meaningless. UNKNOWN was honest and read like a
                 * malfunction; this says what is missing, which is also what
                 * to do about it -- apt update, and the row starts answering. */
                m_updateCache = row("Updates", "No package lists", "attention");
            } else if (days <= 7) {
                m_updateCache = row("Updates", "Up to date", "ok");
            } else {
                m_updateCache = row("Updates", QString("Lists %1d old").arg(days),
                                    "attention");
            }
        }
    }
    m_updateCheckedAt = now;
    return m_updateCache;
}

/* The ports something listens on that other machines can reach. Both families,
 * and any address but this machine's own: a program that listens on "::" is
 * on the network as much as one on 0.0.0.0, and many only do the first. */
QVariantMap SecurityMonitor::ports()
{
    bool read = false;
    QSet<int> open;
    for (const char *table : {"/proc/net/tcp", "/proc/net/tcp6"}) {
        QFile f(QString::fromLatin1(table));
        if (!f.open(QIODevice::ReadOnly))
            continue;
        read = true;
        const QList<QByteArray> lines = f.readAll().split('\n');
        for (int i = 1; i < lines.size(); ++i) {
            const QList<QByteArray> fields = lines[i].simplified().split(' ');
            if (fields.size() < 4 || fields[3] != "0A")        // 0A = LISTEN
                continue;
            // Four bytes at a time, each group back to front: 0100007F is 127.0.0.1.
            const QByteArray at = fields[1].left(fields[1].indexOf(':'));
            if (at == "00000000000000000000000001000000"
                || (at.size() == 8 || at.startsWith("0000000000000000FFFF0000") ? at.endsWith("7F") : false))
                continue;
            open.insert(fields[1].mid(at.size() + 1).toInt(nullptr, 16));
        }
    }
    if (!read)
        return row("Open ports", "Unknown", "idle");
    if (open.isEmpty())
        return row("Open ports", "None exposed", "ok");
    QList<int> all(open.cbegin(), open.cend());
    std::sort(all.begin(), all.end());
    QStringList names;
    for (int i = 0; i < qMin<int>(3, all.size()); ++i)
        names << QString::number(all[i]);
    return row("Open ports", names.join(QStringLiteral(", ")) + (all.size() > 3 ? QStringLiteral(" +%1").arg(all.size() - 3) : QString()),
               "attention");
}

void SecurityMonitor::sample()
{
    m_rows = QVariantList{ firewall(), apparmor(), vpn(), encryption(),
                           updates(), ports() };
    if (const QVariantMap m = medium(); !m.isEmpty())
        m_rows << m;
    emit changed();
}

int SecurityMonitor::okCount() const
{
    int n = 0;
    for (const QVariant &r : m_rows)
        if (r.toMap()["state"].toString() == QLatin1String("ok"))
            ++n;
    return n;
}
