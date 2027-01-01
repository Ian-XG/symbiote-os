// The Store: its list read and searched, and programs put in, renewed and taken out.
#include "src/apps/Shop.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
#include <functional>

static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("shop.cpp:%d: %s\n", __LINE__, #x); } } while (0)
#define SAME(a, b) do { const QString is = (a); if (is != QLatin1String(b)) { ++bad; std::printf("shop.cpp:%d: %s is \"%s\"\n", __LINE__, #a, qPrintable(is)); } } while (0)

static bool until(const std::function<bool()> &so, int ms = 40000)
{
    QElapsedTimer t;
    t.start();
    while (!so() && t.elapsed() < ms)
        { QCoreApplication::processEvents(); QThread::msleep(5); }
    return so();
}
static int make(const QString &in, const char *version, const char *size)
{
    return QProcess::execute(QStringLiteral("bash"), {QStringLiteral("tests/shop-repo.sh"), in, QString::fromLatin1(version), QString::fromLatin1(size)});
}

static void words()
{
    SAME(Shop::meant("/home/a/Downloads/DiscordSetup.exe"), "Discord");
    SAME(Shop::meant("SpotifySetup-1.2.50.335.exe"), "Spotify");
    SAME(Shop::meant("VSCodeUserSetup-x64-1.96.2.exe"), "visual studio code");
    SAME(Shop::meant("ChromeSetup.exe"), "google chrome");
    SAME(Shop::meant("vlc-3.0.21-win64.exe"), "vlc");
    SAME(Shop::meant("steam_latest.deb"), "steam");
    SAME(Shop::meant("google-chrome-stable_current_amd64.deb"), "google chrome");
    SAME(Shop::meant("Obsidian-1.7.7.AppImage"), "Obsidian");
    SAME(Shop::meant("setup (1).exe"), "");

    QString speed;
    CHECK(qAbs(Shop::portion(QString::fromUtf8("\rInstalling 2/3… ████████  50%  3.1\u00a0MB/s\x1b[K"), &speed) - 0.5) < 0.001);
    SAME(speed, "3.1 MB/s");
    CHECK(qAbs(Shop::portion(QString::fromUtf8("Installing… 12%\rInstalling… 75%")) - 0.75) < 0.001);
    CHECK(qAbs(Shop::portion(QString::fromUtf8("\x1b[6nInstalling 1/4… \x1b[2m██\x1b[22m          100%  0 bytes/s\x1b[6n")) - 0.25) < 0.001);
    CHECK(Shop::portion("Looking for matches") < 0);
    CHECK(Shop::portion("") < 0);

    const QStringList m = Shop::may("[Application]\nname=a\n[Context]\nshared=network;ipc;\nsockets=x11;pulseaudio;\ndevices=all;\nfilesystems=xdg-download;xdg-music:ro;!home;\n"
                                    "[Session Bus Policy]\norg.freedesktop.Flatpak=talk\n");
    CHECK(m.contains("Use the network") && m.contains("Start programs outside its box") && m.contains("Use the camera and what is plugged in"));
    CHECK(m.contains("Open Downloads, Music (to read)") && m.contains("See other old-style windows"));
    CHECK(Shop::may("[Context]\nfilesystems=host;home;\n").contains("Open all your files"));
    CHECK(Shop::may("").isEmpty());
    SAME(Shop::inWords("error: Unable to load summary: While fetching https://x: [6] Could not resolve host: dl.flathub.org"), "There is no way to Flathub. Is the network up?");
    SAME(Shop::inWords("error: Something odd"), "Something odd");
    SAME(Shop::inWords(""), "It stopped without saying why");
}

// As long as the real one, with what is odd about it.
static void list()
{
    QTemporaryDir d;
    QFile f(d.path() + "/appstream.xml");
    CHECK(f.open(QIODevice::WriteOnly));
    f.write("<?xml version=\"1.0\"?><components version=\"0.8\" origin=\"flatpak\">");
    const QByteArray pad = "<p>" + QByteArray("A word about it. ").repeated(200) + "</p>";
    for (int i = 0; i < 2500; ++i) {
        const QByteArray n = QByteArray::number(i);
        f.write("<component type=\"desktop-application\"><id>org.x.A" + n + "</id><name>Number " + n + "</name><name xml:lang=\"es\">Numero</name>"
                "<summary>Of many</summary><description>" + pad + "<ul><li>this</li><li xml:lang=\"de\">dies</li></ul></description>"
                "<bundle type=\"flatpak\" runtime=\"r/x86_64/1\">app/org.x.A" + n + "/x86_64/stable</bundle></component>");
    }
    f.write("<component type=\"desktop\"><id>org.gimp.GIMP</id><name>GIMP</name><summary>Edit &amp; paint</summary>"
            "<icon type=\"cached\" height=\"64\" width=\"64\">org.gimp.GIMP.png</icon><icon type=\"cached\" height=\"128\" width=\"128\">org.gimp.GIMP.png</icon>"
            "<icon type=\"cached\" height=\"128\" width=\"128\">../../../etc/passwd</icon>"
            "<developer><name>The team</name></developer><releases><release version=\"3.0\"/><release version=\"2.10\"/></releases>"
            "<screenshots><screenshot><image type=\"source\" width=\"3000\">https://x/big.png</image><image type=\"thumbnail\" width=\"752\">https://x/752.png</image></screenshot></screenshots>"
            "<provides><mediatype>image/png</mediatype><binary>gimp</binary></provides>"
            "<custom><value key=\"flathub::verification::verified\">true</value></custom>"
            "<bundle type=\"flatpak\" runtime=\"r/x86_64/1\">app/org.gimp.GIMP/x86_64/stable</bundle></component>"
            "<component type=\"desktop\"><id>bad</id><name>Bad</name><bundle type=\"flatpak\">app/a; rm x/x86_64/stable</bundle></component>"
            "<component type=\"desktop\"><id>beta</id><name>Beta</name><bundle type=\"flatpak\">app/org.x.B/x86_64/beta</bundle></component>"
            "<component type=\"runtime\"><id>rt</id><name>Rt</name><bundle type=\"runtime\">runtime/r/x86_64/1</bundle></component></components>");
    f.close();
    QElapsedTimer t;
    t.start();
    const auto all = Shop::read(d.path());
    std::printf("shop: %lld MB of list read in %lld ms\n", QFileInfo(f).size() >> 20, t.elapsed());
    CHECK(all.size() == 2501);
    if (all.isEmpty()) return;
    SAME(all.first().name, "Number 0");
    CHECK(all.first().about.endsWith(QString::fromUtf8("•  this")));
    const auto &g = all.last();
    SAME(g.summary, "Edit & paint");
    SAME(g.maker, "The team");
    SAME(g.version, "3.0");
    CHECK(g.verified && g.also.contains("photoshop"));
    CHECK(g.icon.endsWith("/icons/128x128/org.gimp.GIMP.png"));
    CHECK(g.shots == QStringList{"https://x/752.png"});
    CHECK(g.opens == QStringList{"image/png"});
    CHECK(Shop::read("/nowhere").isEmpty());
}

int main(int c, char **v)
{
    QCoreApplication app(c, v);
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    words();
    list();
    if (QStandardPaths::findExecutable("flatpak").isEmpty() || QStandardPaths::findExecutable("script").isEmpty()) {
        std::printf("shop: flatpak is not here, the rest is not tried\n");
        return bad != 0;
    }
    QTemporaryDir d;
    if (make(d.path(), "1.0", "2")) { std::printf("shop.cpp: no catalogue could be made\n"); return 1; }
    qputenv("SYMBIOTE_STORE", (d.path() + "/store.flatpakrepo").toUtf8());
    qputenv("SYMBIOTE_STORE_UNSIGNED", "1");
    Shop s;
    QStringList told;
    QObject::connect(&s, &Shop::done, [&](const QString &, const QString &name, const QString &what) { told << what + ' ' + name; });
    QObject::connect(&s, &Shop::failed, [&](const QString &, const QString &name, const QString &why) { told << "failed " + name + ": " + why; });
    const auto ready = [&] { return s.property("state") == "ready"; };
    const auto mine = [&] { return s.property("mine").toList(); };

    s.open();
    SAME(s.property("state").toString(), "none");       // not before it is asked
    s.open(true);
    CHECK(until(ready));
    SAME(s.property("error").toString(), "");
    CHECK(s.count() == 2);
    s.search("play");
    CHECK(s.property("found").toList().size() == 1);
    s.search("PLAYER test");
    CHECK(s.property("found").toList().size() == 1);
    s.search("zzz");
    CHECK(s.property("found").toList().isEmpty());

    s.weigh("org.test.Notes");
    CHECK(until([&] { return s.property("weight").toMap().value("known").toBool(); }));
    const QVariantMap w = s.property("weight").toMap();
    CHECK(w["download"].toLongLong() > 1900000 && w["shared"].toLongLong() > 2900000 && w["room"].toLongLong() > 0);
    CHECK(w["may"].toStringList() == (QStringList{"Use the network", "Open Downloads"}));

    s.install("org.test.Nothing");
    s.install("org.test.Notes; true");
    CHECK(!s.busy());
    s.install("org.test.Notes");
    s.install("org.test.Notes");     // twice is once
    s.install("org.test.Player");
    CHECK(s.jobs().size() == 2 && s.jobs()["org.test.Player"].toMap()["waits"].toBool());
    CHECK(until([&] { return !s.busy() && mine().size() == 2; }));
    CHECK(told == (QStringList{"install Notes", "install Player"}));
    CHECK(s.has("org.test.Notes") && s.listed("org.test.Notes") && !s.listed("org.test.Nothing"));
    CHECK(s.newer() == 0);

    // A newer one of each, and the list asked for again.
    CHECK(make(d.path(), "2.0", "2") == 0);
    s.open(true);
    CHECK(until([&] { return s.newer() == 2; }));
    told.clear();
    s.updateAll();
    CHECK(until([&] { return !s.busy() && s.newer() == 0; }));
    CHECK(told == QStringList{"update "});
    SAME(mine().value(0).toMap().value("version").toString(), "2.0");

    // Stopped half way, or before its turn: nothing is said to have failed.
    told.clear();
    QDir(QDir::homePath() + "/.var/app/org.test.Notes").mkpath("data");
    s.remove("org.test.Notes", true);
    s.remove("org.test.Player", false);
    s.stop("org.test.Player");
    CHECK(until([&] { return !s.busy() && mine().size() == 1; }));
    SAME(told.join(", "), "remove Notes");
    CHECK(!QFile::exists(QDir::homePath() + "/.var/app/org.test.Notes"));
    s.remove("org.test.Player", false);
    CHECK(until([&] { return !s.busy() && mine().isEmpty(); }));
    // And what both of them shared goes with the last one.
    CHECK(until([&] { return !QFile::exists(QDir::homePath() + "/.local/share/flatpak/runtime/org.test.Platform/x86_64/1/active"); }));

    told.clear();
    QDir(d.path() + "/repo").rename("objects", "gone");
    s.install("org.test.Notes");
    CHECK(until([&] { return !s.busy() && !told.isEmpty(); }));
    CHECK(told.size() == 1 && told.value(0).startsWith("failed Notes: "));
    std::printf("shop: %s\n", bad ? "BAD" : "all good");
    return bad != 0;
}
