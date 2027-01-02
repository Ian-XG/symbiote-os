// What Survival reckons, against what is known to be so, and its downloads:
// that they go on from where they were and that nothing broken gets a name.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include "../src/daily/Shelf.h"
#include "../src/daily/Survive.h"
#include "serve.h"

static int bad = 0, all = 0;
#define CHECK(x) do { ++all; if (!(x)) { ++bad; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static QByteArray slurp(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
static void put(const QString &p, const QByteArray &d) { QDir().mkpath(QFileInfo(p).path()); QFile f(p); if (f.open(QIODevice::WriteOnly)) f.write(d); }
template<typename F> static bool until(F f, int ms = 15000)
{
    QElapsedTimer t;
    t.start();
    while (!f() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20), QCoreApplication::processEvents();
    return f();
}
/** Within `minutes` of a time of the day, in UTC. */
static bool near(const QVariant &ms, const char *when, double minutes)
{
    return std::abs(ms.toDouble() - double(QDateTime::fromString(QString::fromLatin1(when), Qt::ISODate).toMSecsSinceEpoch())) < minutes * 60000;
}

int main(int argc, char **argv)
{
    qputenv("SYMBIOTE_TESTING", "1");
    QCoreApplication app(argc, argv);
    const QString home = QDir::homePath();
    const auto at = [](const char *t) { return QDateTime::fromString(QString::fromLatin1(t), Qt::ISODate); };

    // ── the sky, against the almanac ───────────────────────────
    QVariantMap k = Survive::sky(51.5, -0.13, at("2024-06-21T12:00:00Z"));
    CHECK(near(k["rise"], "2024-06-21T03:43:00Z", 2) && near(k["set"], "2024-06-21T20:21:00Z", 2));
    CHECK(k["up"].toDouble() > 61 && k["up"].toDouble() < 62.5 && std::abs(k["at"].toDouble() - 180) < 3);
    k = Survive::sky(-33.87, 151.21, at("2024-12-21T00:00:00Z"));      // Sydney: 05:41 and 20:05 there, UTC+11
    CHECK(near(k["rise"], "2024-12-20T18:41:00Z", 2) && near(k["set"], "2024-12-21T09:05:00Z", 2));
    CHECK(k["at"].toDouble() > 60 && k["at"].toDouble() < 110);         // mid-morning, in the east
    k = Survive::sky(19.43, -99.13, at("2024-03-20T12:00:00Z"));       // Mexico City: 06:39 and 18:46, UTC-6
    CHECK(near(k["rise"], "2024-03-20T12:39:00Z", 3) && near(k["set"], "2024-03-21T00:46:00Z", 3));
    k = Survive::sky(69.65, 18.96, at("2024-06-21T00:00:00Z"));        // Tromsø
    CHECK(qIsNaN(k["rise"].toDouble()) && k["up"].toDouble() > 0);
    k = Survive::sky(69.65, 18.96, at("2024-12-21T11:00:00Z"));
    CHECK(qIsNaN(k["rise"].toDouble()) && k["up"].toDouble() < 0 && !qIsNaN(k["dawn"].toDouble()));
    CHECK(Survive::sky(0, 0, at("2024-04-08T18:21:00Z"))["moon"] == "New moon");       // there was an eclipse
    CHECK(Survive::sky(0, 0, at("2025-03-14T06:55:00Z"))["moon"] == "Full moon");      // and there
    CHECK(Survive::sky(0, 0, at("2024-09-11T06:06:00Z"))["moon"] == "First quarter");

    // ── Morse ──────────────────────────────────────────────────
    CHECK(Survive::toMorse("SOS") == "... --- ...");
    CHECK(Survive::toMorse("  help me 2 ") == ".... . .-.. .--. / -- . / ..---");
    CHECK(Survive::toMorse(QString::fromUtf8("café año €")) == "-.-. .- ..-. . / .- --.-- ---");
    CHECK(Survive::fromMorse("... --- .../.... .") == "SOS HE");
    CHECK(Survive::fromMorse(QString::fromUtf8("··· ——— ··· ........")) == "SOS?");
    for (const char *t : {"THE QUICK BROWN FOX 0123456789", "WHERE? HERE, NOW.", "A-B (C) X@Y.Z"}) CHECK(Survive::fromMorse(Survive::toMorse(t)) == t);
    CHECK(Survive::toMorse("").isEmpty() && Survive::beats("").isEmpty());
    const QVariantList b = Survive::beats("... --- ...");
    CHECK(b.size() == 18 && b.mid(0, 7) == (QVariantList{1, 1, 1, 1, 1, 3, 3}));
    const QByteArray wav = Survive::wav({1, 1, 3, 1}, 100, 0);
    CHECK(wav.startsWith("RIFF") && wav.mid(8, 4) == "WAVE" && wav.size() > 44);
    const auto u32 = [&wav](int i) { return quint32(quint8(wav[i])) | quint32(quint8(wav[i + 1])) << 8 | quint32(quint8(wav[i + 2])) << 16 | quint32(quint8(wav[i + 3])) << 24; };
    CHECK(u32(4) == quint32(wav.size() - 8) && u32(40) == quint32(wav.size() - 44));

    // ── the battery ────────────────────────────────────────────
    put(home + "/sys/class/power_supply/BAT0/type", "Battery\n"); put(home + "/sys/class/power_supply/BAT0/status", "Discharging\n"); put(home + "/sys/class/power_supply/BAT0/scope", "System\n");
    put(home + "/sys/class/power_supply/BAT0/energy_now", "25000000\n"); put(home + "/sys/class/power_supply/BAT0/energy_full", "50000000\n"); put(home + "/sys/class/power_supply/BAT0/energy_full_design", "60000000\n"); put(home + "/sys/class/power_supply/BAT0/power_now", "10000000\n");
    put(home + "/sys/class/power_supply/BAT0/capacity", "50\n"); put(home + "/sys/class/power_supply/BAT0/present", "1\n");
    qputenv("SYMBIOTE_SYS", (home + "/sys").toUtf8());
    {
        Survive v;
        v.look();
        const QVariantMap m = v.property("battery").toMap();
        CHECK(m["there"].toBool() && m["percent"].toInt() == 50 && qRound(m["wh"].toDouble()) == 25 && qRound(m["watts"].toDouble()) == 10);
        CHECK(std::abs(m["left"].toDouble() - 150) < 10 && m["health"].toInt() == 83 && !m["mains"].toBool());
    }

    // ── downloads ──────────────────────────────────────────────
    QByteArray book(3000000, 0);
    for (qsizetype i = 0; i < book.size(); ++i) book[i] = char(i * 7 ^ i >> 9);
    const QByteArray sum = QCryptographicHash::hash(book, QCryptographicHash::Sha256).toHex();
    std::atomic<int> cuts{2};
    Serve web([&](const QByteArray &q) {
        if (q.startsWith("GET /sum ")) return Serve::ok(sum + "  book.zim\n");
        if (q.startsWith("GET /wrong ")) return Serve::ok(QByteArray(64, 'a') + "\n");
        if (q.startsWith("GET /none ")) return QByteArray("HTTP/1.1 404 No\r\nContent-Length: 0\r\n\r\n");
        if (q.startsWith("GET /slow ")) return Serve::part(q, book, 400000);
        return Serve::part(q, book, cuts-- > 0 ? 1000000 : -1);
    });
    CHECK(web.port > 0);
    const QString url = QStringLiteral("http://127.0.0.1:%1/").arg(web.port);
    {
        Fetch f;
        QStringList done;
        QObject::connect(&f, &Fetch::done, [&](const QString &id) { done << id; });
        CHECK(!f.add({"x", "http://example.com/a", home + "/a", "", 0}).isEmpty() && !f.add({"x", "file:///etc/passwd", home + "/a", "", 0}).isEmpty());
        CHECK(!f.add({"x", url + "book", home + "/a", "", qint64(1) << 60}).isEmpty());
        // Cut twice, and one waiting behind it.
        CHECK(f.add({"one", url + "book", home + "/d/one", url + "sum", book.size()}).isEmpty() && f.add({"two", url + "book", home + "/d/two", QString::fromLatin1(sum), book.size()}).isEmpty());
        CHECK(f.jobs()["two"].toMap()["state"] == "waiting" && f.busy());
        CHECK(until([&] { return done.size() == 2; }));
        CHECK(slurp(home + "/d/one") == book && slurp(home + "/d/two") == book && f.jobs().isEmpty() && !f.busy());
        CHECK(!QFile::exists(home + "/d/one.part"));
        int ranged = 0;
        for (const QByteArray &q : web.asked()) ranged += q.toLower().contains("range: bytes=1000000-") || q.toLower().contains("range: bytes=2000000-");
        CHECK(ranged == 2);
        // Not what it says it is: gone, and never with its name.
        CHECK(f.add({"bad", url + "book", home + "/d/bad", url + "wrong", book.size()}).isEmpty());
        CHECK(until([&] { return f.jobs()["bad"].toMap()["state"] == "failed"; }));
        CHECK(!QFile::exists(home + "/d/bad") && !QFile::exists(home + "/d/bad.part"));
        CHECK(f.add({"none", url + "none", home + "/d/none", "", 0}).isEmpty() && until([&] { return f.jobs()["none"].toMap()["state"] == "failed"; }));
        CHECK(!QFile::exists(home + "/d/none"));
        // Never whole: what came is kept, and it says so.
        CHECK(f.add({"slow", url + "slow", home + "/d/slow", "", book.size() * 20}).isEmpty());
        CHECK(until([&] { return QFileInfo(home + "/d/slow.part").size() > 300000; }));
        f.stop("slow");
        CHECK(until([&] { return !f.busy(); }));
        CHECK(f.jobs()["slow"].toMap()["state"] == "stopped" && QFile::exists(home + "/d/slow.part"));
        CHECK(f.add({"slow", url + "slow", home + "/d/slow", "", book.size() * 20}).isEmpty());
        CHECK(f.add({"late", url + "book", home + "/d/late", "", 0}).isEmpty());
        f.stop("late", true);
        f.stop("slow", true);
        CHECK(until([&] { return !f.busy(); }) && !QFile::exists(home + "/d/slow.part") && !f.jobs().contains("slow") && !f.jobs().contains("late"));
    }

    // ── the shelf ──────────────────────────────────────────────
    const auto entry = [](const char *id, const char *name, const char *title, const char *href, const char *lang) {
        return QByteArray("<entry><id>") + id + "</id><title>" + title + "</title><updated>2026-10-03T00:00:00Z</updated><summary>About\n  it</summary><language>" + lang
            + "</language><name>" + name + "</name><flavour>maxi</flavour><author><name>Somebody</name></author><publisher><name>Else</name></publisher>"
              "<link rel=\"image\" type=\"image/png\" href=\"/x.png\"/><link type=\"application/x-zim\" href=\"" + href + "\" length=\"4200\"/></entry>";
    };
    const QByteArray feed = "<?xml version=\"1.0\"?><feed xmlns=\"http://www.w3.org/2005/Atom\"><id>feed</id><title>All</title>"
        + entry("3", "wikipedia_en_all", "Wikipedia", "https://download.kiwix.org/zim/w_2026.zim.meta4", "eng") + entry("1", "zimgit-water_en", "Water &amp; wells", "https://download.kiwix.org/zim/water.zim", "eng")
        + entry("2", "zimgit-medicine_en", "Medicine", "https://download.kiwix.org/zim/med.zim", "eng") + entry("4", "sopa_es", "Sopas", "https://download.kiwix.org/zim/sopa.zim", "spa")
        + entry("5", "evil", "Evil", "https://x/..%2f.zim/.zim", "eng") + entry("6", "evil", "Evil", "http://x/a.zim", "eng") + entry("7", "evil", "Evil", "https://x/a.sh", "eng") + "</feed>";
    const QList<Shelf::Book> l = Shelf::parse(feed);
    CHECK(l.size() == 4 && l[0].url == "https://download.kiwix.org/zim/w_2026.zim" && l[0].name == "wikipedia_en_all" && l[0].size == 4200 && l[0].date == "2026-10-03");
    CHECK(l.value(1).title == "Water & wells" && l.value(1).about == "About it");
    CHECK(Shelf::parse("not a feed").isEmpty() && Shelf::parse(feed.left(900)).size() <= 1);
    put(home + "/books.xml", feed);
    qputenv("SYMBIOTE_BOOKS", ("file://" + home + "/books.xml").toUtf8());
    {
        Shelf h;
        CHECK(h.found().isEmpty() && h.since().isEmpty());
        h.ask();
        CHECK(until([&] { return !h.asking(); }) && until([&] { return !h.found().isEmpty(); }));
        const QVariantList few = h.found();
        CHECK(few.size() == 3 && few[0].toMap()["name"] == "zimgit-water_en" && few[1].toMap()["kind"] == "Medicine" && few[2].toMap()["name"] == "wikipedia_en_all");
        h.search("sopa", "");
        CHECK(h.found().size() == 1);
        h.search("sopa", "eng");
        CHECK(h.found().isEmpty());
        put(home + "/from a stick/b.zim", QByteArray::fromHex("5a494d04") + "rest");
        put(home + "/from a stick/c.zim", "#!/bin/sh");
        CHECK(!h.take(home + "/from a stick/c.zim").isEmpty() && h.take(home + "/from a stick/b.zim").isEmpty());
        CHECK(until([&] { return h.mine().size() == 1; }));
        CHECK(!h.take(home + "/from a stick/b.zim").isEmpty());
        CHECK(!h.remove(home + "/from a stick/b.zim").isEmpty() && QFile::exists(home + "/from a stick/b.zim"));
        CHECK(!h.remove(Shelf::folder() + "/../library.xml").isEmpty());
        CHECK(h.remove(Shelf::folder() + "/b.zim").isEmpty() && h.mine().isEmpty());
    }
    // It is remembered for when there is no connection.
    qputenv("SYMBIOTE_BOOKS", "file:///nowhere");
    {
        Shelf h;
        CHECK(h.found().size() == 3 && !h.since().isEmpty());
        h.ask();
        CHECK(until([&] { return !h.asking() && !h.property("error").toString().isEmpty(); }) && h.found().size() == 3);
    }
    // The guides: nothing is said without naming a page where it was read.
    {
        const QString text = QString::fromUtf8(slurp(QStringLiteral("qml/daily/Guides.qml")));
        QSet<QString> known;
        const QRegularExpression source(QStringLiteral("\"([a-z0-9-]+)\": \\[\"[^\"]+\", \"[^\"]+\", \"https://[^\"]+\"\\]")), part(QStringLiteral("\\{ h: \"([^\"]+)\"[^}]*?src: \\[([^\\]]*)\\] \\}"));
        for (auto i = source.globalMatch(text); i.hasNext();) known << i.next().captured(1);
        const QString guides = text.section(QStringLiteral("readonly property var all"), 1).section(QStringLiteral("id: \"computer\""), 0, 0);
        int parts = 0;
        for (auto i = part.globalMatch(guides); i.hasNext(); ++parts) {
            const auto m = i.next();
            const QStringList ids = m.captured(2).remove(u'"').remove(u' ').split(u',', Qt::SkipEmptyParts);
            if (ids.isEmpty() && m.captured(1) != u"With this computer") { ++bad; std::printf("FAILED no source: %s\n", qPrintable(m.captured(1))); }
            for (const QString &id : ids) if (!known.contains(id)) { ++bad; std::printf("FAILED unknown source: %s\n", qPrintable(id)); }
        }
        CHECK(known.size() > 40 && parts > 50);
        CHECK(parts == guides.count(QStringLiteral("{ h: ")));
        for (const QString &id : std::as_const(known)) if (text.count(u'"' + id + u'"') < 2) { ++bad; std::printf("FAILED unused source: %s\n", qPrintable(id)); }
    }
    std::printf("survive: %d checks, %d failed\n", all, bad);
    return bad ? 1 : 0;
}
