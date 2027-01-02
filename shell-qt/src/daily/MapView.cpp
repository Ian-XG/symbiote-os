#include "MapView.h"

#include "../PixelIcons.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGRectangleNode>
#include <QSGRendererInterface>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <atomic>
#include <functional>
#include <thread>

using namespace Tiles;
static constexpr double SIDE = 512;             // of a tile, at its own zoom
static constexpr int AROUND = 170;              // what is drawn beyond the window
static constexpr double MOST = 19;

static double between(double v, double a, double b) { return std::clamp((v - a) / (b - a), 0.0, 1.0); }

// ── how things look ────────────────────────────────────────────
enum Class { Path, Rail, Ferry, Small, Major, High, Classes };
static Class classOf(const Feature &f)
{
    if (f.kind == "highway") return High;
    if (f.kind == "major_road") return Major;
    if (f.kind == "path") return Path;
    if (f.kind == "rail" || f.kind == "aerialway" || f.kind == "aeroway") return Rail;
    if (f.kind == "ferry") return Ferry;
    return Small;
}
static double widthOf(Class c, double z)
{
    const double by = std::pow(1.5, z - 15);
    switch (c) {
    case High: return std::max(z < 8 ? 0.9 : 1.6, 6.5 * by);
    case Major: return std::max(0.8, 4.2 * by);
    case Small: return std::max(0.6, 2.2 * by);
    case Path: return std::max(0.7, 0.9 * std::pow(1.3, z - 15));
    default: return 1;
    }
}

struct Piece { std::shared_ptr<const Tile> tile; double x = 0, y = 0, side = 0; QRect clip; QRectF seen; };

static void paint(QPainter &p, const QList<Piece> &all, const MapView::Job &j, const QRectF &part)
{
    const auto ink = [&](double a) { QColor c = j.ink; c.setAlphaF(float(a)); return c; };
    const double z = j.zoom;
    const QColor water = ink(0.12);
    p.setRenderHint(QPainter::Antialiasing);
    const auto each = [&](Layer layer, const std::function<void(const Piece &, const Feature &)> &go) {
        for (const Piece &t : all) {
            if (!part.intersects(t.clip)) continue;
            bool set = false;
            for (const Feature &f : t.tile->all) {
                if (f.layer != layer) continue;
                const QRectF b(t.x + f.box.x() * t.side - 12, t.y + f.box.y() * t.side - 12, f.box.width() * t.side + 24, f.box.height() * t.side + 24);
                if (!b.intersects(part) || !b.intersects(t.clip)) continue;
                if (!set) { p.setClipRect(t.clip); set = true; }
                go(t, f);
            }
        }
    };
    const auto path = [](const Piece &t, const Feature &f) {
        QPainterPath o;
        o.setFillRule(Qt::OddEvenFill);
        for (qsizetype i = 0; i < f.starts.size(); ++i) {
            const int from = f.starts[i], to = i + 1 < f.starts.size() ? f.starts[i + 1] : int(f.points.size());
            QPointF last(1e9, 1e9);
            for (int k = from; k < to; ++k) {
                const QPointF q(t.x + f.points[k].x() * t.side, t.y + f.points[k].y() * t.side);
                if (k == from) o.moveTo(q);
                // What is closer than a third of a point is not seen.
                else if (k + 1 == to || std::abs(q.x() - last.x()) + std::abs(q.y() - last.y()) > 0.35) o.lineTo(q);
                else continue;
                last = q;
            }
        }
        return o;
    };
    const auto fill = [&](const Piece &t, const Feature &f, const QBrush &b) { if (f.type == 3) p.fillPath(path(t, f), b); };
    const auto line = [&](const Piece &t, const Feature &f, const QPen &pen) { if (f.type != 1) p.strokePath(path(t, f), pen); };

    // The sea is under everything, and the land is paper again.
    p.setClipRect(part);
    p.fillRect(part, j.paper);
    p.fillRect(part, water);
    each(Earth, [&](const Piece &t, const Feature &f) { fill(t, f, j.paper); });
    if (z < 9) each(Cover, [&](const Piece &t, const Feature &f) { if (f.kind == "forest") fill(t, f, ink(0.035 * (1 - between(z, 7, 9)))); });
    each(Use, [&](const Piece &t, const Feature &f) {
        static const QSet<QByteArray> green = {"park", "wood", "forest", "garden", "nature_reserve", "national_park", "golf_course", "cemetery", "protected_area", "grassland", "scrub", "orchard", "village_green", "recreation_ground", "pitch"};
        static const QSet<QByteArray> house = {"hospital", "school", "university", "college", "aerodrome", "airfield", "military", "industrial"};
        if (green.contains(f.kind)) fill(t, f, ink(z < 8 ? 0.02 : 0.045));
        else if (house.contains(f.kind) && z > 11) fill(t, f, ink(f.kind == "hospital" ? 0.1 : 0.025));
    });
    each(Water, [&](const Piece &t, const Feature &f) {
        if (f.type == 3) { const QPainterPath o = path(t, f); p.fillPath(o, j.paper); p.fillPath(o, water); }
        else line(t, f, QPen(water, f.kind == "river" ? std::max(1.0, 2.5 * std::pow(1.4, z - 14)) : std::max(0.7, std::pow(1.4, z - 15)), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    });
    if (z >= 13.5) {
        const double a = between(z, 13.5, 15.5);
        each(Buildings, [&](const Piece &t, const Feature &f) {
            const QPainterPath o = path(t, f);
            p.fillPath(o, ink(0.05 * a));
            if (z > 15.5) p.strokePath(o, QPen(ink(0.16 * between(z, 15.5, 16.5)), 0.8));
        });
    }
    for (int c = Path; c < Classes; ++c) {
        if ((c == Path && z < 14) || (c == Small && z < 11.5) || (c == Rail && z < 9)) continue;
        const double w = widthOf(Class(c), z);
        // From near, a street is a band with its edges, where its name fits.
        const bool band = w > 6 && (c == Small || c == Major || c == High);
        for (int pass = band ? 0 : 1; pass < 2; ++pass)
            each(Roads, [&](const Piece &t, const Feature &f) {
                if (classOf(f) != c) return;
                const double thin = f.detail == "service" || f.detail.endsWith("_link") ? 0.6 : 1;
                QPen pen(Qt::black, w * thin, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                if (c == Path) { pen.setColor(ink(0.4)); pen.setCapStyle(Qt::FlatCap); pen.setDashPattern({3, 2}); }
                else if (c == Rail) { pen.setColor(ink(0.45)); pen.setWidthF(f.detail == "subway" ? 1 : 1.3); if (f.tunnel || f.detail == "subway") { pen.setCapStyle(Qt::FlatCap); pen.setDashPattern({4, 3}); } }
                else if (c == Ferry) { pen.setColor(ink(0.35)); pen.setCapStyle(Qt::FlatCap); pen.setDashPattern({2, 4}); }
                else if (band && !pass) { pen.setColor(ink(c == Small ? 0.22 : 0.9)); pen.setWidthF(w * thin + (c == Small ? 1.4 : 2)); }
                else if (band) pen.setColor(c == Small ? j.paper : j.paper);
                else pen.setColor(ink(c == High ? (z < 7 ? 0.4 : 0.92) : c == Major ? (z < 9 ? 0.35 : 0.3 + 0.5 * between(z, 9, 13)) : 0.2 + 0.1 * between(z, 13, 15)));
                if (band && f.tunnel && !pass) { pen.setCapStyle(Qt::FlatCap); pen.setDashPattern({1.2, 0.8}); }
                line(t, f, pen);
            });
    }
    each(Bounds, [&](const Piece &t, const Feature &f) {
        const bool country = f.kind == "country";
        if (!country && f.kind != "region" && z < 11) return;
        QPen pen(ink(country ? 0.6 : 0.28), country ? 1.4 : 0.9, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin);
        pen.setDashPattern(country ? QList<qreal>{5, 2.5, 1, 2.5} : QList<qreal>{3, 3});
        line(t, f, pen);
    });
}

// ── names ──────────────────────────────────────────────────────
static const char *iconOf(const QByteArray &k)
{
    static const QHash<QByteArray, const char *> l = {{"hospital", "cross"}, {"clinic", "cross"}, {"doctors", "cross"}, {"ambulance_station", "cross"}, {"pharmacy", "cross"}, {"drinking_water", "water"}, {"water_point", "water"},
        {"spring", "water"}, {"fuel", "fuel"}, {"police", "shield"}, {"fire_station", "flame"}, {"shelter", "home"}, {"assembly_point", "flag"}, {"phone", "phone"}, {"emergency_phone", "phone"}};
    return l.value(k, nullptr);
}

struct Word {
    QString text;
    QByteArray kind;
    QPointF at;
    double size = 11, angle = 0, strong = 1, order = 0;
    int weight = QFont::Normal;
    bool capitals = false, dot = false, slant = false, shield = false;
    const char *icon = nullptr;
    int counts = 0;
};

static void words(QPainter &p, const QList<Piece> &all, const MapView::Job &j, MapView::Frame &out)
{
    const double z = j.zoom;
    const QRectF whole(0, 0, j.w, j.h);
    QList<Word> l;
    const auto world = [&](const QPointF &s) { const double k = SIDE * std::pow(2.0, z); return QPointF(j.centre.x() + (s.x() - j.w / 2.0) / k, j.centre.y() + (s.y() - j.h / 2.0) / k); };
    for (const Piece &t : all) for (const Feature &f : t.tile->all) {
        if (f.name.isEmpty() && f.ref.isEmpty() && !(f.layer == Pois && iconOf(f.kind))) continue;
        Word w;
        w.text = f.name;
        w.kind = f.layer == Places && !f.detail.isEmpty() ? f.detail : f.layer == Roads ? QByteArray("street") : f.kind;
        if (f.type == 1) {
            const QPointF &q = f.points.first();
            if (q.x() < t.seen.left() || q.x() >= t.seen.right() || q.y() < t.seen.top() || q.y() >= t.seen.bottom()) continue;
            w.at = QPointF(t.x + q.x() * t.side, t.y + q.y() * t.side);
            if (!whole.contains(w.at)) continue;
        }
        if (f.layer == Places && f.type == 1) {
            w.counts = f.width + (f.kind == "country" ? 200 : f.kind == "region" ? 150 : f.kind == "locality" ? 100 : 0);
            if (f.kind == "locality" && !w.text.isEmpty()) out.towns << MapView::Label{w.text, w.kind, world(w.at), QRectF(w.at, QSizeF(1, 1)), f.width};
            if (f.from > z + 1.2) continue;
            w.order = f.from * 10 - f.width;
            if (f.kind == "country") { if (z > 7) continue; w.capitals = true; w.size = 10.5; w.weight = QFont::Medium; w.order -= 100; }
            else if (f.kind == "region") { if (z < 3.6 || z > 9) continue; w.capitals = true; w.size = 9; w.strong = 0.55; }
            else if (f.kind == "locality") { w.size = std::clamp(9.5 + f.width * 0.3 + between(z, 6, 13) * 2, 10.5, 19.0); w.weight = f.width > 10 ? QFont::Medium : QFont::Normal; w.dot = z < 9; }
            else { if (z < 12.3) continue; w.size = 10; w.capitals = true; w.strong = 0.55; w.order += 60; }
        } else if (f.layer == Pois && f.type == 1) {
            static const QSet<QByteArray> little = {"tree", "crossing", "traffic_signals", "bench", "artwork", "bus_stop", "bicycle_parking", "recycling", "waste_basket", "street_lamp", "gate", "bollard", "parking_entrance", "vending_machine", "post_box", "atm"};
            w.icon = iconOf(f.kind);
            if (z < (w.icon ? 13.2 : 15.2) || f.from > z + 2 || (little.contains(f.kind) && z < 17.5)) continue;
            if (w.icon && f.kind != "hospital" && z < 14.6) continue;
            w.size = 10;
            w.strong = 0.8;
            w.dot = true;
            w.order = 300 + f.from * 4 - (w.icon ? 90 : 0) - (f.kind == "hospital" ? 40 : 0);
        } else if (f.layer == Water && f.type != 3) {
            if (f.type == 2 && z < 12) continue;
            if (f.from > z + 1 || (f.kind == "fountain" && z < 17)) continue;
            w.slant = true;
            w.size = f.kind == "ocean" ? 13 : f.kind == "sea" ? 11.5 : 10.5;
            w.strong = 0.5;
            w.order = 120 + f.from * 5;
        } else if (f.layer != Roads) continue;
        if (f.type == 2) {
            const Class c = classOf(f);
            if (f.layer == Roads) {
                if (c == Rail || c == Ferry) continue;
                w.order = 200 - c * 12;
                w.size = z > 16.5 ? 11 : 10;
                w.strong = c == Small || c == Path ? 0.7 : 0.9;
            }
            const bool named = !w.text.isEmpty() && (f.layer == Water || z >= (c == High || c == Major ? 13.2 : c == Small ? 14.7 : 16));
            // The longest straight enough piece of it.
            QFont font(j.face);
            font.setPixelSize(int(std::round(w.size)));
            const double need = named ? QFontMetricsF(font).horizontalAdvance(w.text) + 8 : 0;
            double best = 0, angle = 0;
            QPointF where, middle(1e9, 1e9);
            for (qsizetype i = 0; i < f.starts.size(); ++i) {
                const int from = f.starts[i], to = i + 1 < f.starts.size() ? f.starts[i + 1] : int(f.points.size());
                QPointF a, last;
                double turned = 0, bend = 0;
                for (int k = from; k < to; ++k) {
                    const QPointF q(t.x + f.points[k].x() * t.side, t.y + f.points[k].y() * t.side);
                    if (k == from) { a = last = q; continue; }
                    const double d = std::atan2(q.y() - last.y(), q.x() - last.x());
                    if (k > from + 1) bend += std::abs(std::remainder(d - turned, 2 * M_PI));
                    turned = d;
                    if (bend > 0.45) { a = last; bend = 0; }
                    last = q;
                    const double len = std::hypot(q.x() - a.x(), q.y() - a.y());
                    const QPointF m = (a + q) / 2;
                    if (len > best && whole.contains(m) && t.clip.contains(m.toPoint())) { best = len; angle = std::atan2(q.y() - a.y(), q.x() - a.x()); where = m; }
                    if (middle.x() > 1e8 && whole.contains(q) && t.clip.contains(q.toPoint())) middle = q;
                }
            }
            if (!f.ref.isEmpty() && (c == High || c == Major) && f.layer == Roads && z >= (c == High ? 7.5 : 11) && middle.x() < 1e8) {
                Word s = w;
                s.text = f.ref;
                s.shield = true;
                s.size = 9;
                s.at = best > 0 ? where : middle;
                s.order = 150 - c * 5;
                l << s;
            }
            if (!named || best < need) continue;
            w.at = where;
            w.angle = angle;
            if (std::cos(w.angle) < 0) w.angle += M_PI;
        } else if (f.type != 1) continue;
        l << w;
    }
    std::stable_sort(l.begin(), l.end(), [](const Word &a, const Word &b) { return a.order < b.order; });

    // One after another, each where the ones before left room.
    QList<QRectF> taken;
    QHash<QString, QList<QPointF>> said;
    p.setClipRect(whole);
    p.setRenderHint(QPainter::Antialiasing);
    for (const Word &w : std::as_const(l)) {
        if (taken.size() > 420) break;
        const double apart = w.shield ? 220 : w.angle != 0 || w.kind == "street" ? 260 : w.slant ? 300 : 60;
        QList<QPointF> &had = said[w.text + (w.shield ? QStringLiteral("#") : QString())];
        if (!w.text.isEmpty() && std::any_of(had.cbegin(), had.cend(), [&](const QPointF &h) { return std::hypot(h.x() - w.at.x(), h.y() - w.at.y()) < apart; })) continue;
        QFont f(j.face);
        f.setPixelSize(int(std::round(w.size)));
        f.setWeight(QFont::Weight(w.weight));
        f.setItalic(w.slant);
        QStringList lines{w.capitals ? w.text.toUpper() : w.text};
        if (w.capitals) f.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
        const QFontMetricsF m(f);
        // Long ones in two lines
        if (w.angle == 0 && !w.shield && w.text.size() > 18) {
            const qsizetype half = w.text.size() / 2, a = lines[0].lastIndexOf(u' ', half), b = lines[0].indexOf(u' ', half), cut = a < 0 ? b : b < 0 ? a : half - a < b - half ? a : b;
            if (cut > 0) lines = {lines[0].left(cut), lines[0].mid(cut + 1)};
        }
        double wide = 0;
        for (const QString &t : std::as_const(lines)) wide = std::max(wide, m.horizontalAdvance(t));
        const double high = m.height() * double(lines.size()) * 0.95;
        const bool beside = w.dot || w.icon;
        const double mark = w.icon ? 15 : w.dot ? 5 : 0;
        QRectF box;
        if (w.angle != 0 && !w.shield) {
            const double c = std::abs(std::cos(w.angle)), q = std::abs(std::sin(w.angle));
            box = QRectF(w.at.x() - (wide * c + high * q) / 2, w.at.y() - (wide * q + high * c) / 2, wide * c + high * q, wide * q + high * c);
        } else if (beside) box = QRectF(w.at.x() - mark / 2, w.at.y() - std::max(high, mark) / 2, mark + (w.text.isEmpty() ? 0 : 4 + wide), std::max(high, mark));
        else box = QRectF(w.at.x() - wide / 2, w.at.y() - high / 2, wide, high);
        const QRectF room = box.adjusted(-5, -3, 5, 3);
        if (!whole.contains(box) && !w.icon) continue;
        if (std::any_of(taken.cbegin(), taken.cend(), [&](const QRectF &o) { return o.intersects(room); })) continue;
        taken << room;
        had << w.at;
        out.labels << MapView::Label{w.text.isEmpty() ? QString() : w.text, w.kind, world(w.at), box, w.counts};

        QColor ink = j.ink;
        ink.setAlphaF(float(w.strong));
        if (w.icon) {
            const QRectF square(w.at.x() - 7.5, w.at.y() - 7.5, 15, 15);
            p.setPen(QPen(j.paper, 2));
            p.setBrush(j.ink);
            p.drawRoundedRect(square, 4, 4);
            p.setPen(Qt::NoPen);
            p.setRenderHint(QPainter::SmoothPixmapTransform, false);
            p.drawImage(QRectF(w.at.x() - 4.5, w.at.y() - 4.5, 9, 9), PixelProvider::picture(QString::fromLatin1(w.icon), j.paper));
            p.setRenderHint(QPainter::Antialiasing);
        } else if (w.dot) {
            p.setPen(QPen(j.paper, 1.5));
            p.setBrush(ink);
            p.drawRect(QRectF(w.at.x() - 2.5, w.at.y() - 2.5, 5, 5));
        }
        if (w.text.isEmpty()) continue;
        if (w.shield) {
            const QRectF r = QRectF(w.at.x() - wide / 2 - 4, w.at.y() - 7, wide + 8, 14);
            p.setPen(QPen(j.ink, 1));
            p.setBrush(j.paper);
            p.drawRoundedRect(r, 4, 4);
            p.setFont(f);
            p.drawText(r, Qt::AlignCenter, w.text);
            continue;
        }
        p.save();
        p.translate(w.at);
        if (w.angle != 0) p.rotate(w.angle * 180 / M_PI);
        QPainterPath o;
        double y = -high / 2 + m.ascent() * 0.97;
        for (const QString &t : std::as_const(lines)) { o.addText(beside ? mark / 2 + 4 : -m.horizontalAdvance(t) / 2, y, f, t); y += m.height() * 0.95; }
        QColor halo = j.paper;
        halo.setAlphaF(0.9f);
        p.strokePath(o, QPen(halo, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.fillPath(o, ink);
        p.restore();
    }
}

static void together(int n, const std::function<void(int)> &go)
{
    const int hands = std::min(n, std::clamp(int(std::thread::hardware_concurrency()), 1, 6));
    std::atomic<int> next{0};
    std::vector<std::thread> l;
    for (int i = 1; i < hands; ++i) l.emplace_back([&] { for (int k; (k = next++) < n;) go(k); });
    for (int k; (k = next++) < n;) go(k);
    for (std::thread &t : l) t.join();
}

MapView::Frame MapView::draw(const Job &j)
{
    Frame out;
    out.centre = j.centre;
    out.zoom = j.zoom;
    out.w = j.w;
    out.h = j.h;
    out.image = QImage(QSize(int(std::ceil(j.w * j.dpr)), int(std::ceil(j.h * j.dpr))), QImage::Format_RGB32);
    if (out.image.isNull()) return out;

    const int z = std::clamp(int(std::floor(j.zoom + 0.15)), 0, 15);
    const double side = SIDE * std::pow(2.0, j.zoom - z), n = double(1 << z);
    const double left = j.centre.x() * n - j.w / 2.0 / side, top = j.centre.y() * n - j.h / 2.0 / side;
    struct Want { int x, y; };
    QList<Want> want;
    for (int y = std::max(0, int(std::floor(top))); y < std::min(n, top + j.h / side); ++y)
        for (int x = int(std::floor(left)); x < left + j.w / side; ++x) want << Want{x, y};
    QList<Piece> all(want.size());
    QList<char> there(want.size(), 0);
    Piece *to = all.data();
    char *ok = there.data();
    together(int(want.size()), [&](int i) {
        // Round and round: east of the last one is the first one.
        int tz = z;
        const int over = int(std::floor(want[i].x / n));
        quint32 x = quint32(want[i].x - over * int(n)), y = quint32(want[i].y);
        bool exact = false;
        const std::shared_ptr<const Tile> t = j.atlas->get(tz, x, y, &exact);
        ok[i] = exact;
        if (!t) return;
        const double big = std::pow(2.0, z - tz);
        Piece &p = to[i];
        p.tile = t;
        p.side = side * big;
        p.x = (x * big + over * n - left) * side;
        p.y = (y * big - top) * side;
        const double sx = (want[i].x - left) * side, sy = (want[i].y - top) * side;
        p.clip = QRect(QPoint(int(std::floor(sx)), int(std::floor(sy))), QPoint(int(std::floor(sx + side)) - 1, int(std::floor(sy + side)) - 1));
        p.seen = QRectF((sx - p.x) / p.side, (sy - p.y) / p.side, side / p.side, side / p.side);
    });
    for (qsizetype i = 0; i < want.size(); ++i) if (!there[i]) {
        out.rough = true;
        out.missing << QVariantMap{{QStringLiteral("z"), z}, {QStringLiteral("x"), want[i].x - int(std::floor(want[i].x / n)) * int(n)}, {QStringLiteral("y"), want[i].y}};
    }
    all.removeIf([](const Piece &p) { return !p.tile; });

    // In bands, a hand for each.
    const int bands = std::max(1, j.h / 140), rows = out.image.height();
    uchar *bits = out.image.bits();
    const qsizetype stride = out.image.bytesPerLine();
    together(bands, [&](int i) {
        const int from = int(qint64(rows) * i / bands), till = int(qint64(rows) * (i + 1) / bands);
        QImage band(bits + from * stride, out.image.width(), till - from, stride, QImage::Format_RGB32);
        QPainter p(&band);
        p.translate(0, -from);
        p.scale(j.dpr, j.dpr);
        paint(p, all, j, QRectF(0, from / j.dpr - 1, j.w, (till - from) / j.dpr + 2));
    });
    QPainter p(&out.image);
    p.scale(j.dpr, j.dpr);
    words(p, all, j, out);
    return out;
}

// ── the item ───────────────────────────────────────────────────
MapView::MapView(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setClip(true);
    m_pool.setMaxThreadCount(1);
    m_wait.setSingleShot(true);
    connect(&m_wait, &QTimer::timeout, this, &MapView::begin);
    connect(this, &MapView::sourceChanged, this, [this] { m_atlas.reset(); plan(); });
    connect(this, &MapView::lookChanged, this, &MapView::plan);
}
MapView::~MapView() { m_pool.waitForDone(); }

double MapView::metre() const { return 40075016.686 * std::cos(lat() * M_PI / 180) / (SIDE * std::pow(2.0, m_zoom)); }

void MapView::place(QPointF c, double zoom)
{
    // Not so far out that there is nothing beside the world.
    const double least = height() > 0 ? std::max(0.0, std::log2(height() / SIDE)) : 0;
    m_zoom = std::clamp(zoom, std::min(least, MOST), MOST);
    const double half = height() / 2 / (SIDE * std::pow(2.0, m_zoom));
    m_centre = QPointF(c.x() - std::floor(c.x()), std::clamp(c.y(), std::min(0.5, half), std::max(0.5, 1 - half)));
    ++m_step;
    plan();
    update();
    emit moved();
}

void MapView::go(double lon, double lat, double zoom) { place(toWorld(lon, lat), zoom); }
void MapView::show(double west, double south, double east, double north)
{
    const QPointF a = toWorld(west, north), b = toWorld(east, south);
    const double w = std::max(1.0, width() - 80), h = std::max(1.0, height() - 120);
    place((a + b) / 2, std::min(std::log2(w / SIDE / std::max(1e-9, b.x() - a.x())), std::log2(h / SIDE / std::max(1e-9, b.y() - a.y()))));
}
void MapView::pan(double dx, double dy) { const double k = SIDE * std::pow(2.0, m_zoom); place(m_centre - QPointF(dx, dy) / k, m_zoom); }
void MapView::zoomAt(double by, double x, double y)
{
    const QPointF off(x - width() / 2, y - height() / 2);
    const double k = SIDE * std::pow(2.0, m_zoom), to = std::clamp(m_zoom + by, height() > 0 ? std::max(0.0, std::log2(height() / SIDE)) : 0, MOST);
    place(m_centre + off / k - off / (SIDE * std::pow(2.0, to)), to);
}
QPointF MapView::toScreen(double lon, double lat) const
{
    QPointF d = toWorld(lon, lat) - m_centre;
    d.rx() -= std::round(d.x());
    return d * (SIDE * std::pow(2.0, m_zoom)) + QPointF(width() / 2, height() / 2);
}
QPointF MapView::toPlace(double x, double y) const
{
    QPointF w = m_centre + QPointF(x - width() / 2, y - height() / 2) / (SIDE * std::pow(2.0, m_zoom));
    w.rx() -= std::floor(w.x());
    return fromWorld(w);
}

QVariantMap MapView::at(double x, double y) const
{
    // Where it was when it was drawn
    const double k = std::pow(2.0, m_zoom - m_frame.zoom), full = SIDE * std::pow(2.0, m_zoom);
    const QPointF off = (m_frame.centre - m_centre) * full + QPointF(width() / 2, height() / 2);
    const QPointF in = (QPointF(x, y) - off) / k + QPointF(m_frame.w / 2.0, m_frame.h / 2.0);
    for (const Label &l : m_frame.labels) if (l.box.adjusted(-3, -3, 3, 3).contains(in)) {
        const QPointF g = fromWorld(l.world);
        return {{QStringLiteral("name"), l.name}, {QStringLiteral("kind"), QString::fromUtf8(l.kind).replace(u'_', u' ')}, {QStringLiteral("lon"), g.x()}, {QStringLiteral("lat"), g.y()}};
    }
    return {};
}

QString MapView::title(double x, double y, double w, double h) const
{
    const Label *best = nullptr;
    const QPointF a = toPlace(x, y), b = toPlace(x + w, y + h);
    for (const Label &l : m_frame.towns) {
        const QPointF g = fromWorld(l.world);
        if (g.x() >= a.x() && g.x() <= b.x() && g.y() <= a.y() && g.y() >= b.y() && (!best || l.counts > best->counts)) best = &l;
    }
    return best ? best->name : QString();
}

void MapView::again() { m_atlas.reset(); plan(); }

void MapView::plan()
{
    m_dirty = true;
    if (!m_running && !m_wait.isActive()) m_wait.start(16);
}

void MapView::begin()
{
    if (m_running || !m_dirty || width() < 8 || height() < 8) return;
    m_dirty = false;
    if (!m_atlas) m_atlas = std::make_shared<Atlas>(m_files, m_live);
    Job j;
    j.atlas = m_atlas;
    j.centre = m_centre;
    j.zoom = m_zoom;
    j.dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    j.w = int(width()) + 2 * AROUND;
    j.h = int(height()) + 2 * AROUND;
    j.ink = m_ink;
    j.paper = m_paper;
    j.face = m_face;
    m_running = true;
    emit drawn();
    m_pool.start([this, j] {
        Frame f = draw(j);
        QMetaObject::invokeMethod(this, [this, f = std::move(f)]() mutable {
            m_frame = std::move(f);
            m_new = true;
            m_running = false;
            m_rough = m_frame.rough;
            update();
            emit drawn();
            if (!m_frame.missing.isEmpty()) emit missing(m_frame.missing);
            if (m_dirty) m_wait.start(16);
        });
    });
}

void MapView::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) place(m_centre, m_zoom);
}
void MapView::itemChange(ItemChange c, const ItemChangeData &d)
{
    if (c == ItemDevicePixelRatioHasChanged || c == ItemSceneChange) plan();
    QQuickItem::itemChange(c, d);
}

QSGNode *MapView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *back = static_cast<QSGRectangleNode *>(old);
    if (!back) {
        back = window()->createRectangleNode();
        auto *image = window()->createImageNode();
        image->setOwnsTexture(true);
        image->setFiltering(QSGTexture::Linear);
        image->setTexture(window()->createTextureFromImage(QImage(1, 1, QImage::Format_RGB32)));
        back->appendChildNode(image);
        m_new = !m_frame.image.isNull();
    }
    // Without a graphics card there are no shaders to round the corners with.
    const bool plain = window()->rendererInterface()->graphicsApi() == QSGRendererInterface::Software;
    back->setRect(plain ? QRectF() : boundingRect());
    const double a = 0.12;
    back->setColor(QColor::fromRgbF(float(m_paper.redF() * (1 - a) + m_ink.redF() * a), float(m_paper.greenF() * (1 - a) + m_ink.greenF() * a), float(m_paper.blueF() * (1 - a) + m_ink.blueF() * a)));
    auto *image = static_cast<QSGImageNode *>(back->firstChild());
    if (m_new && !plain) { image->setTexture(window()->createTextureFromImage(m_frame.image, QQuickWindow::TextureIsOpaque)); m_new = false; }
    const double k = std::pow(2.0, m_zoom - m_frame.zoom), full = SIDE * std::pow(2.0, m_zoom);
    QPointF d = m_frame.centre - m_centre;
    d.rx() -= std::round(d.x());
    const QPointF c = d * full + QPointF(width() / 2, height() / 2);
    const QSizeF s(m_frame.w * k, m_frame.h * k);
    const QRectF at(c.x() - s.width() / 2, c.y() - s.height() / 2, s.width(), s.height());
    if (!plain) { image->setRect(m_frame.image.isNull() ? QRectF() : at); return back; }
    const double dpr = window()->effectiveDevicePixelRatio();
    QImage all(QSizeF(width() * dpr, height() * dpr).toSize().expandedTo({1, 1}), QImage::Format_ARGB32_Premultiplied);
    all.fill(Qt::transparent);
    {
        QPainter p(&all);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        p.scale(dpr, dpr);
        p.setPen(Qt::NoPen);
        QPainterPath edge;
        edge.addRoundedRect(boundingRect(), m_radius, m_radius);
        p.fillPath(edge, back->color());
        if (!m_frame.image.isNull()) {
            QBrush b(m_frame.image);
            b.setTransform(QTransform::fromTranslate(at.x(), at.y()).scale(at.width() / m_frame.image.width(), at.height() / m_frame.image.height()));
            QPainterPath in;
            in.addRect(at);
            p.fillPath(edge.intersected(in), b);
        }
    }
    image->setTexture(window()->createTextureFromImage(all));
    image->setRect(boundingRect());
    m_new = false;
    return back;
}
