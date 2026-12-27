#include "SheetCall.h"

#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <cstring>

/* Working out a formula. The functions themselves are in the files next to this
 * one; here is what they have in common: how a place becomes a value, how text
 * becomes a number, and how a function of one value becomes one of a block. */

static constexpr qint64 LARGEST_BLOCK = 2 * 1024 * 1024;

bool nearly(double a, double b)
{
    if (a == b)
        return true;
    return std::fabs(a - b) < std::fabs(a) * 3.6e-15;       // the last bits are nobody's meaning
}

/** Taking 0.1 from 0.3 twice leaves nothing worth mentioning, so it leaves nothing. */
static double plus(double a, double b)
{
    const double r = a + b;
    return (a < 0) != (b < 0) && std::fabs(r) < std::fabs(a) * 3.6e-15 ? 0 : r;
}

double tidySum(const std::vector<double> &v)
{
    // Keeping what each addition loses.
    double s = 0, lost = 0;
    for (const double x : v) {
        const double t = s + x;
        lost += std::fabs(s) >= std::fabs(x) ? (s - t) + x : (x - t) + s;
        s = t;
    }
    return std::isfinite(lost) ? s + lost : s;
}

QString joinedNumber(double v)
{
    if (v == std::floor(v) && std::fabs(v) < 1e15)
        return QString::number(v, 'f', 0);
    QString s = QString::number(v, 'g', 15);
    const int e = int(s.indexOf(u'e'));
    if (e < 0)
        return s;
    const int p = s.mid(e + 1).toInt();
    if (p < 0 && p > -10) {
        s = QString::number(v, 'f', 14 - p);
        while (s.endsWith(u'0'))
            s.chop(1);
        return s;
    }
    if (p > 0 && p < 21 && v == std::floor(v) && s.left(e).remove(u'.').remove(u'-').size() <= p + 1 && p < 20)
        return QString::number(v, 'f', 0).left(p + 1 + (v < 0)).left(15 + (v < 0)).leftJustified(p + 1 + (v < 0), u'0');
    return s.toUpper();
}

bool toNumber(const Value &v, double *n, Value *bad)
{
    switch (v.kind) {
    case Value::Empty: *n = 0; return true;
    case Value::Number:
    case Value::Bool: *n = v.n; return true;
    case Value::Error: *bad = v; return false;
    case Value::Array: return toNumber(firstOf(v), n, bad);
    case Value::Text: break;
    }
    const Value u = v.s.startsWith(u'\'') ? v : understand(v.s.trimmed());
    if (u.kind == Value::Number) {
        *n = u.n;
        return true;
    }
    *bad = Value::error("#VALUE!");
    return false;
}

QString toText(const Value &v)
{
    switch (v.kind) {
    case Value::Number: return joinedNumber(v.n);
    case Value::Bool: return v.n ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    case Value::Text:
    case Value::Error: return v.s;
    case Value::Array: return toText(firstOf(v));
    case Value::Empty: break;
    }
    return {};
}

Value firstOf(const Value &v)
{
    if (v.kind != Value::Array)
        return v;
    return v.cells->isEmpty() ? Value::error("#CALC!") : v.at(0, 0);
}

Value blockOf(qint64 rows, qint64 cols)
{
    if (rows < 1 || cols < 1)
        return Value::error("#CALC!");
    if (rows > MAX_ROWS || cols > MAX_COLS || rows * cols > LARGEST_BLOCK)
        return Value::error("#NUM!");
    return Value::array(int(rows), int(cols));
}

int compareValues(const Value &a, const Value &b)
{
    const auto rank = [](const Value &v) { return v.kind == Value::Text ? 1 : v.kind == Value::Bool ? 2 : 0; };
    Value x = a, y = b;
    // An empty cell is whatever it is compared to would be if it were empty.
    if (x.kind == Value::Empty) { x = y; x.n = 0; x.s = QString(); }
    if (y.kind == Value::Empty) { y = x; y.n = 0; y.s = QString(); }
    if (rank(x) != rank(y))
        return rank(x) < rank(y) ? -1 : 1;
    if (x.kind == Value::Text)
        return qBound(-1, x.s.compare(y.s, Qt::CaseInsensitive), 1);
    return nearly(x.n, y.n) ? 0 : x.n < y.n ? -1 : 1;
}

// ── tests as COUNTIF has them ───────────────────────────────────────────────
/** * any letters, ? one, and ~ before one that is meant as it stands. */
static bool wildFits(const QString &p, const QString &s)
{
    int i = 0, j = 0, star = -1, mark = 0;
    while (j < s.size()) {
        const bool plain = i < p.size() && p[i] == u'~' && i + 1 < p.size();
        const QChar c = plain ? p[i + 1] : i < p.size() ? p[i] : QChar();
        if (!plain && i < p.size() && c == u'*') {
            star = i++;
            mark = j;
        } else if (i < p.size() && ((!plain && c == u'?') || c.toCaseFolded() == s[j].toCaseFolded())) {
            i += plain ? 2 : 1;
            ++j;
        } else if (star >= 0) {
            i = star + 1;
            j = ++mark;
        } else {
            return false;
        }
    }
    while (i < p.size() && p[i] == u'*')
        ++i;
    return i == p.size();
}

Criterion::Criterion(const Value &v)
{
    what = v;
    if (v.kind == Value::Empty) {
        what = Value::num(0);
        return;
    }
    if (v.kind != Value::Text)
        return;
    QString s = v.s;
    const auto take = [&](const char *sign, Node::Op o) {
        if (!s.startsWith(QLatin1String(sign)))
            return false;
        s = s.mid(int(qstrlen(sign)));
        op = o;
        return true;
    };
    const bool said = take("<>", Node::Ne) || take("<=", Node::Le) || take(">=", Node::Ge) || take("<", Node::Lt)
        || take(">", Node::Gt) || take("=", Node::Eq);
    if (s.isEmpty()) {
        blank = true;           // "=" wants nothing at all, "" also takes empty text
        wild = !said;
        return;
    }
    what = understand(s);
    if (what.kind == Value::Text) {
        what.s = s;
        wild = s.contains(u'*') || s.contains(u'?') || s.contains(u'~');
    }
}

bool Criterion::fits(Value::Kind k, double n, const QString &s) const
{
    if (blank) {
        const bool none = k == Value::Empty || (wild && k == Value::Text && s.isEmpty());
        return op == Node::Eq ? none : op == Node::Ne ? k != Value::Empty : false;
    }
    if (k == Value::Error && what.kind != Value::Error)
        return op == Node::Ne;
    if (what.kind == Value::Number) {
        double x = n;
        if (k == Value::Text) {
            // "5" written as text is still found by those who look for 5.
            const Value u = op == Node::Eq || op == Node::Ne ? understand(s) : Value();
            if (u.kind != Value::Number)
                return op == Node::Ne;
            x = u.n;
        } else if (k != Value::Number) {
            return op == Node::Ne;
        }
        const bool same = nearly(x, what.n);
        switch (op) {
        case Node::Eq: return same;
        case Node::Ne: return !same;
        case Node::Lt: return x < what.n && !same;
        case Node::Le: return x < what.n || same;
        case Node::Gt: return x > what.n && !same;
        case Node::Ge: return x > what.n || same;
        default: return false;
        }
    }
    if (what.kind == Value::Bool || what.kind == Value::Error) {
        const bool same = k == what.kind && n == what.n && s == what.s;
        return op == Node::Ne ? !same : op == Node::Eq || op == Node::Le || op == Node::Ge ? same : false;
    }
    if (k != Value::Text)
        return op == Node::Ne;
    if (op == Node::Eq || op == Node::Ne)
        return (wild ? wildFits(what.s, s) : !s.compare(what.s, Qt::CaseInsensitive)) == (op == Node::Eq);
    const int c = s.compare(what.s, Qt::CaseInsensitive);
    return op == Node::Lt ? c < 0 : op == Node::Le ? c <= 0 : op == Node::Gt ? c > 0 : c >= 0;
}

// ── what a function is given ────────────────────────────────────────────────
Value Area::at(int r, int c) const
{
    if (a.isRef) {
        if (r >= fullRows || c >= fullCols)
            return {};
        return w->cell(a.ref.sheet, a.ref.r1 + r, a.ref.c1 + c);
    }
    return a.v.kind == Value::Array ? a.v.at(r, c) : a.v;
}

Value Call::fail(const Value &why)
{
    if (!failed)
        bad = why;
    failed = true;
    return why;
}
Value Call::fail(const char *why) { return fail(Value::error(why)); }

Value Call::one(int i)
{
    if (!has(i))
        return {};
    return firstOf(e.scalar(a[size_t(i)]));
}

double Call::num(int i, double otherwise)
{
    if (!has(i))
        return otherwise;
    double n = 0;
    Value why;
    if (!toNumber(one(i), &n, &why))
        fail(why);
    return n;
}

qint64 Call::whole(int i, qint64 otherwise)
{
    if (!has(i))
        return otherwise;
    const double n = std::floor(num(i));
    if (std::fabs(n) > 9e15) {
        fail("#NUM!");
        return 0;
    }
    return qint64(n);
}

QString Call::text(int i, const QString &otherwise)
{
    if (!has(i))
        return otherwise;
    const Value v = one(i);
    if (v.isError())
        fail(v);
    return toText(v);
}

bool Call::yes(int i, bool otherwise)
{
    if (!has(i))
        return otherwise;
    const Value v = one(i);
    if (v.kind == Value::Text) {
        if (!v.s.compare(QLatin1String("TRUE"), Qt::CaseInsensitive)) return true;
        if (!v.s.compare(QLatin1String("FALSE"), Qt::CaseInsensitive)) return false;
    }
    double n = 0;
    Value why;
    if (!toNumber(v, &n, &why))
        fail(why);
    return n != 0;
}

Area Call::area(int i)
{
    Area r;
    r.w = &w;
    if (i >= count())
        return r;
    r.a = a[size_t(i)];
    if (r.a.isRef) {
        r.rows = r.a.ref.r2 - r.a.ref.r1 + 1;
        r.cols = r.a.ref.c2 - r.a.ref.c1 + 1;
        int ur = 0, uc = 0;
        w.used(r.a.ref.sheet, &ur, &uc);
        r.fullRows = qBound(0, ur - r.a.ref.r1, r.rows);
        r.fullCols = qBound(0, uc - r.a.ref.c1, r.cols);
        return r;
    }
    if (r.a.v.isError())
        fail(r.a.v);
    r.rows = r.fullRows = r.a.v.kind == Value::Array ? r.a.v.rows : 1;
    r.cols = r.fullCols = r.a.v.kind == Value::Array ? r.a.v.cols : 1;
    return r;
}

std::vector<double> Call::numbers(int first, int last, bool all)
{
    struct Take : World::Visitor {
        std::vector<double> out;
        Value bad;
        bool all = false;
        int r = 0, c = 0;
        void at(int row, int col, Value::Kind k, double n, const QString &s) override
        {
            if (k == Value::Number || (all && k == Value::Bool)) {
                out.push_back(n);
            } else if (all && k == Value::Text) {
                out.push_back(0);
            } else if (k == Value::Error && (bad.kind != Value::Error || row < r || (row == r && col < c))) {
                bad.kind = Value::Error;
                bad.s = s;
                r = row, c = col;
            }
        }
    } t;
    t.all = all;
    for (int i = first; i < count() && (last < 0 || i <= last) && !failed; ++i) {
        const Arg &x = a[size_t(i)];
        if (x.isRef) {
            w.each(x.ref, t);
        } else if (x.v.kind == Value::Array) {
            for (int k = 0; k < x.v.cells->size(); ++k) {
                const Value &v = x.v.cells->at(k);
                t.at(k / x.v.cols, k % x.v.cols, v.kind, v.n, v.s);
            }
        } else if (x.missing) {
            t.out.push_back(0);
        } else {
            double n = 0;
            Value why;
            if (toNumber(x.v, &n, &why)) t.out.push_back(n);
            else fail(why);
        }
        if (t.bad.isError())
            fail(t.bad);
    }
    return std::move(t.out);
}

// ── the evaluation itself ───────────────────────────────────────────────────
/** Where a reference points from this cell, which may not be the one the
    formula was read in: a thousand cells below each other share one. */
static bool settle(const World &w, Ref *r)
{
    if (!r->wholeCols) {
        if (!r->ar1) r->r1 += w.downBy;
        if (!r->ar2) r->r2 += w.downBy;
    }
    if (!r->wholeRows) {
        if (!r->ac1) r->c1 += w.rightBy;
        if (!r->ac2) r->c2 += w.rightBy;
    }
    return r->r1 >= 0 && r->c1 >= 0 && r->r2 < MAX_ROWS && r->c2 < MAX_COLS && r->r1 <= r->r2 && r->c1 <= r->c2;
}

Value Eval::deref(const Arg &a)
{
    if (!a.isRef)
        return a.v;
    if (a.ref.r1 == a.ref.r2 && a.ref.c1 == a.ref.c2)
        return w.cell(a.ref.sheet, a.ref.r1, a.ref.c1);
    return w.block(a.ref);
}

/** Where one value is meant. A block gives the one in line with the cell, if
    that is how the formula was written. */
Value Eval::scalar(const Arg &a)
{
    if (!w.implicit || forced)
        return deref(a);
    if (!a.isRef)
        return firstOf(a.v);
    const Ref &r = a.ref;
    if (r.r1 == r.r2 && r.c1 == r.c2)
        return w.cell(r.sheet, r.r1, r.c1);
    if (r.c1 == r.c2 && w.sheetRow >= r.r1 && w.sheetRow <= r.r2)
        return w.cell(r.sheet, w.sheetRow, r.c1);
    if (r.r1 == r.r2 && w.sheetCol >= r.c1 && w.sheetCol <= r.c2)
        return w.cell(r.sheet, r.r1, w.sheetCol);
    return Value::error("#VALUE!");
}

static Value operate(Node::Op op, const Value &a, const Value &b)
{
    if (a.isError()) return a;
    if (b.isError()) return b;
    switch (op) {
    case Node::Join: return Value::text(toText(a) + toText(b));
    case Node::Eq: return Value::boolean(compareValues(a, b) == 0);
    case Node::Ne: return Value::boolean(compareValues(a, b) != 0);
    case Node::Lt: return Value::boolean(compareValues(a, b) < 0);
    case Node::Le: return Value::boolean(compareValues(a, b) <= 0);
    case Node::Gt: return Value::boolean(compareValues(a, b) > 0);
    case Node::Ge: return Value::boolean(compareValues(a, b) >= 0);
    default: break;
    }
    double x = 0, y = 0;
    Value why;
    if (!toNumber(a, &x, &why) || !toNumber(b, &y, &why))
        return why;
    switch (op) {
    case Node::Neg: return Value::num(-x);
    case Node::Percent: return Value::num(x / 100);
    case Node::Add: return Value::num(plus(x, y));
    case Node::Sub: return Value::num(plus(x, -y));
    case Node::Mul: return Value::num(x * y);
    case Node::Div: return y == 0 ? Value::error("#DIV/0!") : Value::num(x / y);
    case Node::Pow:
        if (x == 0 && y == 0) return Value::error("#NUM!");
        if (x == 0 && y < 0) return Value::error("#DIV/0!");
        return Value::num(std::pow(x, y));
    default: return Value::error("#VALUE!");
    }
}

/** One of a block, where a single row or column stands for as many as it takes. */
static Value spread(const Value &v, int r, int c)
{
    if (v.kind != Value::Array)
        return v;
    if (v.rows == 1) r = 0;
    if (v.cols == 1) c = 0;
    return r < v.rows && c < v.cols ? v.at(r, c) : Value::error("#N/A");
}

static Value operateAll(Node::Op op, const Value &a, const Value &b)
{
    if (a.kind != Value::Array && b.kind != Value::Array)
        return operate(op, a, b);
    const int rows = qMax(a.kind == Value::Array ? a.rows : 1, b.kind == Value::Array ? b.rows : 1);
    const int cols = qMax(a.kind == Value::Array ? a.cols : 1, b.kind == Value::Array ? b.cols : 1);
    Value out = blockOf(rows, cols);
    if (out.isError())
        return out;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
            out.at(r, c) = operate(op, spread(a, r, c), spread(b, r, c));
    return out;
}

Value Eval::value(const Node *n)
{
    return deref(arg(n));
}

Arg Eval::arg(const Node *n)
{
    Arg out;
    if (w.stop)
        return out;
    switch (n->op) {
    case Node::Const: out.v = n->value; return out;
    case Node::Missing: out.missing = true; return out;
    case Node::Cell:
        out.ref = n->ref;
        if (!settle(w, &out.ref) || (!out.ref.sheet.isEmpty() && !w.knowsSheet(out.ref.sheet))) {
            out.v = Value::error("#REF!");
            return out;
        }
        out.isRef = true;
        return out;
    case Node::Name:
        for (auto i = names.rbegin(); i != names.rend(); ++i)
            if (i->first == n->name)
                return i->second;
        out.v = Value::error("#NAME?");
        return out;
    case Node::Span: {
        const Arg a = arg(n->args[0].get()), b = arg(n->args[1].get());
        if (!a.isRef || !b.isRef || a.ref.sheet.compare(b.ref.sheet.isEmpty() ? a.ref.sheet : b.ref.sheet, Qt::CaseInsensitive)) {
            out.v = a.v.isError() ? a.v : b.v.isError() ? b.v : Value::error("#VALUE!");
            return out;
        }
        out.isRef = true;
        out.ref.sheet = a.ref.sheet;
        out.ref.block = true;
        out.ref.r1 = qMin(a.ref.r1, b.ref.r1), out.ref.r2 = qMax(a.ref.r2, b.ref.r2);
        out.ref.c1 = qMin(a.ref.c1, b.ref.c1), out.ref.c2 = qMax(a.ref.c2, b.ref.c2);
        return out;
    }
    case Node::Spill: {
        const Arg a = arg(n->args[0].get());
        out.isRef = a.isRef && w.spillOf(a.ref.sheet, a.ref.r1, a.ref.c1, &out.ref);
        if (out.isRef) out.ref.sheet = a.ref.sheet;
        else out.v = Value::error("#REF!");
        return out;
    }
    case Node::Call: {
        // Those that give a place, not what is in it.
        const QString &f = n->name;
        const auto place = [&](const Value &v) {
            if (v.isError() || w.stop) { out.v = v; return; }
            out = names.back().second;
            names.pop_back();
        };
        if (f == QLatin1String("OFFSET") || f == QLatin1String("INDIRECT")
            || f == QLatin1String("INDEX") || f == QLatin1String("XLOOKUP") || f == QLatin1String("IF") || f == QLatin1String("CHOOSE") || f == QLatin1String("LET")) {
            // They leave it under a name nobody can write.
            const size_t before = names.size();
            const Value v = call(n);
            if (names.size() > before && names.back().first == QLatin1String("=")) place({});
            else out.v = v;
            return out;
        }
        out.v = call(n);
        return out;
    }
    default: break;
    }

    /* A sum of four thousand things hangs four thousand deep on the left, and
       that is walked, not climbed into. */
    std::vector<const Node *> chain;
    const Node *at = n;
    while (at->op == Node::Neg || at->op == Node::Percent || (at->op >= Node::Add && at->op <= Node::Ge)) {
        chain.push_back(at);
        at = at->args[0].get();
    }
    Arg left = arg(at);
    Value v = scalar(left);
    for (auto i = chain.rbegin(); i != chain.rend() && !w.stop; ++i) {
        const Node *op = *i;
        Value right;
        if (op->args.size() > 1)
            right = scalar(arg(op->args[1].get()));
        if ((v.kind == Value::Array || right.kind == Value::Array) && !forced)
            w.arrays = true;
        v = operateAll(op->op, v, right);
    }
    out.v = v;
    return out;
}

// ── functions that do not look at everything they are given ─────────────────
static const QHash<QString, const Fn *> &byName();

/** Leave a place for the caller; see arg(). */
static Value givePlace(Eval &e, const Arg &a)
{
    if (!a.isRef)
        return a.v;
    e.names.emplace_back(QStringLiteral("="), a);
    return {};
}

static Value lazyIf(Eval &e, const Node *n)
{
    const int k = int(n->args.size());
    if (k < 1 || k > 3)
        return Value::error("#VALUE!");
    const Value test = e.scalar(e.arg(n->args[0].get()));
    const auto part = [&](int i) {
        Arg a;
        if (i >= k) a.v = Value::boolean(false);
        else a = e.arg(n->args[i].get());
        if (a.missing) { a.missing = false; a.v = Value::num(0); }
        return a;
    };
    if (e.w.stop)
        return {};
    double t = 0;
    Value why;
    if (test.kind != Value::Array) {
        if (test.kind == Value::Text && (!test.s.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) || !test.s.compare(QLatin1String("FALSE"), Qt::CaseInsensitive)))
            t = test.s.size() == 4;
        else if (!toNumber(test, &t, &why))
            return why;
        return givePlace(e, part(t != 0 ? 1 : 2));
    }
    if (!e.forced)
        e.w.arrays = true;
    const Value a = e.deref(part(1)), b = e.deref(part(2));
    const auto tall = [](const Value &v) { return v.kind == Value::Array ? v.rows : 1; };
    const auto wide = [](const Value &v) { return v.kind == Value::Array ? v.cols : 1; };
    Value out = blockOf(qMax(test.rows, qMax(tall(a), tall(b))), qMax(test.cols, qMax(wide(a), wide(b))));
    if (out.isError())
        return out;
    for (int r = 0; r < out.rows; ++r)
        for (int c = 0; c < out.cols; ++c) {
            Value one = spread(test, r, c);
            if (!toNumber(one, &t, &why)) out.at(r, c) = why;
            else {
                one = spread(t != 0 ? a : b, r, c);
                out.at(r, c) = one.kind == Value::Empty ? Value::num(0) : one;
            }
        }
    return out;
}

/** IFERROR and IFNA. */
static Value lazyElse(Eval &e, const Node *n, bool onlyNA)
{
    if (n->args.size() != 2)
        return Value::error("#VALUE!");
    const Value v = e.scalar(e.arg(n->args[0].get()));
    if (e.w.stop)
        return {};
    const auto wrong = [&](const Value &x) { return x.isError() && (!onlyNA || x.s == QLatin1String("#N/A")); };
    if (v.kind != Value::Array) {
        if (!wrong(v))
            return v.kind == Value::Empty ? Value::num(0) : v;
        const Value o = e.scalar(e.arg(n->args[1].get()));
        return o.kind == Value::Empty ? Value::num(0) : o;
    }
    if (!e.forced)
        e.w.arrays = true;
    const Value o = e.deref(e.arg(n->args[1].get()));
    Value out = blockOf(v.rows, v.cols);
    for (int r = 0; r < out.rows; ++r)
        for (int c = 0; c < out.cols; ++c)
            out.at(r, c) = wrong(v.at(r, c)) ? spread(o, r, c) : v.at(r, c);
    return out;
}

static Value lazy(Eval &e, const Node *n, bool *mine)
{
    const QString &f = n->name;
    *mine = true;
    const int k = int(n->args.size());
    if (f == QLatin1String("IF"))
        return lazyIf(e, n);
    if (f == QLatin1String("IFERROR") || f == QLatin1String("IFNA"))
        return lazyElse(e, n, f == QLatin1String("IFNA"));
    if (f == QLatin1String("IFS")) {
        for (int i = 0; i + 1 < k; i += 2) {
            const Value t = firstOf(e.scalar(e.arg(n->args[i].get())));
            if (e.w.stop) return {};
            double x = 0;
            Value why;
            if (!toNumber(t, &x, &why)) return why;
            if (x != 0) return e.value(n->args[i + 1].get());
        }
        return Value::error(k < 2 || k % 2 ? "#VALUE!" : "#N/A");
    }
    if (f == QLatin1String("SWITCH")) {
        if (k < 3) return Value::error("#VALUE!");
        const Value v = firstOf(e.scalar(e.arg(n->args[0].get())));
        if (v.isError()) return v;
        for (int i = 1; i + 1 < k; i += 2) {
            const Value t = firstOf(e.scalar(e.arg(n->args[i].get())));
            if (e.w.stop) return {};
            if (t.isError()) return t;
            if (!compareValues(v, t)) return e.value(n->args[i + 1].get());
        }
        return k % 2 ? Value::error("#N/A") : e.value(n->args[k - 1].get());
    }
    if (f == QLatin1String("CHOOSE")) {
        if (k < 2) return Value::error("#VALUE!");
        const Value v = e.scalar(e.arg(n->args[0].get()));
        if (e.w.stop) return {};
        if (v.kind == Value::Array) {
            // CHOOSE({1,2},A:A,C:C) puts columns side by side.
            QList<Value> all;
            int rows = v.rows, cols = v.cols;
            for (int i = 1; i < k; ++i) {
                all << e.deref(e.arg(n->args[i].get()));
                if (all.last().kind == Value::Array) { rows = qMax(rows, all.last().rows); cols = qMax(cols, all.last().cols); }
            }
            if (!e.forced) e.w.arrays = true;
            Value out = blockOf(rows, cols);
            if (out.isError()) return out;
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c) {
                    double x = 0;
                    Value why;
                    if (!toNumber(spread(v, r, c), &x, &why)) out.at(r, c) = why;
                    else out.at(r, c) = x >= 1 && x < k ? spread(all[int(x) - 1], r, c) : Value::error("#VALUE!");
                }
            return out;
        }
        double x = 0;
        Value why;
        if (!toNumber(v, &x, &why)) return why;
        if (x < 1 || x >= k) return Value::error("#VALUE!");
        return givePlace(e, e.arg(n->args[int(x)].get()));
    }
    if (f == QLatin1String("LET")) {
        if (k < 3 || k % 2 == 0) return Value::error("#VALUE!");
        const size_t before = e.names.size();
        for (int i = 0; i + 1 < k; i += 2) {
            if (n->args[i]->op != Node::Name) { e.names.resize(before); return Value::error("#NAME?"); }
            const Arg a = e.arg(n->args[i + 1].get());
            e.names.emplace_back(n->args[i]->name, a);
        }
        const Arg a = e.arg(n->args[k - 1].get());
        e.names.resize(before);
        return givePlace(e, a);
    }
    *mine = false;
    return {};
}

Value Eval::call(const Node *n)
{
    bool mine = false;
    const Value v = lazy(*this, n, &mine);
    if (mine || w.stop)
        return v;
    const Fn *f = byName().value(n->name);
    if (!f)
        return Value::error("#NAME?");
    if (n->args.size() < f->least || (f->most >= 0 && n->args.size() > f->most))
        return Value::error("#VALUE!");

    std::vector<Arg> args;
    args.reserve(size_t(n->args.size()));
    const char *s = f->spec, *again = nullptr;
    bool lift = false;
    std::vector<char> how;
    for (const NodeP &p : n->args) {
        if (*s == '(') again = ++s;
        if (*s == ')') s = again;
        const char k = *s ? *s : 'a';
        if (*s) ++s;
        how.push_back(k);
        if (k == 'A') ++forced;
        Arg a = arg(p.get());
        if (k == 'A') --forced;
        if (w.stop)
            return {};
        if (k == 's' && !a.missing) {
            a.v = scalar(a);
            a.isRef = false;
            if (a.v.kind == Value::Array) {
                if (f->flags & NoLift) a.v = firstOf(a.v);
                else lift = true;
            }
        } else if (k == 'r' && !a.isRef && !a.missing) {
            return a.v.isError() ? a.v : Value::error("#VALUE!");
        } else if (k == 'a' && !a.isRef && a.v.kind != Value::Array && a.v.isError() && !(f->flags & TakesErrors)) {
            return a.v;
        }
        args.push_back(std::move(a));
    }
    if (w.stop)
        return {};
    if (!lift)
        return run(*f, std::move(args));

    if (!forced)
        w.arrays = true;
    int rows = 1, cols = 1;
    for (size_t i = 0; i < args.size(); ++i)
        if (how[i] == 's' && args[i].v.kind == Value::Array) {
            rows = qMax(rows, args[i].v.rows);
            cols = qMax(cols, args[i].v.cols);
        }
    Value out = blockOf(rows, cols);
    if (out.isError())
        return out;
    for (int r = 0; r < rows && !w.stop; ++r)
        for (int c = 0; c < cols && !w.stop; ++c) {
            std::vector<Arg> one = args;
            for (size_t i = 0; i < one.size(); ++i)
                if (how[i] == 's')
                    one[i].v = spread(one[i].v, r, c);
            const size_t before = names.size();
            const Value v = run(*f, std::move(one));
            if (names.size() > before) {        // a place, of which one value is wanted
                out.at(r, c) = firstOf(deref(names.back().second));
                names.resize(before);
            } else {
                out.at(r, c) = firstOf(v);
            }
        }
    return out;
}

Value Eval::run(const Fn &f, std::vector<Arg> &&args)
{
    Call c{*this, w, std::move(args), {}, false};
    if (!(f.flags & TakesErrors))
        for (const Arg &a : c.a)
            if (!a.isRef && a.v.isError())
                return a.v;
    // Those that look at nothing but the values they are given.
    static const QSet<QByteArray> same{"SUM", "AVERAGE", "COUNT", "COUNTA", "COUNTBLANK", "MAX", "MIN", "MEDIAN", "SUMIF", "SUMIFS", "COUNTIF", "COUNTIFS", "AVERAGEIF", "AVERAGEIFS", "MAXIFS", "MINIFS", "SUMPRODUCT", "SUMSQ",
        "STDEV.S", "STDEV.P", "STDEV", "STDEVP", "VAR.S", "VAR.P", "VAR", "VARP", "LARGE", "SMALL", "PERCENTILE", "PERCENTILE.INC", "QUARTILE", "QUARTILE.INC"};
    QString key;
    bool large = false;
    for (const Arg &a : c.a) large = large || (a.isRef && qint64(a.ref.r2 - a.ref.r1 + 1) * (a.ref.c2 - a.ref.c1 + 1) >= 100);
    if (large && same.contains(QByteArray::fromRawData(f.name, qsizetype(strlen(f.name))))) {
        key = QLatin1String(f.name);
        for (const Arg &a : c.a) {
            if (!a.isRef && a.v.kind == Value::Array) { key.clear(); break; }
            key += a.isRef ? QStringLiteral("|%1|%2|%3|%4|%5").arg(a.ref.sheet).arg(a.ref.r1).arg(a.ref.c1).arg(a.ref.r2).arg(a.ref.c2) : QStringLiteral("|%1|%2|").arg(int(a.missing ? 9 : a.v.kind)).arg(a.v.n, 0, 'g', 17) + a.v.s;
        }
        if (Value v; !key.isEmpty() && w.known(key, &v)) return v;
    }
    const Value v = c.failed ? c.bad : f.f(c);
    if (!key.isEmpty() && !w.stop) w.keep(key, c.failed ? c.bad : v);
    return c.failed ? c.bad : v;
}

Value evaluate(const Node *n, World &w)
{
    Eval e{w, {}, 0};
    const Arg a = e.arg(n);
    Value v = w.implicit ? e.scalar(a) : e.deref(a);
    if (v.kind == Value::Empty)
        v = Value::num(0);              // =A1 of an empty cell is nought
    if (v.kind == Value::Array && v.cells->size() == 1)
        v = firstOf(v).kind == Value::Empty ? Value::num(0) : firstOf(v);
    return v;
}

// ── which there are ─────────────────────────────────────────────────────────
static const FnTable &table()
{
    static const FnTable t = [] {
        FnTable t;
        const auto none = [](Call &) { return Value(); };       // worked out above
        t.push_back({"IF", "saa", 1, 3, none, "test, then, otherwise", "One thing or the other"});
        t.push_back({"IFS", "(sa)", 2, -1, none, "test, then, …", "What goes with the first test that is true"});
        t.push_back({"IFERROR", "aa", 2, 2, none, "value, instead", "Something else if it is an error"});
        t.push_back({"IFNA", "aa", 2, 2, none, "value, instead", "Something else if nothing was found"});
        t.push_back({"SWITCH", "s(sa)", 3, -1, none, "value, case, then, …, otherwise", "What goes with a value"});
        t.push_back({"CHOOSE", "s(a)", 2, -1, none, "which, first, second, …", "One of a list, by number"});
        t.push_back({"LET", "(aa)", 3, -1, none, "name, value, …, formula", "Names for parts of a formula"});
        addMaths(t);
        addStatistics(t);
        addWords(t);
        addTables(t);
        addMoney(t);
        addNetwork(t);
        return t;
    }();
    return t;
}

static const QHash<QString, const Fn *> &byName()
{
    static const QHash<QString, const Fn *> h = [] {
        QHash<QString, const Fn *> h;
        for (const Fn &f : table())
            h.insert(QString::fromLatin1(f.name), &f);
        return h;
    }();
    return h;
}

bool knownFunction(const QString &name) { return byName().contains(name.toUpper()); }

bool restlessFunction(const QString &name)
{
    const Fn *f = byName().value(name);
    return f && f->flags & Restless;
}

QStringList functionNames()
{
    QStringList out;
    for (const Fn &f : table())
        out << QString::fromLatin1(f.name);
    out.sort();
    return out;
}

FunctionHelp functionHelp(const QString &name)
{
    const Fn *f = byName().value(name.toUpper());
    if (!f)
        return {};
    return {QString::fromLatin1(f->name), QString::fromUtf8(f->takes), QString::fromUtf8(f->does)};
}
