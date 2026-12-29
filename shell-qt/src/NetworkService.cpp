#include "NetworkService.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QFile>
#include <QRegularExpression>

#include <algorithm>

namespace {

constexpr auto NM = "org.freedesktop.NetworkManager";
constexpr auto NM_PATH = "/org/freedesktop/NetworkManager";
constexpr auto DEVICE = "org.freedesktop.NetworkManager.Device";
constexpr auto WIFI = "org.freedesktop.NetworkManager.Device.Wireless";
constexpr auto CABLE = "org.freedesktop.NetworkManager.Device.Wired";
constexpr auto POINT = "org.freedesktop.NetworkManager.AccessPoint";
constexpr auto ACTIVE = "org.freedesktop.NetworkManager.Connection.Active";
constexpr auto PROFILE = "org.freedesktop.NetworkManager.Settings.Connection";
constexpr auto IP4 = "org.freedesktop.NetworkManager.IP4Config";
constexpr auto IP6 = "org.freedesktop.NetworkManager.IP6Config";
constexpr auto PROPS = "org.freedesktop.DBus.Properties";

// NMDeviceType, NMDeviceState.
enum { ETHERNET = 1, WIRELESS = 2 };
enum { UNAVAILABLE = 20, PREPARING = 40, NEED_AUTH = 60, ADDRESSING = 70, ACTIVATED = 100, FAILED = 120 };

/* The name in bytes, as the network sends it, and not connection.id: that is a
   label anybody can change, and NetworkManager itself writes "MyNet 1". */
QByteArray ssidOf(const BusInterfaces &settings)
{
    const QVariant raw = settings.value(QStringLiteral("802-11-wireless")).value(QStringLiteral("ssid"));
    return raw.canConvert<QDBusArgument>() ? qdbus_cast<QByteArray>(raw) : raw.toByteArray();
}

int barsFor(int strength)
{
    return strength >= 70 ? 4 : strength >= 50 ? 3 : strength >= 30 ? 2 : 1;
}

bool livesInMemory()
{
    /* NetworkManager writes profiles to /etc/NetworkManager/system-connections.
       On a live boot that is part of the overlay, and without a persistence
       volume the upper layer of it is RAM. */
    QFile mounts(QStringLiteral("/proc/mounts"));
    if (!mounts.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    const QByteArray all = mounts.readAll();
    return all.contains("/lib/live/mount") && !all.contains("persistence");
}

} // namespace

NetworkService::NetworkService(QObject *parent)
    : QObject(parent), m_nm(QLatin1String(NM), QStringLiteral("/org/freedesktop"))
{
    m_persists = !livesInMemory();
    connect(&m_nm, &BusMirror::changed, this, &NetworkService::rebuild);
    connect(&m_nm, &BusMirror::gone, this, [this] {
        m_profiles.clear();
        m_reading.clear();
        m_trying = m_scanning = false;
        m_try = {};
        m_patience.stop();
    });

    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(NM, QString(), DEVICE, "StateChanged", this, SLOT(onDeviceState(QDBusMessage)));
    bus.connect(NM, QString(), PROFILE, "Updated", this, SLOT(onProfileUpdated(QDBusMessage)));

    m_rescan.setInterval(12000);
    connect(&m_rescan, &QTimer::timeout, this, &NetworkService::scan);
    m_scanEnds.setSingleShot(true);
    m_scanEnds.setInterval(9000);
    connect(&m_scanEnds, &QTimer::timeout, this, [this] {
        m_scanning = false;
        m_settled = m_watching;     // refused, as it had just looked: this is what there is
        emit changed();
    });
    m_patience.setSingleShot(true);
    m_patience.setInterval(50000);
    connect(&m_patience, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("%1 is taking too long to answer.").arg(m_try.ssid));
    });
}

// ── talking to NetworkManager ──────────────────────────────────

void NetworkService::call(const QString &path, const char *iface, const char *method,
                          const QVariantList &args, const Reply &done)
{
    QDBusMessage m = QDBusMessage::createMethodCall(QLatin1String(NM), path, QLatin1String(iface),
                                                    QLatin1String(method));
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 25000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [done](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (done)
            done(w->reply());
    });
}

void NetworkService::set(const QString &path, const char *iface, const char *name, const QVariant &value)
{
    call(path, PROPS, "Set", {QLatin1String(iface), QLatin1String(name),
                              QVariant::fromValue(QDBusVariant(value))});
}

// ── what is saved ──────────────────────────────────────────────

void NetworkService::readProfiles()
{
    const QStringList there = m_nm.paths(PROFILE);
    for (auto it = m_profiles.begin(); it != m_profiles.end();)
        it = there.contains(it.key()) ? std::next(it) : m_profiles.erase(it);
    for (const QString &path : there)
        if (!m_profiles.contains(path) && !m_reading.contains(path))
            readProfile(path);
}

void NetworkService::readProfile(const QString &path)
{
    m_reading.insert(path);
    call(path, PROFILE, "GetSettings", {}, [this, path](const QDBusMessage &r) {
        m_reading.remove(path);
        if (r.type() == QDBusMessage::ErrorMessage || r.arguments().isEmpty()
            || !m_nm.has(path, PROFILE))
            return;
        const auto all = qdbus_cast<BusInterfaces>(r.arguments().at(0));
        const QVariantMap about = all.value(QStringLiteral("connection"));
        // Kept also when it is not for Wi-Fi, or it would be read again each time.
        m_profiles.insert(path, {QString::fromUtf8(ssidOf(all)),
                                 about.value(QStringLiteral("autoconnect"), true).toBool(),
                                 all.value(QStringLiteral("802-11-wireless"))
                                     .value(QStringLiteral("assigned-mac-address")).toString().startsWith(QLatin1String("stable")),
                                 about.value(QStringLiteral("timestamp")).toULongLong()});
        rebuild();
    });
}

void NetworkService::onProfileUpdated(const QDBusMessage &m)
{
    readProfile(m.path());
}

QString NetworkService::profileFor(const QString &ssid) const
{
    QString best;
    quint64 when = 0;
    for (auto it = m_profiles.cbegin(); it != m_profiles.cend(); ++it)
        if (it->ssid == ssid && (best.isEmpty() || it->lastUsed > when)) {
            best = it.key();
            when = it->lastUsed;
        }
    return best;
}

// ── what is there ──────────────────────────────────────────────

QVariantMap NetworkService::pointRow(uint flags, uint wpa, uint rsn)
{
    // NM80211ApSecurityFlags, the part about how one signs in.
    enum { PSK = 0x100, EAP = 0x200, SAE = 0x400, OWE = 0x800, EAP_192 = 0x2000 };
    const uint all = wpa | rsn;
    QString kind, label;
    if (all & (EAP | EAP_192)) {
        kind = QStringLiteral("enterprise");
        label = QStringLiteral("Enterprise");
    } else if (all & PSK) {
        kind = QStringLiteral("psk");
        label = all & SAE ? QStringLiteral("WPA2/WPA3") : rsn ? QStringLiteral("WPA2") : QStringLiteral("WPA");
    } else if (all & SAE) {
        kind = QStringLiteral("sae");
        label = QStringLiteral("WPA3");
    } else if (all & OWE) {
        kind = QStringLiteral("owe");
        label = QStringLiteral("Open, encrypted");
    } else if (flags & 1) {
        kind = QStringLiteral("wep");
        label = QStringLiteral("WEP, not secure");
    } else {
        kind = QStringLiteral("open");
        label = QStringLiteral("Open");
    }
    return {{"security", kind}, {"label", label},
            {"secure", kind != QLatin1String("open") && kind != QLatin1String("owe")}};
}

QString NetworkService::bestPoint(const QString &ssid) const
{
    QString best;
    int strongest = -1;
    const auto mine = qdbus_cast<QList<QDBusObjectPath>>(m_nm.value(m_device, WIFI, "AccessPoints"));
    for (const QDBusObjectPath &p : mine) {
        if (QString::fromUtf8(m_nm.value(p.path(), POINT, "Ssid").toByteArray()) != ssid)
            continue;
        const int s = m_nm.value(p.path(), POINT, "Strength").toInt();
        if (s > strongest) {
            strongest = s;
            best = p.path();
        }
    }
    return best;
}

QString NetworkService::securityOf(const QString &ssid) const
{
    const QString p = bestPoint(ssid);
    return p.isEmpty() ? QString()
        : pointRow(m_nm.value(p, POINT, "Flags").toUInt(), m_nm.value(p, POINT, "WpaFlags").toUInt(),
                   m_nm.value(p, POINT, "RsnFlags").toUInt()).value("security").toString();
}

void NetworkService::rebuild()
{
    readProfiles();

    /* The adapter. With two of them, one is often a stick set to listening for
       an audit and taken away from NetworkManager; that is not the one to show. */
    m_device.clear();
    m_deviceName.clear();
    QVariantMap cable;
    int best = -1;
    for (const QString &d : m_nm.paths(DEVICE)) {
        const int kind = m_nm.value(d, DEVICE, "DeviceType").toInt();
        const int state = m_nm.value(d, DEVICE, "State").toInt();
        if (kind == WIRELESS && state >= UNAVAILABLE && state > best) {
            best = state;
            m_device = d;
            m_deviceName = m_nm.value(d, DEVICE, "Interface").toString();
        } else if (kind == ETHERNET && (state == ACTIVATED || (cable.isEmpty() && state >= PREPARING))) {
            const QString a = m_nm.pathValue(d, DEVICE, "ActiveConnection");
            const auto at = qdbus_cast<QList<QVariantMap>>(
                m_nm.value(m_nm.pathValue(a, ACTIVE, "Ip4Config"), IP4, "AddressData"));
            cable = {{"name", m_nm.value(d, DEVICE, "Interface")},
                     {"connected", state == ACTIVATED},
                     {"speed", m_nm.value(d, CABLE, "Speed").toInt()},
                     {"address", at.isEmpty() ? QString() : at.first().value("address").toString()}};
        }
    }
    m_wired = cable;
    m_enabled = !m_device.isEmpty() && m_nm.value(NM_PATH, NM, "WirelessEnabled").toBool();
    m_blocked = !m_device.isEmpty() && !m_nm.value(NM_PATH, NM, "WirelessHardwareEnabled", true).toBool();
    m_portal = m_nm.value(NM_PATH, NM, "Connectivity").toInt() == 2;

    // ── what the adapter is doing ──
    const int state = m_nm.value(m_device, DEVICE, "State").toInt();
    const QString active = m_nm.pathValue(m_device, DEVICE, "ActiveConnection");
    const QString inUse = m_nm.pathValue(m_device, WIFI, "ActiveAccessPoint");
    QString name = m_profiles.value(m_nm.pathValue(active, ACTIVE, "Connection")).ssid;
    if (name.isEmpty())
        name = QString::fromUtf8(m_nm.value(inUse, POINT, "Ssid").toByteArray());

    const bool under = state >= PREPARING && state < ACTIVATED;
    m_joining = m_trying ? m_try.ssid : under ? name : QString();
    m_stage = m_joining.isEmpty() ? QString()
        : state >= ADDRESSING && under ? QStringLiteral("Getting an address…")
        : state == NEED_AUTH ? QStringLiteral("Checking the password…") : QStringLiteral("Connecting…");
    const QString on = state == ACTIVATED ? name : QString();
    if (m_trying && !on.isEmpty() && on == m_try.ssid)
        succeed();

    // ── what is in the air ──
    QMap<QString, QVariantMap> rows;
    const auto points = qdbus_cast<QList<QDBusObjectPath>>(m_nm.value(m_device, WIFI, "AccessPoints"));
    for (const QDBusObjectPath &p : points) {
        const QString path = p.path();
        const QString ssid = QString::fromUtf8(m_nm.value(path, POINT, "Ssid").toByteArray());
        if (!m_enabled || ssid.trimmed().isEmpty() || ssid.at(0).isNull())
            continue;                       // hidden, and there is a way in for those
        const int strength = m_nm.value(path, POINT, "Strength").toInt();
        // One name is often several radios. The one in use speaks for it, else
        // the strongest: the list is of networks.
        if (rows.contains(ssid) && path != inUse
            && (rows[ssid]["mine"].toBool() || rows[ssid]["strength"].toInt() >= strength))
            continue;
        const uint mhz = m_nm.value(path, POINT, "Frequency").toUInt();
        QVariantMap n = pointRow(m_nm.value(path, POINT, "Flags").toUInt(),
                                 m_nm.value(path, POINT, "WpaFlags").toUInt(),
                                 m_nm.value(path, POINT, "RsnFlags").toUInt());
        const QString profile = profileFor(ssid);
        n["ssid"] = ssid;
        n["mine"] = path == inUse;
        n["strength"] = strength;
        n["bars"] = barsFor(strength);
        n["band"] = mhz >= 5925 ? QStringLiteral("6 GHz")
                  : mhz > 4000 ? QStringLiteral("5 GHz") : QStringLiteral("2.4 GHz");
        n["saved"] = !profile.isEmpty() && !(m_trying && m_try.first && ssid == m_try.ssid);
        n["autoJoin"] = m_profiles.value(profile).autoJoin;
        n["ownAddress"] = m_profiles.value(profile).ownAddress;
        n["connected"] = ssid == on;
        n["joining"] = ssid == m_joining;
        rows[ssid] = n;
    }

    /* Known ones first and then the strongest, decided once: while somebody is
       looking, nothing changes places and what turns up goes to the end. All but
       a strong one that was not there when the list was opened: that is a phone
       beside the machine with its hotspot just turned on, and at the end, below
       everybody else's, it looked as if it had not been found. */
    QStringList fresh = rows.keys();
    if (m_watching)
        fresh.erase(std::remove_if(fresh.begin(), fresh.end(),
                                   [this](const QString &s) { return m_order.contains(s); }), fresh.end());
    else
        m_order.clear();
    std::sort(fresh.begin(), fresh.end(), [&rows](const QString &a, const QString &b) {
        const QVariantMap &x = rows[a], &y = rows[b];
        if (x["saved"].toBool() != y["saved"].toBool())
            return x["saved"].toBool();
        if (x["bars"].toInt() != y["bars"].toInt())
            return x["bars"].toInt() > y["bars"].toInt();
        return a.localeAwareCompare(b) < 0;
    });
    if (m_watching && !m_order.isEmpty()) {
        QStringList near;
        for (const QString &s : std::as_const(fresh))
            if (rows[s]["bars"].toInt() >= 3)
                near << s;
        for (const QString &s : std::as_const(near)) {
            fresh.removeAll(s);
            if (m_settled)
                m_justOn.insert(s);
        }
        m_order = near + m_order;
    }
    m_order += fresh;
    for (const QString &s : std::as_const(m_justOn))
        if (rows.contains(s))
            rows[s]["justOn"] = true;
    m_networks.clear();
    for (const QString &s : std::as_const(m_order))
        if (rows.contains(s))
            m_networks.append(rows.value(s));

    // ── the one in use ──
    m_current.clear();
    if (!on.isEmpty()) {
        const QString ip4 = m_nm.pathValue(active, ACTIVE, "Ip4Config");
        const QString ip6 = m_nm.pathValue(active, ACTIVE, "Ip6Config");
        const auto at4 = qdbus_cast<QList<QVariantMap>>(m_nm.value(ip4, IP4, "AddressData"));
        const auto at6 = qdbus_cast<QList<QVariantMap>>(m_nm.value(ip6, IP6, "AddressData"));
        QStringList dns;
        for (const QVariantMap &d : qdbus_cast<QList<QVariantMap>>(m_nm.value(ip4, IP4, "NameserverData")))
            dns << d.value("address").toString();
        m_current = rows.value(on, {{"ssid", on}, {"saved", true}, {"connected", true},
                                    {"bars", barsFor(m_nm.value(inUse, POINT, "Strength").toInt())}});
        m_current["speed"] = m_nm.value(m_device, WIFI, "Bitrate").toInt() / 1000;
        m_current["mac"] = m_nm.value(m_device, WIFI, "HwAddress").toString();
        m_current["address"] = at4.isEmpty() ? QString() : at4.first().value("address").toString();
        m_current["prefix"] = at4.isEmpty() ? 0 : at4.first().value("prefix").toInt();
        m_current["gateway"] = m_nm.value(ip4, IP4, "Gateway").toString();
        m_current["dns"] = dns.join(QStringLiteral(", "));
        for (const QVariantMap &a : at6)    // fe80:: says nothing to anybody
            if (!a.value("address").toString().startsWith(QLatin1String("fe80"))) {
                m_current["address6"] = a.value("address");
                break;
            }
        m_current["autoJoin"] = m_profiles.value(profileFor(on)).autoJoin;
        m_current["ownAddress"] = m_profiles.value(profileFor(on)).ownAddress;
    }

    const qlonglong scanned = m_nm.value(m_device, WIFI, "LastScan").toLongLong();
    if (scanned != m_scanSeen) {
        m_scanSeen = scanned;
        // The list as it was found: from here on, a new name is new.
        if (m_watching)
            m_settled = true;
        m_scanning = false;
        m_scanEnds.stop();
    }
    emit changed();
}

void NetworkService::watch(bool looking)
{
    m_watching = qMax(0, m_watching + (looking ? 1 : -1));
    if (looking && m_watching == 1) {
        m_order.clear();
        m_justOn.clear();
        m_settled = false;
        rebuild();
        scan();
        m_rescan.start();
    } else if (!m_watching) {
        m_rescan.stop();
    }
}

void NetworkService::scan()
{
    // Looking around while signing in makes the adapter leave the channel.
    if (!m_enabled || !m_joining.isEmpty())
        return;
    m_scanning = true;
    m_scanEnds.start();
    emit changed();
    // A refusal means that it has just done one, and the results are on their way.
    call(m_device, WIFI, "RequestScan", {QVariantMap()});
}

// ── joining ────────────────────────────────────────────────────

QString NetworkService::passwordProblem(const QString &security, const QString &password) const
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-fA-F]+$"));
    const int n = password.toUtf8().size();
    if (security == QLatin1String("psk")) {
        if (n < 8)
            return QStringLiteral("At least 8 characters");
        if (n > 63 && !(n == 64 && hex.match(password).hasMatch()))
            return QStringLiteral("At most 63 characters");
    } else if (security == QLatin1String("wep")) {
        if (n != 5 && n != 13 && !((n == 10 || n == 26) && hex.match(password).hasMatch()))
            return QStringLiteral("5 or 13 characters, or 10 or 26 digits");
    } else if (n == 0 && (security == QLatin1String("sae") || security == QLatin1String("enterprise"))) {
        return QStringLiteral("A password is needed");
    }
    return QString();
}

QMap<QString, QVariantMap> NetworkService::settingsFor(const QString &ssid, const QString &security,
                                                       const QString &user, const QString &password,
                                                       bool checkServer, bool hidden)
{
    QMap<QString, QVariantMap> s;
    s["connection"] = {{"type", "802-11-wireless"}, {"id", ssid}, {"autoconnect", true},
                       /* One joined by hand wins over one that is merely in
                          range, and zero means it is never given up on: the
                          default is four tries, after which a laptop that had
                          been out of reach stayed offline when it came back. */
                       {"autoconnect-priority", 10}, {"autoconnect-retries", 0}};
    // As in /etc/NetworkManager/conf.d/10-symbiote.conf, which a profile overrides.
    s["802-11-wireless"] = {{"ssid", ssid.toUtf8()}, {"mode", "infrastructure"},
                            {"powersave", 2u}};
    if (hidden)
        s["802-11-wireless"]["hidden"] = true;
    s["ipv4"] = {{"method", "auto"}};
    s["ipv6"] = {{"method", "auto"}};

    // Flags 0: kept in the profile, which only root can read, and there at boot.
    QVariantMap lock;
    if (security == QLatin1String("psk"))
        lock = {{"key-mgmt", "wpa-psk"}, {"psk", password}, {"psk-flags", 0u}};
    else if (security == QLatin1String("sae"))
        lock = {{"key-mgmt", "sae"}, {"psk", password}, {"psk-flags", 0u}};
    else if (security == QLatin1String("owe"))
        lock = {{"key-mgmt", "owe"}};
    else if (security == QLatin1String("wep"))
        lock = {{"key-mgmt", "none"}, {"wep-key0", password}, {"wep-key-type", 1u}, {"wep-key-flags", 0u}};
    else if (security == QLatin1String("enterprise")) {
        lock = {{"key-mgmt", "wpa-eap"}};
        s["802-1x"] = {{"eap", QStringList{QStringLiteral("peap")}}, {"identity", user},
                       {"password", password}, {"password-flags", 0u},
                       {"phase2-auth", "mschapv2"}, {"system-ca-certs", checkServer}};
    }
    if (!lock.isEmpty())
        s["802-11-wireless-security"] = lock;
    return s;
}

void NetworkService::connectTo(const QString &ssid, const QString &password)
{
    begin(ssid, securityOf(ssid), QString(), password, false, false);
}

void NetworkService::connectAs(const QString &ssid, const QString &user,
                               const QString &password, bool checkServer)
{
    begin(ssid, QStringLiteral("enterprise"), user, password, checkServer, false);
}

void NetworkService::connectHidden(const QString &ssid, const QString &security, const QString &password)
{
    begin(ssid, security, QString(), password, false, true);
}

void NetworkService::begin(const QString &ssid, const QString &security, const QString &user,
                           const QString &password, bool checkServer, bool hidden)
{
    m_lastError.clear();
    m_errorSsid.clear();
    m_badPassword = false;
    m_try = {ssid, !password.isEmpty(), security != QLatin1String("open")
                                            && security != QLatin1String("owe"),
             profileFor(ssid).isEmpty(), QString()};
    const QString point = bestPoint(ssid);
    const QString profile = profileFor(ssid);
    if (m_device.isEmpty() || ssid.isEmpty())
        return;
    if (point.isEmpty() && !hidden && profile.isEmpty()) {
        fail(QStringLiteral("%1 is out of range.").arg(ssid));
        return;
    }
    if (m_try.secured && profile.isEmpty() && password.isEmpty()) {
        fail(QStringLiteral("%1 needs a password.").arg(ssid), true);
        return;
    }
    m_trying = true;
    m_patience.start();
    rebuild();

    // Left blocked by an earlier disconnect it refuses everything.
    if (!m_nm.value(m_device, DEVICE, "Autoconnect", true).toBool())
        set(m_device, DEVICE, "Autoconnect", true);

    if (!profile.isEmpty() && password.isEmpty()) {
        activate(profile, point);
        return;
    }
    const BusInterfaces wanted = settingsFor(ssid, security, user, password, checkServer, hidden);

    /* Known, and a password was typed: the saved one is wrong or old. It is
       changed where it is, so that what else was set for this network stays. */
    if (!profile.isEmpty()) {
        call(profile, PROFILE, "GetSettings", {}, [=](const QDBusMessage &r) {
            if (!m_trying || m_try.ssid != ssid)
                return;
            if (r.type() == QDBusMessage::ErrorMessage || r.arguments().isEmpty()) {
                fail(QStringLiteral("%1 could not be changed.").arg(ssid));
                return;
            }
            auto all = qdbus_cast<BusInterfaces>(r.arguments().at(0));
            for (const char *part : {"802-11-wireless-security", "802-1x"}) {
                all.remove(QLatin1String(part));
                if (wanted.contains(QLatin1String(part)))
                    all.insert(QLatin1String(part), wanted.value(QLatin1String(part)));
            }
            call(profile, PROFILE, "Update", {QVariant::fromValue(all)}, [=](const QDBusMessage &u) {
                if (!m_trying || m_try.ssid != ssid)
                    return;
                if (u.type() == QDBusMessage::ErrorMessage)
                    fail(QStringLiteral("%1 could not be changed: %2").arg(ssid, u.errorMessage()));
                else
                    activate(profile, point);
            });
        });
        return;
    }

    call(NM_PATH, NM, "AddAndActivateConnection",
         {QVariant::fromValue(wanted), QVariant::fromValue(QDBusObjectPath(m_device)),
          QVariant::fromValue(QDBusObjectPath(point.isEmpty() ? QStringLiteral("/") : point))},
         [this, ssid](const QDBusMessage &r) {
        const bool still = m_trying && m_try.ssid == ssid;
        if (r.type() == QDBusMessage::ErrorMessage) {
            if (still)
                fail(QStringLiteral("%1 could not be joined: %2").arg(ssid, r.errorMessage()),
                     r.errorMessage().contains(QLatin1String("psk"))
                     || r.errorMessage().contains(QLatin1String("wep-key")));
            return;
        }
        const QString made = r.arguments().value(0).value<QDBusObjectPath>().path();
        if (still)
            m_try.fresh = made;
        else if (m_errorSsid == ssid || (m_joining != ssid && m_current.value("ssid") != ssid))
            call(made, PROFILE, "Delete", {});  // it failed, or was called off, before this came
    });
}

void NetworkService::activate(const QString &profile, const QString &point)
{
    call(NM_PATH, NM, "ActivateConnection",
         {QVariant::fromValue(QDBusObjectPath(profile)), QVariant::fromValue(QDBusObjectPath(m_device)),
          QVariant::fromValue(QDBusObjectPath(point.isEmpty() ? QStringLiteral("/") : point))},
         [this, ssid = m_try.ssid](const QDBusMessage &r) {
        if (r.type() == QDBusMessage::ErrorMessage && m_trying && m_try.ssid == ssid)
            fail(QStringLiteral("%1 could not be joined: %2").arg(ssid, r.errorMessage()));
    });
}

void NetworkService::onDeviceState(const QDBusMessage &m)
{
    if (!m_trying || m.path() != m_device || m.arguments().size() < 3
        || m.arguments().at(0).toInt() != FAILED)
        return;
    const QString &ssid = m_try.ssid;
    switch (m.arguments().at(2).toInt()) {      // NMDeviceStateReason
    case 7:                                     // no secrets: asked again for the password
        fail(m_try.gavePassword ? QStringLiteral("Wrong password for %1.").arg(ssid)
                                : QStringLiteral("The saved password for %1 no longer works.").arg(ssid), true);
        break;
    case 8: case 9: case 10: case 11:           // the sign-in broke off
        if (m_try.secured)
            fail(QStringLiteral("%1 did not accept the password.").arg(ssid), true);
        else
            fail(QStringLiteral("%1 refused the connection.").arg(ssid));
        break;
    case 5: case 6: case 15: case 16: case 17:  // no address
        fail(QStringLiteral("Joined %1, but it gave out no address. Its router may need a restart.").arg(ssid));
        break;
    case 53:
        fail(QStringLiteral("%1 is out of range.").arg(ssid));
        break;
    case 35:
        fail(QStringLiteral("The adapter's firmware is missing."));
        break;
    default:
        fail(QStringLiteral("%1 could not be joined.").arg(ssid));
    }
}

void NetworkService::fail(const QString &why, bool password)
{
    m_patience.stop();
    m_trying = false;
    m_lastError = why;
    m_errorSsid = m_try.ssid;
    m_badPassword = password;
    // Written for this attempt and good for nothing. Kept, it would be tried
    // again by itself, with the same wrong password.
    if (!m_try.fresh.isEmpty())
        call(m_try.fresh, PROFILE, "Delete", {});
    m_try = {};
    rebuild();
}

void NetworkService::succeed()
{
    m_patience.stop();
    m_trying = false;
    m_try = {};
    m_joining.clear();
    m_stage.clear();
}

void NetworkService::disconnect()
{
    const bool was = std::exchange(m_trying, false);
    m_patience.stop();
    if (was && !m_try.fresh.isEmpty())
        call(m_try.fresh, PROFILE, "Delete", {});
    m_try = {};
    /* The connection and not the adapter. Telling the adapter to disconnect
       stops it from joining anything by itself; this only leaves this one
       network alone until it is asked for again or the machine restarts. */
    const QString active = m_nm.pathValue(m_device, DEVICE, "ActiveConnection");
    if (!active.isEmpty())
        call(NM_PATH, NM, "DeactivateConnection", {QVariant::fromValue(QDBusObjectPath(active))});
    rebuild();
}

void NetworkService::setEnabled(bool on)
{
    if (!on) {
        m_trying = false;
        m_patience.stop();
    }
    set(NM_PATH, NM, "WirelessEnabled", on);
    clearError();
}

void NetworkService::forget(const QString &ssid)
{
    if (m_errorSsid == ssid)
        clearError();
    for (auto it = m_profiles.cbegin(); it != m_profiles.cend(); ++it)
        if (it->ssid == ssid)
            call(it.key(), PROFILE, "Delete", {});
}

void NetworkService::setAutoJoin(const QString &ssid, bool on)
{
    const QString profile = profileFor(ssid);
    if (profile.isEmpty())
        return;
    call(profile, PROFILE, "GetSettings", {}, [this, profile, on](const QDBusMessage &r) {
        if (r.type() == QDBusMessage::ErrorMessage || r.arguments().isEmpty())
            return;
        auto all = qdbus_cast<BusInterfaces>(r.arguments().at(0));
        all["connection"]["autoconnect"] = on;
        // It has no password in it, and NetworkManager then keeps the one it has.
        call(profile, PROFILE, "Update", {QVariant::fromValue(all)});
    });
}

void NetworkService::setOwnAddress(const QString &ssid, bool on)
{
    const QString profile = profileFor(ssid);
    if (profile.isEmpty())
        return;
    call(profile, PROFILE, "GetSettings", {}, [this, profile, ssid, on](const QDBusMessage &r) {
        if (r.type() == QDBusMessage::ErrorMessage || r.arguments().isEmpty())
            return;
        auto all = qdbus_cast<BusInterfaces>(r.arguments().at(0));
        QVariantMap &radio = all["802-11-wireless"];
        // The same thing under its old name, which would contradict it.
        radio.remove("cloned-mac-address");
        radio["assigned-mac-address"] = on ? QStringLiteral("stable-ssid") : QStringLiteral("permanent");
        call(profile, PROFILE, "Update", {QVariant::fromValue(all)}, [this, ssid](const QDBusMessage &u) {
            if (u.type() == QDBusMessage::ErrorMessage) {
                m_lastError = QStringLiteral("%1 could not be changed: %2").arg(ssid, u.errorMessage());
                emit changed();
            } else if (m_current.value("ssid").toString() == ssid) {
                // The address is settled on joining, so join again.
                connectTo(ssid, QString());
            }
        });
    });
}

void NetworkService::clearError()
{
    if (m_lastError.isEmpty())
        return;
    m_lastError.clear();
    m_errorSsid.clear();
    m_badPassword = false;
    emit changed();
}
