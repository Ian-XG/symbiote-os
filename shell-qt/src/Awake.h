#pragma once

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QObject>

/* Keeps the screen on while something is being shown or recorded.
 *
 * logind hands out a file to hold for as long as it matters; symbiote-idle asks
 * who holds one before it dims, locks or turns the screen off. A program that
 * ends in any way lets go of it. */
class Awake : public QObject
{
public:
    explicit Awake(const QString &who, QObject *parent = nullptr) : QObject(parent), m_who(who) {}

    /** `what`: "idle", or another of logind's names. */
    void hold(const QString &why, const QString &what = QStringLiteral("idle"))
    {
        if (m_wanted)
            return;
        m_wanted = true;
        QDBusMessage m = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
            QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
        m << what << m_who << why << QStringLiteral("block");
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
            w->deleteLater();
            const QDBusPendingReply<QDBusUnixFileDescriptor> r = *w;
            if (!r.isError() && m_wanted)
                m_held = r.value();
        });
    }
    void release()
    {
        m_wanted = false;
        m_held = QDBusUnixFileDescriptor();
    }

private:
    QString m_who;
    bool m_wanted = false;
    QDBusUnixFileDescriptor m_held;
};
