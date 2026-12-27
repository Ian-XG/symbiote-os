#pragma once

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QObject>

#include <functional>

/*
 * The BlueZ pairing agent.
 *
 * Pairing is a conversation, not a call. When something asks to pair, BlueZ
 * turns round and asks the *agent* whether to allow it: to compare a six digit
 * code, to supply a PIN, to let a device in. With no agent registered there is
 * nobody to ask and every attempt is refused.
 *
 * Registered as KeyboardDisplay, which is the honest description of this
 * machine: it has a screen to show a code on and a keyboard to type one with.
 *
 * Nobody gets in on silence. The one thing answered without asking is what the
 * person has just asked for themselves, or a device they already trust.
 */
class BluetoothAgent : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.bluez.Agent1")

public:
    explicit BluetoothAgent(QObject *parent = nullptr);
    ~BluetoothAgent() override;

    /* Ask BlueZ to take this agent, without waiting for it. Only once BlueZ is
       known to be there: with no radio it is not running and will not start,
       and the request buys a long wait for a certain failure. */
    void registerWithBluez();
    /** BlueZ has gone, and what it knew about this agent with it. */
    void lost();

    /** Whether this device may come in without anybody being asked. */
    std::function<bool(const QString &device)> welcome;

    /** Answer the question that is open, a yes or a no. */
    void resolve(bool accept);
    /** The same for one that wants a code. Empty is a no. */
    void submitInput(const QString &text);

signals:
    /* What the person is asked. kind: "compare" (is this the code on the other
       one?), "allow" (may it connect?), "show" (type this over there), "pin"
       or "passkey" (type what it says over there; a passkey is digits only). */
    void asked(const QString &device, const QString &kind, const QString &code);
    void cleared();

public slots:
    // org.bluez.Agent1
    void Release();
    void Cancel();
    void RequestConfirmation(const QDBusObjectPath &device, uint passkey);
    void AuthorizeService(const QDBusObjectPath &device, const QString &uuid);
    void RequestAuthorization(const QDBusObjectPath &device);
    void DisplayPasskey(const QDBusObjectPath &device, uint passkey, ushort entered);
    void DisplayPinCode(const QDBusObjectPath &device, const QString &pincode);
    QString RequestPinCode(const QDBusObjectPath &device);
    uint RequestPasskey(const QDBusObjectPath &device);

private:
    enum Wants { Nothing, YesOrNo, Text, Number };

    /** Keep BlueZ's call open until there is an answer. No, if it was sent away. */
    bool hold(Wants wants, const QString &device);
    void refuse(const char *error, const QString &why);

    bool m_registered = false;
    bool m_registering = false;
    int m_turn = 0;
    Wants m_wants = Nothing;
    QDBusMessage m_call;
};
