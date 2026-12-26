#include "BluetoothAgent.h"

#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

namespace {

constexpr auto AGENT_PATH = "/org/symbiote/bluez/agent";

/* Built by hand and not through QDBusInterface, which asks the other side to
   describe itself first and waits for that on the thread that draws. */
QDBusPendingCall manager(const char *method, const QVariantList &more = {})
{
    QDBusMessage m = QDBusMessage::createMethodCall(
        QStringLiteral("org.bluez"), QStringLiteral("/org/bluez"),
        QStringLiteral("org.bluez.AgentManager1"), QLatin1String(method));
    m.setAutoStartService(false);
    m.setArguments(QVariantList{QVariant::fromValue(QDBusObjectPath(QLatin1String(AGENT_PATH)))} + more);
    return QDBusConnection::systemBus().asyncCall(m, 10000);
}

QString sixDigits(uint passkey)
{
    // 001234 must not read as 1234.
    return QStringLiteral("%1").arg(passkey, 6, 10, QLatin1Char('0'));
}

} // namespace

BluetoothAgent::BluetoothAgent(QObject *parent)
    : QObject(parent)
{
    if (!QDBusConnection::systemBus().registerObject(
            QLatin1String(AGENT_PATH), this, QDBusConnection::ExportAllSlots))
        qWarning("bluetooth: could not export the pairing agent on the bus");
}

BluetoothAgent::~BluetoothAgent()
{
    // BlueZ forgets an agent by itself when its owner leaves the bus.
    QDBusConnection::systemBus().unregisterObject(QLatin1String(AGENT_PATH));
}

void BluetoothAgent::registerWithBluez()
{
    if (m_registered || m_registering)
        return;
    m_registering = true;
    const int turn = ++m_turn;

    auto *w = new QDBusPendingCallWatcher(
        manager("RegisterAgent", {QStringLiteral("KeyboardDisplay")}), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, turn](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (turn != m_turn)
            return;
        const QDBusPendingReply<> reply = *w;
        if (reply.isError() && !reply.error().name().endsWith(QLatin1String("AlreadyExists"))) {
            m_registering = false;
            qWarning("bluetooth: RegisterAgent failed: %s", qPrintable(reply.error().message()));
            return;
        }
        // Otherwise BlueZ goes on asking whichever agent it had before.
        auto *d = new QDBusPendingCallWatcher(manager("RequestDefaultAgent"), this);
        connect(d, &QDBusPendingCallWatcher::finished, this, [this, turn](QDBusPendingCallWatcher *d) {
            d->deleteLater();
            if (turn != m_turn)
                return;
            m_registering = false;
            m_registered = !d->isError();
            if (d->isError())
                qWarning("bluetooth: RequestDefaultAgent failed: %s", qPrintable(d->error().message()));
        });
    });
}

void BluetoothAgent::lost()
{
    ++m_turn;
    m_registered = m_registering = false;
    m_wants = Nothing;
    emit cleared();
}

// ── questions ──────────────────────────────────────────────────

bool BluetoothAgent::hold(Wants wants, const QString &device)
{
    /* One at a time. What the person has started overtakes whatever is open;
       a stranger knocking meanwhile does not, and is sent away. */
    if (m_wants != Nothing && !(welcome && welcome(device))) {
        sendErrorReply(QStringLiteral("org.bluez.Error.Rejected"), QStringLiteral("busy with another device"));
        return false;
    }
    if (m_wants != Nothing)
        refuse("org.bluez.Error.Canceled", QStringLiteral("overtaken by another request"));
    setDelayedReply(true);
    m_call = message();
    m_wants = wants;
    return true;
}

void BluetoothAgent::refuse(const char *error, const QString &why)
{
    m_wants = Nothing;
    QDBusConnection::systemBus().send(m_call.createErrorReply(QLatin1String(error), why));
}

void BluetoothAgent::resolve(bool accept)
{
    if (m_wants == Nothing) {           // a code that was only shown, put away
        emit cleared();
        return;
    }
    if (!accept) {
        refuse("org.bluez.Error.Rejected", QStringLiteral("refused by the person"));
    } else if (m_wants == YesOrNo) {
        m_wants = Nothing;
        QDBusConnection::systemBus().send(m_call.createReply());
    } else {
        return;                         // wants a code, and a yes is not one
    }
    emit cleared();
}

void BluetoothAgent::submitInput(const QString &text)
{
    if (m_wants != Text && m_wants != Number)
        return;
    if (text.isEmpty()) {
        resolve(false);
        return;
    }
    QVariant answer = text;
    if (m_wants == Number) {
        // A u, of six digits at most. Anything else would hang the pairing.
        bool ok = false;
        const uint passkey = text.toUInt(&ok);
        if (!ok || text.size() > 6)
            return;
        answer = QVariant::fromValue(passkey);
    }
    m_wants = Nothing;
    QDBusConnection::systemBus().send(m_call.createReply(answer));
    emit cleared();
}

// ── org.bluez.Agent1 ───────────────────────────────────────────

void BluetoothAgent::Release()
{
    lost();
}

void BluetoothAgent::Cancel()
{
    // The other end gave up. The call it was about still gets its answer.
    if (m_wants != Nothing)
        refuse("org.bluez.Error.Canceled", QStringLiteral("canceled"));
    emit cleared();
}

void BluetoothAgent::RequestConfirmation(const QDBusObjectPath &device, uint passkey)
{
    // Also for one being paired from here: comparing is what makes it safe.
    if (hold(YesOrNo, device.path()))
        emit asked(device.path(), QStringLiteral("compare"), sixDigits(passkey));
}

void BluetoothAgent::RequestAuthorization(const QDBusObjectPath &device)
{
    if (welcome && welcome(device.path()))
        return;
    if (hold(YesOrNo, device.path()))
        emit asked(device.path(), QStringLiteral("allow"), QString());
}

/* Asked for each service a device connects. A trusted one never gets this far,
   so what does is worth a look: it used to be let in, whoever it was. */
void BluetoothAgent::AuthorizeService(const QDBusObjectPath &device, const QString &uuid)
{
    Q_UNUSED(uuid)
    RequestAuthorization(device);
}

void BluetoothAgent::DisplayPasskey(const QDBusObjectPath &device, uint passkey, ushort entered)
{
    Q_UNUSED(entered)                   // sent again for every key pressed
    emit asked(device.path(), QStringLiteral("show"), sixDigits(passkey));
}

void BluetoothAgent::DisplayPinCode(const QDBusObjectPath &device, const QString &pincode)
{
    emit asked(device.path(), QStringLiteral("show"), pincode);
}

QString BluetoothAgent::RequestPinCode(const QDBusObjectPath &device)
{
    if (hold(Text, device.path()))
        emit asked(device.path(), QStringLiteral("pin"), QString());
    return QString();                   // not sent: submitInput() answers
}

uint BluetoothAgent::RequestPasskey(const QDBusObjectPath &device)
{
    if (hold(Number, device.path()))
        emit asked(device.path(), QStringLiteral("passkey"), QString());
    return 0;                           // not sent: submitInput() answers
}
