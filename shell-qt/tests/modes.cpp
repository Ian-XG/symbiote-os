// How hard the machine works, against a made-up power-profiles-daemon.
#include "../src/Modes.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <cstdio>

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", what, qPrintable(got), qPrintable(want));
}
static const QString WHO = "org.freedesktop.UPower.PowerProfiles", AT = "/org/freedesktop/UPower/PowerProfiles";

struct Daemon : QDBusVirtualObject
{
    QStringList has{"performance", "balanced", "power-saver"};
    QString now = "balanced", held;
    bool refuse = false;
    int sets = 0;
    QVariantMap all() const
    {
        QList<QVariantMap> p;
        for (const QString &h : has) p << QVariantMap{{"Profile", h}, {"Driver", "fake"}};
        return {{"Profiles", QVariant::fromValue(p)}, {"ActiveProfile", now}, {"PerformanceDegraded", held}};
    }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &bus) override
    {
        if (m.member() == "GetAll") return bus.send(m.createReply(QVariant(all())));
        if (m.member() != "Set") return false;
        ++sets;
        if (refuse) return bus.send(m.createErrorReply(QDBusError::AccessDenied, "Not allowed"));
        now = m.arguments().at(2).value<QDBusVariant>().variant().toString();
        bus.send(m.createReply());
        say(bus, {{"ActiveProfile", now}});
        return true;
    }
    static void say(const QDBusConnection &bus, const QVariantMap &what, const QStringList &gone = {})
    {
        QDBusMessage g = QDBusMessage::createSignal(AT, "org.freedesktop.DBus.Properties", "PropertiesChanged");
        g << WHO << what << gone;
        bus.send(g);
    }
};
static void wait(int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20); }
static QString names(const Modes &m) { QStringList l; for (const QVariant &v : m.list()) l << v.toMap()["v"].toString() + "=" + v.toMap()["t"].toString(); return l.join(' '); }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<QList<QVariantMap>>();
    auto bus = QDBusConnection::connectToBus(qEnvironmentVariable("DBUS_SYSTEM_BUS_ADDRESS"), "daemon");

    Modes m;
    QString refused;
    QObject::connect(&m, &Modes::refused, &m, [&](const QString &w) { refused = w; });
    wait(200);
    is(names(m), "", "nothing to choose without the daemon");

    Daemon d;
    bus.registerVirtualObject(AT, &d);
    bus.registerService(WHO);
    wait(300);
    is(names(m), "power-saver=Saver balanced=Balanced performance=Performance", "in order, the quietest first");
    is(m.now(), "balanced", "what it is");

    m.set("performance");
    is(m.now(), "performance", "shown at once");
    wait(200);
    is(d.now, "performance", "and asked for");
    m.set("performance");
    wait(100);
    is(QString::number(d.sets), "1", "not twice");

    d.now = "power-saver";
    Daemon::say(bus, {{"ActiveProfile", d.now}});
    wait(150);
    is(m.now(), "power-saver", "changed by somebody else");

    d.held = "high-operating-temperature";
    Daemon::say(bus, {}, {"PerformanceDegraded"});
    wait(150);
    is(m.held(), "Held back until the computer cools down", "why it is held back");

    d.refuse = true;
    m.set("balanced");
    wait(200);
    is(m.now(), "power-saver", "back to what it was when refused");
    is(refused, "Not allowed", "and said");

    bus.unregisterService(WHO);
    wait(150);
    is(m.now(), "power-saver", "the daemon resting changes nothing");
    d.refuse = false;
    d.has = {"balanced"};
    bus.registerService(WHO);
    wait(200);
    is(names(m), "", "one is no choice");

    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
