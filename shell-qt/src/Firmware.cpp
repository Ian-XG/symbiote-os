#include "Firmware.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QTimer>

#define s QStringLiteral

Firmware::Firmware(QObject *parent) : QObject(parent), m_dir(qEnvironmentVariable("SYMBIOTE_FIRMWARE_DIR", s("/var/lib/symbiote-firmware")))
{
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &Firmware::readState);
    readState();
}

QString Firmware::state() const
{
    if (!m_error.isEmpty()) return s("failed");
    const QString was = m_said.value(s("state"));
    if (was != s("restart") && was != s("shutdown")) return was;
    // Written before this start: it was done on the way, and is no news any more.
    QFile up(qEnvironmentVariable("SYMBIOTE_UPTIME", s("/proc/uptime")));
    const double since = up.open(QIODevice::ReadOnly) ? up.readAll().split(' ').value(0).toDouble() : 0;
    return QFileInfo(m_dir + s("/state")).lastModified() < QDateTime::currentDateTime().addMSecs(-qint64(since * 1000)) ? QString() : was;
}

void Firmware::readState()
{
    if (m_watch.directories().isEmpty() && QFile::exists(m_dir)) m_watch.addPath(m_dir);
    QMap<QString, QString> said;
    QFile f(m_dir + s("/state"));
    if (f.open(QIODevice::ReadOnly))
        for (const QString &line : QString::fromUtf8(f.readAll()).split(u'\n'))
            if (const qsizetype eq = line.indexOf(u'='); eq > 0) said.insert(line.left(eq), line.mid(eq + 1));
    QFile l(m_dir + s("/list.json"));
    const QJsonObject o = l.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(l.readAll()).object() : QJsonObject();
    const QVariantList parts = o.value(s("parts")).toArray().toVariantList(), news = o.value(s("news")).toArray().toVariantList();
    if (said == m_said && parts == m_parts && news == m_news) return;
    m_said = said;
    m_parts = parts;
    m_news = news;
    emit changed();
}

void Firmware::install(const QString &id)
{
    static const QRegularExpression good(s("\\A[0-9a-f]{40}\\z"));
    if (good.match(id).hasMatch()) start(id);
}

void Firmware::start(const QString &what)
{
    if (busy()) return;
    m_error.clear();
    m_asked = true;
    emit changed();
    QDBusMessage ask = QDBusMessage::createMethodCall(s("org.freedesktop.systemd1"), s("/org/freedesktop/systemd1"),
                                                      s("org.freedesktop.systemd1.Manager"), s("StartUnit"));
    ask << s("symbiote-firmware@%1.service").arg(what) << s("replace");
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
