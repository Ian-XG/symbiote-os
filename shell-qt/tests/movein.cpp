// What somebody had in Windows, from a made-up one into a made-up home.
#include "../src/daily/MoveIn.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static int bad = 0, tried = 0;
#define CHECK(x) do { ++tried; if (!(x)) { ++bad; std::printf("  line %d: %s\n", __LINE__, #x); } } while (0)

static void put(const QString &path, const QByteArray &what, qint64 when = 1700000000)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(what);
    f.close();
    const timespec t[2] = {{when, 0}, {when, 0}};
    ::utimensat(AT_FDCWD, QFile::encodeName(path).constData(), t, 0);
}
static QByteArray get(const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("?"); }
static void until(const std::function<bool()> &ok, int ms = 20000)
{
    QElapsedTimer t;
    t.start();
    while (!ok() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}
static QVariantMap part(const MoveIn &m, int who, const QString &id)
{
    for (const QVariant &v : m.property("people").toList()[who].toMap()["parts"].toList())
        if (v.toMap()["id"] == id) return v.toMap();
    return {};
}
static int all(const QString &folder) { QProcess p; p.start("find", {folder, "-type", "f"}); p.waitForFinished(); return int(p.readAllStandardOutput().count('\n')); }

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QString home = QDir::homePath();
    QTemporaryDir disk;
    const QString d = disk.path(), ana = d + "/Users/Ana", od = ana + "/OneDrive";
    for (const char *n : {"Public", "Default", "defaultuser0"}) put(d + "/Users/" + n + "/NTUSER.DAT", "x");
    put(d + "/Users/Nobody/notes.txt", "not a person's");
    put(d + "/Users/luis/NTUSER.DAT", "x");
    put(ana + "/NTUSER.DAT", "x");
    put(ana + "/AppData/Local/secret", "x");
    put(ana + "/Documents/cv.docx", "cv");
    put(ana + "/Documents/desktop.ini", "x");
    put(ana + "/Documents/~$cv.docx", "x");
    put(ana + "/Documents/Taxes/2024.xlsx", "taxes");
    put(ana + "/Documents/Taxes/Thumbs.db", "x");
    QFile::link(ana + "/Pictures", ana + "/Documents/My Pictures");
    put(ana + "/Desktop/to do.txt", "milk");
    put(ana + "/Pictures/beach.jpg", QByteArray(5000, 'p'));
    put(ana + "/Downloads/setup.exe", "MZ");
    put(ana + "/Saved Games/one/save.dat", "level 9");
    put(ana + "/source/repo/main.c", "int main;");
    put(ana + "/Favorites/a.url", "x");
    put(ana + "/.ssh/id", "x");
    // OneDrive has taken two of them to itself, in Spanish, and keeps one file to itself.
    put(od + "/Documentos/carta.docx", "querida");
    put(od + "/Documentos/Taxes/2023.xlsx", "older");
    put(od + QString::fromUtf8("/Imágenes/perro.jpg"), "guau");
    put(od + "/Trabajo/plan.pptx", "plan");
    QFile hole(od + "/Trabajo/film.mp4");
    CHECK(hole.open(QIODevice::WriteOnly) && hole.resize(3 << 20));
    hole.close();
    put(ana + "/AppData/Local/Google/Chrome/User Data/Default/Bookmarks", R"({"roots":{"bookmark_bar":{"type":"folder","name":"x","children":[
        {"type":"url","name":"Tom & <Jerry>","url":"https://a.example/?q=1&r=\"2\"","date_added":"13300000000000000"},
        {"type":"folder","name":"Recipes","children":[{"type":"url","name":"","url":"https://b.example/"}]},{"type":"folder","name":"Empty","children":[]}]},
        "other":{"type":"folder","children":[]},"synced":{"type":"folder","children":[]}},"version":1})");
    put(ana + "/AppData/Local/Microsoft/Edge/User Data/Default/Bookmarks", "{ broken");
    const QString ff = ana + "/AppData/Roaming/Mozilla/Firefox/Profiles/ab.default-release";
    QDir().mkpath(ff);
    QProcess sql;
    sql.start("sqlite3", {ff + "/places.sqlite", "CREATE TABLE moz_places(id INTEGER PRIMARY KEY,url TEXT);CREATE TABLE moz_bookmarks(id INTEGER PRIMARY KEY,type INT,fk INT,parent INT,position INT,title TEXT,dateAdded INT,guid TEXT);"
        "INSERT INTO moz_places VALUES(1,'https://c.example/'),(2,'place:sort=8');"
        "INSERT INTO moz_bookmarks VALUES(1,2,NULL,0,0,'',0,'root________'),(2,2,NULL,1,0,'menu',0,'menu________'),(3,2,NULL,1,1,'toolbar',0,'toolbar_____'),(4,2,NULL,1,2,'tags',0,'tags________'),"
        "(5,2,NULL,4,0,'tag',0,'t'),(6,1,1,5,0,NULL,0,'u'),(7,1,1,3,0,'C site',1700000000000000,'v'),(8,1,2,3,1,'Most visited',0,'w');"});
    CHECK(sql.waitForFinished() && sql.exitCode() == 0);
    // What is in this home already: one the same, one not, and a folder of that name.
    put(home + "/Documents/cv.docx", "another cv");
    put(home + "/Pictures/beach.jpg", QByteArray(5000, 'p'));
    put(home + "/Documents/Taxes/mine.txt", "mine");

    MoveIn m;
    m.look({d, "/nowhere"});
    until([&] { return !m.looking(); });
    const QVariantList people = m.property("people").toList();
    CHECK(people.size() == 2 && people[0].toMap()["name"] == "Ana" && people[1].toMap()["name"] == "luis");
    CHECK(people[0].toMap()["marks"] == 3 && people[0].toMap()["browsers"] == "Chrome, Firefox");
    CHECK(part(m, 0, "documents")["files"] == 4 && part(m, 0, "pictures")["files"] == 2 && part(m, 0, "pictures")["bytes"] == 5004);
    CHECK(part(m, 0, "onedrive")["files"] == 1 && part(m, 0, "onedrive")["on"] == true);
    CHECK(part(m, 0, "source")["on"] == false && part(m, 0, "saved games")["on"] == true);
    CHECK(part(m, 0, "favorites").isEmpty() && part(m, 0, "appdata").isEmpty() && part(m, 0, ".ssh").isEmpty() && part(m, 0, "music").isEmpty());

    const QStringList want{"desktop", "documents", "pictures", "downloads", "onedrive", "saved games", "bookmarks"};
    const int before = all(d);
    m.begin(ana, want);
    until([&] { return !m.property("busy").toBool(); });
    QVariantMap r = m.property("result").toMap();
    CHECK(get(home + "/Documents/cv.docx") == "another cv" && get(home + "/Documents/cv (2).docx") == "cv");
    CHECK(get(home + "/Documents/Taxes/2024.xlsx") == "taxes" && get(home + "/Documents/Taxes/2023.xlsx") == "older" && get(home + "/Documents/Taxes/mine.txt") == "mine");
    CHECK(get(home + "/Documents/carta.docx") == "querida" && get(home + "/Pictures/perro.jpg") == "guau" && get(home + "/OneDrive/Trabajo/plan.pptx") == "plan");
    CHECK(get(home + "/Desktop/to do.txt") == "milk" && get(home + "/Saved Games/one/save.dat") == "level 9");
    CHECK(!QFile::exists(home + "/Documents/desktop.ini") && !QFile::exists(home + "/Documents/~$cv.docx") && !QFile::exists(home + "/Documents/Taxes/Thumbs.db")
          && !QFileInfo(home + "/Documents/My Pictures").isSymLink() && !QFile::exists(home + "/source"));
    CHECK(!QFile::exists(home + "/OneDrive/Trabajo/film.mp4") && !QFile::exists(home + "/Pictures/beach (2).jpg"));
    CHECK(r["files"] == 9 && r["same"] == 1 && r["renamed"] == 1 && r["online"] == 1 && r["failed"] == 1 && r["stopped"] == false);
    CHECK(get(r["list"].toString()).contains("film.mp4: it is only in OneDrive"));
    CHECK(QFileInfo(home + "/Documents/Taxes/2024.xlsx").lastModified().toSecsSinceEpoch() == 1700000000);
    const QByteArray page = get(home + "/Documents/Bookmarks from Windows.html");
    CHECK(page.startsWith("<!DOCTYPE NETSCAPE-Bookmark-file-1>") && page.contains("HREF=\"https://a.example/?q=1&amp;r=&quot;2&quot;\" ADD_DATE=\"1655526400\">Tom &amp; &lt;Jerry&gt;</A>"));
    CHECK(page.contains("<H3>Recipes</H3>") && page.contains(">https://b.example/</A>") && !page.contains("Empty") && page.contains(">C site</A>") && !page.contains("place:") && page.count("https://c.example/") == 1);
    CHECK(all(d) == before);

    // Again: nothing twice.
    const int here = all(home);
    m.begin(ana, want);
    until([&] { return !m.property("busy").toBool(); });
    r = m.property("result").toMap();
    CHECK(r["files"] == 0 && r["same"] == 10 && all(home) == here);

    // Stopped: no half files, and the next time goes on from there.
    for (int i = 0; i < 60; ++i) put(ana + QString("/Videos/%1.mp4").arg(i), QByteArray(4 << 20, 'v'));
    m.begin(ana, {"videos"});
    until([&] { return QFile::exists(home + "/Videos/3.mp4") || !m.property("busy").toBool(); });
    m.stop();
    until([&] { return !m.property("busy").toBool(); });
    r = m.property("result").toMap();
    const int some = r["files"].toInt();
    CHECK(r["stopped"] == true && some > 0 && some < 60);
    for (const QFileInfo &f : QDir(home + "/Videos").entryInfoList(QDir::Files | QDir::Hidden)) CHECK(f.size() == 4 << 20);
    m.begin(ana, {"videos"});
    until([&] { return !m.property("busy").toBool(); });
    r = m.property("result").toMap();
    CHECK(r["files"].toInt() == 60 - some && r["same"] == some && QDir(home + "/Videos").entryList(QDir::Files | QDir::Hidden).size() == 60);

    // The folder of one person, by itself.
    m.look({ana});
    until([&] { return !m.looking(); });
    CHECK(m.property("people").toList().size() == 1);

    std::printf("%d checks, %d failed\n", tried, bad);
    return bad ? 1 : 0;
}
