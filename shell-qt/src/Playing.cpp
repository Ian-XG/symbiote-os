#include "Playing.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>

#define s QStringLiteral

static const QString PRE = s("org.mpris.MediaPlayer2."), ROOT = s("org.mpris.MediaPlayer2"), PLAYER = s("org.mpris.MediaPlayer2.Player"),
                     PATH = s("/org/mpris/MediaPlayer2"), PROPS = s("org.freedesktop.DBus.Properties"), BUS = s("org.freedesktop.DBus");

// One that only repeats the others.
static bool player(const QString &name) { return name.startsWith(PRE) && name != PRE + s("playerctld"); }

static QString words(const QVariant &v)
{
    QString t = v.canConvert<QDBusArgument>() ? qdbus_cast<QStringList>(v.value<QDBusArgument>()).join(s(", ")) : v.toStringList().join(s(", "));
    return t.simplified().left(200);
}

Playing::Playing(QObject *parent) : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(BUS, s("/org/freedesktop/DBus"), BUS, s("NameOwnerChanged"), this, SLOT(owned(QString,QString,QString)));
    bus.connect(QString(), PATH, PROPS, s("PropertiesChanged"), this, SLOT(news(QString,QVariantMap,QStringList)));
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(QDBusMessage::createMethodCall(BUS, s("/org/freedesktop/DBus"), BUS, s("ListNames"))), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QStringList> names = *w;
        if (names.isError()) return;
        for (const QString &name : names.value()) {
            if (!player(name)) continue;
            QDBusMessage m = QDBusMessage::createMethodCall(BUS, s("/org/freedesktop/DBus"), BUS, s("GetNameOwner"));
            m << name;
            auto *o = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
            connect(o, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *o) {
                o->deleteLater();
                const QDBusPendingReply<QString> owner = *o;
                if (!owner.isError()) add(owner.value());
            });
        }
    });
}

void Playing::owned(const QString &name, const QString &before, const QString &after)
{
    if (!player(name)) return;
    if (!before.isEmpty() && m_all.remove(before)) choose();
    if (!after.isEmpty()) add(after);
}

void Playing::add(const QString &owner)
{
    if (m_all.contains(owner)) return;
    m_all.insert(owner, {});
    ask(owner, ROOT);
    ask(owner, PLAYER);
}

void Playing::ask(const QString &owner, const QString &face)
{
    QDBusMessage m = QDBusMessage::createMethodCall(owner, PATH, PROPS, s("GetAll"));
    m << face;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m, 5000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, owner](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QVariantMap> all = *w;
        if (!all.isError()) take(owner, all.value());
    });
}

void Playing::news(const QString &face, const QVariantMap &what, const QStringList &gone)
{
    if (!calledFromDBus()) return;
    const QString owner = message().service();
    if (!m_all.contains(owner) || (face != PLAYER && face != ROOT)) return;
    take(owner, what);
    // Some say only that it is no longer what it was.
    if (!gone.isEmpty()) ask(owner, face);
}

void Playing::take(const QString &owner, const QVariantMap &what)
{
    const auto i = m_all.find(owner);
    if (i == m_all.end()) return;
    One &o = *i;
    const auto flag = [&](const QString &k, bool &b) { if (what.contains(k)) b = what.value(k).toBool(); };
    flag(s("CanGoNext"), o.next);
    flag(s("CanGoPrevious"), o.back);
    flag(s("CanRaise"), o.raise);
    if (what.contains(s("Identity"))) o.program = words(what.value(s("Identity")));
    if (what.contains(s("PlaybackStatus"))) {
        const QString was = o.status;
        o.status = what.value(s("PlaybackStatus")).toString();
        if (o.status == QLatin1String("Playing") && was != o.status) o.since = ++m_count;
    }
    if (what.contains(s("Metadata"))) {
        const QVariant v = what.value(s("Metadata"));
        const QVariantMap m = v.canConvert<QDBusArgument>() ? qdbus_cast<QVariantMap>(v.value<QDBusArgument>()) : v.toMap();
        o.title = words(m.value(s("xesam:title")));
        o.artist = words(m.value(s("xesam:artist")));
    }
    choose();
}

void Playing::choose()
{
    QString best;
    for (auto i = m_all.cbegin(); i != m_all.cend(); ++i) {
        // Open with nothing in it is nothing to show.
        if (i->status != QLatin1String("Playing") && i->status != QLatin1String("Paused")) continue;
        if (best.isEmpty()) { best = i.key(); continue; }
        const One &b = m_all[best];
        const bool p = i->status == QLatin1String("Playing"), q = b.status == QLatin1String("Playing");
        if (p != q ? p : i->since > b.since) best = i.key();
    }
    m_now = best;
    emit changed();
}

void Playing::tell(const QString &face, const QString &what)
{
    if (!m_now.isEmpty()) QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(m_now, PATH, face, what));
}
