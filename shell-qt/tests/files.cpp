/* What Files does to files, tried on real ones. Built with -DSYMBIOTE_TESTING=ON.
   A second folder on another file system may be given, for moving across. */
#include "../src/apps/FileWork.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cstdio>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

static int bad = 0, tried = 0;
#define CHECK(x) do { ++tried; if (!(x)) { ++bad; std::printf("FAILED line %d: %s\n", __LINE__, #x); } } while (0)

static void put(const QString &p, const QByteArray &b)
{
    QDir().mkpath(QFileInfo(p).path());
    QFile f(p);
    if (!f.open(QIODevice::WriteOnly) || f.write(b) != b.size())
        std::printf("could not write %s\n", qPrintable(p)), ++bad;
}
static QByteArray get(const QString &p)
{
    QFile f(p);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<none>");
}
static bool link(const char *to, const QString &at) { return ::symlink(to, QFile::encodeName(at).constData()) == 0; }
static int leftovers(const QString &dir)
{
    return int(QDir(dir).entryList({QStringLiteral(".symbiote-*")}, QDir::AllEntries | QDir::Hidden | QDir::System).size());
}

static void wait(FileWork &w)
{
    QElapsedTimer t;
    t.start();
    while (w.busy() && t.elapsed() < 20000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

static void suite(const QString &a, const QString &b)
{
    using J = FileJob;
    QDir().mkpath(a);
    QDir().mkpath(b);

    // a tree with everything awkward in it
    put(a + "/t/x.txt", "ex");
    put(a + "/t/sub/ñandú 100%.txt", "bird");
    put(a + "/t/sub/run.sh", "#!/bin/sh");
    ::chmod(QFile::encodeName(a + "/t/sub/run.sh").constData(), 04755);
    const QString outside = a + "/outside";
    put(outside + "/keep", "kept");
    CHECK(link(QFile::encodeName(outside).constData(), a + "/t/way-out"));
    CHECK(link("nowhere", a + "/t/broken"));
    QDir().mkpath(a + "/t/empty");
    {
        J j(J::Copy, {a + "/t"}, b);
        j.run();
        CHECK(j.errors.isEmpty());
        CHECK(get(b + "/t/sub/ñandú 100%.txt") == "bird");
        CHECK(QFileInfo(b + "/t/way-out").isSymLink() && QFile::symLinkTarget(b + "/t/way-out") == outside);
        CHECK(QFileInfo(b + "/t/broken").isSymLink());
        CHECK(QFileInfo(b + "/t/empty").isDir());
        struct stat st;
        CHECK(::stat(QFile::encodeName(b + "/t/sub/run.sh").constData(), &st) == 0 && (st.st_mode & 07777) == 0755);
        CHECK(QFileInfo(a + "/t/x.txt").lastModified() == QFileInfo(b + "/t/x.txt").lastModified());
        CHECK(leftovers(b + "/t") == 0);
    }
    // again, each way of answering
    put(a + "/t/x.txt", "new");
    { J j(J::Copy, {a + "/t/x.txt"}, b + "/t", J::Skip); j.run(); CHECK(get(b + "/t/x.txt") == "ex"); }
    { J j(J::Copy, {a + "/t/x.txt"}, b + "/t", J::KeepBoth); j.run();
      CHECK(get(b + "/t/x.txt") == "ex" && get(b + "/t/x (2).txt") == "new"); }
    { J j(J::Copy, {a + "/t/x.txt"}, b + "/t", J::Replace); j.run(); CHECK(get(b + "/t/x.txt") == "new"); }
    // a folder over a folder joins them, and keeps what only the old one had
    put(b + "/t/only-here", "stay");
    put(a + "/t/x.txt", "newer");
    { J j(J::Copy, {a + "/t"}, b, J::Replace); j.run();
      CHECK(get(b + "/t/only-here") == "stay" && get(b + "/t/x.txt") == "newer" && j.errors.isEmpty()); }
    // pasted where it is
    { J j(J::Copy, {a + "/t/x.txt"}, a + "/t", J::Replace); j.run();
      CHECK(get(a + "/t/x (2).txt") == "newer" && get(a + "/t/x.txt") == "newer"); }
    // into itself, straight and through a link
    { J j(J::Copy, {a + "/t"}, a + "/t/sub"); j.run(); CHECK(j.failed == 1 && !J::there(a + "/t/sub/t")); }
    link(QFile::encodeName(a + "/t/sub").constData(), a + "/way-in");
    { J j(J::Move, {a + "/t"}, a + "/way-in"); j.run(); CHECK(j.failed == 1 && get(a + "/t/x.txt") == "newer"); }
    // a file where a folder is, and the other way about
    put(b + "/clash/in", "1");
    put(a + "/clash", "file");
    { J j(J::Copy, {a + "/clash"}, b, J::Replace); j.run(); CHECK(j.failed == 1 && get(b + "/clash/in") == "1"); }
    { J j(J::Move, {b + "/clash"}, a, J::Replace); j.run(); CHECK(j.failed == 1 && get(a + "/clash") == "file" && get(b + "/clash/in") == "1"); }
    // a pipe must neither hang nor be copied
    ::mkfifo(QFile::encodeName(a + "/pipe").constData(), 0600);
    { J j(J::Copy, {a + "/pipe"}, b); j.run(); CHECK(j.failed == 1 && !J::there(b + "/pipe")); }

    // moving
    put(a + "/m/deep/f", "move me");
    { J j(J::Move, {a + "/m"}, b); j.run();
      CHECK(j.errors.isEmpty() && get(b + "/m/deep/f") == "move me" && !J::there(a + "/m")); }
    put(a + "/m/deep/f", "second");
    put(a + "/m/deep/g", "gee");
    { J j(J::Move, {a + "/m"}, b, J::Replace); j.run();
      CHECK(get(b + "/m/deep/f") == "second" && get(b + "/m/deep/g") == "gee" && !J::there(a + "/m")); }
    put(a + "/m2", "x");
    put(b + "/m2", "y");
    { J j(J::Move, {a + "/m2"}, b, J::KeepBoth); j.run();
      CHECK(get(b + "/m2") == "y" && get(b + "/m2 (2)") == "x" && !J::there(a + "/m2")); }
    // moving a link moves the link
    link(QFile::encodeName(b + "/m").constData(), a + "/ln");
    { J j(J::Move, {a + "/ln"}, b); j.run();
      CHECK(QFileInfo(b + "/ln").isSymLink() && !J::there(a + "/ln") && get(b + "/m/deep/g") == "gee"); }
    // two names for one file
    put(a + "/one", "1");
    CHECK(::link(QFile::encodeName(a + "/one").constData(), QFile::encodeName(a + "/two").constData()) == 0);
    { J j(J::Copy, {a + "/one"}, a + "/hl"); QDir().mkpath(a + "/hl");
      CHECK(::link(QFile::encodeName(a + "/one").constData(), QFile::encodeName(a + "/hl/one").constData()) == 0);
      J k(J::Copy, {a + "/one"}, a + "/hl", J::Replace); k.run(); CHECK(get(a + "/hl/one") == "1" && get(a + "/one") == "1"); }

    // stopped half way: neither a half file nor a lost one
    put(a + "/big", QByteArray(180 << 20, 'b'));
    put(b + "/big", "the old one");
    for (const auto kind : {J::Copy, J::Move}) {
        J j(kind, {a + "/big"}, b, J::Replace);
        std::thread t([&] { j.run(); });
        while (j.done == 0 && j.moved.isEmpty() && kind == J::Copy) std::this_thread::yield();
        j.stop = true;
        t.join();
        if (kind == J::Copy)
            CHECK(get(b + "/big") == "the old one");
        CHECK(QFileInfo(a + "/big").size() == (180 << 20) || QFileInfo(b + "/big").size() == (180 << 20));
        CHECK(leftovers(b) == 0);
    }

    // deleting
    link(QFile::encodeName(b + "/m").constData(), b + "/t/into-m");
    ::chmod(QFile::encodeName(b + "/t/sub").constData(), 0500);
    { J j(J::Erase, {b + "/t"}); j.run();
      CHECK(j.errors.isEmpty() && !J::there(b + "/t") && get(b + "/m/deep/g") == "gee" && get(outside + "/keep") == "kept"); }
    // Only asked. Trying it would find a mistake here by losing the machine.
    CHECK(!J::precious("/").isEmpty() && !J::precious(QDir::homePath() + "/").isEmpty()
          && !J::precious("/proc").isEmpty() && J::precious(b + "/m").isEmpty());

    // the trash, there and back
    put(a + "/bin me.tar.gz", "rubbish");
    J t(J::Trash, {a + "/bin me.tar.gz"});
    t.run();
    CHECK(t.moved.size() == 1 && !J::there(a + "/bin me.tar.gz"));
    if (t.moved.size() == 1) {
        const QString in = t.moved[0].second;
        CHECK(J::origin(in) == a + "/bin me.tar.gz");
        CHECK(J::trashes().contains(QFileInfo(QFileInfo(in).path()).path()));
        put(a + "/bin me.tar.gz", "a new one");
        J r(J::Restore, {in});
        r.run();
        CHECK(get(a + "/bin me.tar.gz") == "a new one" && get(a + "/bin me (2).tar.gz") == "rubbish");
        CHECK(J::origin(in).isEmpty());
    }

    // the queue, and undoing
    FileWork w;
    put(a + "/u/1", "1");
    put(a + "/u/2", "2");
    QDir().mkpath(b + "/to");
    put(b + "/to/2", "taken");
    w.move({a + "/u/1", a + "/u/2"}, b + "/to", "both");
    wait(w);
    CHECK(get(b + "/to/1") == "1" && get(b + "/to/2 (2)") == "2" && !w.undoText().isEmpty());
    w.undo();
    wait(w);
    CHECK(get(a + "/u/1") == "1" && get(b + "/to/2") == "taken" && !J::there(b + "/to/1"));
    CHECK(get(a + "/u/2") == "2" || get(a + "/u/2 (2)") == "2");
    w.trash({a + "/u/1"});
    wait(w);
    CHECK(!J::there(a + "/u/1"));
    w.undo();
    wait(w);
    CHECK(get(a + "/u/1") == "1");
    CHECK(w.rename(a + "/u/1", "2/3") != "" && w.rename(a + "/u/1", "..") != "" && w.rename(a + "/u/1", " ") != "");
    put(a + "/u/9", "nine");
    CHECK(w.rename(a + "/u/1", "9") != "" && get(a + "/u/9") == "nine");
    CHECK(w.rename(a + "/u/1", "-rf ~") == "" && get(a + "/u/-rf ~") == "1");
    w.undo();
    CHECK(get(a + "/u/1") == "1");
    CHECK(w.makeFolder(a + "/u", "9") != "" && w.makeFolder(a + "/u", "dir") == "" && w.makeFile(a + "/u", "dir") != "");
}

int main(int argc, char **argv)
{
    if (::geteuid() == 0) {
        std::printf("Not as root: this deletes things for a living.\n");
        return 2;
    }
    QTemporaryDir home, one;
    qputenv("HOME", home.path().toLocal8Bit());
    qunsetenv("XDG_DATA_HOME");
    QCoreApplication app(argc, argv);
    suite(one.path() + "/a", one.path() + "/b");
    if (argc > 1) {
        QTemporaryDir other(QString::fromLocal8Bit(argv[1]) + "/sym-XXXXXX");
        suite(one.path() + "/c", other.path() + "/d");
    }
    std::printf("%d checks, %d failed\n", tried, bad);
    return bad ? 1 : 0;
}
