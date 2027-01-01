// Archives: made, read, taken out, changed; locked, damaged and with bad names.
#include "../src/daily/Archive.h"

#include <QDir>
#include <QStandardPaths>
#include <unistd.h>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <cstdio>

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const QString &what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", qPrintable(what), qPrintable(got), qPrintable(want));
}
static void yes(bool b, const QString &what) { is(b ? "yes" : "no", "yes", what); }

struct Box {
    Archive a;
    QString done, where, failed, file;
    bool needs = false;
    Box()
    {
        QObject::connect(&a, &Archive::done, [this](const QString &w, const QString &at) { done = w; where = at; });
        QObject::connect(&a, &Archive::failed, [this](const QString &w, bool n) { failed = w; needs = n; });
        QObject::connect(&a, &Archive::ready, [this](const QString &f) { file = f; });
    }
    QString state() { return a.property("state").toString(); }
    void wait() { QElapsedTimer t; for (t.start(); t.elapsed() < 20000;) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); if (a.property("doing").toString().isEmpty() && state() != "reading") return; } }
    void read(const QString &p, const QString &pw = {}) { a.read(p, pw); wait(); }
    void extract(const QStringList &n, const QString &to, const QString &pw = {}) { done = where = failed = {}; needs = false; a.extract(n, to, pw); wait(); }
    void pack(const QStringList &p, const QString &to, const QString &kind, const QString &pw = {}) { done = where = failed = {}; a.pack(p, to, kind, pw); wait(); }
    QString names() { QStringList o; for (const auto &e : a.entries()) o << e.toMap()["name"].toString() + (e.toMap()["dir"].toBool() ? "/" : ""); return o.join(' '); }
};
static void write(const QString &f, const QByteArray &b) { QDir().mkpath(QFileInfo(f).path()); QFile o(f); if (!o.open(QIODevice::WriteOnly)) abort(); o.write(b); }
static QString text(const QString &f) { QFile i(f); return i.open(QIODevice::ReadOnly) ? QString::fromUtf8(i.readAll()) : "(none)"; }
static int hidden(const QString &d) { return QDir(d).entryList({".*"}, QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size(); }
static void sh(const QString &in, const QString &c) { QProcess p; p.setWorkingDirectory(in); p.start("sh", {"-c", c}); p.waitForFinished(); }

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir t;
    const QString in = t.filePath("Trip"), out = t.filePath("out"), one = t.filePath("-odd @name.txt");
    write(in + "/año 1.txt", "uno"); write(in + "/sub/two[1]*.txt", "dos"); write(in + "/sub/deep/3.txt", "tres"); write(one, "odd");
    QFile::link("sub/deep", in + "/link"); QDir().mkpath(in + "/empty");
    write(in + "/run.sh", "#!/bin/sh\n"); QFile::setPermissions(in + "/run.sh", QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);

    QStringList kinds{"zip", "7z", "tar.gz", "tar.xz"};
    if (!QStandardPaths::findExecutable("zstd").isEmpty()) kinds << "tar.zst";
    for (const QString &k : std::as_const(kinds)) {
        Box b;
        const QString f = t.filePath("made." + k), to = out + "/" + k;
        QDir().mkpath(to);
        b.pack({in, one}, f, k);
        is(b.done + b.failed, "Made", k + ": made"); is(QString::number(hidden(t.path())), "0", k + ": nothing left beside it");
        b.read(f);
        is(b.state(), "open", k + ": opens"); is(b.names(), "Trip/ -odd @name.txt", k + ": its top");
        b.a.go("Trip"); is(b.names(), "empty/ sub/ año 1.txt link run.sh", k + ": a folder in it");
        b.a.setSearch("TWO"); is(b.names(), "two[1]*.txt", k + ": looked for"); b.a.setSearch("");
        b.extract({}, to); is(b.done + b.failed, "Extracted", k + ": all of it"); is(b.where, to + "/made", k + ": in a folder of its name");
        is(text(to + "/made/Trip/año 1.txt") + text(to + "/made/Trip/sub/two[1]*.txt") + text(to + "/made/-odd @name.txt"), "unodosodd", k + ": as it was");
        yes(QFileInfo(to + "/made/Trip/link").isSymLink() && QFileInfo(to + "/made/Trip/run.sh").isExecutable() && QFileInfo(to + "/made/Trip/empty").isDir(), k + ": links, programs and empty folders");
        b.extract({}, to); is(b.where.section('/', -1), "made (2)", k + ": again, and nothing is written over");
        b.extract({"Trip/sub/two[1]*.txt", "Trip/sub/deep"}, to); is(text(to + "/two[1]*.txt") + text(to + "/deep/3.txt"), "dostres", k + ": only some");
        is(QDir(to).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).join(' '), "deep made made (2) two[1]*.txt", k + ": and nothing else");
        b.a.look("-odd @name.txt"); b.wait(); is(text(b.file), "odd", k + ": looked at"); yes(!QFileInfo(b.file).isWritable() || !::geteuid(), k + ": not to be changed there");
        const bool may = k == "zip" || k == "7z"; yes(b.a.mayChange() == may, k + ": whether it may be changed");
        if (may) {
            const QString more = t.filePath("more.txt"); write(more, "more"); b.a.add({more}); b.wait(); is(b.done, "Added", k + ": one more"); is(b.names(), "Trip/ -odd @name.txt more.txt", k + ": in it");
            b.a.remove({"Trip/sub", "-odd @name.txt"}); b.wait(); is(b.names(), "Trip/ more.txt", k + ": some less"); b.a.go("Trip"); is(b.names(), "empty/ año 1.txt link run.sh", k + ": and only those");
        }
    }
    for (const QString k : {"zip", "7z"}) {
        Box b;
        const QString f = t.filePath("locked." + k), to = out + "/l" + k;
        QDir().mkpath(to);
        const QString key = k == "zip" ? "s3 cr$t" : "s3 cr€t"; b.pack({in}, f, k, key); is(b.done + b.failed, "Made", k + " locked: made");
        b.read(f);
        if (k == "7z") { is(b.state(), "password", "7z locked: not even the names"); b.read(f, "no"); is(b.state() + b.a.property("why").toString(), "passwordThat is not its password", "7z locked: the wrong one"); b.read(f, "s3 cr€t"); }
        is(b.state(), "open", k + " locked: opens"); yes(b.a.property("locked").toBool(), k + " locked: it says so");
        if (k == "zip") { b.extract({}, to); yes(b.needs, "zip locked: asks"); b.extract({}, to, "no"); yes(b.needs, "zip locked: asks again"); is(QString::number(QDir(to).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot).size()), "0", "zip locked: and leaves nothing"); }
        b.extract({}, to, key); is(text(to + "/Trip/año 1.txt"), "uno", k + " locked: with the password");
        const QString more = t.filePath("more.txt"); write(more, "more"); b.a.add({more}); b.wait(); is(b.done + b.failed, "Added", k + " locked: one more");
        bool all = true; for (const auto &e : b.a.entries()) if (!e.toMap()["dir"].toBool()) all &= e.toMap()["locked"].toBool(); yes(all, k + " locked: that one too");
    }
    {   // what means harm
        sh(t.path(), "mkdir -p x/y; echo bad > evil; cd x/y; tar cPf ../../up.tar ../../evil; cd ../..; ln -s \"$PWD/out\" x/way; tar cf way.tar -C x way; rm x/way; mkdir x/way; echo in > x/way/in; tar rf way.tar -C x way/in; rm evil");
        QDir().mkpath(out + "/h"); Box b;
        b.read(t.filePath("up.tar")); is(b.names(), "evil", "a name that leads out is shown without that"); b.extract({}, out + "/h"); yes(!QFile::exists(out + "/evil") && !QFile::exists(t.filePath("evil")), "and does not get out");
        b.read(t.filePath("way.tar")); b.extract({}, out + "/h"); yes(!QFile::exists(out + "/in"), "nor through a link");
    }
    {   // what is broken
        Box b; QDir().mkpath(out + "/d");
        write(t.filePath("no.zip"), "this is nothing"); b.read(t.filePath("no.zip")); is(b.state(), "failed", "no archive"); yes(!b.a.property("why").toString().isEmpty(), "and why");
        b.read(t.filePath("gone.zip")); is(b.state(), "failed", "not there");
        QByteArray noise(300000, 0); for (auto &c : noise) c = char(rand()); write(t.filePath("n/first"), "first"); write(t.filePath("n/z"), noise);
        b.pack({t.filePath("n")}, t.filePath("n.tar.gz"), "tar.gz"); QFile::resize(t.filePath("n.tar.gz"), 150000);
        b.read(t.filePath("n.tar.gz")); is(b.state(), "open", "half of one can be looked into"); yes(!b.failed.isEmpty(), "and it says that it is half");
        b.extract({}, out + "/d"); yes(b.failed.contains("The rest of it"), "what there is comes out"); yes(QDir(out + "/d/n").exists(), "and is there");
        b.pack({t.filePath("nothing")}, t.filePath("q.zip"), "zip"); yes(!b.failed.isEmpty() && !QFile::exists(t.filePath("q.zip")), "of what is not there none is made");
    }
    {
        Box b; QDir().mkpath(out + "/w"); QFile::link("../../etc", t.filePath("n/far")); b.pack({t.filePath("n")}, t.filePath("far.zip"), "zip"); b.read(t.filePath("far.zip")); b.extract({}, out + "/w");
        yes(b.failed.contains("lead out") && QFile::exists(out + "/w/n/first") && !QFileInfo(out + "/w/n/far").isSymLink(), "a link that leads out stays behind, and the rest comes");
        b.pack({in}, t.filePath("eur.zip"), "zip", "€"); yes(b.failed.contains("7z takes any"), "a password that a zip cannot have");
    }
    {   // stopped half way
        Box b; QByteArray noise(40000000, 0); for (qsizetype i = 0; i < noise.size(); i += 7) noise[i] = char(rand()); write(t.filePath("big"), noise);
        b.a.pack({t.filePath("big")}, t.filePath("big.7z"), "7z", {}); for (int i = 0; i < 20; ++i) QCoreApplication::processEvents(QEventLoop::AllEvents, 10); b.a.stop();
        yes(!QFile::exists(t.filePath("big.7z")), "stopped, there is none"); is(QString::number(hidden(t.path())), "0", "nor half of one");
        sh(t.path(), "gzip -k more.txt"); b.read(t.filePath("more.txt.gz")); is(b.names(), "more.txt", "one file, squeezed");
    }
    is(Archive::stem("a.b.tar.gz") + Archive::stem("x.zip") + Archive::stem(".rc") + Archive::nameFor({"/a/Some Trip", "/a/c"}), "a.bx.rca", "names");
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
