#include "BusMirror.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

#include <algorithm>

namespace {
constexpr auto OM = "org.freedesktop.DBus.ObjectManager";
constexpr auto PROPS = "org.freedesktop.DBus.Properties";
}

BusMirror::BusMirror(const QString &service, const QString &root, QObject *parent)
    : QObject(parent), m_service(service), m_root(root)
{
    qDBusRegisterMetaType<BusInterfaces>();
    qDBusRegisterMetaType<BusObjects>();
    qDBusRegisterMetaType<QList<QVariantMap>>();

    m_tell.setSingleShot(true);
    m_tell.setInterval(40);
    connect(&m_tell, &QTimer::timeout, this, &BusMirror::changed);

    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(service, root, OM, "InterfacesAdded", this, SLOT(onAdded(QDBusMessage)));
    bus.connect(service, root, OM, "InterfacesRemoved", this, SLOT(onRemoved(QDBusMessage)));
    // No path: from every object it has.
    bus.connect(service, QString(), PROPS, "PropertiesChanged", this,
                SLOT(onProperties(QDBusMessage)));

    auto *watcher = new QDBusServiceWatcher(service, bus,
                                            QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this](const QString &, const QString &, const QString &owner) {
        ++m_asked;                          // an answer still on its way is stale
        m_objects.clear();
        m_alive = false;
        emit gone();
        touch();
        if (!owner.isEmpty())
            ask();
    });
    ask();
}

void BusMirror::ask()
{
    QDBusMessage call = QDBusMessage::createMethodCall(m_service, m_root, OM,
                                                       QStringLiteral("GetManagedObjects"));
    // Not there is an answer too. The watcher says when that changes.
    call.setAutoStartService(false);
    const int turn = ++m_asked;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(call, 15000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, turn](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (turn != m_asked)
            return;
        const QDBusPendingReply<BusObjects> reply = *w;
        if (reply.isError()) {
            // Up, but too busy to answer, as at the end of a slow boot.
            if (reply.error().type() == QDBusError::NoReply
                || reply.error().type() == QDBusError::Timeout)
                QTimer::singleShot(2000, this, [this, turn] { if (turn == m_asked) ask(); });
            return;
        }
        m_objects.clear();
        const BusObjects all = reply.value();
        for (auto it = all.cbegin(); it != all.cend(); ++it)
            m_objects.insert(it.key().path(), it.value());
        m_alive = true;
        touch();
    });
}

void BusMirror::onAdded(const QDBusMessage &m)
{
    if (m.arguments().size() < 2)
        return;
    const QString path = m.arguments().at(0).value<QDBusObjectPath>().path();
    const BusInterfaces more = qdbus_cast<BusInterfaces>(m.arguments().at(1));
    BusInterfaces &mine = m_objects[path];
    for (auto it = more.cbegin(); it != more.cend(); ++it)
        mine.insert(it.key(), it.value());
    touch();
}

void BusMirror::onRemoved(const QDBusMessage &m)
{
    if (m.arguments().size() < 2)
        return;
    const QString path = m.arguments().at(0).value<QDBusObjectPath>().path();
    const auto it = m_objects.find(path);
    if (it == m_objects.end())
        return;
    for (const QString &iface : m.arguments().at(1).toStringList())
        it->remove(iface);
    if (it->isEmpty() || !std::any_of(it->keyBegin(), it->keyEnd(), [](const QString &i) {
            return !i.startsWith(QLatin1String("org.freedesktop.DBus")); }))
        m_objects.erase(it);
    touch();
}

void BusMirror::onProperties(const QDBusMessage &m)
{
    if (m.arguments().size() < 3)
        return;
    const auto it = m_objects.find(m.path());
    if (it == m_objects.end())
        return;
    QVariantMap &mine = (*it)[m.arguments().at(0).toString()];
    const QVariantMap news = qdbus_cast<QVariantMap>(m.arguments().at(1));
    for (auto p = news.cbegin(); p != news.cend(); ++p)
        mine.insert(p.key(), p.value());
    for (const QString &gone : m.arguments().at(2).toStringList())
        mine.remove(gone);
    touch();
}

bool BusMirror::has(const QString &path, const char *iface) const
{
    const auto it = m_objects.constFind(path);
    return it != m_objects.cend() && it->contains(QLatin1String(iface));
}

QVariant BusMirror::value(const QString &path, const char *iface, const char *name,
                          const QVariant &otherwise) const
{
    const auto it = m_objects.constFind(path);
    return it == m_objects.cend()
        ? otherwise : it->value(QLatin1String(iface)).value(QLatin1String(name), otherwise);
}

QString BusMirror::pathValue(const QString &path, const char *iface, const char *name) const
{
    const QString p = value(path, iface, name).value<QDBusObjectPath>().path();
    return p == QLatin1String("/") ? QString() : p;
}

QStringList BusMirror::paths(const char *iface) const
{
    QStringList out;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it)
        if (it->contains(QLatin1String(iface)))
            out << it.key();
    // .../9 before .../10, the order they were made in.
    std::sort(out.begin(), out.end(), [](const QString &a, const QString &b) {
        return a.size() != b.size() ? a.size() < b.size() : a < b;
    });
    return out;
}
