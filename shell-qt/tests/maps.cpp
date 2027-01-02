// Maps: the files against what their plan says, and bringing a piece of a
// made-up world from a server that hangs up half way.
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QSet>

#include "../src/daily/Gps.h"
#include "../src/daily/MapView.h"
#include "../src/daily/Maps.h"
#include "serve.h"

using namespace Tiles;
static int bad = 0, all = 0;
#define CHECK(x) do { ++all; if (!(x)) { ++bad; std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

static QByteArray slurp(const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
static void put(const QString &p, const QByteArray &d) { QDir().mkpath(QFileInfo(p).path()); QFile f(p); if (f.open(QIODevice::WriteOnly)) f.write(d); }
template<typename F> static bool until(F f, int ms = 20000)
{
    QElapsedTimer t;
    t.start();
    while (!f() && t.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents | QEventLoop::WaitForMoreEvents, 20), QCoreApplication::processEvents();
    return f();
}

// ── a tile, written by hand ────────────────────────────────────
static QByteArray num(quint64 v) { QByteArray o; for (; v > 127; v >>= 7) o += char(v | 128); return o += char(v); }
static QByteArray part(int field, const QByteArray &d) { return num(quint64(field) << 3 | 2) + num(quint64(d.size())) + d; }
static quint64 zig(qint64 v) { return quint64(v) << 1 ^ quint64(v >> 63); }
struct Thing { int type; QList<QPoint> points; QList<std::pair<QByteArray, QByteArray>> tags; };
static QByteArray layer(const QByteArray &name, const QList<Thing> &l)
{
    QList<QByteArray> keys, values;
    QByteArray o = part(1, name);
    for (const Thing &t : l) {
        QByteArray tags, shape;
        for (const auto &[k, v] : t.tags) {
            if (!keys.contains(k)) keys << k;
            if (!values.contains(v)) values << v;
            tags += num(quint64(keys.indexOf(k))) + num(quint64(values.indexOf(v)));
        }
        QPoint at;
        for (qsizetype i = 0; i < t.points.size(); ++i) {
            if (i == 0) shape += num(1 << 3 | 1);
            if (i == 1) shape += num(quint64(t.points.size() - 1) << 3 | 2);
            shape += num(zig(t.points[i].x() - at.x())) + num(zig(t.points[i].y() - at.y()));
            at = t.points[i];
        }
        if (t.type == 3) shape += num(1 << 3 | 7);
        o += part(2, part(2, tags) + num(3 << 3) + num(quint64(t.type)) + part(4, shape));
    }
    for (const QByteArray &k : std::as_const(keys)) o += part(3, k);
    // A name as text, and a number as one that may be less than nothing
    for (const QByteArray &v : std::as_const(values)) o += part(4, v.startsWith('#') ? num(6 << 3) + num(zig(v.mid(1).toLongLong())) : part(1, v));
    return part(3, o + num(5 << 3) + num(4096) + num(15 << 3) + num(2));
}

template<typename F> static bool anybody(const QList<QByteArray> &l, F f) { return std::any_of(l.cbegin(), l.cend(), f); }

int main(int argc, char **argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    qputenv("SYMBIOTE_TESTING", "1");
    qputenv("no_proxy", "127.0.0.1");
    QGuiApplication app(argc, argv);

    // ── the numbers of the tiles, as in the plan of PMTiles ────
    CHECK(idOf(0, 0, 0) == 0 && idOf(1, 0, 0) == 1 && idOf(1, 0, 1) == 2 && idOf(1, 1, 1) == 3 && idOf(1, 1, 0) == 4 && idOf(2, 0, 0) == 5 && idOf(12, 3423, 1763) == 19078479);
    auto *dice = QRandomGenerator::global();
    bool same = true;
    for (int i = 0; i < 3000; ++i) {
        const int z = dice->bounded(0, 21);
        const quint32 x = dice->generate() & ((1u << z) - 1), y = dice->generate() & ((1u << z) - 1);
        int z2; quint32 x2, y2;
        ofId(idOf(z, x, y), z2, x2, y2);
        same = same && z == z2 && x == x2 && y == y2;
    }
    CHECK(same);

    // ── the tiles of an area, against one by one ───────────────
    const QRectF area(QPointF(-10.2, 35.9), QPointF(3.4, 44.1));
    for (int z : {0, 1, 5, 7, 9}) {
        const QList<Span> l = inside(area, z);
        const QPointF a = toWorld(-10.2, 44.1), b = toWorld(3.4, 35.9);
        quint64 in = 0, should = 0;
        bool right = true;
        for (const Span &s : l) in += s.second - s.first;
        for (int x = int(a.x() * (1 << z)); x <= int(b.x() * (1 << z)); ++x) for (int y = int(a.y() * (1 << z)); y <= int(b.y() * (1 << z)); ++y) {
            ++should;
            const quint64 id = idOf(z, quint32(x), quint32(y));
            right = right && std::any_of(l.cbegin(), l.cend(), [id](const Span &s) { return id >= s.first && id < s.second; });
        }
        CHECK(in == should && right);
    }
    CHECK(joined({{5, 7}, {1, 3}, {3, 4}, {6, 9}}) == QList<Span>({{1, 4}, {5, 9}}));

    // ── on the ground ──────────────────────────────────────────
    CHECK(std::abs(metres(-0.1276, 51.5072, 2.3522, 48.8566) - 343600) < 800);       // London to Paris
    CHECK(std::abs(metres(0, 0, 0, 90) - 10007557) < 10);
    CHECK(std::abs(bearing(0, 0, 10, 0) - 90) < 1e-9 && bearing(0, 0, 0, 10) == 0 && std::abs(bearing(0, 10, 0, 0) - 180) < 1e-9);
    const QPointF back = fromWorld(toWorld(-99.13, 19.43));
    CHECK(std::abs(back.x() + 99.13) < 1e-9 && std::abs(back.y() - 19.43) < 1e-9);

    // ── gzip and directories ───────────────────────────────────
    const QByteArray some = QByteArray("what is here ").repeated(4000);
    CHECK(open(close(some), 2) == some && open(close(some), 2, 1000).isEmpty() && open(close(some).chopped(9), 2).isEmpty() && open(QByteArray("no"), 2).isEmpty() && open(some, 7).isEmpty());
    QList<Entry> many;
    for (quint64 i = 0, at = 0; i < 60000; ++i) { const quint32 len = quint32(dice->bounded(1, 90000)); many << Entry{i * 3 + 7, quint32(i % 50 ? 1 : 2), len, i % 17 ? at : 5}; at += len; }
    QByteArray root, leaves;
    directories(many, root, leaves);
    CHECK(root.size() <= 16384 - 127 && !leaves.isEmpty());
    QList<Entry> up, down;
    CHECK(directory(root, 2, up) && !up.first().run);
    bool found = true;
    for (int i = 0; i < 400; ++i) {
        const Entry &e = many[dice->bounded(0, int(many.size()))];
        const Entry *u = find(up, e.id);
        found = found && u && directory(leaves.mid(qsizetype(u->offset), u->length), 2, down);
        const Entry *d = found ? find(down, e.id + e.run - 1) : nullptr;
        found = found && d && d->offset == e.offset && d->length == e.length && !find(down, e.id + 2);
    }
    CHECK(found);
    CHECK(!directory("rubbish", 2, down) && !directory(close(num(9999999)), 2, down) && !directory(close(num(2) + num(5) + num(0)), 2, down));
    Header h;
    h.west = -103.6; h.south = 20.45; h.east = -103.1; h.north = 20.9; h.to = 15; h.rootLength = 9; h.data = 1234567890123;
    Header k;
    CHECK(k.read(h.write()) && k.west == h.west && k.north == h.north && k.data == h.data && k.to == 15);
    CHECK(!k.read(h.write().replace(7, 1, "\x02")) && !k.read("PMTiles") && !k.read(QByteArray(127, '\xff')));

    // ── a tile ─────────────────────────────────────────────────
    const auto tile = [](const QByteArray &town) {
        return layer("earth", {{3, {{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}}, {{"kind", "earth"}}}})
            + layer("water", {{3, {{0, 0}, {900, 0}, {0, 900}}, {{"kind", "water"}}}})
            + layer("roads", {{2, {{-50, 2000}, {2000, 2000}, {4150, 2000}}, {{"kind", "highway"}, {"kind_detail", "motorway"}, {"name", "Avenida de " + town}, {"shield_text", "54"}, {"min_zoom", "#3"}}}})
            + layer("places", {{1, {{2048, 2048}}, {{"kind", "locality"}, {"kind_detail", "city"}, {"name", town}, {"name:en", "City of " + town}, {"min_zoom", "#1"}, {"population_rank", "#12"}}}})
            + layer("pois", {{1, {{1000, 3000}}, {{"kind", "drinking_water"}, {"min_zoom", "#15"}}}, {1, {{3000, 3000}}, {{"kind", "bench"}}}, {1, {{3000, 1000}}, {{"kind", "hospital"}, {"name", "Hospital Ángel"}}}})
            + layer("something", {{1, {{1, 1}}, {{"kind", "x"}}}});
    };
    Tile t;
    const QByteArray one = tile("Ñuñoa");
    CHECK(decode(one, t) && t.all.size() == 7);
    CHECK(t.all[2].layer == Roads && t.all[2].from == 3 && t.all[2].ref == "54" && t.all[2].points.size() == 3 && t.all[0].points.size() == 5 && t.all[3].width == 12);
    CHECK(t.all[3].name == QString::fromUtf8("Ñuñoa") && t.all[3].points == QList<QPointF>{QPointF(0.5, 0.5)});
    Tile words;
    CHECK(decode(one, words, true) && words.all.size() == 4);
    // Broken ones do no harm, whatever they say.
    for (int i = 0; i < 4000; ++i) {
        QByteArray b = one;
        for (int n = dice->bounded(1, 6); n--;) b[dice->bounded(0, int(b.size()))] = char(dice->generate());
        Tile x;
        decode(i % 3 ? b : b.left(dice->bounded(0, int(b.size()))), x);
        if (i % 40) continue;
        QList<Entry> e;
        directory(b, 1, e);
    }

    // ── a small world ──────────────────────────────────────────
    const QString home = QDir::homePath(), made = home + "/world.pmtiles";
    QHash<quint64, QByteArray> what;
    {
        QList<Entry> l;
        QByteArray body;
        const QList<Span> here = joined(inside(QRectF(QPointF(-4, 40), QPointF(-3, 41)), 15).mid(0, 900) + inside(QRectF(QPointF(-4, 40), QPointF(-3, 41)), 14).mid(0, 200));
        for (quint64 id = 0; id < 1365; ++id) {
            // Two pieces of sea that are the same one, and a hole
            if (id == 600 || id == 601) { if (id == 600) { l << Entry{600, 2, l[3].length, l[3].offset}; } what[id] = what[3]; continue; }
            if (id == 700) continue;
            const QByteArray d = close(tile("T" + QByteArray::number(id)) + QByteArray());
            l << Entry{id, 1, quint32(d.size()), quint64(body.size())};
            what[id] = d;
            body += d;
        }
        for (const Span &s : here) for (quint64 id = s.first; id < s.second; ++id) {
            const QByteArray d = close(tile("Calle " + QByteArray::number(id % 97)));
            l << Entry{id, 1, quint32(d.size()), quint64(body.size())};
            what[id] = d;
            body += d;
        }
        // In leaves, as the real one
        QByteArray dirs;
        QList<Entry> top;
        for (qsizetype i = 0; i < l.size(); i += 300) { const QByteArray d = directory(l.mid(i, 300)); top << Entry{l[i].id, 0, quint32(d.size()), quint64(dirs.size())}; dirs += d; }
        const QByteArray r = directory(top);
        Header w;
        w.rootLength = quint64(r.size()); w.meta = 127 + w.rootLength; w.leaves = w.meta; w.leavesLength = quint64(dirs.size()); w.data = std::max<quint64>(16384, w.leaves + w.leavesLength); w.dataLength = quint64(body.size()); w.to = 15;
        QByteArray file = w.write() + r + dirs;
        file.resize(qsizetype(w.data), '\0');
        put(made, file + body);
    }
    const QByteArray world = slurp(made);
    std::atomic<int> mode{0}, cuts{0};
    Serve s([&](const QByteArray &q) -> QByteArray {
        if (q.startsWith("GET /list")) return Serve::ok(R"([{"key":"20200101.pmtiles","version":"3.9.0"},{"key":"20260101.pmtiles","version":"4.1.0"},{"key":"20270101.pmtiles","version":"4.2.0"},{"key":"20280101.pmtiles","version":"5.0.0"},{"key":"../x","version":"4.0.0"}])");
        if (!q.startsWith("GET /20270101.pmtiles ")) return "HTTP/1.1 404 No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        if (mode == 1) return Serve::ok(world);                                                 // knows nothing of pieces
        if (mode == 2) return "HTTP/1.1 404 No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        if (mode == 3 && cuts++ < 2) return Serve::part(q, world, 700);                            // hangs up
        return Serve::part(q, world);
    });
    const QByteArray at = "http://127.0.0.1:" + QByteArray::number(s.port);
    qputenv("SYMBIOTE_MAPS", at);
    qputenv("SYMBIOTE_MAPS_LIST", at + "/list");

    const auto get = [](const QObject &o, const char *n) { return o.property(n).toMap(); };
    {
        Maps m;
        CHECK(m.property("mine").toList().isEmpty() && !m.get("x", 15).isEmpty());
        m.ask(-4, 40, -3, 41);
        CHECK(until([&] { return !get(m, "plan")["asking"].toBool(); }));
        const QVariantMap plan = get(m, "plan");
        CHECK(plan["error"].toString().isEmpty() && plan["most"] == 15 && plan["date"] == "2027-01-01" && plan["sizes"].toList().size() == 10);
        CHECK(!anybody(s.asked(), [](const QByteArray &q) { return q.startsWith("GET /2028") || q.startsWith("GET /2020"); }));

        // Hung up twice on the way: it goes on from there by itself.
        mode = 3;
        QString said;
        QObject::connect(&m, &Maps::said, [&](const QString &w) { said = w; });
        CHECK(m.get("  Mi  Ñandú ", 15).isEmpty() && !m.get("other", 15).isEmpty());
        CHECK(until([&] { return get(m, "job").isEmpty(); }) && said == QString::fromUtf8("Mi Ñandú is here"));
        CHECK(cuts >= 2);
        const QVariantList mine = m.property("mine").toList();
        CHECK(mine.size() == 1);
        const QVariantMap one = mine.value(0).toMap();
        CHECK(one["title"] == QString::fromUtf8("Mi Ñandú") && one["to"] == 15 && one["date"] == "2027-01-01" && one["west"].toDouble() == -4 && one["north"].toDouble() == 41);
        CHECK(QFileInfo(one["file"].toString()).fileName() == QString::fromUtf8("mi-ñandú.pmtiles"));
        CHECK(QDir(Maps::folder()).entryList(QDir::Files | QDir::Hidden).size() == 3);

        // Every tile of the area is the world's, and there is no other.
        File f(one["file"].toString());
        CHECK(f.good());
        QList<Span> should;
        for (int z = 0; z <= 15; ++z) should += inside(QRectF(QPointF(-4, 40), QPointF(-3, 41)), z);
        int had = 0;
        bool right = true;
        for (const Span &p : joined(should)) for (quint64 id = p.first; id < p.second; ++id) {
            bool has = false;
            const QByteArray d = f.raw(id, &has);
            right = right && has == what.contains(id) && d == what.value(id);
            had += has;
        }
        CHECK(right && had > 1000);
        quint64 seen = 0;
        CHECK(f.walk([&](const Entry &e) { seen += e.run; return true; }) && seen == quint64(had) && f.header().addressed == seen);
        CHECK(QJsonDocument::fromJson(f.meta()).object()["attribution"].toString().contains("OpenStreetMap"));

        // ── what is in it ──────────────────────────────────────
        const auto names = [&] { QStringList l; for (const QVariant &v : m.property("found").toList()) l << v.toMap()["name"].toString(); return l; };
        const auto looked = [&] { return until([&] { return !m.property("looking").toBool(); }); };
        m.find("calle 12", -3.5, 40.5);
        CHECK(looked() && names().value(0) == "Calle 12");
        m.find("city of cal", -3.5, 40.5);
        CHECK(looked() && names().value(0).startsWith("Calle"));
        m.find("hospital angel", -3.5, 40.5);
        CHECK(looked() && names().value(0) == QString::fromUtf8("Hospital Ángel"));
        m.find("alle 12", -3.5, 40.5);      // not from the middle of a word
        CHECK(looked() && names().isEmpty());
        m.near("water", -3.9, 40.5);
        CHECK(looked() && names().value(0).isEmpty() && m.property("found").toList().size() > 5 && m.property("found").toList()[0].toMap()["kind"] == "drinking water");
        double last = 0;
        bool sorted = true;
        for (const QVariant &v : m.property("found").toList()) { sorted = sorted && v.toMap()["away"].toDouble() >= last; last = v.toMap()["away"].toDouble(); }
        CHECK(sorted);
        m.find("40.41, -3.70", -3.5, 40.5);
        CHECK(names().size() == 1 && m.property("found").toList()[0].toMap()["lon"].toDouble() == -3.7);

        // ── drawn ──────────────────────────────────────────────
        MapView::Job j;
        j.atlas = std::make_shared<Atlas>(m.property("files").toStringList(), QString());
        j.centre = toWorld(-3.9, 40.9);
        j.w = 640; j.h = 420; j.ink = Qt::black; j.paper = Qt::white;
        for (double z : {0.0, 3.4, 8.0, 14.5, 18.2}) {
            j.zoom = z;
            const MapView::Frame d = MapView::draw(j);
            CHECK(d.image.size() == QSize(640, 420));
            bool ink = false;
            for (int i = 0; i < 640 * 420 && !ink; ++i) ink = qGray(d.image.pixel(i % 640, i / 640)) < 250;
            CHECK(ink);
            CHECK(z > 3 || d.labels.size() > 0);
        }
        // A copy of it, from elsewhere
        QFile::copy(one["file"].toString(), home + "/stick.pmtiles");
        CHECK(m.rename(one["file"].toString(), "Other").isEmpty() && m.property("mine").toList()[0].toMap()["title"] == "Other");
        CHECK(!m.remove("/etc/passwd").isEmpty() && m.remove(one["file"].toString()).isEmpty());
        CHECK(QDir(Maps::folder()).entryList(QDir::Files | QDir::Hidden).isEmpty());
        CHECK(!m.take(home + "/nothing.pmtiles").isEmpty() && m.take(home + "/stick.pmtiles").isEmpty());
        QStringList added;
        QObject::connect(&m, &Maps::added, &m, [&](const QString &f) { added << f; });
        CHECK(until([&] { return added.size() == 1; }) && m.property("mine").toList().size() == 1 && m.property("mine").toList()[0].toMap()["file"] == added[0]);
        CHECK(m.remove(m.property("files").toStringList()[0]).isEmpty());
        // One with a broken piece is not taken.
        QByteArray broken = slurp(home + "/stick.pmtiles");
        for (qsizetype i = broken.size() - 3000; i < broken.size() - 2900; ++i) broken[i] = char(~broken[i]);
        put(home + "/broken.pmtiles", broken);
        CHECK(m.take(home + "/broken.pmtiles").isEmpty() && until([&] { return get(m, "job")["state"] == "failed"; }) && m.property("mine").toList().isEmpty());
        m.throwAway();
        CHECK(get(m, "job").isEmpty());

        // ── a server that sends everything, and one where it is gone ──
        m.ask(-4, 40, -3, 41);
        CHECK(until([&] { return get(m, "plan").contains("sizes"); }));
        mode = 1;
        CHECK(m.get("a", 14).isEmpty() && until([&] { return get(m, "job")["state"] == "failed"; }) && get(m, "job")["error"].toString().contains("pieces"));
        mode = 2;
        m.goOn();
        CHECK(get(m, "job")["state"] == "coming" && until([&] { return get(m, "job")["state"] == "failed"; }) && get(m, "job")["error"].toString().contains("new one"));
    }
    {
        // Another day it is still there, and goes on.
        Maps m;
        CHECK(get(m, "job")["state"] == "stopped" && get(m, "job")["title"] == "a");
        mode = 0;
        m.goOn();
        CHECK(until([&] { return m.property("mine").toList().size() == 1; }) && m.property("mine").toList()[0].toMap()["to"] == 14);

        // ── looked at without having it ────────────────────────
        CHECK(m.live().isEmpty());
        m.look(true);
        CHECK(until([&] { return !m.live().isEmpty(); }));
        int came = 0;
        QObject::connect(&m, &Maps::came, [&] { ++came; });
        int z = 5; quint32 x = 0, y = 0;
        ofId(700, z, x, y);
        m.want({QVariantMap{{"z", 2}, {"x", 1}, {"y", 1}}, QVariantMap{{"z", z}, {"x", x}, {"y", y}}, QVariantMap{{"z", 99}, {"x", 1}, {"y", 1}}, QVariantMap{{"z", 2}, {"x", 77}, {"y", 1}}});
        CHECK(until([&] { return came > 0; }));
        CHECK(slurp(m.live() + Atlas::liveName(2, 1, 1)) == what[idOf(2, 1, 1)] && QFile::exists(m.live() + Atlas::liveName(z, x, y)) && slurp(m.live() + Atlas::liveName(z, x, y)).isEmpty());
        CHECK(QDir(m.live()).entryList(QDir::Files).size() == 2);
        Atlas a({}, m.live());
        bool exact = false;
        z = 4; x = 5; y = 6;
        CHECK(a.get(z, x, y, &exact) && z == 2 && !exact);
        const QString live = m.live();
        m.look(false);
        CHECK(!QFile::exists(live) && m.live().isEmpty());

        // ── pins ───────────────────────────────────────────────
        m.pin(" The  well ", -3.5, 40.25);
        m.pin("", 10, -20);
        CHECK(m.property("pins").toList().size() == 2 && m.property("pins").toList()[0].toMap()["name"] == "The well");
        m.namePin(m.property("pins").toList()[1].toMap()["id"].toString(), "<b>&");
        CHECK(m.writeGpx(home + "/p.gpx").isEmpty() && slurp(home + "/p.gpx").contains("&lt;b&gt;&amp;"));
        m.unpin(m.property("pins").toList()[0].toMap()["id"].toString());
        CHECK(m.readGpx(home + "/p.gpx").isEmpty());
        put(home + "/no.gpx", "<gpx><wpt lat=\"91\" lon=\"0\"><name>x</name></wpt>");
        CHECK(!m.readGpx(home + "/no.gpx").isEmpty());
    }
    Maps m;
    const QVariantList pins = m.property("pins").toList();
    CHECK(pins.size() == 3 && pins[0].toMap()["name"] == "<b>&" && pins[1].toMap()["lat"].toDouble() == 40.25 && pins[1].toMap()["lon"].toDouble() == -3.5);

    // ── what is written by hand ────────────────────────────────
    const auto c = [](const char *w, double lat, double lon) { const QVariantMap r = Maps::coordinates(QString::fromUtf8(w)); return !r.isEmpty() && std::abs(r["lat"].toDouble() - lat) < 1e-4 && std::abs(r["lon"].toDouble() - lon) < 1e-4; };
    CHECK(c("20.67, -103.35", 20.67, -103.35) && c("20.67 -103.35", 20.67, -103.35) && c("20°40'12\"N 103°21'00\"W", 20.67, -103.35) && c("N 20.5, W 103.5", 20.5, -103.5) && c("33.9° S, 18.4° E", -33.9, 18.4));
    for (const char *w : {"calle 5", "12 34", "91.0, 10", "5 de mayo", "10.5", "", "1.0, 181.0"}) CHECK(Maps::coordinates(QString::fromUtf8(w)).isEmpty());
    CHECK(Maps::fold(QString::fromUtf8("  Güímar, L'Hospitalet—Nº 5 ")) == "guimar lhospitalet no 5");

    // ── a receiver ─────────────────────────────────────────────
    const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t n = sizeof a;
    CHECK(!bind(fd, reinterpret_cast<sockaddr *>(&a), n) && !listen(fd, 2) && !getsockname(fd, reinterpret_cast<sockaddr *>(&a), &n));
    qputenv("SYMBIOTE_GPSD", QByteArray::number(ntohs(a.sin_port)));
    Gps g;
    g.setOn(true);
    int peer;
    do peer = accept4(fd, nullptr, nullptr, SOCK_CLOEXEC); while (peer < 0 && errno == EINTR);
    char b[200] = {};
    CHECK(read(peer, b, sizeof b - 1) > 0 && QByteArray(b).startsWith("?WATCH={"));
    const auto tell = [&](const QByteArray &d) { return write(peer, d.constData(), size_t(d.size())) == d.size(); };
    CHECK(tell("{\"class\":\"VERSION\"}\n{\"class\":\"DEVICES\",\"devices\":[]}\n") && until([&] { return g.property("word").toString().startsWith("No receiver"); }));
    CHECK(tell("{\"class\":\"TPV\",\"mode\":1}\n{\"class\":\"TPV\",\"mode\":3,\"lat\":20.5,") && until([&] { return g.property("word").toString().startsWith("Waiting"); }));
    CHECK(tell("\"lon\":-103.25,\"eph\":7.5}\n") && until([&] { return get(g, "at")["lat"] == 20.5; }) && get(g, "at")["lon"] == -103.25 && get(g, "at")["error"] == 7.5 && g.property("word").toString().isEmpty());
    close(peer);
    CHECK(until([&] { return get(g, "at").isEmpty() && !g.property("word").toString().isEmpty(); }));
    close(fd);
    g.setOn(false);

    std::printf("maps: %d checks, %d failed\n", all, bad);
    return bad ? 1 : 0;
}
