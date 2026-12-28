#include "RegionService.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>

RegionService::RegionService(QObject *parent)
    : QObject(parent)
    , m_dir(qEnvironmentVariable("SYMBIOTE_COUNTRY_DIR", QStringLiteral("/run/symbiote-country")))
{
    QFile codes(QStringLiteral("/usr/share/zoneinfo/iso3166.tab"));
    if (codes.open(QIODevice::ReadOnly)) {
        for (const QString &line : QString::fromUtf8(codes.readAll()).split(QLatin1Char('\n'))) {
            const int tab = line.indexOf(QLatin1Char('\t'));
            if (tab == 2 && !line.startsWith(QLatin1Char('#')))
                m_names.insert(line.left(2), line.mid(3).trimmed());
        }
    }
    /* The folder as well as the file: the file may not be there yet, and a
       new one in its place is another file to the watcher. */
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, &RegionService::read);
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, &RegionService::read);
    read();
}

void RegionService::read()
{
    const QString path = m_dir + QStringLiteral("/now");
    if (m_watch.directories().isEmpty() && QFile::exists(m_dir))
        m_watch.addPath(m_dir);
    if (m_watch.files().isEmpty() && QFile::exists(path))
        m_watch.addPath(path);

    QString code, source;
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        const QStringList said = QString::fromUtf8(f.readAll()).simplified().split(QLatin1Char(' '));
        if (m_names.contains(said.value(0))) {
            code = said.value(0);
            source = said.value(1);
        }
    }
    if (code == m_code && source == m_source)
        return;
    m_code = code;
    m_source = source;
    m_lastError.clear();
    emit changed();
}

void RegionService::choose(const QString &code)
{
    if (code != QLatin1String("auto") && !m_names.contains(code))
        return;
    m_lastError.clear();
    emit changed();

    QDBusMessage ask = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.systemd1"), QStringLiteral("/org/freedesktop/systemd1"),
        QStringLiteral("org.freedesktop.systemd1.Manager"), QStringLiteral("StartUnit"));
    ask << QStringLiteral("symbiote-country@%1.service").arg(code) << QStringLiteral("replace");
    auto *wait = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(ask), this);
    connect(wait, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            m_lastError = QStringLiteral("The region could not be changed: %1").arg(w->error().message());
            emit changed();
        }
        // The folder is not there until the service has run once.
        read();
    });
}

QVariantList RegionService::search(const QString &text, int limit) const
{
    const QString needle = text.trimmed();
    if (needle.isEmpty())
        return {};
    QVariantList begins, contains;
    for (auto it = m_names.constBegin(); it != m_names.constEnd(); ++it) {
        const QVariantMap row{{QStringLiteral("code"), it.key()}, {QStringLiteral("name"), it.value()}};
        if (it.key().compare(needle, Qt::CaseInsensitive) == 0)
            begins.prepend(row);
        else if (it.value().startsWith(needle, Qt::CaseInsensitive))
            begins << row;
        else if (it.value().contains(needle, Qt::CaseInsensitive))
            contains << row;
    }
    return (begins + contains).mid(0, limit);
}
