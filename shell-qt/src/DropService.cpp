#include "DropService.h"

#include <QDBusConnection>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUrl>

DropService::DropService(QObject *parent) : QObject(parent)
{
    connect(&m_helper, &QProcess::readyReadStandardOutput, this, &DropService::read);
    connect(&m_helper, &QProcess::finished, this, [this] {
        m_state.clear();
        m_rest.clear();
        emit changed();
    });
    connect(&m_helper, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            emit failed(QStringLiteral("Drop is not installed"));
    });
    m_helper.setProcessChannelMode(QProcess::ForwardedErrorChannel);

    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QStringLiteral("/drop"), this, QDBusConnection::ExportScriptableSlots)
        || !bus.registerService(QStringLiteral("org.symbiote.Shell")))
        qWarning("drop: not on the session bus, so the file manager cannot reach it");
}

DropService::~DropService()
{
    // It closes the port and stops when nobody is writing to it any more.
    disconnect(&m_helper, nullptr, this, nullptr);
    if (m_helper.state() != QProcess::NotRunning) {
        m_helper.closeWriteChannel();
        m_helper.waitForFinished(4000);
    }
}

void DropService::say(const QVariantMap &words)
{
    if (m_helper.state() == QProcess::NotRunning)
        m_helper.start(QStringLiteral("symbiote-drop"), {QStringLiteral("--serve")});
    m_helper.write(QJsonDocument(QJsonObject::fromVariantMap(words))
                       .toJson(QJsonDocument::Compact) + '\n');
}

void DropService::read()
{
    m_rest += m_helper.readAllStandardOutput();
    int end;
    while ((end = int(m_rest.indexOf('\n'))) >= 0) {
        const QJsonObject said = QJsonDocument::fromJson(m_rest.left(end)).object();
        m_rest.remove(0, end + 1);
        if (said.isEmpty())
            continue;
        const auto asks = m_state.value(QStringLiteral("asks")).toList().size();
        m_state = said.toVariantMap();
        emit changed();
        if (m_state.value(QStringLiteral("asks")).toList().size() > asks)
            emit wanted();
        const QString error = m_state.value(QStringLiteral("error")).toString();
        if (!error.isEmpty())
            emit failed(error);
    }
}

void DropService::show()
{
    say({{QStringLiteral("do"), QStringLiteral("show")}});
}

void DropService::hide()
{
    if (m_helper.state() != QProcess::NotRunning)
        say({{QStringLiteral("do"), QStringLiteral("hide")}});
}

void DropService::withdraw()
{
    say({{QStringLiteral("do"), QStringLiteral("withdraw")}});
}

void DropService::send(const QString &peer)
{
    say({{QStringLiteral("do"), QStringLiteral("send")}, {QStringLiteral("to"), peer}});
}

void DropService::answer(const QString &ask, bool yes)
{
    say({{QStringLiteral("do"), QStringLiteral("answer")},
         {QStringLiteral("id"), ask}, {QStringLiteral("yes"), yes}});
}

void DropService::stop(const QString &move)
{
    say({{QStringLiteral("do"), QStringLiteral("stop")}, {QStringLiteral("id"), move}});
}

void DropService::Offer(const QStringList &paths)
{
    if (paths.isEmpty())
        return;
    say({{QStringLiteral("do"), QStringLiteral("offer")}, {QStringLiteral("paths"), paths}});
    emit wanted();
}

void DropService::offerUrls(const QVariantList &urls)
{
    QStringList paths;
    for (const QVariant &u : urls) {
        const QUrl url = u.toUrl();
        if (url.isLocalFile())
            paths << url.toLocalFile();
    }
    Offer(paths);
}

void DropService::openDownloads()
{
    QString path = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    if (path.isEmpty() || path == QDir::homePath())
        path = QDir::homePath() + QStringLiteral("/Downloads");
    QProcess::startDetached(QStringLiteral("symbiote-app"), {QStringLiteral("files"), path});
}
