// Backups: made, found again with their password, looked into and brought back.
#include "src/apps/Backup.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <sys/stat.h>

static int bad = 0;
#define CHECK(x) do { if (!(x)) { ++bad; std::printf("backup.cpp:%d: %s\n", __LINE__, #x); } } while (0)

static void put(const QString &path, const QByteArray &what)
{
    QDir().mkpath(path.section(u'/', 0, -2));
    QFile f(path);
    CHECK(f.open(QIODevice::WriteOnly) && f.write(what) == what.size());
}
static QByteArray get(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(not there)");
}
static void rest(Backup &b)
{
    QEventLoop l;
    QTimer t;
    QObject::connect(&t, &QTimer::timeout, &l, [&] { if (b.property("busy").toString().isEmpty()) l.quit(); });
    t.start(20);
    QTimer::singleShot(60000, &l, [&] { CHECK(!"it never ended"); l.quit(); });
    l.exec();
}
static QVariantList copies(const Backup &b) { return b.property("copies").toList(); }
static QString state(const Backup &b) { return b.property("state").toString() + b.property("error").toString(); }

int main(int c, char **v)
{
    QCoreApplication app(c, v);
    if (QStandardPaths::findExecutable(QStringLiteral("restic")).isEmpty()) {
        std::printf("backup: restic is not here, not tried\n");
        return 0;
    }
    const QString home = QDir::homePath();
    QTemporaryDir drive(QStringLiteral("/var/tmp/symbiote-drive-XXXXXX"));    // not in the home
    put(home + "/Documents/letter.txt", "one");
    put(home + "/Documents/odd [name]*?.txt", "odd");
    put(home + "/Documents/deep/er/x", "x");
    put(home + "/.cache/big", "no");
    put(home + "/.local/share/Trash/files/old", "no");

    QString folder;
    Backup b;
    QObject::connect(&b, &Backup::broughtBack, [&](const QString &f) { folder = f; });
    CHECK(!b.wrong("short", "short").isEmpty() && !b.wrong("long enough", "not the same").isEmpty() && b.wrong("long enough", "long enough").isEmpty());
    CHECK(Backup::last().isEmpty());
    b.setPlace(drive.path());
    CHECK(state(b) == "none");
    b.begin("long enough");
    rest(b);
    CHECK(state(b) == "ready" && copies(b).size() == 1);
    CHECK(Backup::last()["place"] == drive.path() && Backup::last()["when"].toLongLong() > 1700000000000LL);
    const QString first = copies(b).value(0).toMap()["id"].toString();
    CHECK(copies(b).value(0).toMap()["mine"].toBool() && copies(b).value(0).toMap()["time"].toLongLong() > 1700000000000LL);

    // Changed, and gone; the copy still has both.
    put(home + "/Documents/letter.txt", "two");
    QFile::remove(home + "/Documents/odd [name]*?.txt");
    b.run();
    rest(b);
    CHECK(copies(b).size() == 2 && copies(b).value(1).toMap()["id"] == first);
    b.browse(first, home);
    rest(b);
    QStringList names;
    for (const QVariant &i : b.property("inside").toList())
        names << i.toMap()["name"].toString();
    CHECK(names.value(0) == "Documents" && names.contains(".local") && !names.contains(".cache"));
    b.browse(first, home + "/Documents");
    rest(b);
    CHECK(b.property("inside").toList().size() == 3 && b.property("at").toString() == home + "/Documents");

    b.bringBack(first, home + "/Documents/odd [name]*?.txt", false);
    rest(b);
    CHECK(get(folder + "/odd [name]*?.txt") == "odd" && QDir(folder).entryList(QDir::Files).size() == 1);
    const QString was = folder;
    b.bringBack(first, home + "/Documents", true);
    rest(b);
    CHECK(folder != was && get(folder + "/Documents/letter.txt") == "one" && get(folder + "/Documents/deep/er/x") == "x");
    b.bringBack(first, {}, true);
    rest(b);
    CHECK(get(folder + "/Documents/letter.txt") == "one" && !QFile::exists(folder + "/.local/share/Trash/files/old"));
    CHECK(get(home + "/Documents/letter.txt") == "two");

    // Only what is missing, where it was.
    QDir(home + "/Documents/deep").removeRecursively();
    b.bringBack(first, {}, true, true);
    rest(b);
    CHECK(get(home + "/Documents/deep/er/x") == "x" && get(home + "/Documents/odd [name]*?.txt") == "odd");
    CHECK(get(home + "/Documents/letter.txt") == "two" && QDir(home).entryList({"Brought*"}).size() == 3);

    {   // The same machine later: open at once.
        Backup again;
        again.setPlace(drive.path());
        rest(again);
        CHECK(state(again) == "ready" && copies(again).size() == 2);
    }
    // Another machine: the password is asked for, and a wrong one is said to be.
    CHECK(QDir(home + "/.config/symbiote/backup").removeRecursively());
    Backup other;
    other.setPlace(drive.path());
    CHECK(state(other) == "locked");
    other.unlock("something else");
    rest(other);
    CHECK(state(other) == "lockedThat is not its password");
    other.unlock("long enough");
    rest(other);
    CHECK(state(other) == "ready" && copies(other).size() == 2);
    // Pulled out in the middle of things.
    CHECK(QDir(drive.path() + "/Symbiote Backup").removeRecursively());
    other.run();
    rest(other);
    CHECK(state(other) == "readyThe drive is not there any more");

    // Copies kept inside the home itself are not copied again.
    put(home + "/stick/note.txt", "note");
    Backup in;
    in.setPlace(home + "/stick");
    in.begin("long enough");
    rest(in);
    in.browse(copies(in).value(0).toMap()["id"].toString(), home + "/stick");
    rest(in);
    CHECK(state(in) == "ready" && in.property("inside").toList().size() == 1);
    CHECK(copies(in).value(0).toMap()["files"].toInt() > 1);

    // A copy with nothing in it is not called one.
    for (const QString &n : QDir(home).entryList(QDir::Dirs | QDir::NoDotAndDotDot))
        QDir(home + u'/' + n).removeRecursively();
    QTemporaryDir second(QStringLiteral("/var/tmp/symbiote-drive-XXXXXX"));
    Backup none;
    none.setPlace(second.path());
    none.begin("long enough");
    rest(none);
    CHECK(state(none) == "readyNothing was copied. This backup is empty");

    struct stat d, f;
    put(home + "/f", "f");
    std::printf("backup: %s\n", ::stat(QFile::encodeName(home).constData(), &d) == 0 && ::stat(QFile::encodeName(home + "/f").constData(), &f) == 0
        && d.st_dev != f.st_dev ? "in a home as on a stick" : "in an ordinary home");
    std::printf(bad ? "backup: %d wrong\n" : "backup: all right\n", bad);
    return bad ? 1 : 0;
}
