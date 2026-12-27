#include "SheetPaint.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QTextLayout>

#include <algorithm>
#include <cmath>

QColor Inks::over(double a) const
{
    const auto mix = [a](int x, int y) { return int(std::lround(x + (y - x) * a)); };
    return QColor(mix(paper.red(), ink.red()), mix(paper.green(), ink.green()), mix(paper.blue(), ink.blue()));
}

// ── where things are ────────────────────────────────────────────────────────
void SheetAxis::set(double usual, const QMap<int, double> &sizes, const QMap<int, double> &grown, const QMap<int, quint8> &hidden, int count)
{
    m_usual = usual;
    m_count = count;
    m_where.clear();
    m_more.clear();
    QMap<int, double> all = grown;
    for (auto i = sizes.begin(); i != sizes.end(); ++i) all[i.key()] = i.value();
    for (auto i = hidden.begin(); i != hidden.end(); ++i) if (i.value()) all[i.key()] = 0;
    double sum = 0;
    for (auto i = all.begin(); i != all.end(); ++i) {
        m_where.push_back(i.key());
        m_more.push_back(sum += i.value() - usual);
    }
}

double SheetAxis::at(int i) const
{
    const auto k = std::lower_bound(m_where.begin(), m_where.end(), i) - m_where.begin();
    return i * m_usual + (k ? m_more[size_t(k) - 1] : 0);
}

int SheetAxis::of(double p) const
{
    if (p <= 0)
        return next(-1, 1);
    int lo = 0, hi = m_count - 1;
    while (lo < hi) {                       // the last that begins at or before it
        const int mid = lo + (hi - lo + 1) / 2;
        if (at(mid) <= p) lo = mid; else hi = mid - 1;
    }
    while (lo > 0 && size(lo) <= 0) --lo;
    return lo;
}

int SheetAxis::next(int i, int step) const
{
    int k = i + step;
    while (k >= 0 && k < m_count && size(k) <= 0) k += step;
    return k < 0 || k >= m_count ? qBound(0, i, m_count - 1) : k;
}

// ── looks that depend on the value ──────────────────────────────────────────
void SheetRules::prepare(const SheetData &s)
{
    m_sheet = s.id;
    m_ready.clear();
    for (const Rule &r : s.meta.rules) {
        Ready q;
        if (r.kind == Rule::Compare || r.kind == Rule::Formula)
            for (const QString &f : r.a) q.f.push_back(m_core.parse(f, nullptr, s.id));
        QList<double> all;
        const bool numbers = r.kind == Rule::Top || r.kind == Rule::Average || r.kind == Rule::Scale || r.kind == Rule::Bar;
        if (numbers || r.kind == Rule::Twice || r.kind == Rule::Once)
            for (const Box &b : r.where)
                s.each(b, [&](int, int, Cell &x) {
                    if (numbers) { if (x.kind == Value::Number) all << x.n; }
                    else if (x.kind != Value::Empty) ++q.count[show(x.value(), {}).toCaseFolded()];
                });
        std::sort(all.begin(), all.end());
        const auto percentile = [&](double p) {
            if (all.isEmpty()) return 0.0;
            const double k = qBound(0.0, p, 1.0) * (double(all.size()) - 1);
            const int i = int(k);
            return i + 1 < all.size() ? all[i] + (all[i + 1] - all[i]) * (k - i) : all[i];
        };
        if (r.kind == Rule::Top && !all.isEmpty()) {
            const qsizetype n = qBound<qsizetype>(1, r.percent ? all.size() * r.rank / 100 : r.rank, all.size());
            q.marks << (r.bottom ? all[n - 1] : all[all.size() - n]);
        } else if (r.kind == Rule::Average && !all.isEmpty()) {
            double sum = 0;
            for (double v : all) sum += v;
            q.marks << sum / double(all.size());
        } else if (numbers) {
            const double lo = all.isEmpty() ? 0 : all.first(), hi = all.isEmpty() ? 0 : all.last();
            for (const Rule::Stop &p : r.stops) {
                if (p.type == QLatin1String("color")) continue;
                const double v = p.value.toDouble();
                if (p.type == QLatin1String("min")) q.marks << (r.kind == Rule::Bar ? qMin(0.0, lo) : lo);
                else if (p.type == QLatin1String("max")) q.marks << hi;
                else if (p.type == QLatin1String("percent")) q.marks << lo + (hi - lo) * v / 100;
                else if (p.type == QLatin1String("percentile")) q.marks << percentile(v / 100);
                else { const Value w = m_core.ask(p.value, s, 0, 0); q.marks << (w.kind == Value::Number ? w.n : v); }
            }
        }
        m_ready.push_back(std::move(q));
    }
}

bool SheetRules::holds(const SheetData &s, const Rule &r, Ready &q, int row, int col, const Cell *x)
{
    const Value v = x ? x->value() : Value();
    const auto asked = [&](size_t i) { return i < q.f.size() && q.f[i] ? m_core.ask(q.f[i].get(), s, row, col, row - r.where[0].r1, col - r.where[0].c1) : Value(); };
    switch (r.kind) {
    case Rule::Compare: {
        if (v.kind == Value::Error || (v.kind == Value::Empty && r.op != QLatin1String("equal"))) return false;
        const Value a = asked(0);
        if (a.kind == Value::Error) return false;
        const int k = compareValues(v, a);
        if (r.op == QLatin1String("greaterThan")) return k > 0;
        if (r.op == QLatin1String("greaterThanOrEqual")) return k >= 0;
        if (r.op == QLatin1String("lessThan")) return k < 0;
        if (r.op == QLatin1String("lessThanOrEqual")) return k <= 0;
        if (r.op == QLatin1String("equal")) return !k;
        if (r.op == QLatin1String("notEqual")) return k;
        const Value b = asked(1);
        const bool in = compareValues(v, compareValues(a, b) <= 0 ? a : b) >= 0 && compareValues(v, compareValues(a, b) <= 0 ? b : a) <= 0;
        return r.op == QLatin1String("between") ? in : r.op == QLatin1String("notBetween") && !in;
    }
    case Rule::Formula: { const Value a = asked(0); return (a.kind == Value::Bool || a.kind == Value::Number) && a.n != 0; }
    case Rule::Contains: return v.kind != Value::Error && show(v, {}).contains(r.a.value(0), Qt::CaseInsensitive) && v.kind != Value::Empty;
    case Rule::NotContains: return !show(v, {}).contains(r.a.value(0), Qt::CaseInsensitive);
    case Rule::Begins: return show(v, {}).startsWith(r.a.value(0), Qt::CaseInsensitive) && v.kind != Value::Empty;
    case Rule::Ends: return show(v, {}).endsWith(r.a.value(0), Qt::CaseInsensitive) && v.kind != Value::Empty;
    case Rule::Blank: return show(v, {}).trimmed().isEmpty();
    case Rule::NotBlank: return !show(v, {}).trimmed().isEmpty();
    case Rule::Errors: return v.kind == Value::Error;
    case Rule::NoErrors: return v.kind != Value::Error;
    case Rule::Top: return v.kind == Value::Number && !q.marks.isEmpty() && (r.bottom ? v.n <= q.marks[0] : v.n >= q.marks[0]);
    case Rule::Average: return v.kind == Value::Number && !q.marks.isEmpty() && (r.bottom ? v.n < q.marks[0] : v.n > q.marks[0]);
    case Rule::Twice: return v.kind != Value::Empty && q.count.value(show(v, {}).toCaseFolded()) > 1;
    case Rule::Once: return v.kind != Value::Empty && q.count.value(show(v, {}).toCaseFolded()) == 1;
    default: return false;
    }
}

SheetRules::Over SheetRules::at(const SheetData &s, int r, int c, const Cell *x)
{
    Over o;
    if (s.meta.rules.isEmpty())
        return o;
    if (m_sheet != s.id || m_ready.size() != size_t(s.meta.rules.size()))
        prepare(s);
    for (int i = 0; i < s.meta.rules.size(); ++i) {
        const Rule &q = s.meta.rules[i];
        if (std::none_of(q.where.begin(), q.where.end(), [&](const Box &b) { return b.has(r, c); }))
            continue;
        Ready &ready = m_ready[size_t(i)];
        if (q.kind == Rule::Scale) {
            if (!x || x->kind != Value::Number || ready.marks.size() < 2 || o.fill.isValid()) continue;
            int k = 0;
            while (k + 2 < ready.marks.size() && x->n > ready.marks[k + 1]) ++k;
            const double a = ready.marks[k], b = ready.marks[k + 1], t = b > a ? qBound(0.0, (x->n - a) / (b - a), 1.0) : 0;
            const QColor f = QColor::fromRgba(q.stops[k].color | 0xff000000u), g = QColor::fromRgba(q.stops[k + 1].color | 0xff000000u);
            o.fill = QColor(int(f.red() + (g.red() - f.red()) * t), int(f.green() + (g.green() - f.green()) * t), int(f.blue() + (g.blue() - f.blue()) * t));
            o.any = true;
            continue;
        }
        if (q.kind == Rule::Bar) {
            if (!x || x->kind != Value::Number || ready.marks.size() < 2) continue;
            const double a = ready.marks[0], b = ready.marks[1];
            o.bar = b > a ? qBound(0.0, (x->n - a) / (b - a), 1.0) : 0;
            for (const Rule::Stop &p : q.stops) if (p.type == QLatin1String("color") && p.color) o.barInk = QColor::fromRgba(p.color);
            o.any = true;
            continue;
        }
        if (!holds(s, q, ready, r, c, x))
            continue;
        o.any = true;
        // The first that says something about it is right.
        const Style &l = q.look;
        o.look.bold |= l.bold, o.look.italic |= l.italic, o.look.strike |= l.strike;
        if (!o.look.underline) o.look.underline = l.underline;
        if (!o.look.ink) o.look.ink = l.ink;
        if (!o.look.fill) o.look.fill = l.fill;
        if (o.look.format.isEmpty()) o.look.format = l.format;
        for (auto e : {&Style::left, &Style::right, &Style::top, &Style::bottom}) if (!(o.look.*e).kind) o.look.*e = l.*e;
        if (q.stop) break;
    }
    return o;
}

// ── drawing cells ───────────────────────────────────────────────────────────
QString SheetPainter::family(const QString &name)
{
    static QHash<QString, QString> known;
    const auto i = known.constFind(name);
    if (i != known.constEnd())
        return *i;
    static const QStringList plain{"", "calibri", "aptos", "aptos narrow", "arial", "helvetica", "segoe ui", "verdana", "tahoma", "liberation sans", "carlito", "inter"};
    QString f = QStringLiteral("Inter");
    if (!plain.contains(name.toLower()) && QFontDatabase::families().contains(name, Qt::CaseInsensitive))
        f = name;
    return *known.insert(name, f);
}

QFont SheetPainter::font(const Style &s) const
{
    QFont f(family(s.font.isEmpty() ? m_core.font : s.font));
    // Inter is wider than what these files are mostly written in.
    f.setPixelSize(qMax(1, int(std::lround((s.size > 0 ? s.size : m_core.size) * 1.18 * zoom))));
    f.setWeight(s.bold ? QFont::DemiBold : QFont::Normal);
    f.setItalic(s.italic);
    f.setUnderline(s.underline);
    f.setStrikeOut(s.strike);
    return f;
}

QColor SheetPainter::colorOf(quint32 c, const Inks &i, const QColor &fill)
{
    const auto light = [](const QColor &x) { return 0.299 * x.redF() + 0.587 * x.greenF() + 0.114 * x.blueF(); };
    if (c) {
        const QColor x = QColor::fromRgba(c);
        // Black written on white paper is ink; on a dark page that is white.
        if (!fill.isValid() && i.dark && light(x) < 0.2 && qMax(x.red(), qMax(x.green(), x.blue())) < 70) return i.ink;
        return x;
    }
    if (!fill.isValid()) return i.ink;
    return light(fill) > 0.55 ? QColor(0x14, 0x14, 0x14) : QColor(0xfa, 0xfa, 0xfa);
}

QString SheetPainter::fitting(const Value &v, const Style &s, const QFont &f, double room, bool *hashes) const
{
    QString t = show(v, s.format);
    if (v.kind != Value::Number)
        return t;
    const QFontMetricsF m(f);
    if (m.horizontalAdvance(t) <= room)
        return t;
    if (s.format.isEmpty()) {
        // Fewer digits after the point do no harm.
        const bool tiny = v.n != 0 && std::fabs(v.n) < 1e-4, huge = std::fabs(v.n) >= 1e11;
        for (int d = 10; d > 0; --d) {
            QString u = QString::number(v.n, tiny || huge ? 'E' : 'f', d - 1);
            if (!tiny && !huge && u.contains(u'.')) { while (u.endsWith(u'0')) u.chop(1); if (u.endsWith(u'.')) u.chop(1); }
            if (m.horizontalAdvance(u) <= room) return u;
        }
    }
    *hashes = true;
    return QString(qMax(1, int(room / qMax(1.0, m.horizontalAdvance(u'#')))), u'#');
}

static QColor formatInk(const QString &f, double v, const Inks &i)
{
    if (!f.contains(u'['))
        return {};
    const QStringList s = f.split(u';');
    const QString one = v < 0 && s.size() > 1 ? s[1] : v == 0 && s.size() > 2 ? s[2] : s[0];
    static const QHash<QString, QColor> all{{"red", {0xd0, 0x30, 0x30}}, {"blue", {0x30, 0x50, 0xd0}}, {"green", {0x20, 0x90, 0x40}}, {"yellow", {0xc0, 0xa0, 0}}, {"magenta", {0xc0, 0x30, 0xc0}}, {"cyan", {0, 0xa0, 0xa0}}, {"black", {}}, {"white", {0xff, 0xff, 0xff}}};
    const int a = int(one.indexOf(u'[')), b = int(one.indexOf(u']'));
    const QColor c = a >= 0 && b > a ? all.value(one.mid(a + 1, b - a - 1).toLower()) : QColor();
    return c.isValid() && i.dark ? c.lighter(140) : c;
}

static void edge(QPainter &p, const Edge &e, QPointF a, QPointF b, const Inks &i, double zoom)
{
    if (!e.kind) return;
    QColor c = e.color ? QColor::fromRgba(e.color) : i.ink;
    if (e.color && i.dark && c.lightnessF() < 0.12) c = i.ink;
    if (e.kind == Edge::Hair) c.setAlphaF(0.45f);
    const double w = (e.kind == Edge::Medium ? 2 : e.kind == Edge::Thick ? 3 : 1) * qMax(1.0, std::round(zoom));
    QPen pen(c, w, e.kind == Edge::Dashed ? Qt::DashLine : e.kind == Edge::Dotted || e.kind == Edge::Hair ? Qt::DotLine : Qt::SolidLine, Qt::FlatCap);
    p.setPen(pen);
    // Lines of an odd width lie on half pixels, or they are drawn grey.
    const double h = std::fmod(w, 2) ? -0.5 : 0;
    const bool across = a.y() == b.y();
    const QPointF d = across ? QPointF(0, h) : QPointF(h, 0);
    if (e.kind == Edge::Double) {
        const QPointF k = across ? QPointF(0, 1) : QPointF(1, 0);
        p.drawLine(a + d - k, b + d - k);
        p.drawLine(a + d + k, b + d + k);
    } else {
        p.drawLine(a + d, b + d);
    }
}

void SheetPainter::cells(QPainter &p, const SheetData &s, const SheetAxis &rows, const SheetAxis &cols, const Box &box, QPointF origin, const QRectF &clip, int skipR, int skipC)
{
    p.save();
    p.setClipRect(clip);
    const double x0 = cols.at(box.c1), y0 = rows.at(box.r1);
    const auto X = [&](int c) { return std::round(origin.x() + (cols.at(c) - x0) * zoom); };
    const auto Y = [&](int r) { return std::round(origin.y() + (rows.at(r) - y0) * zoom); };
    std::vector<double> xs, ys;
    for (int c = box.c1; c <= box.c2 + 1; ++c) xs.push_back(X(c));
    for (int r = box.r1; r <= box.r2 + 1; ++r) ys.push_back(Y(r));
    // The lines first; what has a fill hides them.
    if (lines && s.meta.grid) {
        p.setPen(QPen(inks.over(0.085), 1));
        QList<QLineF> all;
        for (size_t i = 1; i < xs.size(); ++i) all << QLineF(xs[i] - 0.5, clip.top(), xs[i] - 0.5, qMin(clip.bottom(), ys.back()));
        for (size_t i = 1; i < ys.size(); ++i) all << QLineF(clip.left(), ys[i] - 0.5, qMin(clip.right(), xs.back()), ys[i] - 0.5);
        p.drawLines(all);
    }
    QList<const Box *> merged;
    for (const Box &b : s.meta.merges) if (b.meets(box)) merged << &b;
    const auto inMerge = [&](int r, int c) -> const Box * { for (const Box *b : merged) if (b->has(r, c)) return b; return nullptr; };

    struct Line { Edge e; QPointF a, b; };
    QList<Line> borders;
    std::vector<Put> texts;
    texts.reserve(512);
    const auto one = [&](int r, int c, const QRectF &q, const Cell *x) {
        const int id = m_core.styleAt(s, r, c);
        const Style &base = m_core.style(id);
        const SheetRules::Over o = m_rules.at(s, r, c, x);
        QColor fill = o.look.fill ? QColor::fromRgba(o.look.fill) : o.fill.isValid() ? o.fill : base.fill ? QColor::fromRgba(base.fill) : QColor();
        if (fill.isValid()) p.fillRect(q, fill);
        if (o.bar >= 0) {
            QColor b = o.barInk.isValid() ? o.barInk : inks.ink;
            b.setAlphaF(o.barInk.isValid() ? 0.45f : 0.16f);
            p.fillRect(QRectF(q.left() + 2, q.top() + 2, (q.width() - 5) * o.bar, q.height() - 5), b);
        }
        const auto e = [&](Edge Style::*k) -> const Edge & { return (o.look.*k).kind ? o.look.*k : base.*k; };
        if (e(&Style::left).kind) borders << Line{e(&Style::left), q.topLeft(), q.bottomLeft()};
        if (e(&Style::right).kind) borders << Line{e(&Style::right), q.topRight(), q.bottomRight()};
        if (e(&Style::top).kind) borders << Line{e(&Style::top), q.topLeft(), q.topRight()};
        if (e(&Style::bottom).kind) borders << Line{e(&Style::bottom), q.bottomLeft(), q.bottomRight()};
        if (!x || x->kind == Value::Empty || (r == skipR && c == skipC)) return;
        Put t;
        t.look = &base;
        const bool changed = o.any && (o.look.bold || o.look.italic || o.look.strike || o.look.underline || !o.look.format.isEmpty());
        t.own = base;
        if (changed) {
            t.own.bold |= o.look.bold, t.own.italic |= o.look.italic, t.own.strike |= o.look.strike;
            if (o.look.underline) t.own.underline = o.look.underline;
            if (!o.look.format.isEmpty()) t.own.format = o.look.format;
        }
        const Value v = x->value();
        const double pad = 4 * zoom;
        t.where = q;
        const QFont f = font(t.own);
        bool hashes = false;
        t.text = base.turn ? show(v, t.own.format) : fitting(v, t.own, f, q.width() - pad * 1.5 - base.indent * 9 * zoom, &hashes);
        if (t.text.isEmpty()) return;
        t.ink = colorOf(o.look.ink ? o.look.ink : base.ink, inks, fill);
        if (v.kind == Value::Number && !base.ink && !o.look.ink)
            if (const QColor k = formatInk(t.own.format, v.n, inks); k.isValid()) t.ink = k;
        if (v.kind == Value::Error && !base.ink && !fill.isValid()) t.ink = inks.muted;
        t.h = base.h == Style::Left || base.h == Style::Fill || base.h == Style::Justify ? Qt::AlignLeft : base.h == Style::Center || base.h == Style::Across ? Qt::AlignHCenter : base.h == Style::Right ? Qt::AlignRight
            : v.kind == Value::Text ? Qt::AlignLeft : v.kind == Value::Number ? Qt::AlignRight : Qt::AlignHCenter;
        t.room = q;
        t.size = QFontMetricsF(f).horizontalAdvance(t.text);
        // Words that are too long run on over empty cells.
        if (v.kind == Value::Text && !base.wrap && !base.turn && base.h != Style::Fill && !inMerge(r, c) && t.size > q.width() - 2 * pad) {
            double more = t.size + 2 * pad - q.width(), left = t.h == Qt::AlignRight ? more : t.h == Qt::AlignHCenter ? more / 2 : 0, right = more - left;
            for (int k = c + 1; right > 0 && k < MAX_COLS && k < c + 60 && !s.full(r, k) && !inMerge(r, k); ++k) { const double w = cols.size(k) * zoom; t.room.setRight(t.room.right() + w); right -= w; }
            for (int k = c - 1; left > 0 && k >= 0 && k > c - 60 && !s.full(r, k) && !inMerge(r, k); --k) { const double w = cols.size(k) * zoom; t.room.setLeft(t.room.left() - w); left -= w; }
        }
        texts.push_back(std::move(t));
    };
    const bool rowLooks = !s.meta.rowStyles.isEmpty(), colLooks = !s.meta.colStyles.isEmpty(), rules = !s.meta.rules.isEmpty();
    for (int c = box.c1; c <= box.c2; ++c) {
        const size_t i = size_t(c - box.c1);
        if (xs[i + 1] <= xs[i]) continue;
        const bool plain = !rules && !rowLooks && !(colLooks && s.meta.colStyles.contains(c));
        for (int r = box.r1; r <= box.r2; ++r) {
            const size_t k = size_t(r - box.r1);
            if (ys[k + 1] <= ys[k]) continue;
            const Cell *x = s.at(r, c);
            if ((plain && (!x || x->blank())) || (!merged.isEmpty() && inMerge(r, c))) continue;
            one(r, c, QRectF(xs[i], ys[k], xs[i + 1] - xs[i], ys[k + 1] - ys[k]), x);
        }
    }
    for (const Box *b : merged) {
        const QRectF q(QPointF(X(b->c1), Y(b->r1)), QPointF(X(b->c2 + 1), Y(b->r2 + 1)));
        p.fillRect(q.adjusted(0, 0, -1, -1), inks.paper);
        one(b->r1, b->c1, q, s.at(b->r1, b->c1));
    }
    // What begins left of what is seen may run on into it.
    if (box.c1 > 0)
        for (int r = box.r1; r <= box.r2; ++r) {
            if (s.full(r, box.c1)) continue;
            for (int c = box.c1 - 1; c >= 0 && c > box.c1 - 30; --c)
                if (const Cell *x = s.at(r, c); x && x->kind != Value::Empty) {
                    if (x->kind == Value::Text && !inMerge(r, c) && cols.size(c) > 0 && rows.size(r) > 0) {
                        const size_t n = texts.size();
                        const auto keep = borders;
                        one(r, c, QRectF(QPointF(X(c), Y(r)), QPointF(X(c + 1), Y(r + 1))), x);
                        borders = keep;
                        if (texts.size() > n && texts.back().room.right() <= clip.left()) texts.pop_back();
                    }
                    break;
                }
        }
    for (const Line &l : borders) edge(p, l.e, l.a, l.b, inks, zoom);
    for (const Put &t : texts) {
        const Style &b = *t.look;
        p.setFont(font(t.own));
        p.setPen(t.ink);
        const double pad = 4 * zoom, in = b.indent * 9 * zoom;
        const Qt::Alignment v = b.v == Style::Top ? Qt::AlignTop : b.v == Style::Middle ? Qt::AlignVCenter : Qt::AlignBottom;
        const QRectF q = t.where.adjusted(pad + (t.h == Qt::AlignLeft ? in : 0), 1, -pad - (t.h == Qt::AlignRight ? in : 0), -2);
        if (b.turn) {
            p.save();
            p.setClipRect(t.where, Qt::IntersectClip);
            if (b.turn == 255) {
                QString down;
                for (const QChar ch : t.text) down += QString(ch) + u'\n';
                p.drawText(q, int(Qt::AlignHCenter | v), down.chopped(1));
            } else {
                const QFontMetricsF m(p.font());
                const double w = t.size, h = m.height(), a = b.turn * M_PI / 180, high = std::fabs(w * std::sin(a)) + h * std::cos(a);
                const double cy = b.v == Style::Top ? q.top() + high / 2 : b.v == Style::Middle ? q.center().y() : q.bottom() - high / 2;
                const double wide = w * std::cos(a) + std::fabs(h * std::sin(a));
                p.translate(t.h == Qt::AlignLeft ? q.left() + wide / 2 : t.h == Qt::AlignRight ? q.right() - wide / 2 : q.center().x(), cy);
                p.rotate(-b.turn);
                p.drawText(QRectF(-w / 2 - 2, -h / 2, w + 4, h), int(Qt::AlignCenter), t.text);
            }
            p.restore();
            continue;
        }
        const bool wraps = b.wrap || b.h == Style::Justify;
        if (wraps) {
            p.save();
            p.setClipRect(t.where, Qt::IntersectClip);
            const QRectF need = p.boundingRect(QRectF(0, 0, q.width(), 1e6), int(Qt::TextWordWrap | t.h), t.text);
            // What does not fit is cut off at its end, not at both.
            p.drawText(need.height() > q.height() ? QRectF(q.left(), q.top(), q.width(), 1e6) : q, int(Qt::TextWordWrap | t.h | (need.height() > q.height() ? Qt::Alignment(Qt::AlignTop) : v)), t.text);
            p.restore();
            continue;
        }
        QString line = t.text;
        line.replace(u'\n', u' ');
        const double over = t.size - q.width();
        QRectF w = q;
        if (over > 0) w.adjust(t.h == Qt::AlignRight ? -over : t.h == Qt::AlignHCenter ? -over / 2 : 0, 0, t.h == Qt::AlignLeft ? over : t.h == Qt::AlignHCenter ? over / 2 : 0, 0);
        const bool cut = w.left() < t.room.left() || w.right() > t.room.right() || QFontMetricsF(p.font()).height() > t.where.height() + 6;
        if (cut) { p.save(); p.setClipRect(t.room, Qt::IntersectClip); }
        p.drawText(w.adjusted(-2, -20, 2, 0).adjusted(t.h == Qt::AlignLeft ? 2 : 0, v == Qt::AlignTop ? 20 : 0, t.h == Qt::AlignRight ? -2 : 0, v == Qt::AlignTop ? 40 : 0)
                       .adjusted(0, v == Qt::AlignVCenter ? 0 : 0, 0, v == Qt::AlignVCenter ? 20 : 0), int(Qt::TextSingleLine | t.h | v), line);
        if (cut) p.restore();
    }
    p.restore();
}

double SheetPainter::wantsHeight(const SheetData &s, int r, const SheetAxis &cols) const
{
    double high = 0;
    for (int c = 0; c < int(s.cols.size()); ++c) {
        const Cell *x = s.at(r, c);
        if (!x || x->kind == Value::Empty) continue;
        const Style &b = m_core.style(m_core.styleAt(s, r, c));
        if (!b.size && !b.wrap && !b.turn) continue;
        const Box *m = s.mergeAt(r, c);
        if (m && m->rows() > 1) continue;
        const QFontMetricsF f(font(b));
        double h = f.height();
        const QString t = show(x->value(), b.format);
        if (b.turn && b.turn != 255) h = std::fabs(f.horizontalAdvance(t) * std::sin(b.turn * M_PI / 180)) + h;
        else if (b.wrap && x->kind == Value::Text) h = f.boundingRect(QRectF(0, 0, qMax(8.0, (m ? cols.at(m->c2 + 1) - cols.at(m->c1) : cols.size(c)) * zoom - 8 * zoom - b.indent * 9 * zoom), 1e6), Qt::TextWordWrap, t).height();
        high = qMax(high, h);
    }
    return high ? std::ceil(high / zoom) + 4 : 0;
}

double SheetPainter::wantsWidth(const SheetData &s, int c, int rows) const
{
    double wide = 0;
    int left = 200000;              // more would only take time
    s.each({0, c, rows - 1, c}, [&](int r, int, Cell &x) {
        if (x.kind == Value::Empty || --left < 0) return;
        const Box *m = s.meta.merges.isEmpty() ? nullptr : s.mergeAt(r, c);
        if (m && m->cols() > 1) return;
        const Style &b = m_core.style(m_core.styleAt(s, r, c));
        const QFontMetricsF f(font(b));
        double w = 0;
        for (const QString &l : show(x.value(), b.format).split(u'\n')) w = qMax(w, f.horizontalAdvance(l.left(300)));
        if (b.turn) w = b.turn == 255 ? f.height() : std::fabs(w * std::cos(b.turn * M_PI / 180)) + f.height();
        wide = qMax(wide, w + b.indent * 9);
    });
    return wide ? qMin(600.0, std::ceil(wide / zoom) + 10) : 0;
}
