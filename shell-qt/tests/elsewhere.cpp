// Folders of other computers. What is typed, as an address; and with "try
// ADDRESS USER PASSWORD" a server that is really there, which the tests that
// run by themselves do not have.
#include "../src/apps/Elsewhere.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QTimer>
#include <cstdio>

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", what, qPrintable(got), qPrintable(want));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc > 4) {
        Elsewhere e;
        int words = 0;
        QString path;
        const auto wait = [&](int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms && path.isEmpty()) app.processEvents(QEventLoop::AllEvents, 20); };
        QObject::connect(&e, &Elsewhere::asked, [&](const QVariantMap &m) { QStringList l; for (auto i = m.begin(); i != m.end(); ++i) l << i.key() + "=" + i.value().toString(); printf("asked %s\n", qPrintable(l.join(" | "))); const QString domain = m.value("domain").toString(); ++words;
            // A person takes their time.
            QTimer::singleShot(700, &e, [&, domain] { if (words > 2) return e.cancel(); e.answer(argv[3], domain, words == 1 ? "wrong" : argv[4], false); }); });
        QObject::connect(&e, &Elsewhere::questioned, [&](const QString &t, const QStringList &c) { printf("question %s [%s]\n", qPrintable(t.simplified()), qPrintable(c.join(", "))); e.choose(0); });
        QObject::connect(&e, &Elsewhere::failed, [&](const QString &w) { printf("failed: %s\n", qPrintable(w)); path = "-"; });
        QObject::connect(&e, &Elsewhere::shares, [&](const QString &h, const QVariantList &l) { for (const QVariant &v : l) printf("%s has %s at %s\n", qPrintable(h), qPrintable(v.toMap()["t"].toString()), qPrintable(v.toMap()["uri"].toString())); e.connectTo(l.last().toMap()["uri"].toString()); });
        QObject::connect(&e, &Elsewhere::opened, [&](const QString &p) { path = p; });
        QObject::connect(&e, &Elsewhere::closed, [&](const QString &p) { printf("closed %s\n", qPrintable(p)); });
        wait(600);
        e.connectTo(argv[2]);
        wait(20000);
        printf("at %s: %s\n", qPrintable(path), qPrintable(QDir(path).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).mid(0, 6).join(", ")));
        path.clear(); wait(400);
        for (const QVariant &v : e.list()) { const auto m = v.toMap(); printf("list: %s | %s | %s | open %d saved %d\n", qPrintable(m["id"].toString()), qPrintable(m["t"].toString()), qPrintable(m["path"].toString()), m["open"].toBool(), m["saved"].toBool()); if (m["open"].toBool()) e.close(m["id"].toString()); }
        wait(1500);
        for (const QVariant &v : e.list()) { const auto m = v.toMap(); printf("then: %s | open %d\n", qPrintable(m["t"].toString()), m["open"].toBool()); e.forget(m["id"].toString()); }
        printf("left: %d\n", int(e.list().size()));
        return 0;
    }
    const QList<std::pair<const char *, const char *>> typed{
        {"\\\\nas\\photos", "smb://nas/photos"}, {"//nas/photos/2024", "smb://nas/photos/2024"}, {"nas", "smb://nas/"}, {" nas/photos ", "smb://nas/photos"}, {"192.168.1.20", "smb://192.168.1.20/"}, {"\\\\PC\\My files", "smb://pc/My%20files"},
        {"me@host:/srv/x", "sftp://me@host/srv/x"}, {"host:/srv", "sftp://host/srv"}, {"me@host:", "sftp://me@host/"}, {"ssh://me@host", "sftp://me@host/"}, {"SFTP://host/a", "sftp://host/a"}, {"sftp://host:2222/a", "sftp://host:2222/a"},
        {"https://cloud.example/remote.php/dav", "davs://cloud.example/remote.php/dav"}, {"cifs://nas/a", "smb://nas/a"}, {"smb://me:secret@nas/a", "smb://me@nas/a"}, {"ftp://host", "ftp://host/"},
        {"", ""}, {"C:\\Users", ""}, {"c:/x", ""}, {"/home/me", ""}, {"~/x", ""}, {"file:///etc", ""}, {"javascript://x", ""}, {"smb://", ""}, {"a\nb", ""}, {"two words", ""}};
    for (const auto &[in, out] : typed) is(Elsewhere::tidy(in), out, in);
    is(Elsewhere::nameOf("smb://nas/photos/2024"), "photos on nas", "a name"); is(Elsewhere::nameOf("sftp://me@host/"), "host", "of a whole one"); is(Elsewhere::nameOf("sftp://me@host/srv/x"), "x on host", "of a folder in one"); is(Elsewhere::nameOf("smb://pc/My%20files"), "My files on pc", "with a space");
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
