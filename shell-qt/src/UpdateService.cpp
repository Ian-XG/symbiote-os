#include "UpdateService.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QTimer>
#include <QVersionNumber>

namespace {
QString readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
} // namespace

UpdateService::UpdateService(QObject *parent)
    : QObject(parent)
    , m_dir(qEnvironmentVariable("SYMBIOTE_UPDATE_DIR", QStringLiteral("/run/symbiote-update")))
    // "2.7 (ecdacb4, 2026-12-28)"
    , m_version(readAll(QStringLiteral("/etc/symbiote-version")).section(QLatin1Char(' '), 0, 0).trimmed())
    , m_live(readAll(QStringLiteral("/proc/cmdline")).split(QLatin1Char(' ')).contains(QLatin1String("boot=live")))
{
    /* The state is a new file each time, put in the place of the last one, so
       it is the folder that changes. It is not there until the first run. */
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &UpdateService::read);
    read();
}

QString UpdateService::state() const
{
    if (!m_error.isEmpty())
        return QStringLiteral("failed");
    return m_said.value(QStringLiteral("state"), QStringLiteral("idle"));
}

QString UpdateService::size() const
{
    const double mb = m_said.value(QStringLiteral("bytes")).toDouble() / 1e6;
    if (mb <= 0)
        return {};
    if (mb >= 1000)
        return QStringLiteral("%1 GB").arg(mb / 1000, 0, 'f', 1);
    return QStringLiteral("%1 MB").arg(mb < 1 ? 1 : qRound(mb));
}

bool UpdateService::newer(const QString &a, const QString &b)
{
    return QVersionNumber::fromString(a).normalized() > QVersionNumber::fromString(b).normalized();
}

QString UpdateService::release() const
{
    const QString there = m_said.value(QStringLiteral("release"));
    // Not told which one this is: then there is nothing to compare.
    return !there.isEmpty() && !m_version.isEmpty() && newer(there, m_version) ? there : QString();
}

void UpdateService::read()
{
    if (m_watch.directories().isEmpty() && QFile::exists(m_dir))
        m_watch.addPath(m_dir);

    QMap<QString, QString> said;
    for (const QString &line : readAll(m_dir + QStringLiteral("/state")).split(QLatin1Char('\n'))) {
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq > 0)
            said.insert(line.left(eq), line.mid(eq + 1));
    }
    if (said == m_said)
        return;

    const QString before = m_said.value(QStringLiteral("state"));
    const QString now = said.value(QStringLiteral("state"));
    m_said = said;
    if (now != before) {
        m_list.clear();
        for (const QString &line : readAll(m_dir + QStringLiteral("/list")).split(QLatin1Char('\n'))) {
            const QStringList w = line.split(QLatin1Char(' '));
            if (w.size() == 4)
                m_list << QVariantMap{{QStringLiteral("name"), w[0]},
                                      {QStringLiteral("here"), w[1]},
                                      {QStringLiteral("there"), w[2]},
                                      {QStringLiteral("security"), w[3] == QLatin1String("security")}};
        }
    }
    emit changed();
    if (before == QLatin1String("installing") && now != before)
        emit finished(now == QLatin1String("done"));
}

void UpdateService::start(const QString &what)
{
    if (busy())
        return;
    m_error.clear();
    m_asked = true;
    emit changed();

    QDBusMessage ask = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
        QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartUnit"));
    ask << QStringLiteral("symbiote-update@%1.service").arg(what) << QStringLiteral("replace");
    auto *wait = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask), this);
    connect(wait, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            m_asked = false;
            m_error = QStringLiteral("Updates could not be started: %1").arg(w->error().message());
            emit changed();
            return;
        }
        // Started. What it says next comes from the folder, which the first
        // run has just made.
        QTimer::singleShot(700, this, [this] {
            m_asked = false;
            read();
            emit changed();
        });
    });
}
