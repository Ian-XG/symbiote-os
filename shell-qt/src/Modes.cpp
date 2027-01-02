#include "Modes.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusVariant>

#define s QStringLiteral

static const QString WHO = s("org.freedesktop.UPower.PowerProfiles"), AT = s("/org/freedesktop/UPower/PowerProfiles"),
                     PROPS = s("org.freedesktop.DBus.Properties"), BUS = s("org.freedesktop.DBus");

Modes::Modes(QObject *parent) : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::systemBus();
    bus.connect(WHO, AT, PROPS, s("PropertiesChanged"), this, SLOT(news(QString,QVariantMap,QStringList)));
    bus.connect(BUS, s("/org/freedesktop/DBus"), BUS, s("NameOwnerChanged"), {WHO}, QString(), this, SLOT(owned(QString,QString,QString)));
    ask();
}

void Modes::ask()
{
    QDBusMessage m = QDBusMessage::createMethodCall(WHO, AT, PROPS, s("GetAll"));
    m << WHO;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 20000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QVariantMap> all = *w;
        if (!all.isError()) take(all.value());
    });
}

void Modes::take(const QVariantMap &all)
{
    if (const QVariant v = all.value(s("Profiles")); v.isValid()) {
        QStringList has;
        const auto some = v.canConvert<QDBusArgument>() ? qdbus_cast<QList<QVariantMap>>(v.value<QDBusArgument>()) : QList<QVariantMap>();
        for (const QVariantMap &p : some)
            has << p.value(s("Profile")).toString();
        m_list.clear();
        const char *const names[][2] = {{"power-saver", "Saver"}, {"balanced", "Balanced"}, {"performance", "Performance"}};
        for (const auto &n : names)
            if (has.contains(QLatin1String(n[0])))
                m_list << QVariantMap{{s("v"), QString::fromLatin1(n[0])}, {s("t"), QString::fromLatin1(n[1])}};
    }
    if (const QVariant v = all.value(s("ActiveProfile")); v.isValid())
        m_now = v.toString();
    if (const QVariant v = all.value(s("PerformanceDegraded")); v.isValid()) {
        const QString why = v.toString();
        m_held = why.isEmpty() ? QString()
               : why == s("lap-detected") ? s("Held back while the computer is on a lap")
               : why == s("high-operating-temperature") ? s("Held back until the computer cools down")
                                                        : s("Held back by the computer for now");
    }
    emit changed();
}

void Modes::news(const QString &face, const QVariantMap &what, const QStringList &gone)
{
    if (face != WHO) return;
    if (gone.isEmpty()) take(what);
    else ask();
}

void Modes::owned(const QString &, const QString &, const QString &after)
{
    if (!after.isEmpty()) return ask();
    // It went, and will be started again by whoever asks: what there was still holds.
}

void Modes::set(const QString &mode)
{
    if (mode == m_now) return;
    const QString was = std::exchange(m_now, mode);
    emit changed();
    QDBusMessage m = QDBusMessage::createMethodCall(WHO, AT, PROPS, s("Set"));
    m << WHO << s("ActiveProfile") << QVariant::fromValue(QDBusVariant(mode));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 20000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, was, mode](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (!w->isError()) return;
        if (m_now == mode) m_now = was;
        emit changed();
        emit refused(w->error().message());
    });
}
