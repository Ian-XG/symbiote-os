#include "DeckModel.h"
#include "Ole.h"

#include <QFile>
#include <QMap>
#include <QSet>

#include <cmath>

/* .ppt, of PowerPoint 97 to 2003: [MS-PPT] and [MS-ODRAW]. Only to be read;
 * saving goes to a .pptx. Lengths in it are 576 to the inch. */
namespace deck {
namespace {

constexpr double UNIT = .125;                   // in points
constexpr double EMU = 1 / 12700.;

struct Rec { int ver = 0, inst = 0, type = 0; At in; };

/** f(record): true to go on. */
template<class F> void each(At a, F f)
{
    while (a.has(8)) {
        Rec r;
        const int head = a.u16();
        r.ver = head & 15, r.inst = head >> 4, r.type = a.u16();
        const quint32 len = a.u32();
        r.in = a.part(qMin<qsizetype>(len, a.n - a.i));
        if (!f(r)) return;
    }
}
At child(const At &a, int type, int inst = -1) { At out; each(a, [&](const Rec &r) { if (r.type != type || (inst >= 0 && r.inst != inst)) return true; out = r.in; return false; }); return out; }
At at(const QByteArray &b, quint32 o) { At a(b); a.i = o; if (!a.has(8)) return {}; return a; }

struct Shape { quint32 type = 0, flags = 0, id = 0; QMap<int, quint32> p; QMap<int, QByteArray> more; QRectF box; bool boxed = false; At text; int place = 0; quint32 click = 0; };

struct Reader
{
    State &out;
    QStringList *losses;
    QByteArray doc;
    QHash<quint32, quint32> places;             // persistent things, by their number
    QHash<qsizetype, QByteArray> pictures;
    QVector<quint32> blips;                     // where each is among the pictures
    QHash<int, MediaP> media_;
    QStringList fonts;
    QHash<quint32, QString> links;
    Shape usual;
    struct Colours { QRgb c[8] = {0xffffffff, 0xff000000, 0xff808080, 0xff000000, 0xff00cc99, 0xff3333cc, 0xffccccff, 0xffb2b2b2}; };
    struct Kind { Levels levels[9]; };
    Levels other;                               // what is in no place looks like this
    struct Background { At drawing; Colours colours; Kind kinds; int master = 0; int up = -1; Fill ground; };
    QHash<quint32, Background> masters;
    struct Text { int type = 4; QString text; At looks; QVector<int> numbers; struct Link { int from, to; quint32 id; }; QVector<Link> links; };
    Colours now;
    bool old = false;

    void lose(const char *what) { const QString w = QLatin1String(what); if (losses && !losses->contains(w)) *losses << w; }

    // ── colours and looks ──────────────────────────────────────
    Ink ink(quint32 v, double seen = 1) const
    {
        const int f = v >> 24, r = v & 255, g = v >> 8 & 255, b = v >> 16 & 255;
        const Ink i = Ink::of(f == 8 ? QColor(now.c[r & 7]) : f == 0x10 ? QColor(r == 0xf0 ? 0x808080 : 0) : QColor(r, g, b));
        return seen < 1 ? i.withAlpha(float(qMax(0., seen))) : i;
    }
    Ink wordInk(quint32 v) const { const int i = v >> 24; return i < 8 ? Ink::of(QColor(now.c[i])) : i == 0xfe ? Ink::of(QColor(int(v & 255), int(v >> 8 & 255), int(v >> 16 & 255))) : Ink(); }
    /** An ink that waits for the colours of the slide it will be on. */
    static Ink later(quint32 v) { Ink i; i.kind = Ink::Rgb; i.rgb = v; i.slot = qint8(127); return i; }
    void settle(Look *l) const { if (l->ink.slot == 127) l->ink = wordInk(l->ink.rgb); }
    static void settleMark(const Reader &r, Stance *s) { if (s->signInk.slot == 127) s->signInk = r.wordInk(s->signInk.rgb); }

    void stance(At &a, Stance *s) const
    {
        const quint32 m = a.u32();
        if (m & 0xf) { const int f = a.u16(); if (m & 1) s->marks = f & 1 ? Stance::Sign : Stance::NoMark, s->set |= Stance::Bullet; if (m & 4) { if (!(f & 4)) s->set &= ~quint32(Stance::BulletInk); } }
        if (m & 0x80) { const ushort c = a.u16(); s->sign = c >= 0xe000 || c < 0x21 || (c >= 0x6c && c <= 0xff) ? QStringLiteral("•") : QString(QChar(c)); }
        if (m & 0x10) a.u16();
        if (m & 0x40) { const int z = a.i16(); s->signSize = z > 0 ? qBound(25, z, 400) / 100.f : float(z) ; if (z < 0) s->signSize = z * 1.f; s->set |= Stance::BulletSize; }
        if (m & 0x20) { s->signInk = later(a.u32()), s->set |= Stance::BulletInk; }
        if (m & 0x800) { const int v = a.u16(); s->align = v == 1 ? Stance::Centre : v == 2 ? Stance::ToRight : v == 3 ? Stance::Justify : Stance::ToLeft, s->set |= Stance::Align; }
        const auto space = [&](bool line) { const int v = a.i16(); return v >= 0 ? v / 100.f : float(v * UNIT) * (line ? 1 : 1); };
        if (m & 0x1000) s->spacing = space(true), s->set |= Stance::Spacing;
        if (m & 0x2000) s->before = space(false), s->set |= Stance::Before;
        if (m & 0x4000) s->after = space(false), s->set |= Stance::After;
        // Both are from the edge; the first line is said from the others here.
        float first = s->left + s->indent;
        if (m & 0x100) s->left = float(a.i16() * UNIT), s->set |= Stance::Left;
        if (m & 0x400) first = float(a.i16() * UNIT), s->set |= Stance::Indent;
        if (m & 0x500) s->indent = first - s->left;
        if (m & 0x8000) a.u16();
        if (m & 0x100000) a.skip(4 * a.u16());
        if (m & 0x10000) a.u16();
        if (m & 0xe0000) a.u16();
        if (m & 0x200000) { if (a.u16() == 1) s->rtl = true, s->set |= Stance::Rtl; }
    }
    void letters(At &a, Look *l) const
    {
        const quint32 m = a.u32();
        if (m & 0xffff) {
            const int f = a.u16();
            if (m & 1) l->bold = f & 1, l->set |= Look::Bold;
            if (m & 2) l->italic = f & 2, l->set |= Look::Italic;
            if (m & 4) l->under = f & 4, l->set |= Look::Under;
        }
        if (m & 0x10000) { const QString n = fonts.value(a.u16()); if (!n.isEmpty()) l->font = n, l->set |= Look::Font; }
        if (m & 0x200000) a.u16();
        if (m & 0x400000) a.u16();
        if (m & 0x800000) a.u16();
        if (m & 0x20000) l->size = qBound(1, int(a.u16()), 4000), l->set |= Look::Size;
        if (m & 0x40000) l->ink = later(a.u32()), l->set |= Look::Colour;
        if (m & 0x80000) l->base = qBound(-100, int(a.i16()), 100) / 100.f, l->set |= Look::Base;
    }
    /** All five levels; what one does not say is as in the one before. */
    Levels levels(At a, int inst) const
    {
        Levels l(LEVELS);
        const int n = qMin(5, int(a.u16()));
        for (Level &v : l) v.r.set = Look::Size | Look::Font | Look::Colour, v.r.font = QStringLiteral("Arial"), v.r.ink = later(0x01000000), v.p.marks = Stance::NoMark, v.p.set = Stance::Bullet;
        for (int i = 0; i < n && a.ok(); ++i) {
            if (i) l[i] = l[i - 1];
            if (inst >= 5) a.u16();
            stance(a, &l[i].p), letters(a, &l[i].r);
        }
        for (int i = qMax(1, n); i < LEVELS; ++i) l[i] = l[i - 1];
        return l;
    }
    static int like(int type) { return type == 5 || type == 7 || type == 8 ? 1 : type == 6 ? 0 : type; }
    const Levels &levelsOf(int type, const Kind &k) const
    {
        if (type >= 0 && type < 9 && !k.levels[type].isEmpty()) return k.levels[type];
        const int t = like(type);
        return t >= 0 && t < 9 && !k.levels[t].isEmpty() ? k.levels[t] : other;
    }

    // ── words ──────────────────────────────────────────────────
    /** The texts one after the other, as they are in a list of slides or in a box. */
    static QVector<Text> texts(const At &a)
    {
        QVector<Text> out;
        quint32 click = 0;
        each(a, [&](Rec r) {
            if (r.type == 0xf9f) { Text t; t.type = int(r.in.u32() & 15); out << t; }
            else if (out.isEmpty()) return true;
            else if (r.type == 0xfa0) out.last().text = r.in.chars(int(r.in.n / 2), true);
            else if (r.type == 0xfa8) out.last().text = r.in.chars(int(r.in.n), false);
            else if (r.type == 0xfa1) out.last().looks = r.in;
            else if (r.type == 0xfd8) out.last().numbers << r.in.i32();
            else if (r.type == 0xff2) { At i = child(r.in, 0xff3); i.u32(); click = i.u32(); }
            else if (r.type == 0xfdf && click) { Text::Link l; l.from = r.in.i32(), l.to = r.in.i32(), l.id = click; out.last().links << l; click = 0; }
            return out.size() < 100000;
        });
        return out;
    }
    void words(const Text &t, const Kind &kinds, Words *w) const
    {
        const Levels base = levelsOf(t.type, kinds);
        const int n = int(t.text.size());
        struct Par { int level = 0; Stance s; bool own = false; };
        struct Let { int to = 0; QByteArray how; };
        QVector<QPair<int, Par>> paras;
        QVector<QPair<int, At>> lets;
        At a = t.looks;
        for (int at = 0; a.has(6) && at <= n;) {
            const quint32 k = a.u32();
            Par p;
            p.level = qBound(0, int(a.u16()), LEVELS - 1);
            p.s = base[p.level].p;
            stance(a, &p.s);
            at += int(qMin(k, quint32(n + 1)));
            paras << qMakePair(at, p);
            if (!k || !a.ok()) break;
        }
        for (int at = 0; a.has(8) && at <= n;) {
            const quint32 k = a.u32();
            at += int(qMin(k, quint32(n + 1)));
            lets << qMakePair(at, a);
            Look skip;
            letters(a, &skip);
            if (!k || !a.ok()) break;
        }
        w->paras.clear();
        int p = 0, l = 0, from = 0;
        while (from <= n) {
            int end = int(t.text.indexOf(u'\r', from));
            if (end < 0) end = n;
            while (p < paras.size() && paras[p].first <= from) ++p;
            Para q;
            q.level = p < paras.size() ? paras[p].second.level : 0;
            q.stance = p < paras.size() ? paras[p].second.s : base[q.level].p;
            settleMark(*this, &q.stance);
            const auto look = [&](int at) {
                while (l < lets.size() && lets[l].first <= at) ++l;
                Look k = base[q.level].r;
                if (l < lets.size()) { At how = lets[l].second; letters(how, &k); }
                settle(&k);
                return k;
            };
            for (int i = from; i < end;) {
                Run r;
                r.look = look(i);
                int to = l < lets.size() ? qMin(end, qMax(i + 1, lets[l].first)) : end;
                if (t.numbers.contains(i)) { r.field = QStringLiteral("slidenum"), r.text = QStringLiteral("‹#›"), i += 1; q.runs << r; continue; }
                for (const int m : t.numbers) if (m > i) to = qMin(to, m);
                for (const Text::Link &k : t.links) { if (k.from > i) to = qMin(to, k.from); else if (k.to > i) { to = qMin(to, k.to); r.look.link = links.value(k.id); } }
                r.text = t.text.mid(i, to - i).replace(QChar(0xb), QChar(0x2028));
                q.runs << r;
                i = to;
            }
            q.end = look(qMax(from, end - 1));
            w->paras << q;
            from = end + 1;
            if (w->paras.size() > 20000) break;
        }
        w->tidy();
    }

    // ── shapes ─────────────────────────────────────────────────
    static void properties(const Rec &r, Shape *s)
    {
        At a = r.in, more = r.in;
        more.skip(6 * r.inst);
        for (int i = 0; i < r.inst && a.has(6); ++i) {
            const int id = a.u16();
            const quint32 v = a.u32();
            s->p.insert(id & 0x3fff, v);
            if (!(id & 0x8000)) continue;
            // The length of a list may or may not count the six bytes it begins with.
            At list = more;
            const int many = list.u16(), size = (list.u16(), list.u16());
            const qsizetype all = qsizetype(many) * (size == 0xfff0 ? 4 : size);
            static const QSet<int> lists{0x145, 0x146, 0x151, 0x152, 0x155, 0x156, 0x157, 0x197, 0x1cf};
            s->more.insert(id & 0x3fff, more.bytes(qsizetype(v) + (v && all == qsizetype(v) && lists.contains(id & 0x3fff) ? 6 : 0)));
        }
    }
    Shape shape(const At &a, bool inGroup) const
    {
        Shape s = usual;
        each(a, [&](Rec r) {
            if (r.type == 0xf00a) s.type = quint32(r.inst), s.id = r.in.u32(), s.flags = r.in.u32();
            else if (r.type == 0xf00b || r.type == 0xf122) properties(r, &s);
            else if (r.type == 0xf010 && !inGroup) {
                double t, l, rr, b;
                if (r.in.n >= 16) t = r.in.i32(), l = r.in.i32(), rr = r.in.i32(), b = r.in.i32();
                else t = r.in.i16(), l = r.in.i16(), rr = r.in.i16(), b = r.in.i16();
                s.box = QRectF(QPointF(l, t) * UNIT, QPointF(rr, b) * UNIT).normalized(), s.boxed = true;
            } else if (r.type == 0xf00f) { const double l = r.in.i32(), t = r.in.i32(), rr = r.in.i32(), b = r.in.i32(); s.box = QRectF(QPointF(l, t), QPointF(rr, b)).normalized(), s.boxed = true; }
            else if (r.type == 0xf00d) s.text = r.in;
            else if (r.type == 0xf011) {
                At p = child(r.in, 0xbc3);
                p.i32();
                s.place = p.n ? p.u8() : 0;
                At i = child(child(r.in, 0xff2), 0xff3);
                i.u32();
                if (i.n) s.click = i.u32();
            }
            return true;
        });
        return s;
    }
    MediaP media(int i)
    {
        if (i < 1 || i > blips.size()) return {};
        const auto had = media_.constFind(i);
        if (had != media_.constEnd()) return *had;
        const QByteArray b = pictures.value(blips[i - 1]);
        const MediaP m = b.isEmpty() ? nullptr : Media::of(b);
        if (!m) lose(old ? "Pictures of an old kind (.emf and .wmf), and charts kept as such" : "Pictures of a kind that is not known here");
        media_.insert(i, m);
        return m;
    }
    Fill fill(const Shape &s, bool usually)
    {
        const quint32 b = s.p.value(0x1bf);
        if (b & 0x100000 ? !(b & 0x10) : !usually) return {};
        const int kind = int(s.p.value(0x180));
        const double seen = s.p.value(0x182, 0x10000) / 65536.;
        const Ink one = ink(s.p.value(0x181, 0x08000004), seen), two = ink(s.p.value(0x183, 0x08000000), s.p.value(0x184, 0x10000) / 65536.);
        if (kind >= 4 && kind <= 7) {
            Fill f;
            f.kind = Fill::Gradient, f.radial = kind == 5 || kind == 6;
            const double angle = qint32(s.p.value(0x18b)) / 65536.;
            const int focus = qint32(s.p.value(0x18c));
            f.angle = float(std::fmod(90 + angle + 1080, 360));
            if (focus && std::abs(focus) < 100) { const float m = std::abs(focus) / 100.f; f.stops = focus > 0 ? QVector<Fill::Stop>{{0, two}, {m, one}, {1, two}} : QVector<Fill::Stop>{{0, one}, {m, two}, {1, one}}; }
            else f.stops = focus == 0 ? QVector<Fill::Stop>{{0, two}, {1, one}} : QVector<Fill::Stop>{{0, one}, {1, two}};
            return f;
        }
        if (kind == 2 || kind == 3) { Fill f; f.media = media(int(s.p.value(0x186))); if (!f.media) return Fill::of(one); f.kind = Fill::Picture, f.tile = kind == 2, f.alpha = float(seen); return f; }
        if (kind == 1) lose("Hatched fills");
        return Fill::of(one);
    }
    Line line(const Shape &s, bool usually) const
    {
        Line l;
        const quint32 b = s.p.value(0x1ff);
        if (b & 0x80000 ? !(b & 8) : !usually) return l;
        l.fill = Fill::of(ink(s.p.value(0x1c0, 0x08000001), s.p.value(0x1c1, 0x10000) / 65536.));
        l.width = float(qBound(.25, s.p.value(0x1cb, 9525) * EMU, 200.));
        static const char *const dashes[] = {"", "sysDash", "sysDot", "sysDashDot", "sysDashDotDot", "dot", "dash", "lgDash", "dashDot", "lgDashDot", "lgDashDotDot"};
        l.dash = QLatin1String(dashes[qMin(10u, s.p.value(0x1ce))]);
        static const Line::End ends[] = {Line::Plain, Line::Triangle, Line::Stealth, Line::Diamond, Line::Oval, Line::Arrow};
        l.head = ends[qMin(5u, s.p.value(0x1d0))], l.tail = ends[qMin(5u, s.p.value(0x1d1))];
        return l;
    }
    static QString named(int type)
    {
        static const QHash<int, QString> all{{1, "rect"}, {2, "roundRect"}, {3, "ellipse"}, {4, "diamond"}, {5, "triangle"}, {6, "rtTriangle"}, {7, "parallelogram"}, {8, "trapezoid"}, {9, "hexagon"}, {10, "octagon"}, {11, "plus"}, {12, "star5"},
            {13, "rightArrow"}, {15, "homePlate"}, {16, "cube"}, {19, "arc"}, {20, "line"}, {21, "plaque"}, {22, "can"}, {23, "donut"}, {32, "line"}, {33, "bentConnector2"}, {34, "bentConnector3"}, {35, "bentConnector4"}, {36, "bentConnector5"},
            {37, "curvedConnector2"}, {38, "curvedConnector3"}, {39, "curvedConnector4"}, {40, "curvedConnector5"}, {53, "ribbon"}, {54, "ribbon2"}, {55, "chevron"}, {56, "pentagon"}, {57, "noSmoking"}, {58, "star8"}, {59, "star16"}, {60, "star32"},
            {61, "wedgeRectCallout"}, {62, "wedgeRoundRectCallout"}, {63, "wedgeEllipseCallout"}, {64, "wave"}, {65, "foldedCorner"}, {66, "leftArrow"}, {67, "downArrow"}, {68, "upArrow"}, {69, "leftRightArrow"}, {70, "upDownArrow"}, {71, "irregularSeal1"},
            {72, "irregularSeal2"}, {73, "lightningBolt"}, {74, "heart"}, {75, "rect"}, {76, "quadArrow"}, {84, "bevel"}, {85, "leftBracket"}, {86, "rightBracket"}, {87, "leftBrace"}, {88, "rightBrace"}, {89, "leftUpArrow"}, {90, "bentUpArrow"}, {91, "bentArrow"},
            {92, "star24"}, {93, "stripedRightArrow"}, {94, "notchedRightArrow"}, {95, "blockArc"}, {96, "smileyFace"}, {97, "verticalScroll"}, {98, "horizontalScroll"}, {99, "circularArrow"}, {106, "cloudCallout"}, {109, "flowChartProcess"}, {110, "flowChartDecision"},
            {111, "flowChartInputOutput"}, {112, "flowChartPredefinedProcess"}, {113, "flowChartInternalStorage"}, {114, "flowChartDocument"}, {115, "flowChartMultidocument"}, {116, "flowChartTerminator"}, {117, "flowChartPreparation"}, {118, "flowChartManualInput"},
            {119, "flowChartManualOperation"}, {120, "flowChartConnector"}, {121, "flowChartPunchedCard"}, {122, "flowChartPunchedTape"}, {123, "flowChartSummingJunction"}, {124, "flowChartOr"}, {125, "flowChartCollate"}, {126, "flowChartSort"}, {127, "flowChartExtract"},
            {128, "flowChartMerge"}, {130, "flowChartOnlineStorage"}, {131, "flowChartMagneticTape"}, {132, "flowChartMagneticDisk"}, {133, "flowChartMagneticDrum"}, {134, "flowChartDisplay"}, {135, "flowChartDelay"}, {176, "flowChartAlternateProcess"},
            {177, "flowChartOffpageConnector"}, {183, "sun"}, {184, "moon"}, {185, "bracketPair"}, {186, "bracePair"}, {187, "star4"}, {188, "doubleWave"}, {202, "rect"}};
        return all.value(type);
    }
    /** One drawn by hand: its points, what is done from one to the next, and
        what some of the points are worked out from. */
    static bool drawn(const Shape &s, Element *e)
    {
        const double l = qint32(s.p.value(0x140)), t = qint32(s.p.value(0x141));
        double r = qint32(s.p.value(0x142, 21600)), b = qint32(s.p.value(0x143, 21600));
        // With no measure of its own it is in hundredths of a millimetre.
        if (r <= l) r = l + e->box.width() * 2540 / 72;
        if (b <= t) b = t + e->box.height() * 2540 / 72;
        // Those without a measure of their own that are worked out are written wrongly.
        const bool odd = s.p.value(0x142, 21600) == 0;
        QVector<double> sums;
        At u(s.more.value(0x156));
        const int many = u.u16();
        if (odd && many) return false;
        u.u16(), u.u16();
        for (int i = 0; i < many && u.has(8) && i < 2000; ++i) {
            const int what = u.u16();
            double v[3];
            for (int k = 0; k < 3; ++k) {
                v[k] = u.i16();
                if (!(what & (0x2000 << k))) continue;
                const int id = int(v[k]) & 0xffff;
                v[k] = id >= 0x400 && id < 0x480 ? sums.value(id - 0x400) : id == 0x140 ? l : id == 0x141 ? t : id == 0x142 ? r : id == 0x143 ? b : qint32(s.p.value(id));
            }
            const double x = v[0], y = v[1], z = v[2], turn = M_PI / 180 / 65536;
            double out = 0;
            switch (what & 0x1fff) {
            case 0: out = x + y - z; break;
            case 1: out = z ? x * y / z : x * y; break;
            case 2: out = (x + y) / 2; break;
            case 3: out = std::abs(x); break;
            case 4: out = qMin(x, y); break;
            case 5: out = qMax(x, y); break;
            case 6: out = x > 0 ? y : z; break;
            case 7: out = std::sqrt(x * x + y * y + z * z); break;
            case 8: out = std::atan2(y, x) / turn; break;
            case 9: out = x * std::sin(y * turn); break;
            case 10: out = x * std::cos(y * turn); break;
            case 11: out = x * std::cos(std::atan2(z, y)); break;
            case 12: out = x * std::sin(std::atan2(z, y)); break;
            case 13: out = std::sqrt(qMax(0., x)); break;
            case 14: out = x + y * 65536 - z * 65536; break;
            case 15: out = y ? z * std::sqrt(qMax(0., 1 - x / y * (x / y))) : 0; break;
            case 16: out = x * std::tan(y * turn); break;
            }
            sums << (std::isfinite(out) ? out : 0);
        }
        At v(s.more.value(0x145)), g(s.more.value(0x146));
        const int n = v.u16();
        v.u16();
        const int size = v.u16();
        QVector<QPointF> pts;
        const auto one = [&] { if (size != 8) return double(v.i16()); const quint32 q = v.u32(); return q >= 0x80000000u && q < 0x80000800u ? sums.value(int(q & 0x7ff)) : double(qint32(q)); };
        for (int i = 0; i < n && v.ok(); ++i) { const double x = one(), y = one(); pts << QPointF(x, y); }
        if (pts.isEmpty()) return false;
        const QSizeF room(qMax(1., r - l), qMax(1., b - t));
        QVector<Stroke> all;
        Stroke k;
        k.size = room;
        int at = 0;
        QPointF now;
        const auto add = [&](Stroke::What w, QPointF p = {}, QPointF p1 = {}, QPointF p2 = {}) {
            Stroke::Step q;
            q.what = w, q.x = float(p.x() - l), q.y = float(p.y() - t), q.x1 = float(p1.x() - l), q.y1 = float(p1.y() - t), q.x2 = float(p2.x() - l), q.y2 = float(p2.y() - t);
            k.steps << q;
            if (w != Stroke::Close) now = p;
        };
        const auto done = [&] { if (k.steps.size() > 1) all << k; k = Stroke(); k.size = room; };
        /** A part of an oval, in as many curves as it takes; angles in degrees, downwards. */
        const auto arc = [&](QPointF c, double rx, double ry, double from, double by, bool go) {
            const int parts = qBound(1, int(std::ceil(std::abs(by) / 90)), 8);
            const double step = by / parts * M_PI / 180, h = 4. / 3 * std::tan(step / 4);
            double w = from * M_PI / 180;
            const auto on = [&](double q) { return c + QPointF(rx * std::cos(q), ry * std::sin(q)); };
            add(go || k.steps.isEmpty() ? Stroke::Move : Stroke::To, on(w));
            for (int i = 0; i < parts; ++i, w += step)
                add(Stroke::Cubic, on(w + step), on(w) + QPointF(-rx * std::sin(w), ry * std::cos(w)) * h, on(w + step) - QPointF(-rx * std::sin(w + step), ry * std::cos(w + step)) * h);
        };
        const int count = g.u16();
        g.u16(), g.u16();
        if (count) {
            for (int i = 0; i < count && g.ok(); ++i) {
                const int q = g.u16(), what = q >> 13, times = qMax(1, q & 0x1fff);
                if (what == 2 && at < pts.size()) add(Stroke::Move, pts[at++]);
                else if (what == 0) for (int j = 0; j < times && at < pts.size(); ++j) add(Stroke::To, pts[at++]);
                else if (what == 1) for (int j = 0; j < times && at + 2 < pts.size(); ++j, at += 3) add(Stroke::Cubic, pts[at + 2], pts[at], pts[at + 1]);
                else if (what == 3) add(Stroke::Close);
                else if (what == 4) done();
                else if (what == 5 || what == 6) {
                    const int how = q >> 8 & 0x1f, take = q & 0xff;
                    if (how == 0xa) k.filled = false;
                    else if (how == 0xb) k.stroked = false;
                    else if (how == 1 || how == 2) for (int j = 0; j < take / 3 && at + 2 < pts.size(); ++j, at += 3) arc(pts[at], pts[at + 1].x(), pts[at + 1].y(), pts[at + 2].x() / 65536, qBound(-360., pts[at + 2].y() / 65536, 360.), how == 2);
                    else if (how >= 3 && how <= 6) for (int j = 0; j < take / 4 && at + 3 < pts.size(); ++j, at += 4) {
                        // A box, and two places that say where on the oval in it to begin and to end.
                        const QRectF o(pts[at], pts[at + 1]);
                        const QPointF c = o.center();
                        const double rx = std::abs(o.width()) / 2, ry = std::abs(o.height()) / 2;
                        const auto way = [&](QPointF p) { return std::atan2((p.y() - c.y()) / qMax(ry, 1e-6), (p.x() - c.x()) / qMax(rx, 1e-6)) * 180 / M_PI; };
                        const double from = way(pts[at + 2]);
                        double by = std::fmod(way(pts[at + 3]) - from + 720, 360);
                        if (how < 5) by -= 360;
                        arc(c, rx, ry, from, by == 0 || by == -360 ? 360 : by, how == 4 || how == 6);
                    } else if (how == 7 || how == 8) for (int j = 0; j < take && at < pts.size(); ++j, ++at) {
                        // A quarter of an oval, sideways first or not, by turns.
                        const QPointF a = now, z = pts[at];
                        const bool across = (how == 7) == !(j & 1);
                        const QPointF m = across ? QPointF(z.x(), a.y()) : QPointF(a.x(), z.y());
                        add(Stroke::Cubic, z, a + (m - a) * .5523, z + (m - z) * .5523);
                    } else if (how == 9) for (int j = 0; j < take / 2 && at + 1 < pts.size(); ++j, at += 2) add(Stroke::Cubic, pts[at + 1], now + (pts[at] - now) * 2 / 3, pts[at + 1] + (pts[at] - pts[at + 1]) * 2 / 3);
                }
                if (k.steps.size() > 200000) break;
            }
        } else {
            for (const QPointF &p : std::as_const(pts)) add(k.steps.isEmpty() ? Stroke::Move : Stroke::To, p);
        }
        done();
        if (all.isEmpty()) return false;
        // Some programs write these wrongly: better a box than lines all over the slide.
        for (const Stroke &q : std::as_const(all)) for (const Stroke::Step &p : q.steps) if (p.what != Stroke::Close && (std::abs(p.x / room.width() - .5) > 1.5 || std::abs(p.y / room.height() - .5) > 1.5)) return false;
        e->geom.clear(), e->strokes = all;
        return true;
    }

    struct Where { const Kind *kinds; const QVector<Text> *list; bool master; int *id; const QHash<quint32, At> *texts; };
    bool element(const Shape &s, const Where &w, Element *e)
    {
        if (s.flags & 0x408 || !s.boxed) return false;          // gone, or the ground behind all
        if (w.master && s.place) return false;
        e->id = ++*w.id, e->box = s.box;
        e->flipH = s.flags & 0x40, e->flipV = s.flags & 0x80;
        e->angle = float(std::fmod(qint32(s.p.value(4)) / 65536. + 3600, 360));
        // One that lies on its side is said by the box it then fills.
        if (std::fmod(e->angle + 45, 180) >= 90) { const QPointF c = e->box.center(); e->box.setSize(e->box.size().transposed()); e->box.moveCenter(c); }
        const bool words_ = s.text.n > 0, box = s.type == 202 || s.place;
        e->fill = fill(s, !box && s.type != 20 && s.type != 75 && !(s.type >= 32 && s.type <= 40)), e->line = line(s, !box && s.type != 75);
        if (s.p.value(0x23f) & 2 && s.p.value(0x23f) & 0x20000) e->shadow.on = true, e->shadow.ink = ink(s.p.value(0x201, 0x808080), .6), e->shadow.blur = 4, e->shadow.dist = 2.8f, e->shadow.angle = 45;
        e->name = QString(reinterpret_cast<const QChar *>(s.more.value(0x380).constData()), s.more.value(0x380).size() / 2).remove(QChar(u'\0')).left(200);
        e->alt = QString(reinterpret_cast<const QChar *>(s.more.value(0x381).constData()), s.more.value(0x381).size() / 2).remove(QChar(u'\0')).left(2000);
        e->link = links.value(s.click);
        if (const int pib = int(s.p.value(0x104)); pib && s.type == 75) {
            e->media = media(pib);
            if (!e->media) return false;
            e->kind = Element::Picture;
            const auto cut = [&](int k) { return qint32(s.p.value(k)) / 65536.; };
            if (const double t = cut(0x100), b = cut(0x101), l = cut(0x102), r = cut(0x103); l >= 0 && r >= 0 && t >= 0 && b >= 0 && l + r < .98 && t + b < .98) e->crop = QRectF(l, t, 1 - l - r, 1 - t - b);
            return true;
        }
        const QString geom = named(int(s.type));
        if ((geom.isEmpty() || !knownShape(geom)) && s.more.contains(0x145) && drawn(s, e)) { }
        else if (!geom.isEmpty() && knownShape(geom)) {
            e->geom = geom;
            static const QSet<QString> one{"roundRect", "triangle", "parallelogram", "trapezoid", "hexagon", "octagon", "plus", "cube", "bevel", "plaque"};
            if (s.p.contains(0x147) && one.contains(geom)) e->setKnob("adj", qBound(0., qint32(s.p[0x147]) / 21600., 1.) * 100000);
            else if (geom.startsWith(QLatin1String("wedge")) && s.p.contains(0x147) && s.p.contains(0x148)) e->setKnob("adj1", qint32(s.p[0x147]) / 21600. * 100000 - 50000), e->setKnob("adj2", qint32(s.p[0x148]) / 21600. * 100000 - 50000);
        } else if (s.type > 1 || !words_ || s.more.contains(0x145)) lose("Some shapes: they are drawn as boxes");
        if (words_) {
            QVector<Text> t = texts(s.text);
            // The words of the places of a slide are kept with the list of slides.
            if (const At ref = child(s.text, 0xf9e); ref.n && w.list) { At r = ref; const int i = r.i32(); if (i >= 0 && i < w.list->size()) t = {w.list->at(i)}; }
            const quint32 b = s.p.value(0x85);
            Words &q = e->words;
            q.l = float(qMin(1000., s.p.value(0x81, 91440) * EMU)), q.t = float(qMin(1000., s.p.value(0x82, 45720) * EMU)), q.r = float(qMin(1000., s.p.value(0x83, 91440) * EMU)), q.b = float(qMin(1000., s.p.value(0x84, 45720) * EMU));
            const int anchor = int(s.p.value(0x87));
            q.anchor = anchor == 1 || anchor == 4 ? 1 : anchor == 2 || anchor == 5 ? 2 : 0;
            q.wrap = b != 2, q.fit = s.p.value(0xbf) & 2 && !s.place ? Words::Grow : Words::Fixed;
            if (const quint32 f = s.p.value(0x88); f == 1 || f == 3 || f == 5) q.turn = QStringLiteral("vert"); else if (f == 2) q.turn = QStringLiteral("vert270");
            q.set = Words::Inset | Words::Anchor | Words::Wrap | Words::FitS | Words::Turn;
            if (!t.isEmpty()) words(t[0], *w.kinds, &q);
            if (anchor >= 3 && anchor <= 5) for (Para &p : q.paras) p.stance.align = Stance::Centre, p.stance.set |= Stance::Align;
            if (q.paras.isEmpty()) q.paras << Para();
            e->isText = box;
            if (!w.master) {
                const int type = t.isEmpty() ? 4 : t[0].type;
                if (s.place == 13 || s.place == 15 || s.place == 17) e->role = QStringLiteral("title");
                else if (s.place == 16 && type != 1) e->role = QStringLiteral("subTitle"), e->index = 1;
                else if (s.place == 14 || s.place == 16 || s.place == 18 || (s.place == 19 && like(type) == 1)) e->role = QStringLiteral("body"), e->index = 1;
            }
            if (q.empty() && s.place) return false;
        }
        return true;
    }
    void group(const At &a, const Where &w, QVector<Element> *to, int deep, const QTransform &map)
    {
        if (deep > MAX_DEEP) return;
        bool first = true;
        QTransform in = map;
        Element g;
        each(a, [&](Rec r) {
            if (to->size() >= MAX_ELEMENTS) return false;
            if (r.type == 0xf004) {
                const Shape s = shape(r.in, deep > 1);
                if (first) {
                    first = false;
                    if (deep > 0 && s.boxed) {
                        // What is inside counts in lengths of its own.
                        At o = child(r.in, 0xf009);
                        const double l = o.i32(), t = o.i32(), rr = o.i32(), b = o.i32();
                        const QRectF box = deep > 1 ? map.mapRect(s.box) : s.box;
                        in = QTransform();
                        if (rr != l && b != t) in.translate(box.x(), box.y()), in.scale(box.width() / (rr - l), box.height() / (b - t)), in.translate(-l, -t);
                        g.box = box, g.id = ++*w.id, g.angle = float(std::fmod(qint32(s.p.value(4)) / 65536. + 3600, 360));
                        g.flipH = s.flags & 0x40, g.flipV = s.flags & 0x80;
                    }
                    return true;
                }
                Shape m = s;
                if (deep > 0) m.box = in.mapRect(s.box);
                Element e;
                if (element(m, w, &e)) {
                    if (!e.role.isEmpty()) for (const Element &o : std::as_const(*to)) if (o.role == e.role) { e.role.clear(), e.index = 0; break; }
                    (deep > 0 ? g.parts : *to) << e;
                }
            } else if (r.type == 0xf003) group(r.in, w, deep > 0 ? &g.parts : to, deep + 1, in);
            return true;
        });
        if (deep > 0 && !g.parts.isEmpty()) { g.kind = Element::Group; if (g.box.isEmpty()) g.box = around(g.parts); *to << g; }
    }
    /** All that is on a slide or a master, and the ground behind it. */
    void drawing(const At &slide, const Where &w, QVector<Element> *to, Fill *ground)
    {
        const At page = child(child(slide, 0x40c), 0xf002);
        each(page, [&](Rec r) {
            if (r.type == 0xf003) group(r.in, w, to, 0, {});
            else if (r.type == 0xf004 && ground) { const Shape s = shape(r.in, false); if (s.flags & 0x400) *ground = fill(s, true); }
            return true;
        });
    }

    // ── the whole ──────────────────────────────────────────────
    At container(quint32 ref, int *type = nullptr) const
    {
        const auto i = places.constFind(ref);
        if (i == places.constEnd()) return {};
        At a = at(doc, *i);
        if (!a.has(8)) return {};
        a.u16();
        const int t = a.u16();
        const quint32 len = a.u32();
        if (type) *type = t;
        return a.part(qMin<qsizetype>(len, a.n - a.i));
    }
    Colours colours(const At &a, const Colours &was) const
    {
        At c = child(a, 0x7f0, 1);
        if (c.n < 32) return was;
        Colours o;
        for (QRgb &q : o.c) { const int r = c.u8(), g = c.u8(), b = c.u8(); c.u8(); q = qRgb(r, g, b); }
        return o;
    }
    Background &masterOf(quint32 id, const QHash<quint32, quint32> &refs, int deep = 0)
    {
        const auto had = masters.find(id);
        if (had != masters.end()) return *had;
        int type = 0;
        const At a = container(refs.value(id), &type);
        Background b;
        quint32 up = 0;
        if (type == 0x3ee && deep < 4) {
            // A master for titles has one of its own.
            At s = child(a, 0x3ef);
            s.skip(12);
            up = s.u32();
            const Background &u = masterOf(up, refs, deep + 1);
            b.kinds = u.kinds, b.colours = u.colours, b.ground = u.ground;
        }
        b.drawing = a;
        b.colours = colours(a, b.colours);
        each(a, [&](const Rec &r) { if (r.type == 0xfa3 && r.inst < 9) b.kinds.levels[r.inst] = levels(r.in, r.inst); return true; });
        if (b.kinds.levels[1].size()) for (const int k : {5, 7, 8}) if (b.kinds.levels[k].isEmpty()) b.kinds.levels[k] = b.kinds.levels[1];
        const Colours was = now;
        now = b.colours;
        MasterP m(new Master(*makeTheme(QStringLiteral("paper"), out.size)));
        m->stamp = newStamp(), m->key.clear(), m->name = QStringLiteral("Theme %1").arg(out.masters.size() + 1);
        m->elements.clear();
        int n = 1;
        const Where w{&b.kinds, nullptr, true, &n, nullptr};
        Fill ground;
        drawing(a, w, &m->elements, &ground);
        if (ground.kind == Fill::None) ground = b.ground.kind != Fill::None ? b.ground : Fill::of(Ink::of(QColor(now.c[0])));
        b.ground = m->ground = ground;
        for (Layout &l : m->layouts) {
            l.grounded = false, l.master = true;
            l.elements.erase(std::remove_if(l.elements.begin(), l.elements.end(), [](const Element &e) { return !e.isHolder(); }), l.elements.end());
        }
        const auto usually = [&](int type) { Levels v = levelsOf(type, b.kinds); for (Level &q : v) settle(&q.r), settleMark(*this, &q.p); return v; };
        m->title = usually(0), m->body = usually(1), m->other = usually(4);
        m->headFont = m->title[0].r.font, m->bodyFont = m->body[0].r.font;
        static const Slot slots_[] = {Bg1, Tx1, Bg2, Tx2, Accent1, Accent2, Hlink, Visited};
        for (int i = 0; i < 8; ++i) m->colours[size_t(slots_[i])] = now.c[i];
        m->colours[Accent3] = now.c[6], m->colours[Accent4] = now.c[2], m->colours[Accent5] = now.c[7], m->colours[Accent6] = now.c[3];
        out.masters << m;
        b.master = int(out.masters.size()) - 1;
        now = was;
        return *masters.insert(id, b);
    }

    QString read(const QString &path)
    {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return f.errorString();
        if (f.size() > (1024 << 20)) return QStringLiteral("The file is too large to open here");
        const QByteArray file = f.readAll();
        QString why, none;
        oleStream(file, {QStringLiteral("EncryptedPackage")}, &none);
        if (none.isEmpty()) return QStringLiteral("It is locked with a password, and cannot be read here");
        doc = oleStream(file, {QStringLiteral("PowerPoint Document")}, &why);
        if (!why.isEmpty()) return QStringLiteral("There is no presentation in this file");
        At user(oleStream(file, {QStringLiteral("Current User")}, &why));
        user.skip(12);
        if (user.u32() == 0xf3d1c4df) return QStringLiteral("It is locked with a password, and cannot be read here");
        quint32 edit = user.u32(), root = 0;
        pictures = officePictures(oleStream(file, {QStringLiteral("Pictures")}, &none), &old);
        // Each time it was saved what had changed was put after the rest.
        QSet<quint32> been;
        while (edit && !been.contains(edit) && been.size() < 10000) {
            been << edit;
            At a = at(doc, edit);
            a.u16();
            if (a.u16() != 0xff5) break;
            const quint32 size = a.u32();
            a.skip(8);
            const quint32 before = a.u32(), list = a.u32(), ref = a.u32();
            if (size >= 32) return QStringLiteral("It is locked with a password, and cannot be read here");
            if (!root) root = ref;
            At d = at(doc, list);
            d.skip(4);
            At p = d.part(d.u32());
            while (p.has(4)) { const quint32 v = p.u32(); for (quint32 i = 0, n = v >> 20, id = v & 0xfffff; i < n && p.has(4); ++i) { const quint32 o = p.u32(); if (!places.contains(id + i)) places.insert(id + i, o); } }
            edit = before;
        }
        int type = 0;
        const At all = container(root, &type);
        if (type != 0x3e8) return QStringLiteral("The file is damaged");
        At size = child(all, 0x3e9);
        const double w = size.i32() * UNIT, h = size.i32() * UNIT;
        out.size = QSizeF(qBound(72., w, 4032.), qBound(72., h, 4032.));
        const At surroundings = child(all, 0x3f2);
        each(child(surroundings, 0x7d5), [&](Rec r) { if (r.type == 0xfb7 && r.inst < 4096) { while (fonts.size() <= r.inst) fonts << QString(); fonts[r.inst] = r.in.chars(32, true).section(QChar(u'\0'), 0, 0); } return true; });
        each(surroundings, [&](const Rec &r) { if (r.type == 0xfa3 && r.inst == 4) other = levels(r.in, 4); return true; });
        if (other.isEmpty()) other = levels({}, 4);
        each(child(all, 0x409), [&](Rec r) {
            if (r.type != 0xfd7) return true;
            At id = child(r.in, 0xfd3);
            At to = child(r.in, 0xfba, 1);
            const QString url = to.chars(int(to.n / 2), true);
            if (safeLink(url) && !url.startsWith(QLatin1String("slide:"))) links.insert(id.u32(), url);
            return true;
        });
        each(child(child(all, 0x40b), 0xf000), [&](const Rec &r) {
            if (r.type == 0xf00b) properties(r, &usual);
            if (r.type == 0xf001) each(r.in, [&](Rec b) { if (b.type == 0xf007) { b.in.skip(28); blips << b.in.u32(); } else blips << 0xffffffff; return true; });
            return true;
        });

        struct One { quint32 ref, id; QVector<Text> texts; };
        QVector<One> slides;
        QHash<quint32, quint32> behind, notes;
        each(all, [&](const Rec &list) {
            if (list.type != 0xff0) return true;
            At a = list.in;
            // Under each slide are the words of its places, until the next one.
            At texts_;
            const auto cut = [&](qsizetype from, qsizetype to) { At p = list.in; p.i = from; return p.part(to - from); };
            qsizetype begin = 0;
            One one{0, 0, {}};
            const auto done = [&](qsizetype end) { if (one.ref && list.inst == 0 && slides.size() < MAX_SLIDES) { one.texts = texts(cut(begin, end)); slides << one; } };
            while (a.has(8)) {
                const qsizetype here = a.i;
                a.u16();
                const int t = a.u16();
                const quint32 n = a.u32();
                At p = a.part(qMin<qsizetype>(n, a.n - a.i));
                if (t != 0x3f3) continue;
                done(here);
                one.ref = p.u32(), p.skip(8), one.id = p.u32(), begin = a.i;
                if (list.inst == 1) behind.insert(one.id, one.ref);
                else if (list.inst == 2) notes.insert(one.id, one.ref);
            }
            done(list.in.n);
            return true;
        });
        struct Foot { int flags = 0; QString footer, date; };
        const auto feet = [&](const At &from, Foot was) {
            each(from, [&](const Rec &r) {
                if (r.type != 0xfd9 || (r.inst != 3 && r.inst != 0)) return true;
                At a = child(r.in, 0xfda);
                a.u16(), was.flags = a.u16();
                At d = child(r.in, 0xfba, 0), t = child(r.in, 0xfba, 2);
                was.date = d.chars(int(d.n / 2), true), was.footer = t.chars(int(t.n / 2), true);
                return false;
            });
            return was;
        };
        const Foot usually = feet(all, {});
        QHash<quint32, quint64> byId;
        for (const One &o : std::as_const(slides)) {
            const At a = container(o.ref, &type);
            if (type != 0x3ee) continue;
            At head = child(a, 0x3ef);
            head.skip(12);
            const quint32 master = head.u32(), about = head.u32();
            const int flags = head.u16();
            const Background b = masterOf(master, behind);
            now = flags & 2 ? b.colours : colours(a, b.colours);
            SlideP s(new Slide);
            s->master = b.master, s->masterShown = flags & 1;
            int n = 1;
            const Where where{&b.kinds, &o.texts, false, &n, nullptr};
            Fill ground;
            drawing(a, where, &s->elements, &ground);
            if (!(flags & 4) && ground.kind != Fill::None) s->grounded = true, s->ground = ground;
            // What stands at the foot is on the master, and shown where the slide says so.
            const Foot foot = feet(a, usually);
            if (flags & 1) {
                QSet<int> has;
                const std::function<void(const At &, const std::function<void(const At &)> &)> boxes = [](const At &page, const std::function<void(const At &)> &g) { each(child(child(child(page, 0x40c), 0xf002), 0xf003), [&](const Rec &r) { if (r.type == 0xf004) g(r.in); return true; }); };
                boxes(a, [&](const At &q) { has << shape(q, false).place; });
                boxes(b.drawing, [&](const At &q) {
                    Shape m = shape(q, false);
                    const bool shown = (m.place == 7 && foot.flags & 1) || (m.place == 8 && foot.flags & 8) || (m.place == 9 && foot.flags & 0x20);
                    if (!shown || has.contains(m.place)) return;
                    Element e;
                    const int place = m.place;
                    const Where mine{&b.kinds, nullptr, false, &n, nullptr};
                    if (!element(m, mine, &e)) return;
                    if (place != 8) {
                        const QString t = place == 7 ? foot.date : foot.footer;
                        if (t.isEmpty() || e.words.paras.isEmpty()) return;
                        Para p = e.words.paras[0];
                        Run r;
                        r.look = p.runs.isEmpty() ? p.end : p.runs[0].look, r.text = t;
                        p.runs = {r}, e.words.paras = {p};
                    }
                    s->elements << e;
                });
            }
            s->nextId = n + 1;
            At show = child(a, 0x3f9);
            if (show.n) {
                const int ms = show.i32();
                show.u32();
                const int way = show.u8(), effect = show.u8(), f2 = show.u16();
                s->hidden = f2 & 4, s->transition.click = f2 & 1;
                if (f2 & 0x400) s->transition.after = qBound(0, ms, 86400000);
                if (effect) { s->transition.kind = effect == 20 ? Transition::Push : Transition::Fade, s->transition.ms = 600, s->transition.from = quint8(way == 0 ? 0 : way == 1 ? 1 : way == 2 ? 2 : 3); if (effect != 6 && effect != 23 && effect != 20) lose("Some ways to go on to the next slide: it fades in instead"); }
            }
            bool moves = false;
            each(child(a, 0x1388), [&](const Rec &r) { if (r.type == 0x138a) each(r.in, [&](const Rec &q) { moves |= q.type == 0xf144; return true; }); return true; });
            if (moves) lose("Things that move one by one: all of a slide comes at once");
            if (about) {
                const Where none_{&b.kinds, nullptr, false, &n, nullptr};
                QVector<Element> on;
                drawing(container(notes.value(about)), none_, &on, nullptr);
                QStringList t;
                eachElement(on, [&](const Element &e) { if (e.role == QLatin1String("body") || e.words.size() > 3) t << e.words.plain(); });
                s->notes = t.join(u'\n').trimmed();
            }
            bool title = false, sub = false, body = false;
            for (const Element &e : std::as_const(s->elements)) title |= e.role == QLatin1String("title"), sub |= e.role == QLatin1String("subTitle"), body |= e.role == QLatin1String("body");
            const Master &m = *out.masters[s->master];
            s->layout = qBound(0, layoutLike(m, sub && title ? QStringLiteral("title") : body ? QStringLiteral("obj") : title ? QStringLiteral("titleOnly") : QStringLiteral("blank")), qMax(0, int(m.layouts.size()) - 1));
            byId.insert(o.id, s->uid);
            out.slides << s;
        }
        return out.slides.isEmpty() ? QStringLiteral("There are no slides in this file") : QString();
    }
};

} // namespace

QString readPpt(const QString &path, State *out, QStringList *losses)
{
    State s;
    Reader r{s, losses, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, false};
    const QString why = r.read(path);
    if (why.isEmpty()) *out = s;
    return why;
}

} // namespace deck
