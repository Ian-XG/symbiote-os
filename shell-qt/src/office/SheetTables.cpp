#include "SheetCall.h"

#include <algorithm>
#include <cmath>
#include <numeric>

/* Looking things up, and functions whose answer is a block. */

static Value notEmpty(const Value &v) { return v.kind == Value::Empty ? Value::num(0) : v; }

/** A place as the answer; Functions.cpp takes it from here. */
static Value place(Call &c, const Ref &r)
{
    Arg a;
    a.isRef = true;
    a.ref = r;
    c.e.names.emplace_back(QStringLiteral("="), a);
    return {};
}

/** A row or a column of an area, gone along as one line. */
struct Line {
    const Area &a;
    bool down;
    int size() const { return down ? a.rows : a.cols; }
    int full() const { return down ? a.fullRows : a.fullCols; }
    Value at(int i) const { return down ? a.at(i, 0) : a.at(0, i); }
};

static bool sameKind(const Value &a, const Value &b)
{
    return a.kind == b.kind;
}

/** Where exactly this stands, * and ? standing for anything if `wild`. */
static int exactly(Call &c, const Line &l, const Value &what, bool wild, bool backwards = false)
{
    const bool pattern = wild && what.kind == Value::Text && (what.s.contains(u'*') || what.s.contains(u'?') || what.s.contains(u'~'));
    if (l.down && l.a.a.isRef && !pattern && !backwards) {
        Ref r = l.a.a.ref;
        r.c2 = r.c1;
        const int at = c.w.find(r, what);
        if (at >= -1) return at;
    }
    Criterion k(what);
    if (pattern) { k.op = Node::Eq; k.what = what; k.wild = true; k.blank = false; }
    const int n = l.full();
    for (int j = 0; j < n && !c.w.stop; ++j) {
        const int i = backwards ? n - 1 - j : j;
        const Value v = l.at(i);
        if (pattern ? k.fits(v.kind, v.n, v.s) : sameKind(v, what) && !v.isError() && !compareValues(v, what)) return i;
    }
    return -1;
}

/** The last that is not larger (`up`: rising order), or not smaller, in a line that is in order. */
static int inOrder(Call &c, const Line &l, const Value &what, bool up)
{
    int lo = 0, hi = l.full() - 1, best = -1;
    while (lo <= hi && !c.w.stop) {
        const int mid = lo + (hi - lo) / 2;
        // Past what is of another kind; that has no place in the order.
        int at = mid;
        Value v = l.at(at);
        while (at <= hi && (v.kind != what.kind)) v = ++at <= hi ? l.at(at) : Value();
        if (at > hi) { hi = mid - 1; continue; }
        const int k = compareValues(v, what);
        if (up ? k <= 0 : k >= 0) { best = at; lo = at + 1; }
        else hi = mid - 1;
    }
    return best;
}

/** 0 exact, -1 or the next smaller, 1 or the next larger, 2 wild; `way` 1 from the front, -1 from the back. */
static int xmatch(Call &c, const Line &l, const Value &what, int mode, int way)
{
    const bool back = way == -1;
    if (what.isError()) return -1;
    if (what.kind == Value::Empty) {
        for (int i = 0; i < l.size(); ++i) if (l.at(i).kind == Value::Empty) return i;
        return -1;
    }
    const int e = exactly(c, l, what, mode == 2, back);
    if (e >= 0 || mode == 0 || mode == 2) return e;
    int best = -1;
    Value bv;
    const int n = l.full();
    for (int j = 0; j < n && !c.w.stop; ++j) {
        const int i = back ? n - 1 - j : j;
        const Value v = l.at(i);
        if (!sameKind(v, what)) continue;
        const int k = compareValues(v, what);
        if (mode < 0 ? k > 0 : k < 0) continue;
        if (best < 0 || (mode < 0 ? compareValues(v, bv) > 0 : compareValues(v, bv) < 0)) { best = i; bv = v; }
    }
    return best;
}

static Value lookupIn(Call &c, bool down)
{
    const Value what = notEmpty(c.one(0));
    const Area a = c.area(1);
    const qint64 which = c.whole(2);
    const bool near = c.yes(3, true);
    if (c.failed) return {};
    if (which < 1) return Value::error("#VALUE!");
    if (which > (down ? a.cols : a.rows)) return Value::error("#REF!");
    const Line l{a, down};
    const int at = near ? inOrder(c, l, what, true) : exactly(c, l, what, true);
    if (at < 0) return Value::error("#N/A");
    return notEmpty(down ? a.at(at, int(which) - 1) : a.at(int(which) - 1, at));
}

static Value match(Call &c)
{
    const Value what = notEmpty(c.one(0));
    const Area a = c.area(1);
    const double how = c.num(2, 1);
    if (c.failed) return {};
    if (a.rows > 1 && a.cols > 1) return Value::error("#N/A");
    const Line l{a, a.cols == 1};
    int at = -1;
    if (how == 0) at = exactly(c, l, what, true);
    else if (how > 0) at = inOrder(c, l, what, true);
    else {
        for (int i = 0; i < l.full(); ++i) {
            const Value v = l.at(i);
            if (!sameKind(v, what)) continue;
            const int k = compareValues(v, what);
            if (k < 0) break;
            at = i;
            if (k == 0) break;
        }
    }
    return at < 0 ? Value::error("#N/A") : Value::num(at + 1);
}

static Value lookup(Call &c)
{
    const Value what = notEmpty(c.one(0));
    const Area a = c.area(1);
    if (c.failed) return {};
    const bool down = a.rows >= a.cols;
    const Line l{a, down};
    const int at = inOrder(c, l, what, true);
    if (at < 0) return Value::error("#N/A");
    if (c.count() < 3) return notEmpty(down ? a.at(at, a.cols - 1) : a.at(a.rows - 1, at));
    const Area r = c.area(2);
    if (c.failed) return {};
    if (r.rows > 1 && r.cols > 1) return Value::error("#N/A");
    const Line o{r, r.cols == 1};
    return at < o.size() ? notEmpty(o.at(at)) : Value::error("#N/A");
}

static Value xlookup(Call &c)
{
    const Value what = c.one(0);
    const Area a = c.area(1), r = c.area(2);
    const int mode = int(c.whole(4)), way = int(c.whole(5, 1));
    if (c.failed) return {};
    if (a.rows > 1 && a.cols > 1) return Value::error("#VALUE!");
    const bool down = a.cols == 1 && (a.rows > 1 || r.rows == 1);
    if (down ? r.rows != a.rows : r.cols != a.cols) return Value::error("#VALUE!");
    const int at = xmatch(c, Line{a, down}, what, mode, way < 0 ? -1 : 1);
    if (at < 0) return c.has(3) ? c.e.deref(c.a[3]) : Value::error("#N/A");
    if (r.a.isRef) {
        Ref p = r.a.ref;
        if (down) p.r1 = p.r2 = p.r1 + at; else p.c1 = p.c2 = p.c1 + at;
        p.wholeCols = p.wholeRows = false;
        return place(c, p);
    }
    Value out = down ? blockOf(1, r.cols) : blockOf(r.rows, 1);
    for (int i = 0; i < out.cells->size(); ++i) (*out.cells)[i] = down ? r.at(at, i) : r.at(i, at);
    return out.cells->size() == 1 ? out.at(0, 0) : out;
}

static Value indexIn(Call &c)
{
    const Area a = c.area(0);
    qint64 r = c.whole(1), k = c.whole(2);
    if (c.failed) return {};
    if (c.count() < 3 && a.rows == 1) { k = r; r = a.cols == 1 ? r : 1; if (a.cols == 1) k = 1; }
    if (r < 0 || k < 0) return Value::error("#VALUE!");
    if (r > a.rows || k > a.cols) return Value::error("#REF!");
    if (c.count() < 3 && k == 0 && a.cols == 1) k = 1;
    if (a.a.isRef) {
        Ref p = a.a.ref;
        if (r) p.r1 = p.r2 = p.r1 + int(r) - 1;
        if (k) p.c1 = p.c2 = p.c1 + int(k) - 1;
        if (r) p.wholeCols = false;
        if (k) p.wholeRows = false;
        p.block = !r || !k;
        return place(c, p);
    }
    if (r && k) return a.at(int(r) - 1, int(k) - 1);
    Value out = blockOf(r ? 1 : a.rows, k ? 1 : a.cols);
    if (out.isError()) return out;
    for (int i = 0; i < out.rows; ++i) for (int j = 0; j < out.cols; ++j) out.at(i, j) = a.at(r ? int(r) - 1 : i, k ? int(k) - 1 : j);
    return out;
}

static Value offset(Call &c)
{
    Ref r = c.a[0].ref;
    const qint64 down = c.whole(1), right = c.whole(2);
    qint64 h = c.whole(3, r.r2 - r.r1 + 1), w = c.whole(4, r.c2 - r.c1 + 1);
    if (c.failed) return {};
    if (!h || !w) return Value::error("#REF!");
    qint64 r1 = r.r1 + down, c1 = r.c1 + right;
    if (h < 0) { r1 += h + 1; h = -h; }
    if (w < 0) { c1 += w + 1; w = -w; }
    if (r1 < 0 || c1 < 0 || r1 + h > MAX_ROWS || c1 + w > MAX_COLS) return Value::error("#REF!");
    r.r1 = int(r1), r.c1 = int(c1), r.r2 = int(r1 + h - 1), r.c2 = int(c1 + w - 1);
    r.block = h > 1 || w > 1;
    r.wholeCols = r.wholeRows = false;
    return place(c, r);
}

static Value indirect(Call &c)
{
    const QString s = c.text(0).trimmed();
    if (c.failed) return {};
    const QList<Piece> p = pieces(s);
    if (p.size() != 1 || p[0].kind != Piece::Reference || !c.yes(1, true)) return Value::error("#REF!");
    if (!p[0].ref.sheet.isEmpty() && !c.w.knowsSheet(p[0].ref.sheet)) return Value::error("#REF!");
    return place(c, p[0].ref);
}

static Value address(Call &c)
{
    const qint64 r = c.whole(0), k = c.whole(1), how = c.whole(2, 1);
    const bool a1 = c.yes(3, true);
    if (c.failed) return {};
    if (r < 1 || k < 1 || r > MAX_ROWS || k > MAX_COLS || how < 1 || how > 4) return Value::error("#VALUE!");
    QString s;
    if (a1) {
        Ref x;
        x.r1 = x.r2 = int(r) - 1, x.c1 = x.c2 = int(k) - 1;
        x.ar1 = how == 1 || how == 2, x.ac1 = how == 1 || how == 3;
        x.sheet = c.text(4);
        return Value::text(refText(x));
    }
    s = (how == 1 || how == 2 ? QStringLiteral("R%1") : QStringLiteral("R[%1]")).arg(r) + (how == 1 || how == 3 ? QStringLiteral("C%1") : QStringLiteral("C[%1]")).arg(k);
    return Value::text(c.has(4) ? c.text(4) + u'!' + s : s);
}

/** ROW and COLUMN. */
static Value whereabouts(Call &c, bool row)
{
    if (!c.count()) return Value::num(row ? c.w.sheetRow + 1 : c.w.sheetCol + 1);
    const Ref &r = c.a[0].ref;
    const int from = row ? r.r1 : r.c1, n = (row ? r.r2 : r.c2) - from + 1;
    if (n == 1 || c.w.implicit) {
        const int here = row ? c.w.sheetRow : c.w.sheetCol;
        return Value::num((n > 1 && here >= from && here < from + n && c.e.forced == 0 ? here : from) + 1);
    }
    if (!c.e.forced) c.w.arrays = true;
    Value out = row ? blockOf(n, 1) : blockOf(1, n);
    if (out.isError()) return out;
    for (int i = 0; i < n; ++i) (*out.cells)[i] = Value::num(from + i + 1);
    return out;
}

// ── sums and counts of what fits ────────────────────────────────────────────
struct Test { Area a; Criterion k; };

/** The places all the tests let through, as places in the first block. */
static bool fitting(Call &c, int from, std::vector<Test> *all)
{
    for (int i = from; i + 1 < c.count(); i += 2) {
        if (!c.a[size_t(i)].isRef && c.a[size_t(i)].v.kind != Value::Array) { c.fail("#VALUE!"); return false; }
        all->push_back({c.area(i), Criterion(c.one(i + 1))});
        if (c.failed) return false;
        if (all->back().a.rows != (*all)[0].a.rows || all->back().a.cols != (*all)[0].a.cols) { c.fail("#VALUE!"); return false; }
    }
    return true;
}

struct Conditional { std::vector<double> v; qint64 fit = 0; };

/** `what` is summed where the tests fit; without it they are only counted. */
static bool gather(Call &c, const std::vector<Test> &tests, const Area *what, Conditional *out)
{
    const Area &first = tests[0].a;
    // Emptiness can be looked for, so go as far as any of them, and count the rest.
    int rows = 0, cols = 0;
    for (const Test &t : tests) { rows = qMax(rows, t.a.fullRows); cols = qMax(cols, t.a.fullCols); }
    if (what) { rows = qMax(rows, qMin(what->fullRows, first.rows)); cols = qMax(cols, qMin(what->fullCols, first.cols)); }
    struct Take : World::Visitor {
        std::vector<quint8> &fits;
        const Criterion &k;
        int r1, c1, cols;
        quint8 stage;
        Take(std::vector<quint8> &f, const Criterion &cr, int r, int cc, int n, quint8 s) : fits(f), k(cr), r1(r), c1(cc), cols(n), stage(s) {}
        void at(int r, int col, Value::Kind kind, double n, const QString &s) override
        {
            quint8 &f = fits[size_t(r - r1) * size_t(cols) + size_t(col - c1)];
            if (kind == Value::Empty) return;
            const bool y = k.fits(kind, n, s);
            f = y ? (f == stage || f == stage + 100 ? quint8(stage + 1) : f) : quint8(255);
        }
    };
    if (qint64(rows) * cols > 40000000) { c.fail("#NUM!"); return false; }
    std::vector<quint8> fits(size_t(rows) * size_t(cols), 0);
    quint8 stage = 0;
    for (const Test &t : tests) {
        const bool empties = t.k.fits(Value::Empty, 0, {});
        if (t.a.a.isRef) {
            Take take(fits, t.k, t.a.a.ref.r1, t.a.a.ref.c1, cols, stage);
            Ref r = t.a.a.ref;
            r.r2 = qMin(r.r2, r.r1 + rows - 1), r.c2 = qMin(r.c2, r.c1 + cols - 1);
            r.wholeCols = r.wholeRows = false;
            if (rows && cols) c.w.each(r, take);
        } else {
            for (int r = 0; r < rows; ++r)
                for (int k = 0; k < cols; ++k) {
                    const Value v = t.a.at(r, k);
                    quint8 &f = fits[size_t(r) * size_t(cols) + size_t(k)];
                    if (v.kind != Value::Empty) f = t.k.fits(v.kind, v.n, v.s) ? (f == stage ? quint8(stage + 1) : f) : quint8(255);
                }
        }
        for (quint8 &f : fits) if (f == stage) f = empties ? quint8(stage + 1) : quint8(255);
        if (++stage > 126) { c.fail("#VALUE!"); return false; }
    }
    if (c.w.stop) return false;
    if (!what) {
        for (const quint8 f : fits) out->fit += f == stage;
        bool beyond = true;
        for (const Test &t : tests) beyond = beyond && t.k.fits(Value::Empty, 0, {});
        if (beyond) out->fit += qint64(first.rows) * first.cols - qint64(rows) * cols;
        return true;
    }
    for (int r = 0; r < rows; ++r)
        for (int k = 0; k < cols; ++k) {
            if (fits[size_t(r) * size_t(cols) + size_t(k)] != stage) continue;
            ++out->fit;
            Value v;
            // The block to sum may be given by its corner only.
            if (what->a.isRef) {
                const int rr = what->a.ref.r1 + r, cc = what->a.ref.c1 + k;
                if (rr < MAX_ROWS && cc < MAX_COLS) v = c.w.cell(what->a.ref.sheet, rr, cc);
            } else if (r < what->rows && k < what->cols) {
                v = what->at(r, k);
            }
            if (v.isError()) { c.fail(v); return false; }
            if (v.kind == Value::Number) out->v.push_back(v.n);
        }
    return true;
}

/** SUMIF and its like. `how`: 0 sum, 1 average, 2 count, 3 least, 4 most. */
template<int How, bool Many> static Value conditional(Call &c)
{
    std::vector<Test> tests;
    Area what;
    if (Many && How != 2) {
        if (c.count() % 2 == 0) return Value::error("#VALUE!");
        what = c.area(0);
        if (c.failed || !fitting(c, 1, &tests)) return {};
        if (what.rows != tests[0].a.rows || what.cols != tests[0].a.cols) return Value::error("#VALUE!");
    } else if (Many) {
        if (c.count() % 2) return Value::error("#VALUE!");
        if (!fitting(c, 0, &tests)) return {};
    } else {
        if (!c.a[0].isRef && c.a[0].v.kind != Value::Array) return Value::error("#VALUE!");
        tests.push_back({c.area(0), Criterion(c.one(1))});
        what = How != 2 && c.has(2) ? c.area(2) : tests[0].a;
        if (c.failed) return {};
    }
    Conditional out;
    if (!gather(c, tests, How == 2 ? nullptr : &what, &out)) return {};
    if (How == 2) return Value::num(double(out.fit));
    if (How == 0) return Value::num(tidySum(out.v));
    if (How == 1) return out.v.empty() ? Value::error("#DIV/0!") : Value::num(tidySum(out.v) / double(out.v.size()));
    if (out.v.empty()) return Value::num(0);
    return Value::num(How == 3 ? *std::min_element(out.v.begin(), out.v.end()) : *std::max_element(out.v.begin(), out.v.end()));
}

// ── blocks from blocks ──────────────────────────────────────────────────────
/** All of it; a whole column only as far as it is written on. */
static Value all(Call &c, int i)
{
    const Area a = c.area(i);
    if (c.failed) return c.bad;
    if (a.a.isRef) {
        const Value v = c.w.block(a.a.ref);
        if (v.kind == Value::Array || v.isError()) return v;
        Value o = blockOf(1, 1);
        o.at(0, 0) = v;
        return o;
    }
    if (a.a.v.kind == Value::Array) return a.a.v;
    Value o = blockOf(1, 1);
    o.at(0, 0) = a.a.v;
    return o;
}

static Value pick(const Value &v, const std::vector<int> &which, bool rows)
{
    Value out = rows ? blockOf(qint64(which.size()), v.cols) : blockOf(v.rows, qint64(which.size()));
    if (out.isError()) return out;
    for (int r = 0; r < out.rows; ++r)
        for (int k = 0; k < out.cols; ++k) out.at(r, k) = rows ? v.at(which[size_t(r)], k) : v.at(r, which[size_t(k)]);
    return out;
}

static Value filter(Call &c)
{
    const Value v = all(c, 0), test = all(c, 1);
    if (v.isError()) return v;
    if (test.isError()) return test;
    const bool rows = test.cols == 1 && (test.rows == v.rows || c.area(0).rows == c.area(1).rows);
    if (!rows && !(test.rows == 1 && test.cols == v.cols)) return Value::error("#VALUE!");
    std::vector<int> keep;
    for (int i = 0; i < qMin(rows ? v.rows : v.cols, int(test.cells->size())); ++i) {
        const Value &t = test.cells->at(i);
        if (t.isError()) return t;
        double n = 0;
        Value why;
        if (!toNumber(t, &n, &why)) return why;
        if (n != 0) keep.push_back(i);
    }
    if (keep.empty()) return c.has(2) ? c.e.deref(c.a[2]) : Value::error("#CALC!");
    return pick(v, keep, rows);
}

/** Empty cells last, whichever way it goes. */
static int inSort(const Value &a, const Value &b, int way)
{
    if (a.kind == Value::Empty || b.kind == Value::Empty) return a.kind == b.kind ? 0 : a.kind == Value::Empty ? 1 : -1;
    if (a.isError() || b.isError()) return a.isError() == b.isError() ? 0 : a.isError() ? 1 : -1;
    return compareValues(a, b) * way;
}

static Value sort(Call &c)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    const bool across = c.yes(3);
    std::vector<int> by, way;
    for (const double x : c.has(1) ? c.numbers(1, 1) : std::vector<double>{1}) by.push_back(int(x) - 1);
    for (const double x : c.has(2) ? c.numbers(2, 2) : std::vector<double>{1}) way.push_back(int(x));
    if (c.failed) return {};
    if (by.empty() || way.empty()) return Value::error("#VALUE!");
    for (const int x : by) if (x < 0 || x >= (across ? v.rows : v.cols)) return Value::error("#VALUE!");
    for (const int x : way) if (x != 1 && x != -1) return Value::error("#VALUE!");
    std::vector<int> order(size_t(across ? v.cols : v.rows));
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        for (size_t i = 0; i < by.size(); ++i) {
            const int k = across ? inSort(v.at(by[i], a), v.at(by[i], b), way[i % way.size()]) : inSort(v.at(a, by[i]), v.at(b, by[i]), way[i % way.size()]);
            if (k) return k < 0;
        }
        return false;
    });
    return pick(v, order, !across);
}

static Value sortBy(Call &c)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    std::vector<Value> by;
    std::vector<int> way;
    for (int i = 1; i < c.count(); i += 2) {
        by.push_back(all(c, i));
        if (by.back().isError()) return by.back();
        way.push_back(int(c.whole(i + 1, 1)));
        if (by.back().cells->size() != by[0].cells->size()) return Value::error("#VALUE!");
    }
    if (c.failed) return {};
    const bool rows = by[0].cols == 1 && by[0].rows == v.rows;
    if (!rows && !(by[0].rows == 1 && by[0].cols == v.cols)) return Value::error("#VALUE!");
    std::vector<int> order(size_t(rows ? v.rows : v.cols));
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        for (size_t i = 0; i < by.size(); ++i)
            if (const int k = inSort(by[i].cells->at(a), by[i].cells->at(b), way[i])) return k < 0;
        return false;
    });
    return pick(v, order, rows);
}

static Value unique(Call &c)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    const bool across = c.yes(1), once = c.yes(2);
    const int n = across ? v.cols : v.rows, m = across ? v.rows : v.cols;
    QHash<QString, int> seen;
    std::vector<int> order, times;
    for (int i = 0; i < n; ++i) {
        QString key;
        for (int j = 0; j < m; ++j) {
            const Value &x = across ? v.at(j, i) : v.at(i, j);
            key += QString::number(x.kind) + (x.kind == Value::Text || x.isError() ? x.s.toCaseFolded() : QString::number(x.n, 'g', 15)) + QChar(1);
        }
        const auto it = seen.constFind(key);
        if (it != seen.constEnd()) { ++times[size_t(*it)]; continue; }
        seen.insert(key, int(order.size()));
        order.push_back(i);
        times.push_back(1);
    }
    if (once) {
        std::vector<int> only;
        for (size_t i = 0; i < order.size(); ++i) if (times[i] == 1) only.push_back(order[i]);
        order = only;
    }
    return order.empty() ? Value::error("#CALC!") : pick(v, order, !across);
}

static Value transpose(Call &c)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    Value out = blockOf(v.cols, v.rows);
    if (out.isError()) return out;
    for (int r = 0; r < v.rows; ++r) for (int k = 0; k < v.cols; ++k) out.at(k, r) = v.at(r, k);
    return out;
}

static Value stack(Call &c, bool down)
{
    std::vector<Value> parts;
    qint64 rows = 0, cols = 0;
    for (int i = 0; i < c.count(); ++i) {
        parts.push_back(all(c, i));
        if (parts.back().isError()) return parts.back();
        const Value &p = parts.back();
        rows = down ? rows + p.rows : qMax<qint64>(rows, p.rows);
        cols = down ? qMax<qint64>(cols, p.cols) : cols + p.cols;
    }
    Value out = blockOf(rows, cols);
    if (out.isError()) return out;
    out.cells->fill(Value::error("#N/A"));
    int at = 0;
    for (const Value &p : parts) {
        for (int r = 0; r < p.rows; ++r) for (int k = 0; k < p.cols; ++k) out.at(down ? at + r : r, down ? k : at + k) = p.at(r, k);
        at += down ? p.rows : p.cols;
    }
    return out;
}

static Value take(Call &c, bool drop)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    const auto range = [&](int i, int n) {
        std::vector<int> out;
        qint64 k = c.has(i) ? c.whole(i) : drop ? 0 : n;
        for (int j = 0; j < n; ++j)
            if (drop ? (k >= 0 ? j >= k : j < n + k) : (k >= 0 ? j < k : j >= n + k)) out.push_back(j);
        return out;
    };
    const auto rows = range(1, v.rows), cols = range(2, v.cols);
    if (rows.empty() || cols.empty()) return Value::error("#CALC!");
    return pick(pick(v, rows, true), cols, false);
}

static Value chosen(Call &c, bool rows)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    std::vector<int> which;
    const int n = rows ? v.rows : v.cols;
    for (const double x : c.numbers(1)) {
        const int i = int(x);
        if (!i || std::abs(i) > n) return Value::error("#VALUE!");
        which.push_back(i > 0 ? i - 1 : n + i);
    }
    return c.failed ? Value() : pick(v, which, rows);
}

/** TOCOL and TOROW: one line of it all. */
static Value unrolled(Call &c, bool down)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    const qint64 skip = c.whole(1);
    const bool byCol = c.yes(2);
    std::vector<Value> out;
    for (int i = 0; i < (byCol ? v.cols : v.rows); ++i)
        for (int j = 0; j < (byCol ? v.rows : v.cols); ++j) {
            const Value &x = byCol ? v.at(j, i) : v.at(i, j);
            if ((skip & 1 && x.kind == Value::Empty) || (skip & 2 && x.isError())) continue;
            out.push_back(x);
        }
    Value o = down ? blockOf(qint64(out.size()), 1) : blockOf(1, qint64(out.size()));
    if (!o.isError()) std::copy(out.begin(), out.end(), o.cells->begin());
    return o;
}

static Value wrapped(Call &c, bool rows)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    const qint64 n = c.whole(1);
    if (n < 1) return Value::error("#NUM!");
    if (v.rows > 1 && v.cols > 1) return Value::error("#VALUE!");
    const qint64 m = v.cells->size(), lines = (m + n - 1) / n;
    Value out = rows ? blockOf(lines, qMin(n, qMax<qint64>(n, 1))) : blockOf(n, lines);
    if (out.isError()) return out;
    out.cells->fill(c.has(2) ? c.one(2) : Value::error("#N/A"));
    for (int i = 0; i < m; ++i) (rows ? out.at(int(i / n), int(i % n)) : out.at(int(i % n), int(i / n))) = v.cells->at(i);
    return out;
}

static Value expand(Call &c)
{
    const Value v = all(c, 0);
    if (v.isError()) return v;
    const qint64 rows = c.whole(1, v.rows), cols = c.whole(2, v.cols);
    if (rows < v.rows || cols < v.cols) return Value::error("#VALUE!");
    Value out = blockOf(rows, cols);
    if (out.isError()) return out;
    out.cells->fill(c.has(3) ? c.one(3) : Value::error("#N/A"));
    for (int r = 0; r < v.rows; ++r) for (int k = 0; k < v.cols; ++k) out.at(r, k) = v.at(r, k);
    return out;
}

void addTables(FnTable &t)
{
    const auto add = [&t](Fn f) { t.push_back(f); };
    add({"VLOOKUP", "sass", 3, 4, [](Call &c) { return lookupIn(c, true); }, "what, block, column, near", "Finds a row by its first column; FALSE for exactly that"});
    add({"HLOOKUP", "sass", 3, 4, [](Call &c) { return lookupIn(c, false); }, "what, block, row, near", "Finds a column by its first row; FALSE for exactly that"});
    add({"XLOOKUP", "saaass", 3, 6, xlookup, "what, where, answers, if none, near, order", "Finds something in one line and gives what is beside it"});
    add({"XMATCH", "sass", 2, 4, [](Call &c) {
             const Value what = c.one(0);
             const Area a = c.area(1);
             const int mode = int(c.whole(2)), way = int(c.whole(3, 1));
             if (c.failed) return Value();
             if (a.rows > 1 && a.cols > 1) return Value::error("#VALUE!");
             const int at = xmatch(c, Line{a, a.cols == 1}, what, mode, way < 0 ? -1 : 1);
             return at < 0 ? Value::error("#N/A") : Value::num(at + 1);
         }, "what, where, near, order", "Where something stands in a line"});
    add({"MATCH", "sas", 2, 3, match, "what, where, how", "Where something stands in a line; 0 for exactly that"});
    add({"LOOKUP", "sAA", 2, 3, lookup, "what, where, answers", "Finds something in a line that is in order"});
    add({"INDEX", "ass", 2, 3, indexIn, "block, row, column", "What stands in that row and column"});
    add({"OFFSET", "rssss", 3, 5, offset, "from, down, right, rows, columns", "A block some way off from a cell", Restless | NoLift});
    add({"INDIRECT", "ss", 1, 2, indirect, "address", "The cell whose address is written as text", Restless | NoLift});
    add({"ADDRESS", "sssss", 2, 5, address, "row, column, how, A1, sheet", "An address as text"});
    add({"ROW", "r", 0, 1, [](Call &c) { return whereabouts(c, true); }, "cell", "The number of its row"});
    add({"COLUMN", "r", 0, 1, [](Call &c) { return whereabouts(c, false); }, "cell", "The number of its column"});
    add({"ROWS", "a", 1, 1, [](Call &c) { const Area a = c.area(0); return Value::num(a.rows); }, "block", "How many rows it has"});
    add({"COLUMNS", "a", 1, 1, [](Call &c) { const Area a = c.area(0); return Value::num(a.cols); }, "block", "How many columns it has"});
    add({"SHEET", "a", 0, 1, [](Call &c) { return Value::num(c.w.sheetNumber(c.count() && c.a[0].isRef ? c.a[0].ref.sheet : c.count() ? c.text(0) : QString())); }, "cell", "The number of its sheet"});
    add({"SHEETS", "", 0, 0, [](Call &c) { return Value::num(c.w.sheetCount()); }, "", "How many sheets there are"});
    add({"HYPERLINK", "ss", 1, 2, [](Call &c) { return c.count() > 1 ? notEmpty(c.one(1)) : Value::text(c.text(0)); }, "address, words", "A link"});

    add({"COUNTIF", "as", 2, 2, conditional<2, false>, "block, test", "How many cells fit a test like \">5\" or \"open*\""});
    add({"COUNTIFS", "(as)", 2, -1, conditional<2, true>, "block, test, …", "How many fit all of the tests"});
    add({"SUMIF", "asa", 2, 3, conditional<0, false>, "block, test, sum", "The sum of what fits a test"});
    add({"SUMIFS", "a(as)", 3, -1, conditional<0, true>, "sum, block, test, …", "The sum of what fits all of the tests"});
    add({"AVERAGEIF", "asa", 2, 3, conditional<1, false>, "block, test, average", "The average of what fits a test"});
    add({"AVERAGEIFS", "a(as)", 3, -1, conditional<1, true>, "average, block, test, …", "The average of what fits all of the tests"});
    add({"MINIFS", "a(as)", 3, -1, conditional<3, true>, "block, block, test, …", "The least of what fits all of the tests"});
    add({"MAXIFS", "a(as)", 3, -1, conditional<4, true>, "block, block, test, …", "The most of what fits all of the tests"});

    add({"FILTER", "aaa", 2, 3, filter, "block, which, if none", "The rows for which a test is true"});
    add({"SORT", "aaas", 1, 4, sort, "block, by column, 1 or -1, across", "A block in order"});
    add({"SORTBY", "a(as)", 2, -1, sortBy, "block, by, 1 or -1, …", "A block in the order of another"});
    add({"UNIQUE", "ass", 1, 3, unique, "block, across, only once", "Each only once"});
    add({"TRANSPOSE", "A", 1, 1, transpose, "block", "Rows as columns"});
    add({"HSTACK", "(a)", 1, -1, [](Call &c) { return stack(c, false); }, "block, …", "Blocks side by side"});
    add({"VSTACK", "(a)", 1, -1, [](Call &c) { return stack(c, true); }, "block, …", "Blocks below each other"});
    add({"TAKE", "ass", 2, 3, [](Call &c) { return take(c, false); }, "block, rows, columns", "The first of it, or the last with a minus"});
    add({"DROP", "ass", 2, 3, [](Call &c) { return take(c, true); }, "block, rows, columns", "All but the first of it"});
    add({"CHOOSECOLS", "a(a)", 2, -1, [](Call &c) { return chosen(c, false); }, "block, column, …", "Some of the columns"});
    add({"CHOOSEROWS", "a(a)", 2, -1, [](Call &c) { return chosen(c, true); }, "block, row, …", "Some of the rows"});
    add({"TOCOL", "ass", 1, 3, [](Call &c) { return unrolled(c, true); }, "block, skip, by column", "All of it in one column"});
    add({"TOROW", "ass", 1, 3, [](Call &c) { return unrolled(c, false); }, "block, skip, by column", "All of it in one row"});
    add({"WRAPROWS", "ass", 2, 3, [](Call &c) { return wrapped(c, true); }, "line, how many, filler", "A line broken into rows"});
    add({"WRAPCOLS", "ass", 2, 3, [](Call &c) { return wrapped(c, false); }, "line, how many, filler", "A line broken into columns"});
    add({"EXPAND", "asss", 2, 4, expand, "block, rows, columns, filler", "A block made larger"});
}
