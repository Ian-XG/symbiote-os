// The firmware, the light of monitors, and the mouse, touchpad and keys.
#include "../src/Firmware.h"
#include "../src/Inputs.h"
#include "../src/Monitors.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <cstdio>

static int bad = 0, count = 0;
#define CHECK(x) do { ++count; if (!(x)) { ++bad; printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static void put(const QString &p, const QByteArray &d, bool runs = false)
{
    QDir().mkpath(QFileInfo(p).path());
    QFile f(p);
    if (f.open(QIODevice::WriteOnly)) f.write(d);
    f.close();
    if (runs) f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}
static QString text(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); }
template<typename F> static bool until(F f, int ms = 15000)
{
    QElapsedTimer t;
    t.start();
    while (!f() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20);
    return f();
}

int main(int argc, char **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    qputenv("SYMBIOTE_TESTING", "1");
    QCoreApplication app(argc, argv);
    const QString home = QDir::homePath();

    // ── firmware ───────────────────────────────────────────────
    {
        const QString dir = home + "/fw";
        qputenv("SYMBIOTE_FIRMWARE_DIR", dir.toUtf8());
        put(home + "/up-long", "100000.0 1\n");
        put(home + "/up-now", "0.0 0\n");
        qputenv("SYMBIOTE_UPTIME", (home + "/up-long").toUtf8());
        CHECK(Firmware().state().isEmpty() && !Firmware().busy());
        put(dir + "/list.json", R"({"parts":[{"name":"BIOS","version":"1"}],"news":[{"id":"0123456789012345678901234567890123456789","name":"BIOS","here":"1","there":"2"}]})");
        put(dir + "/state", "state=ready\npercent=0\nstep=\nerror=\npart=\nchecked=1700000000\n");
        Firmware f;
        CHECK(f.state() == "ready" && f.checked() == 1700000000 && f.property("news").toList().size() == 1 && f.property("parts").toList().size() == 1);
        QFile::remove(dir + "/state");
        put(dir + "/state", "state=installing\npercent=40\nstep=Writing it\n");
        CHECK(until([&] { return f.state() == "installing"; }) && f.busy() && f.percent() == 40 && f.step() == "Writing it");
        QFile::remove(dir + "/state");
        put(dir + "/state", "state=restart\npercent=100\n");
        CHECK(until([&] { return f.state() == "restart"; }) && !f.busy());
        // And after that restart it is no news.
        QTimer::singleShot(30, &app, [] {});
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
        qputenv("SYMBIOTE_UPTIME", (home + "/up-now").toUtf8());
        CHECK(Firmware().state().isEmpty());
        // Only what is an id becomes the name of a unit.
        f.install("../../x");
        f.install("check");
        CHECK(!f.busy());
    }

    // ── monitors ───────────────────────────────────────────────
    const QString said = "Display 1\n   I2C bus:          /dev/i2c-5\n   DRM connector:    card1-DP-1\n   Monitor:          DEL:DELL U2720Q:ABC123\n\n"
                         "Invalid display\n   I2C bus:          /dev/i2c-7\n   Monitor:          BOE::\n\nDisplay 2\n   I2C bus:          /dev/i2c-11\n   Monitor:          GSM::\n";
    {
        const auto l = Monitors::read(said);
        CHECK(l.size() == 2 && l[0].bus == "5" && l[0].name == "DELL U2720Q" && l[1].bus == "11" && l[1].name == "Monitor");
        CHECK(Monitors::read("No displays found.\n").isEmpty() && Monitors::read("").isEmpty());
        int now = 0, most = 0;
        CHECK(Monitors::readLight("VCP 10 C 75 100\n", now, most) && now == 75 && most == 100);
        CHECK(Monitors::readLight("VCP 10 C 30 255\n", now, most) && most == 255);
        CHECK(!Monitors::readLight("VCP 10 ERR\n", now, most) && !Monitors::readLight("VCP 10 C 3 0\n", now, most));
        put(home + "/drm/card1-eDP-1/status", "connected\n");
        put(home + "/drm/card1-DP-1/status", "disconnected\n");
        CHECK(!Monitors::outside(home + "/drm"));
        qputenv("SYMBIOTE_DRM", (home + "/drm").toUtf8());
        put(home + "/said", said.toUtf8());
        // The second has no such control, and 40 ms is how long the first takes.
        put(home + "/ddc", "#!/bin/sh\necho \"$*\" >> \"$HOME/asked\"\ncase \"$*\" in\n  detect*) cat \"$HOME/said\" ;;\n  \"getvcp 10 --brief --bus 5\") echo 'VCP 10 C 75 100' ;;\n  getvcp*) exit 1 ;;\n  setvcp*) sleep 0.04 ;;\nesac\n", true);
        qputenv("SYMBIOTE_DDCUTIL", (home + "/ddc").toUtf8());
        {
            // A laptop with nothing plugged in asks nothing.
            Monitors none;
            until([] { return false; }, 300);
            CHECK(none.all().isEmpty() && !QFile::exists(home + "/asked"));
        }
        put(home + "/drm/card1-DP-1/status", "connected\n");
        Monitors m;
        CHECK(until([&] { return m.all().size() == 1; }) && m.light("5") == 75 && m.light("9") == 0);
        QFile::remove(home + "/asked");
        // A slider being moved: the last one counts, and not each is sent.
        for (int i = 74; i >= 0; --i) m.setLight("5", i);
        CHECK(m.light("5") == 5);
        const auto last = [&] { return text(home + "/asked").trimmed().section(u'\n', -1); };
        CHECK(until([&] { return last() == "setvcp 10 5 --bus 5 --noverify"; }));
        until([] { return false; }, 200);
        CHECK(text(home + "/asked").count(u'\n') == 2);
        // Unplugged
        put(home + "/drm/card1-DP-1/status", "disconnected\n");
        m.look();
        CHECK(m.all().isEmpty());
    }

    // ── mouse, touchpad, keys ──────────────────────────────────
    CHECK(Inputs::hasPad("I: Bus=0018\nN: Name=\"Elan Touchpad\"\nB: PROP=5\nB: EV=b\nB: ABS=2e0800000000003\n\nI: x\n"));
    CHECK(!Inputs::hasPad("N: Name=\"Logitech Mouse\"\nB: PROP=0\nB: EV=17\n\nN: Name=\"TPPS/2 IBM TrackPoint\"\nB: PROP=21\nB: EV=7\n\nN: Name=\"Touchscreen\"\nB: PROP=2\nB: EV=b\n"));
    CHECK(!Inputs::hasPad("N: Name=\"A mouse\"\nB: PROP=1\nB: EV=17\n\nN: Name=\"Tablet\"\nB: PROP=0\nB: EV=1b\n"));
    {
        put(home + "/devices", "N: Name=\"Elan Touchpad\"\nB: PROP=5\nB: EV=b\n");
        qputenv("SYMBIOTE_INPUTS", (home + "/devices").toUtf8());
        put(home + "/.config/labwc/environment", "# mine\nFOO=1\nXKB_DEFAULT_LAYOUT=latam\nXKB_DEFAULT_VARIANT=deadtilde\n");
        put(home + "/.config/foot/foot.ini", "include=/x/light.ini\n\n[key-bindings]\nclipboard-copy=Control+Shift+c\n");
        const QString env = home + "/.config/labwc/environment", rc = home + "/.config/labwc/rc.xml", foot = home + "/.config/foot/foot.ini", terminal = text(foot);
        Inputs i;
        CHECK(i.pad() && i.now()["tap"].toBool() && i.now()["rate"] == 25);
        i.set("padNatural", true);
        i.set("mouseSpeed", 400);
        i.set("nothing", 1);
        i.set("rate", "x");
        CHECK(i.now()["mouseSpeed"] == 100 && !i.now().contains("nothing") && i.now()["rate"] == 25);
        CHECK(until([&] { return text(rc).contains("symbiote: end"); }));
        const QString first = text(rc);
        CHECK(first.contains("<pointerSpeed>1.00</pointerSpeed>") && first.count("<naturalScroll>yes") == 1 && !first.contains("NextWindow"));
        CHECK(text(env).startsWith("# mine\nFOO=1\n") && text(env).contains("XKB_DEFAULT_LAYOUT=latam\n") && text(env).contains("XKB_DEFAULT_VARIANT=deadtilde\n") && text(env).contains("XKB_DEFAULT_OPTIONS=\n"));
        CHECK(text(foot) == terminal);
        i.set("mac", true);
        i.set("also", "us");
        i.set("caps", "escape");
        CHECK(until([&] { return text(env).contains("ctrl:swap_lwin_lctl,ctrl:swap_rwin_rctl,caps:escape,grp:alt_shift_toggle\n"); }));
        CHECK(text(env).contains("XKB_DEFAULT_LAYOUT=latam,us\n") && text(env).contains("XKB_DEFAULT_VARIANT=deadtilde,\n") && text(env).count("XKB_") == 3);
        CHECK(text(rc).count("symbiote: end") == 1 && text(rc).contains("NextWindow") && text(foot).contains("\\x03=Mod4+c\n") && text(foot).startsWith(terminal));
        // Another that starts now has the same.
        CHECK(Inputs().now() == i.now());
        i.set("also", "x; rm");
        i.set("mac", false);
        CHECK(until([&] { return text(env).contains("XKB_DEFAULT_LAYOUT=latam\n"); }) && text(env).contains("XKB_DEFAULT_OPTIONS=caps:escape\n") && text(foot) == terminal);

        // A file of somebody's own stays what it was, and one that is not that is left alone.
        const QString mine = "<?xml version=\"1.0\"?>\n<labwc_config>\n  <core><gap>9</gap></core>\n</labwc_config>\n";
        const QString with = Inputs::put(mine, "  A\n");
        CHECK(with.startsWith("<?xml version=\"1.0\"?>\n<labwc_config>\n  <core><gap>9</gap></core>\n") && with.endsWith("</labwc_config>\n") && with.contains("  A\n"));
        CHECK(Inputs::put(with, "  B\n").count("symbiote:") == 2 && !Inputs::put(with, "  B\n").contains("  A\n"));
        CHECK(Inputs::put("hello", "x").isEmpty());
        QString why;
        QObject::connect(&i, &Inputs::refused, [&](const QString &w) { why = w; });
        put(rc, "not xml");
        i.set("left", true);
        CHECK(until([&] { return !why.isEmpty(); }) && text(rc) == "not xml");
    }

    printf("machine: %d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
