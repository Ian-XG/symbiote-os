// What somebody had in Windows and on a Mac, from a made-up one into a made-up home.
#include "../src/daily/MoveIn.h"
#include "../src/daily/Plist.h"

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

    // A Mac, with its system on one volume and its people on another.
    const QByteArray marks = QByteArray::fromHex(
        "62706c6973743030d60102030405060728291c2a2b584368696c6472656e555469746c655756657273696f6e5f100f576562426f6f6b6d61726b547970655464617461547768656ea4080b1e21d20204"
        "090a57486973746f72795f1014576562426f6f6b6d61726b5479706550726f7879d30102040c1d1ca20d15d30e0f041013145d55524944696374696f6e6172795955524c537472696e67d11112557469"
        "746c656e004100f1006f0073002000260020006400ed00610073002065e5672c5f101268747470733a2f2f612e6578616d706c652f5f1013576562426f6f6b6d61726b547970654c656166d301020416"
        "1b1ca117d30e0f04181a14d111195f101478787878787878787878787878787878787878785f101268747470733a2f2f622e6578616d706c652f57526563657461735f1013576562426f6f6b6d61726b"
        "547970654c6973745c426f6f6b6d61726b73426172d30102041f201ca05d426f6f6b6d61726b734d656e75d301020422271ca123d30e0f04242614d11125554c617465725f101268747470733a2f2f63"
        "2e6578616d706c652f5f1015636f6d2e6170706c652e52656164696e674c69737450100343616263233ff800000000000000080015001e0024002c003e00430048004d0052005a00710078007b008200"
        "90009a009d00a300c000d500eb00f200f400fb00fe0115012a013201480155015c015d016b01720174017b017e0184019901b101b201b401b80000000000000201000000000000002c00000000000000"
        "0000000000000001c1");
    const QString mac = d + "/symbiote-mac/sdz2", eva = mac + "/Macintosh HD - Data/Users/eva";
    put(mac + "/Macintosh HD/System/x", "x");
    for (const char *n : {"Shared", "Guest"}) put(mac + "/Macintosh HD - Data/Users/" + n + "/Library/x", "x");
    put(eva + "/Library/Safari/Bookmarks.plist", marks);
    put(eva + "/Library/Application Support/Google/Chrome/Default/Bookmarks", R"({"roots":{"bookmark_bar":{"type":"folder","children":[{"type":"url","name":"D","url":"https://d.example/"}]}}})");
    put(eva + "/Library/Mobile Documents/com~apple~CloudDocs/Viaje/plan.txt", "plan");
    put(eva + "/Library/Mobile Documents/com~apple~CloudDocs/Documents/nube.txt", "nube");
    put(eva + "/Library/Mobile Documents/com~apple~CloudDocs/.lejos.pdf.icloud", "x");
    put(eva + "/Library/Mobile Documents/com~apple~Pages/Documents/novela.pages", "PK");
    put(eva + "/Documents/hola.txt", "hola");
    put(eva + "/Documents/.DS_Store", "x");
    put(eva + "/Documents/._hola.txt", "x");
    put(eva + "/Documents/vacio.bin", QByteArray(9000, '\0'));
    put(eva + "/Movies/peli.mov", "peli");
    put(eva + "/Public/Drop Box/x", "x");
    put(eva + "/Pictures/perro.png", "png");
    put(eva + "/Pictures/Photos Library.photoslibrary/originals/A/A1.heic", "foto");
    put(eva + "/Pictures/Photos Library.photoslibrary/resources/derivatives/A1.jpeg", "small");
    m.look({mac});
    until([&] { return !m.looking(); });
    CHECK(m.property("people").toList().size() == 1);
    const QVariantMap her = m.property("people").toList().value(0).toMap();
    CHECK(her["name"] == "eva" && her["mac"] == true && her["marks"] == 4 && her["browsers"] == "Safari, Chrome");
    CHECK(part(m, 0, "documents")["files"] == 3 && part(m, 0, "videos")["files"] == 1 && part(m, 0, "photos")["files"] == 1 && part(m, 0, "pictures")["files"] == 1);
    CHECK(part(m, 0, "icloud drive")["files"] == 1 && part(m, 0, "icloud pages")["files"] == 1 && part(m, 0, "library").isEmpty() && part(m, 0, "public").isEmpty());
    m.begin(eva, {"documents", "pictures", "photos", "videos", "icloud drive", "icloud pages", "bookmarks"});
    until([&] { return !m.property("busy").toBool(); });
    r = m.property("result").toMap();
    CHECK(get(home + "/Documents/hola.txt") == "hola" && get(home + "/Documents/nube.txt") == "nube" && get(home + "/Videos/peli.mov") == "peli" && get(home + "/Pictures/perro.png") == "png");
    CHECK(get(home + "/Pictures/Photos library/A/A1.heic") == "foto" && !QFile::exists(home + "/Pictures/Photos Library.photoslibrary"));
    CHECK(get(home + "/iCloud Drive/Viaje/plan.txt") == "plan" && get(home + "/iCloud Drive/Pages/novela.pages") == "PK");
    CHECK(!QFile::exists(home + "/Documents/.DS_Store") && !QFile::exists(home + "/Documents/._hola.txt") && !QFile::exists(home + "/Documents/vacio.bin"));
    CHECK(r["mac"] == true && r["online"] == 2 && r["failed"] == 2 && get(r["list"].toString()).contains("vacio.bin: it is only in iCloud"));
    const QByteArray safari = get(home + "/Documents/Bookmarks from the Mac.html");
    CHECK(safari.contains(QByteArray("<A HREF=\"https://a.example/\">Años &amp; días 日本</A>")) && safari.contains("<H3>Recetas</H3>") && safari.contains("<H3>Reading list</H3>") && safari.contains("https://d.example/") && !safari.contains("History"));
    // A list that is broken is nothing, or less: never a crash.
    const QVariantMap list = readPlist(marks).toMap();
    CHECK(list["Version"] == 3 && list["when"] == 1.5 && list["data"] == QByteArray("abc"));
    for (int i = 0; i < 5000; ++i) {
        QByteArray b = marks;
        if (i % 5 == 0) b.truncate(i % b.size());
        for (int k = 0; k < 4; ++k) if (!b.isEmpty()) b[(k % 2 ? b.size() - 1 - (i * 7 + k) % qMin<qsizetype>(60, b.size()) : (i * 7919 + k * 104729) % b.size())] = char(i * 31 + k * 57);
        readPlist(b);
    }

    std::printf("%d checks, %d failed\n", tried, bad);
    return bad ? 1 : 0;
}
