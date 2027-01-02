// Fingers in place of the password, against a made-up fprintd.
#include "../src/Fingers.h"

#include <QStandardPaths>
#include <QCoreApplication>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", what, qPrintable(got), qPrintable(want));
}
static const QString AT = "/net/reactivated/Fprint", DEVICE = "net.reactivated.Fprint.Device", WRONG = "net.reactivated.Fprint.Error.";

struct Reader : QDBusVirtualObject
{
    QStringList has, calls;
    QString refuse;             // "Method Error"
    bool there = true, claimed = false, learning = false;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &bus) override
    {
        const QString what = m.member();
        const auto no = [&](const char *e) { return bus.send(m.createErrorReply(WRONG + e, "no")); };
        const auto yes = [&](const QVariantList &v = {}) { return bus.send(m.createReply(v)); };
        if (what == "GetDefaultDevice") return there ? yes({QVariant::fromValue(QDBusObjectPath(AT + "/Device/0"))}) : no("NoSuchDevice");
        if (what == "GetAll") return yes({QVariantMap{{"name", "Made-up  Reader"}, {"scan-type", "press"}, {"num-enroll-stages", -1}}});
        if (what == "Get") return yes({QVariant::fromValue(QDBusVariant(claimed ? 3 : -1))});
        calls << what + (m.arguments().isEmpty() ? QString() : '(' + m.arguments()[0].toString() + ')');
        if (!refuse.isEmpty() && refuse.section(' ', 0, 0) == what) return no(refuse.section(' ', 1).toLatin1());
        if (what == "ListEnrolledFingers") return has.isEmpty() ? no("NoEnrolledPrints") : yes({has});
        if (what == "Claim") { if (claimed) return no("AlreadyInUse"); claimed = true; return yes(); }
        if (!claimed) return no("ClaimDevice");
        if (what == "Release") claimed = learning = false;
        if (what == "EnrollStart") learning = true, wanted = m.arguments()[0].toString();
        if (what == "EnrollStop") learning = false;
        if (what == "DeleteEnrolledFinger") has.removeAll(m.arguments()[0].toString());
        return yes();
    }
    void say(const QDBusConnection &bus, const char *result, bool done)
    {
        if (QLatin1String(result) == "enroll-completed") has << wanted;
        QDBusMessage g = QDBusMessage::createSignal(AT + "/Device/0", DEVICE, "EnrollStatus");
        g << QString(result) << done;
        bus.send(g);
    }
    QString wanted;
};
static void wait(int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10); }
static QString names(const QVariantList &l) { QStringList n; for (const QVariant &v : l) n << v.toMap()["t"].toString(); return n.join(", "); }

static void script()
{
    const QString it = "../distro/config/includes.chroot/usr/local/bin/symbiote-finger";
    if (!QFile::exists(it)) return;
    QTemporaryDir d;
    const QByteArray sudo = "#%PAM-1.0\n\n# common-auth comes later\nsession    required   pam_limits.so\n\n@include common-auth\n@include common-account\n",
                     login = "#%PAM-1.0\nauth\trequired\tpam_env.so\n@include common-auth\n";
    const auto put = [&](const char *n, const QByteArray &t) { QFile f(d.filePath(n)); f.open(QIODevice::WriteOnly); f.write(t); };
    const auto get = [&](const char *n) { QFile f(d.filePath(n)); f.open(QIODevice::ReadOnly); return QString(f.readAll()); };
    put("sudo", sudo), put("sudo-i", login);
    QFile::setPermissions(d.filePath("sudo"), QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    qputenv("SYMBIOTE_PAM", d.path().toUtf8());
    const auto run = [&](const QStringList &a) { QProcess p; p.start("sh", QStringList{it} << a); p.waitForFinished(); return p.exitCode(); };
    const QString line = "auth\tsufficient\tpam_fprintd.so max-tries=3 timeout=10\t# symbiote-finger\n";
    Fingers f;
    is(f.sudo() ? "on" : "off", "off", "sudo as it comes");
    is(QString::number(run({"sudo", "on"})), "0", "turned on");
    is(get("sudo"), QString(sudo).replace("@include common-auth", line + "@include common-auth"), "one line more, before the password");
    is(get("sudo-i"), QString(login).replace("auth\trequired", line + "auth\trequired"), "and the same for a whole session");
    is(f.sudo() ? "on" : "off", "on", "and it is seen");
    run({"sudo", "on"});
    is(QString::number(get("sudo").count("pam_fprintd")), "1", "twice is once");
    is(QString::number(run({"sudo", "off"})), "0", "turned off");
    is(get("sudo"), sudo, "as it was");
    is(get("sudo-i"), login, "both");
    is(QString::number(QFile::permissions(d.filePath("sudo")) & 0x0fff, 16), "644", "anybody reads it, as before");
    is(QString::number(QDir(d.path()).entryList(QDir::Files | QDir::Hidden).size()), "2", "nothing is left about");
    is(QString::number(run({"sudo", "maybe"})) + QString::number(run({})), "22", "what it does not know");
    put("sudo", "auth sufficient pam_permit.so\n");
    run({"sudo", "on"});
    is(get("sudo"), "auth sufficient pam_permit.so\n", "one that asks in another way is left alone");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    auto bus = QDBusConnection::connectToBus(qEnvironmentVariable("DBUS_SYSTEM_BUS_ADDRESS"), "reader");
    Fingers f;
    QString learnt;
    QObject::connect(&f, &Fingers::learnt, [&](const QString &w) { learnt = w; });
    f.look();
    wait(300);
    is(f.present() ? "yes" : "no", "no", "without the service");
    f.learn("right-thumb");
    is(f.learning(), "", "there is nothing to teach");

    Reader r;
    bus.registerVirtualObject(AT, &r, QDBusConnection::SubPath);
    bus.registerService("net.reactivated.Fprint");
    f.look();
    wait(300);
    is(f.reader(), "Made-up Reader", "which it is");
    is(names(f.known()) + '|' + names(f.others()).section(", ", 0, 2), "|Right index finger, Left index finger, Right thumb", "it knows none");

    f.learn("../../etc");
    is(f.learning(), "", "that is not a finger");
    r.calls.clear();
    f.learn("right-index-finger");
    is(f.learning() + (f.ready() ? " ready" : ""), "right-index-finger", "until the password");
    wait(300);
    is(f.ready() ? QString::number(f.steps()) : "no", "3", "how many times");
    is(r.calls.join(' '), "Claim() EnrollStart(right-index-finger)", "what it was asked");
    r.say(bus, "enroll-stage-passed", false), wait(50);
    is(QString::number(f.step()) + f.say(), "1Lift it, and touch again", "once");
    r.say(bus, "enroll-retry-scan", false), wait(50);
    is(QString::number(f.step()) + f.say(), "1It did not see that one. Lift it, and touch again", "one that does not count");
    r.say(bus, "enroll-stage-passed", false), r.say(bus, "enroll-completed", true), wait(300);
    is(learnt + ' ' + f.learning() + f.error(), "right-index-finger ", "learnt");
    is(names(f.known()), "Right index finger", "and known");
    is(r.claimed || r.learning ? "held" : "free", "free", "the reader is let go");

    f.learn("left-thumb"), wait(200);
    f.stop(), wait(200);
    is(f.learning() + f.error() + (r.claimed ? "held" : "") + names(f.known()), "Right index finger", "given up");
    f.learn("left-thumb"), f.stop(), wait(300);
    is(r.claimed ? "held" : "free", "free", "given up before it began");

    for (const auto &[how, why] : std::initializer_list<std::pair<const char *, const char *>>{
             {"EnrollStart PermissionDenied", "It needs your password."}, {"Claim AlreadyInUse", "Something else is using the reader."}, {"EnrollStart Internal", "The reader did not do it."}}) {
        r.refuse = how;
        f.learn("left-thumb"), wait(200);
        is(f.learning() + f.error() + (r.claimed ? " held" : ""), why, how);
    }
    r.refuse.clear();
    for (const auto &[how, why] : std::initializer_list<std::pair<const char *, const char *>>{
             {"enroll-duplicate", "It knows that finger already."}, {"enroll-disconnected", "The reader is gone."}, {"enroll-failed", "It did not work. Clean the reader and try again."}, {"enroll-unknown-error", "It did not work. Clean the reader and try again."}}) {
        f.learn("left-thumb"), wait(200);
        r.say(bus, how, true), wait(200);
        is(f.learning() + f.error() + (r.claimed ? " held" : ""), why, how);
    }
    r.say(bus, "enroll-completed", true), wait(100);
    r.has.removeAll("left-thumb");
    is(f.learning() + learnt, "right-index-finger", "what nobody asked for is not listened to");

    is(QFile::exists(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/symbiote/finger-known") ? "there" : "gone", "there", "the lock screen can say so");
    f.forget("right-index-finger"), wait(300);
    is(names(f.known()) + r.has.join(' ') + (r.claimed ? "held" : ""), "", "forgotten");
    is(QFile::exists(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/symbiote/finger-known") ? "there" : "gone", "gone", "and the lock screen no longer speaks of it");
    r.there = false;
    f.look(), wait(200);
    is(f.present() ? "yes" : "no", "no", "pulled out");

    is(f.locks() ? "on" : "off", "on", "it opens the screen, unless told");
    f.setLocks(false);
    is(f.locks() ? "on" : "off", "off", "told");
    f.setLocks(true);
    is(f.locks() ? "on" : "off", "on", "and back");
    script();
    printf("fingers: %d of %d right\n", count - bad, count);
    return bad != 0;
}
