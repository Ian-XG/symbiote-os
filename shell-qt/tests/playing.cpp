// What is playing: made-up players, each with a place of its own on the bus.
#include "../src/Playing.h"

#include <QCoreApplication>
#include <QDBusAbstractAdaptor>
#include <QDBusConnection>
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

struct Root : QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2")
    Q_PROPERTY(QString Identity MEMBER name)
    Q_PROPERTY(bool CanRaise MEMBER can)
public:
    explicit Root(QObject *on) : QDBusAbstractAdaptor(on) {}
    QString name, *log = nullptr;
    bool can = true;
public slots:
    void Raise() { *log += "raise "; }
};
struct Play : QDBusAbstractAdaptor
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.mpris.MediaPlayer2.Player")
    Q_PROPERTY(QString PlaybackStatus MEMBER status)
    Q_PROPERTY(QVariantMap Metadata MEMBER about)
    Q_PROPERTY(bool CanGoNext MEMBER next)
    Q_PROPERTY(bool CanGoPrevious MEMBER back)
public:
    explicit Play(QObject *on) : QDBusAbstractAdaptor(on) {}
    QString status = "Stopped", *log = nullptr;
    QVariantMap about;
    bool next = false, back = false;
public slots:
    void PlayPause() { *log += "toggle "; }
    void Next() { *log += "next "; }
    void Previous() { *log += "back "; }
};
struct Fake
{
    QObject on;
    Root root{&on};
    Play play{&on};
    QString log, name;
    QDBusConnection bus;
    Fake(const QString &n, const QString &who) : name("org.mpris.MediaPlayer2." + n), bus(QDBusConnection::connectToBus(QDBusConnection::SessionBus, n)) { root.name = who; root.log = play.log = &log; bus.registerObject("/org/mpris/MediaPlayer2", &on); }
    void come() { bus.registerService(name); }
    void go() { bus.unregisterService(name); }
    void say(const QVariantMap &m, const QStringList &gone = {}) { QDBusMessage s = QDBusMessage::createSignal("/org/mpris/MediaPlayer2", "org.freedesktop.DBus.Properties", "PropertiesChanged"); s << "org.mpris.MediaPlayer2.Player" << m << gone; bus.send(s); }
};
static void wait() { QElapsedTimer t; t.start(); while (t.elapsed() < 150) QCoreApplication::processEvents(QEventLoop::AllEvents, 10); }
static QString seen(const Playing &p) { return !p.there() ? QString("none") : QString("%1 %2|%3|%4%5%6").arg(p.playing() ? ">" : "=", p.title(), p.by(), p.canBack() ? "b" : "", p.canNext() ? "n" : "", p.canRaise() ? "r" : ""); }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Fake a("one", "Music"), b("browser.instance_1_7", "Browser"), c("playerctld", "Again");
    a.play.status = "Paused"; a.play.about = {{"xesam:title", "A song"}, {"xesam:artist", QStringList{"Somebody", "Another"}}}; a.play.next = true;
    a.come();
    Playing p;
    is(seen(p), "none", "before anybody answers");
    wait(); is(seen(p), "= A song|Somebody, Another|nr", "one that was there already");
    c.play.status = "Playing"; c.come(); wait(); is(seen(p), "= A song|Somebody, Another|nr", "what repeats the others is left out");
    b.root.can = false; b.come(); wait(); is(seen(p), "= A song|Somebody, Another|nr", "one with nothing in it");
    b.play.status = "Playing"; b.say({{"PlaybackStatus", "Playing"}, {"Metadata", QVariantMap{{"xesam:title", "  A <b>film</b>\n"}}}}); wait();
    is(seen(p), "> A <b>film</b>|Browser|", "what plays goes first");
    p.toggle(); p.raise(); wait(); is(b.log + "," + a.log, "toggle raise ,", "it is the one that is told");
    a.say({{"PlaybackStatus", "Playing"}}); wait(); is(seen(p), "> A song|Somebody, Another|nr", "the one that began last");
    b.say({{"PlaybackStatus", "Playing"}}); wait(); is(seen(p), "> A song|Somebody, Another|nr", "the same said twice is not beginning");
    p.next(); p.back(); wait(); is(a.log, "next back ", "next and back");
    a.say({{"PlaybackStatus", "Paused"}}); wait(); is(seen(p), "> A <b>film</b>|Browser|", "back to the other");
    b.say({{"PlaybackStatus", "Paused"}}); wait(); is(seen(p), "= A song|Somebody, Another|nr", "both still: what began last");
    a.play.about = {}; a.say({}, {"Metadata"}); wait(); is(seen(p), "= Music||nr", "asked again when it only says it changed");
    a.say({{"Metadata", QVariantMap{{"xesam:title", QString(5000, 'x')}}}}); wait(); is(QString::number(p.title().size()), "200", "a title without end");
    a.go(); wait(); is(seen(p), "= A <b>film</b>|Browser|", "one that leaves");
    b.go(); wait(); is(seen(p), "none", "nobody"); p.toggle();
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
#include "playing.moc"
