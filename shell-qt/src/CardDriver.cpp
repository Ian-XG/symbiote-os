#include "CardDriver.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTimer>

#define s QStringLiteral

CardDriver::CardDriver(QObject *parent)
    : QObject(parent)
    , m_dir(qEnvironmentVariable("SYMBIOTE_NVIDIA_DIR", s("/var/lib/symbiote-nvidia")))
    , m_sys(qEnvironmentVariable("SYMBIOTE_SYS", s("/sys")))
{
    const auto word = [](const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.read(20).trimmed() : QByteArray(); };
    const QDir pci(m_sys + s("/bus/pci/devices"));
    for (const QString &d : pci.entryList(QDir::AllEntries | QDir::NoDotAndDotDot))
        if (word(pci.filePath(d + s("/vendor"))) == "0x10de" && word(pci.filePath(d + s("/class"))).startsWith("0x03"))
            m_card = true;
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &CardDriver::readState);
    readState();
}

QString CardDriver::state() const
{
    if (!m_error.isEmpty()) return s("failed");
    const QString was = m_said.value(s("state"));
    if (m_asked || was == s("installing") || was == s("removing")) return s("busy");
    if (was == s("failed")) return was;
    const bool running = QFile::exists(m_sys + s("/module/nvidia_drm"));
    if (was == s("restart")) {
        if (running) return s("on");
        // Written before this start, and it did not come with it.
        QFile up(s("/proc/uptime"));
        const double since = up.open(QIODevice::ReadOnly) ? up.readAll().split(' ').value(0).toDouble() : 0;
        const QDateTime start = QDateTime::currentDateTime().addMSecs(-qint64(since * 1000));
        return QFileInfo(m_dir + s("/state")).lastModified() < start ? s("idle") : was;
    }
    // Somebody may have put it in a terminal and never been in Settings.
    return running && was != s("undone") ? s("on") : s("off");
}

void CardDriver::readState()
{
    if (m_watch.directories().isEmpty() && QFile::exists(m_dir)) m_watch.addPath(m_dir);
    QMap<QString, QString> said;
    QFile f(m_dir + s("/state"));
    if (f.open(QIODevice::ReadOnly))
        for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n'))
            if (const qsizetype eq = line.indexOf(u'='); eq > 0) said.insert(line.left(eq), line.mid(eq + 1));
    if (said == m_said) return;
    m_said = said;
    emit changed();
}

void CardDriver::turn(bool on)
{
    if (state() == s("busy")) return;
    m_error.clear();
    m_asked = true;
    emit changed();
    QDBusMessage ask = QDBusMessage::createMethodCall(s("org.freedesktop.systemd1"), s("/org/freedesktop/systemd1"),
                                                      s("org.freedesktop.systemd1.Manager"), s("StartUnit"));
    ask << s("symbiote-nvidia@%1.service").arg(on ? s("on") : s("off")) << s("replace");
    auto *wait = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask), this);
    connect(wait, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            m_asked = false;
            m_error = s("It could not be started: %1").arg(w->error().message());
            emit changed();
            return;
        }
        // What it says next comes from the folder, which the first run has just made.
        QTimer::singleShot(700, this, [this] {
            m_asked = false;
            readState();
            emit changed();
        });
    });
}
