// What the desktop starts for the apps that may not start anything themselves.
#include "../src/Starter.h"
#include "../src/apps/Desk.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <cstdio>

static int bad = 0, count = 0;
#define CHECK(x) do { ++count; if (!(x)) { ++bad; printf("  line %d: %s\n", __LINE__, #x); } } while (0)

static void put(const QString &at, const QByteArray &what)
{
    QDir().mkpath(at.section(u'/', 0, -2));
    QFile f(at);
    if (f.open(QIODevice::WriteOnly)) f.write(what);
}

int main(int argc, char **argv)
{
    QTemporaryDir d;
    const QString home = d.path() + "/home", sys = d.path() + "/usr";
    qputenv("HOME", home.toUtf8());
    qputenv("XDG_DATA_HOME", (home + "/.local/share").toUtf8());
    qputenv("XDG_DATA_DIRS", sys.toUtf8());
    QCoreApplication app(argc, argv);

    const QByteArray entry = "[Desktop Entry]\nType=Application\nName=X\nExec=x %f\n";
    put(sys + "/applications/x.desktop", entry);
    put(sys + "/applications/shell.desktop", entry + "Terminal=true\n");
    put(sys + "/applications/notes.txt", entry);
    put(home + "/.local/share/applications/mine.desktop", entry);
    put(home + "/Downloads/evil.desktop", entry);
    put(home + "/.local/share/flatpak/app/y.desktop", entry);
    QFile::link(home + "/.local/share/flatpak/app/y.desktop", sys + "/applications/y.desktop");
    QFile::link(home + "/Downloads/evil.desktop", home + "/.local/share/applications/linked.desktop");

    CHECK(Starter::installed(sys + "/applications/x.desktop"));
    CHECK(Starter::installed(home + "/.local/share/applications/mine.desktop"));
    CHECK(Starter::installed(sys + "/applications/y.desktop"));
    CHECK(!Starter::installed(sys + "/applications/shell.desktop"));
    CHECK(!Starter::installed(sys + "/applications/notes.txt"));
    CHECK(!Starter::installed(home + "/Downloads/evil.desktop"));
    CHECK(!Starter::installed(sys + "/applications/../../home/Downloads/evil.desktop"));
    CHECK(!Starter::installed(home + "/.local/share/applications/linked.desktop"));
    CHECK(!Starter::installed("") && !Starter::installed("x.desktop") && !Starter::installed(sys + "/applications/none.desktop"));

    CHECK(Starter::fitting("files", {"/home/me"}) && Starter::fitting("files", {"--select", "/home/me/a b.txt"}) && Starter::fitting("editor", {}));
    CHECK(!Starter::fitting("files", {"--steps", "/x"}) && !Starter::fitting("editor", {"/a", "--draft"}) && !Starter::fitting("player", {"http://x/"}));
    CHECK(!Starter::fitting("scan", {"/x"}) && !Starter::fitting("signin", {}) && !Starter::fitting("../x", {}) && !Starter::fitting("", {}));

    CHECK(Starter::page("https://example.org/a?b=c#d") && Starter::page("http://example.org") && Starter::page("mailto:a@example.org"));
    CHECK(!Starter::page("file:///etc/passwd") && !Starter::page("javascript:alert(1)") && !Starter::page("https:///x") && !Starter::page("--help") && !Starter::page("") && !Starter::page("smb://x/"));

    CHECK(Desk::program("application/x-java-archive") && Desk::program("application/java-archive") && Desk::program("application/x-executable") && Desk::program("application/x-desktop"));
    CHECK(!Desk::program("application/pdf") && !Desk::program("application/x-shellscript") && !Desk::program("text/plain"));
    CHECK(!Starter::held());
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
