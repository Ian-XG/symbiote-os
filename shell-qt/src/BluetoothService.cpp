#include "BluetoothService.h"
#include "BluetoothAgent.h"

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>

#include <algorithm>
#include <fcntl.h>
#include <linux/rfkill.h>
#include <unistd.h>

namespace {

constexpr auto BLUEZ = "org.bluez";
constexpr auto ADAPTER = "org.bluez.Adapter1";
constexpr auto DEVICE = "org.bluez.Device1";
constexpr auto BATTERY = "org.bluez.Battery1";
constexpr auto PROPS = "org.freedesktop.DBus.Properties";

/* Pairing waits for a person with a headset in their hand, and most stay in
   pairing mode for about a minute. */
constexpr int PAIRING = 65000;
constexpr int LINKING = 30000;
constexpr int SHORT = 8000;

struct Kind { const char *icon, *glyph, *name; };
constexpr Kind KINDS[] = {
    {"audio-headset", "headphones", "Headset"},
    {"audio-headphones", "headphones", "Headphones"},
    {"audio-card", "volume", "Speaker"},
    {"multimedia-player", "volume", "Player"},
    {"input-keyboard", "keyboard", "Keyboard"},
    {"input-mouse", "mouse", "Mouse"},
    {"input-tablet", "mouse", "Tablet"},
    {"input-gaming", "gamepad", "Controller"},
    {"phone", "phone", "Phone"},
    {"computer", "display", "Computer"},
    {"video-display", "display", "Display"},
};

/* The aeroplane switch. While the kernel holds the radio off BlueZ can only say
   that it could not be turned on. Logged in at the machine one may write here. */
bool unblock()
{
    const int fd = open("/dev/rfkill", O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return false;
    rfkill_event e = {};
    e.type = RFKILL_TYPE_BLUETOOTH;
    e.op = RFKILL_OP_CHANGE_ALL;
    e.soft = 0;
    const bool ok = write(fd, &e, RFKILL_EVENT_SIZE_V1) == RFKILL_EVENT_SIZE_V1;
    close(fd);
    return ok;
}

} // namespace

BluetoothService::BluetoothService(QObject *parent)
    : QObject(parent), m_bus(QLatin1String(BLUEZ), QStringLiteral("/"))
{
    m_agent = new BluetoothAgent(this);
    // Being paired or connected from here is the permission; so is trust.
    m_agent->welcome = [this](const QString &path) {
        return m_doing.contains(path)
            || (isPaired(path) && m_bus.value(path, DEVICE, "Trusted").toBool());
    };
    connect(m_agent, &BluetoothAgent::asked, this,
            [this](const QString &path, const QString &kind, const QString &code) {
        ask({{"path", path}, {"name", nameOf(path)}, {"kind", kind}, {"code", code}});
    });
    connect(m_agent, &BluetoothAgent::cleared, this, [this] { ask({}); });
    connect(&m_bus, &BusMirror::changed, this, &BluetoothService::rebuild);
    connect(&m_bus, &BusMirror::gone, this, [this] {
        m_agent->lost();
        m_doing.clear();
        m_searching = m_powered = m_settled = false;
    });
}

void BluetoothService::call(const QString &path, const char *iface, const char *method,
                            const QVariantList &args, int patience, const Reply &done)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QLatin1String(BLUEZ), path, QLatin1String(iface),
                                                    QLatin1String(method));
    m.setAutoStartService(false);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, patience), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (done)
            done(w->isError() ? w->error().name() : QString(), w->error().message());
    });
}

void BluetoothService::set(const QString &path, const char *iface, const char *name,
                           const QVariant &value, const Reply &done)
{
    call(path, PROPS, "Set", {QLatin1String(iface), QLatin1String(name),
                              QVariant::fromValue(QDBusVariant(value))}, SHORT, done);
}

bool BluetoothService::isPaired(const QString &path) const
{
    return m_bus.value(path, DEVICE, "Paired").toBool();
}

QString BluetoothService::nameOf(const QString &path) const
{
    // The alias is the name unless somebody gave it another.
    return m_bus.value(path, DEVICE, "Alias", m_bus.value(path, DEVICE, "Address")).toString();
}

void BluetoothService::ask(const QVariantMap &question)
{
    if (m_question == question)
        return;
    m_question = question;
    emit questionChanged();
}

// ── what there is ──────────────────────────────────────────────

void BluetoothService::rebuild()
{
    const QStringList adapters = m_bus.paths(ADAPTER);
    m_adapter = adapters.value(0);
    // With a dongle next to a built-in one that is off, the one that is on.
    for (const QString &a : adapters)
        if (m_bus.value(a, ADAPTER, "Powered").toBool()) {
            m_adapter = a;
            break;
        }
    const bool was = m_powered;
    m_powered = m_bus.value(m_adapter, ADAPTER, "Powered").toBool();
    m_discovering = m_bus.value(m_adapter, ADAPTER, "Discovering").toBool();
    m_visible = m_powered && m_bus.value(m_adapter, ADAPTER, "Discoverable").toBool();
    m_adapterName = m_bus.value(m_adapter, ADAPTER, "Alias").toString();
    if (m_powered)
        m_blocked = false;

    if (!m_adapter.isEmpty())
        m_agent->registerWithBluez();

    QMap<QString, QVariantMap> rows;
    QHash<QString, QString> connected;
    QStringList said;
    for (const QString &path : m_bus.paths(DEVICE)) {
        if (m_bus.pathValue(path, DEVICE, "Adapter") != m_adapter)
            continue;
        const bool paired = isPaired(path);
        const bool on = m_bus.value(path, DEVICE, "Connected").toBool();
        const QString name = nameOf(path);
        const bool mine = paired || on || m_doing.contains(path);
        /* BlueZ makes an alias out of the address when there is no name. And
           without a signal it is a memory of one that has been around. */
        if (!mine && (m_bus.value(path, DEVICE, "Name").toString().trimmed().isEmpty()
                      || !m_bus.value(path, DEVICE, "RSSI").isValid()))
            continue;
        QVariantMap d{{"path", path}, {"name", name}, {"paired", paired},
                      {"connected", on && !m_doing.contains(path)},
                      {"address", m_bus.value(path, DEVICE, "Address")},
                      {"doing", m_doing.value(path)},
                      {"battery", on ? m_bus.value(path, BATTERY, "Percentage", -1).toInt() : -1},
                      {"glyph", "bluetooth"}, {"kind", ""}};
        const QString icon = m_bus.value(path, DEVICE, "Icon").toString();
        for (const Kind &k : KINDS)
            if (icon == QLatin1String(k.icon)) {
                d["glyph"] = QLatin1String(k.glyph);
                d["kind"] = QLatin1String(k.name);
            }
        rows[path] = d;

        // One passing through on its way to being paired is not a guest yet.
        if (on && paired && !m_doing.contains(path)) {
            const int left = d["battery"].toInt();
            connected[path] = name;
            said << (left >= 0 ? QStringLiteral("%1 %2%").arg(name).arg(left) : name);
            if (left >= 0 && left <= 10 && !m_warned.value(path))
                emit batteryLow(name, left);
            if (left >= 0)
                m_warned[path] = left <= 10 || (left <= 20 && m_warned.value(path));
        }
    }
    m_summary = said.join(QStringLiteral(", "));

    // Settled when somebody starts looking, as in NetworkService.
    QStringList fresh = rows.keys();
    if (m_watching)
        fresh.erase(std::remove_if(fresh.begin(), fresh.end(),
                                   [this](const QString &p) { return m_order.contains(p); }), fresh.end());
    else
        m_order.clear();
    std::sort(fresh.begin(), fresh.end(), [&rows](const QString &a, const QString &b) {
        const QVariantMap &x = rows[a], &y = rows[b];
        for (const char *first : {"connected", "paired"})
            if (x[first].toBool() != y[first].toBool())
                return x[first].toBool();
        const int byName = x["name"].toString().localeAwareCompare(y["name"].toString());
        return byName ? byName < 0 : a < b;
    });
    m_order += fresh;
    m_devices.clear();
    for (const QString &p : std::as_const(m_order))
        if (rows.contains(p))
            m_devices.append(rows.value(p));

    // What was there when the session began is not news.
    if (m_settled) {
        for (auto it = connected.cbegin(); it != connected.cend(); ++it)
            if (!m_known.contains(it.key()))
                emit arrived(it.value());
        for (auto it = m_known.cbegin(); it != m_known.cend(); ++it)
            if (!connected.contains(it.key()) && !m_doing.contains(it.key()))
                emit departed(it.value());
    }
    m_known = connected;
    m_settled = m_bus.alive();

    if (!m_question.isEmpty() && !m_bus.has(m_question.value("path").toString(), DEVICE))
        ask({});
    if (m_powered != was) {
        m_searching = false;
        search();
    }
    emit changed();
}

// ── the radio ──────────────────────────────────────────────────

void BluetoothService::watch(bool looking)
{
    m_watching = qMax(0, m_watching + (looking ? 1 : -1));
    if (looking && m_watching == 1) {
        m_order.clear();
        rebuild();
    }
    search();
}

/* Searching takes most of the radio's time: it makes connecting slower and
   music stutter. So only while somebody looks, and never while connecting. */
void BluetoothService::search()
{
    const bool want = m_watching && m_powered && m_doing.isEmpty();
    if (want == m_searching)
        return;
    m_searching = want;
    call(m_adapter, ADAPTER, want ? "StartDiscovery" : "StopDiscovery", {}, SHORT,
         [this, want](const QString &error, const QString &) {
        if (want && !error.isEmpty() && !error.endsWith(QLatin1String("InProgress")))
            m_searching = false;
    });
}

void BluetoothService::setPowered(bool on)
{
    clearError();
    if (!on) {
        set(m_adapter, ADAPTER, "Powered", false);
        return;
    }
    const bool freed = unblock();
    // Let go of, the radio takes a moment to be there.
    QTimer::singleShot(freed ? 250 : 0, this, [this] {
        set(m_adapter, ADAPTER, "Powered", true, [this](const QString &error, const QString &message) {
            if (error.isEmpty() || m_powered)
                return;
            QTimer::singleShot(900, this, [this, message] {
                if (m_powered)
                    return;
                set(m_adapter, ADAPTER, "Powered", true, [this](const QString &error, const QString &message) {
                    if (error.isEmpty())
                        return;
                    const QString state = m_bus.value(m_adapter, ADAPTER, "PowerState").toString();
                    m_blocked = state == QLatin1String("off-blocked")
                             || error.endsWith(QLatin1String("Blocked"));
                    if (!m_blocked)
                        m_lastError = QStringLiteral("Bluetooth could not be turned on: %1").arg(message);
                    emit changed();
                });
            });
        });
    });
}

void BluetoothService::setVisible(bool on)
{
    set(m_adapter, ADAPTER, "Discoverable", on);
}

// ── devices ────────────────────────────────────────────────────

void BluetoothService::doing(const QString &path, const QString &what)
{
    if (what.isEmpty())
        m_doing.remove(path);
    else
        m_doing[path] = what;
    search();
    rebuild();
}

void BluetoothService::connectDevice(const QString &path)
{
    if (!m_bus.has(path, DEVICE) || m_doing.contains(path))
        return;
    clearError();
    if (isPaired(path)) {
        link(path, true);
        return;
    }
    doing(path, QStringLiteral("Pairing…"));
    call(path, DEVICE, "Pair", {}, PAIRING, [this, path](const QString &error, const QString &message) {
        // A code that was only on the screen to be typed has served its purpose.
        if (m_question.value("path") == path)
            ask({});
        if (!m_doing.contains(path))
            return;                         // called off meanwhile
        if (!error.isEmpty() && !error.endsWith(QLatin1String("AlreadyExists")))
            failed(path, error, message);
        else
            link(path, true);
    });
}

void BluetoothService::link(const QString &path, bool again)
{
    doing(path, QStringLiteral("Connecting…"));
    // Trusted, it may come back by itself without anybody being asked.
    set(path, DEVICE, "Trusted", true);
    call(path, DEVICE, "Connect", {}, LINKING, [=](const QString &error, const QString &message) {
        if (!m_doing.contains(path))
            return;
        if (error.isEmpty() || error.endsWith(QLatin1String("AlreadyConnected"))) {
            doing(path, QString());
            return;
        }
        /* Just paired, many headsets drop the link once to start over as a
           known device, and the first try falls into that gap. */
        if (again && (message.contains(QLatin1String("abort")) || message.contains(QLatin1String("busy"))
                      || error.endsWith(QLatin1String("InProgress")))) {
            QTimer::singleShot(1500, this, [this, path] { if (m_doing.contains(path)) link(path, false); });
            return;
        }
        failed(path, error, message);
    });
}

void BluetoothService::disconnectDevice(const QString &path)
{
    const QString was = m_doing.value(path);
    if (was == QLatin1String("Pairing…")) {
        doing(path, QString());
        call(path, DEVICE, "CancelPairing", {}, SHORT);
        return;
    }
    if (!was.isEmpty()) {
        doing(path, QString());
        call(path, DEVICE, "Disconnect", {}, SHORT);
        return;
    }
    doing(path, QStringLiteral("Disconnecting…"));
    call(path, DEVICE, "Disconnect", {}, SHORT, [this, path](const QString &, const QString &) {
        doing(path, QString());
    });
}

void BluetoothService::forget(const QString &path)
{
    if (m_errorPath == path)
        clearError();
    m_doing.remove(path);
    call(m_adapter, ADAPTER, "RemoveDevice", {QVariant::fromValue(QDBusObjectPath(path))}, SHORT);
}

void BluetoothService::answer(bool yes, const QString &code)
{
    if (yes && !code.isEmpty())
        m_agent->submitInput(code);
    else
        m_agent->resolve(yes);
}

// ── when it does not work ──────────────────────────────────────

void BluetoothService::failed(const QString &path, const QString &error, const QString &message)
{
    m_lastError = explain(nameOf(path), error, message);
    m_errorPath = path;
    doing(path, QString());
}

QString BluetoothService::explain(const QString &name, const QString &error, const QString &message)
{
    const QString m = message.toLower();
    const auto has = [&m, &error](const char *what) {
        return m.contains(QLatin1String(what)) || error.endsWith(QLatin1String(what));
    };
    if (has("key-missing"))
        return QStringLiteral("%1 no longer knows this computer. Forget it here and connect again.").arg(name);
    if (has("profile-unavailable") || has("NotAvailable"))
        return QStringLiteral("%1 is paired, but it offers nothing this system can use.").arg(name);
    if (has("page-timeout") || has("page timeout") || has("host is down") || has("NoReply") || has("Timeout"))
        return QStringLiteral("%1 did not answer. It may be off, too far away, or in use by something else.").arg(name);
    if (has("AuthenticationTimeout"))
        return QStringLiteral("%1 waited too long. Put it in pairing mode and try again.").arg(name);
    if (has("AuthenticationCanceled") || has("AuthenticationFailed") || has("AuthenticationRejected"))
        return QStringLiteral("%1 was not paired. Put it in pairing mode and try again.").arg(name);
    if (has("refused") || has("busy"))
        return QStringLiteral("%1 refused. It is probably connected to something else.").arg(name);
    if (has("NotReady"))
        return QStringLiteral("Bluetooth is not ready. Turn it off and on again.");
    return QStringLiteral("%1 could not be connected: %2").arg(name, message);
}

void BluetoothService::clearError()
{
    if (m_lastError.isEmpty())
        return;
    m_lastError.clear();
    m_errorPath.clear();
    emit changed();
}
