#include "SheetCall.h"

#include <QRandomGenerator>

#include <algorithm>
#include <cmath>
#include <numeric>

static double roundTo(double x, int places, int way)        // way: 0 nearest, 1 up, -1 down
{
    if (places > 300) return x;
    if (places < -300) return 0;
    const double k = std::pow(10.0, std::abs(places));
    double a = std::fabs(x);
    a = places < 0 ? a / k : a * k;
    if (!std::isfinite(a) || a >= 9e15)
        return x;
    // 1.005 is meant, though the nearest number there is lies a hair below.
    const double close = std::round(a);
    if (nearly(a, close)) a = close;
    else if (way > 0) a = std::ceil(a);
    else if (way < 0) a = std::floor(a);
    else a = std::floor(nearly(a + 0.5, std::round(a + 0.5)) ? std::round(a + 0.5) : a + 0.5);
    a = places < 0 ? a * k : a / k;
    return x < 0 ? -a : a;
}

static double ceilOf(double x) { const double r = std::round(x); return nearly(x, r) ? r : std::ceil(x); }
static double floorOf(double x) { const double r = std::round(x); return nearly(x, r) ? r : std::floor(x); }

static Value factorial(double n, bool twice)
{
    n = std::floor(n);
    if (n < (twice ? -1 : 0) || n > (twice ? 300 : 170))
        return Value::error("#NUM!");
    double r = 1;
    for (double i = n; i > 1; i -= twice ? 2 : 1)
        r *= i;
    return Value::num(r);
}

static Value choose(double n, double k)
{
    n = std::floor(n), k = std::floor(k);
    if (n < 0 || k < 0 || k > n)
        return Value::error("#NUM!");
    k = qMin(k, n - k);
    if (k > 1e6)
        return Value::num(std::exp(std::lgamma(n + 1) - std::lgamma(k + 1) - std::lgamma(n - k + 1)));
    double r = 1;
    for (double i = 1; i <= k && std::isfinite(r); ++i)
        r = r * (n - k + i) / i;
    return Value::num(r < 1e15 ? std::round(r) : r);
}

/** A block of numbers, or why not. */
static bool matrix(Call &c, int i, std::vector<double> *m, int *rows, int *cols)
{
    const Area a = c.area(i);
    if (c.failed) return false;
    if (qint64(a.rows) * a.cols > 250000) { c.fail("#NUM!"); return false; }
    *rows = a.rows, *cols = a.cols;
    m->resize(size_t(a.rows) * size_t(a.cols));
    for (int r = 0; r < a.rows; ++r)
        for (int k = 0; k < a.cols; ++k) {
            const Value v = a.at(r, k);
            if (v.kind != Value::Number) { c.fail(v.isError() ? v : Value::error("#VALUE!")); return false; }
            (*m)[size_t(r) * size_t(a.cols) + size_t(k)] = v.n;
        }
    return true;
}

/** Gauss, with the largest first. `inv` becomes the inverse if it is given. */
static double solve(std::vector<double> &m, int n, std::vector<double> *inv)
{
    double det = 1;
    const auto at = [n](std::vector<double> &v, int r, int c) -> double & { return v[size_t(r) * size_t(n) + size_t(c)]; };
    if (inv) {
        inv->assign(size_t(n) * size_t(n), 0);
        for (int i = 0; i < n; ++i) at(*inv, i, i) = 1;
    }
    for (int i = 0; i < n; ++i) {
        int p = i;
        for (int r = i + 1; r < n; ++r)
            if (std::fabs(at(m, r, i)) > std::fabs(at(m, p, i))) p = r;
        if (std::fabs(at(m, p, i)) < 1e-300) return 0;
        if (p != i) {
            det = -det;
            for (int c = 0; c < n; ++c) {
                std::swap(at(m, p, c), at(m, i, c));
                if (inv) std::swap(at(*inv, p, c), at(*inv, i, c));
            }
        }
        const double d = at(m, i, i);
        det *= d;
        for (int r = inv ? 0 : i + 1; r < n; ++r) {
            if (r == i) continue;
            const double k = at(m, r, i) / d;
            if (k == 0) continue;
            for (int c = i; c < n; ++c) at(m, r, c) -= k * at(m, i, c);
            if (inv) for (int c = 0; c < n; ++c) at(*inv, r, c) -= k * at(*inv, i, c);
        }
        if (inv) for (int c = 0; c < n; ++c) at(*inv, i, c) /= d;
        if (inv) for (int c = i + 1; c < n; ++c) at(m, i, c) /= d;
        if (inv) at(m, i, i) = 1;
    }
    return det;
}

static double variance(const std::vector<double> &v, bool sample)
{
    const double mean = tidySum(v) / double(v.size());
    std::vector<double> d;
    d.reserve(v.size());
    for (const double x : v) d.push_back((x - mean) * (x - mean));
    return tidySum(d) / double(v.size() - (sample ? 1 : 0));
}

/** SUBTOTAL and AGGREGATE: everything but what is itself one, and what is hidden. */
static Value subtotal(Call &c, int which, int from, bool skipHidden, bool skipErrors, bool skipOwn)
{
    struct Take : World::Visitor {
        World &w;
        QString sheet;
        std::vector<double> v;
        qint64 full = 0;
        bool hidden, errors, own;
        Value bad;
        explicit Take(World &world) : w(world) {}
        void at(int r, int col, Value::Kind k, double n, const QString &s) override
        {
            if (w.rowHidden(sheet, r, hidden)) return;
            if (own) {
                const QString f = w.formulaAt(sheet, r, col);
                if (f.startsWith(QLatin1String("SUBTOTAL("), Qt::CaseInsensitive) || f.startsWith(QLatin1String("AGGREGATE("), Qt::CaseInsensitive)) return;
            }
            if (k == Value::Error) {
                if (!errors && !bad.isError()) { bad.kind = k; bad.s = s; }
                return;
            }
            ++full;
            if (k == Value::Number) v.push_back(n);
        }
    } t(c.w);
    t.hidden = skipHidden, t.errors = skipErrors, t.own = skipOwn;
    int last = c.count();
    if (which > 13) last = from + 1;
    for (int i = from; i < last; ++i) {
        const Arg &a = c.a[size_t(i)];
        if (a.isRef) {
            t.sheet = a.ref.sheet;
            c.w.each(a.ref, t);
        } else if (which > 13 && a.v.kind == Value::Array) {
            for (const Value &v : *a.v.cells) {
                if (v.kind == Value::Number) t.v.push_back(v.n);
                else if (v.isError() && !skipErrors && !t.bad.isError()) t.bad = v;
            }
        } else {
            return c.fail("#VALUE!");
        }
    }
    if (t.bad.isError() && which != 2 && which != 3) return t.bad;
    std::vector<double> &v = t.v;
    const auto n = v.size();
    switch (which) {
    case 1: return n ? Value::num(tidySum(v) / double(n)) : Value::error("#DIV/0!");
    case 2: return Value::num(double(n));
    case 3: return Value::num(double(t.full));
    case 4: return Value::num(n ? *std::max_element(v.begin(), v.end()) : 0);
    case 5: return Value::num(n ? *std::min_element(v.begin(), v.end()) : 0);
    case 6: { double p = n ? 1 : 0; for (const double x : v) p *= x; return Value::num(p); }
    case 7: return n > 1 ? Value::num(std::sqrt(variance(v, true))) : Value::error("#DIV/0!");
    case 8: return n ? Value::num(std::sqrt(variance(v, false))) : Value::error("#DIV/0!");
    case 9: return Value::num(tidySum(v));
    case 10: return n > 1 ? Value::num(variance(v, true)) : Value::error("#DIV/0!");
    case 11: return n ? Value::num(variance(v, false)) : Value::error("#DIV/0!");
    default: break;
    }
    std::sort(v.begin(), v.end());
    if (which == 12) {
        if (!n) return Value::error("#NUM!");
        return Value::num(n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2);
    }
    const double k = which == 13 ? 0 : c.num(from + 1);
    if (which == 14 || which == 15) {
        const qint64 at = qint64(std::ceil(k));
        if (at < 1 || at > qint64(n)) return Value::error("#NUM!");
        return Value::num(which == 14 ? v[n - size_t(at)] : v[size_t(at) - 1]);
    }
    if (which >= 16 && which <= 19) {
        const bool open = which > 17;
        double p = which == 17 || which == 19 ? std::floor(k) / 4 : k;
        if (!n || p < 0 || p > 1) return Value::error("#NUM!");
        double at = open ? p * double(n + 1) - 1 : p * double(n - 1);
        if (at < 0 || at > double(n - 1) || (open && (p <= 0 || p >= 1))) return Value::error("#NUM!");
        const size_t lo = size_t(at);
        return Value::num(lo + 1 < n ? v[lo] + (at - double(lo)) * (v[lo + 1] - v[lo]) : v[lo]);
    }
    return Value::error("#VALUE!");
}

static Value fromBase(Call &c, int base, int digits)
{
    const QString s = c.text(0).trimmed();
    if (c.failed) return {};
    if (s.size() > 10) return c.fail("#NUM!");
    bool ok = s.isEmpty();
    qint64 v = ok ? 0 : s.toLongLong(&ok, base);
    if (!ok || s.startsWith(u'-') || s.startsWith(u'+') || s.contains(u'x', Qt::CaseInsensitive)) return c.fail("#NUM!");
    Q_UNUSED(digits)
    const qint64 all = base == 2 ? 1024 : base == 8 ? (1ll << 30) : (1ll << 40);
    if (v >= all / 2) v -= all;             // ten digits, the first of which is the sign
    return Value::num(double(v));
}

static Value toBase(Call &c, double from, int base)
{
    if (c.failed) return {};
    const qint64 v = qint64(std::floor(from));
    const qint64 all = base == 2 ? 1024 : base == 8 ? (1ll << 30) : (1ll << 40);
    if (v < -all / 2 || v >= all / 2) return c.fail("#NUM!");
    QString s = QString::number(v < 0 ? v + all : v, base).toUpper();
    if (c.has(1) && v >= 0) {
        const qint64 places = c.whole(1);
        if (places < s.size() || places > 10) return c.fail("#NUM!");
        s = s.rightJustified(int(places), u'0');
    }
    return Value::text(s);
}

template<int From, int To> static Value rebase(Call &c)
{
    double v = 0;
    if (From == 10) {
        v = std::trunc(c.num(0));
    } else {
        const Value x = fromBase(c, From, 10);
        if (c.failed) return x;
        v = x.n;
    }
    return To == 10 ? Value::num(v) : toBase(c, v, To);
}

static Value bits(Call &c, int op)
{
    const double a = c.num(0), b = c.num(1);
    if (c.failed) return {};
    const double top = 281474976710656.0;
    if (a < 0 || a >= top || a != std::floor(a) || (op < 3 && (b < 0 || b >= top || b != std::floor(b)))) return c.fail("#NUM!");
    const quint64 x = quint64(a);
    if (op < 3) {
        const quint64 y = quint64(b);
        return Value::num(double(op == 0 ? x & y : op == 1 ? x | y : x ^ y));
    }
    const int by = int(qBound(-60.0, b, 60.0)) * (op == 3 ? 1 : -1);
    if (std::fabs(b) > 53) return c.fail("#NUM!");
    const double r = by >= 0 ? double(x) * std::pow(2.0, by) : std::floor(double(x) / std::pow(2.0, -by));
    return r < top ? Value::num(r) : c.fail("#NUM!");
}

/** Pairs of numbers from two blocks of one size; pairs that are not both numbers do not count. */
static bool pairs(Call &c, std::vector<double> *x, std::vector<double> *y)
{
    const Area a = c.area(0), b = c.area(1);
    if (c.failed) return false;
    if (a.rows != b.rows || a.cols != b.cols) { c.fail("#N/A"); return false; }
    for (int r = 0; r < qMin(a.fullRows, b.fullRows); ++r)
        for (int k = 0; k < a.cols; ++k) {
            const Value p = a.at(r, k), q = b.at(r, k);
            if (p.isError() || q.isError()) { c.fail(p.isError() ? p : q); return false; }
            if (p.kind != Value::Number || q.kind != Value::Number) continue;
            x->push_back(p.n);
            y->push_back(q.n);
        }
    return true;
}

static Value sumproduct(Call &c)
{
    std::vector<Area> all;
    for (int i = 0; i < c.count(); ++i) {
        all.push_back(c.area(i));
        if (c.failed) return {};
        if (all.back().rows != all[0].rows || all.back().cols != all[0].cols) return c.fail("#VALUE!");
    }
    int rows = all[0].fullRows, cols = all[0].fullCols;
    for (const Area &a : all) { rows = qMin(rows, a.fullRows); cols = qMin(cols, a.fullCols); }
    std::vector<double> parts;
    parts.reserve(size_t(rows) * size_t(cols));
    for (int r = 0; r < rows; ++r)
        for (int k = 0; k < cols; ++k) {
            double p = 1;
            for (const Area &a : all) {
                const Value v = a.at(r, k);
                if (v.isError()) return v;
                // A test is no number here, as it is in no function that sums.
                p *= v.kind == Value::Number || (v.kind == Value::Bool && all.size() == 1 && false) ? v.n : 0;
            }
            parts.push_back(p);
        }
    return Value::num(tidySum(parts));
}

static bool romanOf(int v, int loose, QString *out)
{
    if (v < 0 || v > 3999) return false;
    static const struct { int n; const char *s; int from; } all[] = {
        {1000, "M", 0}, {999, "IM", 4}, {995, "VM", 3}, {990, "XM", 2}, {950, "LM", 1}, {900, "CM", 0},
        {500, "D", 0}, {499, "ID", 4}, {495, "VD", 3}, {490, "XD", 2}, {450, "LD", 1}, {400, "CD", 0},
        {100, "C", 0}, {99, "IC", 2}, {95, "VC", 1}, {90, "XC", 0}, {50, "L", 0}, {49, "IL", 2}, {45, "VL", 1}, {40, "XL", 0},
        {10, "X", 0}, {9, "IX", 0}, {5, "V", 0}, {4, "IV", 0}, {1, "I", 0}};
    for (const auto &a : all)
        while (a.from <= loose && v >= a.n) { *out += QLatin1String(a.s); v -= a.n; }
    return true;
}

static Value ceiling(Call &c, bool up)
{
    const double x = c.num(0), s = c.has(1) ? c.num(1) : x < 0 ? -1 : 1;
    if (x == 0 || c.failed) return Value::num(0);
    if (s == 0) return up ? Value::num(0) : Value::error("#DIV/0!");
    if (x > 0 && s < 0) return Value::error("#NUM!");
    return Value::num((up ? ceilOf(x / s) : floorOf(x / s)) * s);
}
static Value ceilingMath(Call &c, bool up, bool precise)
{
    const double x = c.num(0), s = std::fabs(c.num(1, 1));
    const bool away = !precise && c.num(2) != 0;
    if (s == 0 || c.failed) return Value::num(0);
    if (x < 0 && away) return Value::num((up ? floorOf(x / s) : ceilOf(x / s)) * s);
    return Value::num((up ? ceilOf(x / s) : floorOf(x / s)) * s);
}

static double gcd(double a, double b) { while (b >= 1) { const double t = std::fmod(a, b); a = b; b = t; } return a; }

/** Those that have only to be said. */
#define ONE(EXPR) [](Call &c) { const double x = c.num(0); Q_UNUSED(x) return EXPR; }
#define INSIDE(TEST, EXPR) [](Call &c) { const double x = c.num(0); return TEST ? Value::num(EXPR) : Value::error("#NUM!"); }

void addMaths(FnTable &t)
{
    const auto add = [&t](Fn f) { t.push_back(f); };
    add({"SUM", "(a)", 1, -1, [](Call &c) { return Value::num(tidySum(c.numbers(0))); }, "number, …", "All of them together"});
    add({"PRODUCT", "(a)", 1, -1, [](Call &c) { const auto v = c.numbers(0); double p = v.empty() ? 0 : 1; for (const double x : v) p *= x; return Value::num(p); }, "number, …", "All of them multiplied"});
    add({"SUMSQ", "(a)", 1, -1, [](Call &c) { auto v = c.numbers(0); for (double &x : v) x *= x; return Value::num(tidySum(v)); }, "number, …", "The sum of the squares"});
    add({"SUMPRODUCT", "(A)", 1, -1, sumproduct, "block, block, …", "Multiplies cell by cell and adds that up"});
    add({"SUMX2MY2", "AA", 2, 2, [](Call &c) { std::vector<double> x, y; if (!pairs(c, &x, &y)) return Value(); double s = 0; for (size_t i = 0; i < x.size(); ++i) s += x[i] * x[i] - y[i] * y[i]; return x.empty() ? Value::error("#DIV/0!") : Value::num(s); }, "x, y", "Sum of x² − y²"});
    add({"SUMX2PY2", "AA", 2, 2, [](Call &c) { std::vector<double> x, y; if (!pairs(c, &x, &y)) return Value(); double s = 0; for (size_t i = 0; i < x.size(); ++i) s += x[i] * x[i] + y[i] * y[i]; return x.empty() ? Value::error("#DIV/0!") : Value::num(s); }, "x, y", "Sum of x² + y²"});
    add({"SUMXMY2", "AA", 2, 2, [](Call &c) { std::vector<double> x, y; if (!pairs(c, &x, &y)) return Value(); double s = 0; for (size_t i = 0; i < x.size(); ++i) s += (x[i] - y[i]) * (x[i] - y[i]); return x.empty() ? Value::error("#DIV/0!") : Value::num(s); }, "x, y", "Sum of (x − y)²"});
    add({"SUBTOTAL", "s(r)", 2, -1, [](Call &c) {
             qint64 w = c.whole(0);
             if (c.failed) return Value();
             const bool hidden = w > 100;
             if (hidden) w -= 100;
             if (w < 1 || w > 11) return Value::error("#VALUE!");
             return subtotal(c, int(w), 1, hidden, false, true);
         }, "how, block, …", "Sum (9), average (1), count (2) … of the rows that show"});
    add({"AGGREGATE", "ss(a)", 3, -1, [](Call &c) {
             const qint64 w = c.whole(0), o = c.whole(1);
             if (c.failed) return Value();
             if (w < 1 || w > 19 || o < 0 || o > 7) return Value::error("#VALUE!");
             if (w > 13 && c.count() < 4) return Value::error("#VALUE!");
             return subtotal(c, int(w), 2, o == 1 || o == 3 || o == 5 || o == 7, o == 2 || o == 3 || o == 6 || o == 7, o < 4);
         }, "how, what to skip, block, …", "Like SUBTOTAL, and can pass over errors"});
    add({"ABS", "s", 1, 1, ONE(Value::num(std::fabs(x))), "number", "Without its sign"});
    add({"SIGN", "s", 1, 1, ONE(Value::num(x > 0 ? 1 : x < 0 ? -1 : 0)), "number", "1, 0 or −1"});
    add({"SQRT", "s", 1, 1, INSIDE(x >= 0, std::sqrt(x)), "number", "The square root"});
    add({"SQRTPI", "s", 1, 1, INSIDE(x >= 0, std::sqrt(x * M_PI)), "number", "The square root of π times it"});
    add({"EXP", "s", 1, 1, ONE(Value::num(std::exp(x))), "number", "e to that power"});
    add({"LN", "s", 1, 1, INSIDE(x > 0, std::log(x)), "number", "The natural logarithm"});
    add({"LOG10", "s", 1, 1, INSIDE(x > 0, std::log10(x)), "number", "The logarithm to base 10"});
    add({"LOG", "ss", 1, 2, [](Call &c) {
             const double x = c.num(0), b = c.num(1, 10);
             if (x <= 0 || b <= 0) return Value::error("#NUM!");
             if (b == 1) return Value::error("#DIV/0!");
             return Value::num(b == 10 ? std::log10(x) : b == 2 ? std::log2(x) : std::log(x) / std::log(b));
         }, "number, base", "The logarithm, to base 10 if none is given"});
    add({"POWER", "ss", 2, 2, [](Call &c) {
             const double x = c.num(0), y = c.num(1);
             if (x == 0 && y == 0) return Value::error("#NUM!");
             if (x == 0 && y < 0) return Value::error("#DIV/0!");
             return Value::num(std::pow(x, y));
         }, "number, power", "One to the power of the other"});
    add({"PI", "", 0, 0, [](Call &) { return Value::num(M_PI); }, "", "3.14159…"});
    add({"SIN", "s", 1, 1, ONE(Value::num(std::sin(x))), "angle", "The sine; angles are in radians"});
    add({"COS", "s", 1, 1, ONE(Value::num(std::cos(x))), "angle", "The cosine; angles are in radians"});
    add({"TAN", "s", 1, 1, ONE(Value::num(std::tan(x))), "angle", "The tangent; angles are in radians"});
    add({"ASIN", "s", 1, 1, INSIDE(std::fabs(x) <= 1, std::asin(x)), "number", "The angle with this sine"});
    add({"ACOS", "s", 1, 1, INSIDE(std::fabs(x) <= 1, std::acos(x)), "number", "The angle with this cosine"});
    add({"ATAN", "s", 1, 1, ONE(Value::num(std::atan(x))), "number", "The angle with this tangent"});
    add({"ATAN2", "ss", 2, 2, [](Call &c) { const double x = c.num(0), y = c.num(1); return x == 0 && y == 0 ? Value::error("#DIV/0!") : Value::num(std::atan2(y, x)); }, "x, y", "The angle towards a point"});
    add({"SINH", "s", 1, 1, ONE(Value::num(std::sinh(x))), "number", "The hyperbolic sine"});
    add({"COSH", "s", 1, 1, ONE(Value::num(std::cosh(x))), "number", "The hyperbolic cosine"});
    add({"TANH", "s", 1, 1, ONE(Value::num(std::tanh(x))), "number", "The hyperbolic tangent"});
    add({"ASINH", "s", 1, 1, ONE(Value::num(std::asinh(x))), "number", "The number with this hyperbolic sine"});
    add({"ACOSH", "s", 1, 1, INSIDE(x >= 1, std::acosh(x)), "number", "The number with this hyperbolic cosine"});
    add({"ATANH", "s", 1, 1, INSIDE(std::fabs(x) < 1, std::atanh(x)), "number", "The number with this hyperbolic tangent"});
    const auto inverse = [](double v) { return v == 0 ? Value::error("#DIV/0!") : Value::num(1 / v); };
    Q_UNUSED(inverse)
    add({"COT", "s", 1, 1, ONE(x == 0 ? Value::error("#DIV/0!") : Value::num(1 / std::tan(x))), "angle", "The cotangent"});
    add({"SEC", "s", 1, 1, ONE(Value::num(1 / std::cos(x))), "angle", "The secant"});
    add({"CSC", "s", 1, 1, ONE(x == 0 ? Value::error("#DIV/0!") : Value::num(1 / std::sin(x))), "angle", "The cosecant"});
    add({"COTH", "s", 1, 1, ONE(x == 0 ? Value::error("#DIV/0!") : Value::num(1 / std::tanh(x))), "number", "The hyperbolic cotangent"});
    add({"SECH", "s", 1, 1, ONE(Value::num(1 / std::cosh(x))), "number", "The hyperbolic secant"});
    add({"CSCH", "s", 1, 1, ONE(x == 0 ? Value::error("#DIV/0!") : Value::num(1 / std::sinh(x))), "number", "The hyperbolic cosecant"});
    add({"ACOT", "s", 1, 1, ONE(Value::num(M_PI / 2 - std::atan(x))), "number", "The angle with this cotangent"});
    add({"ACOTH", "s", 1, 1, INSIDE(std::fabs(x) > 1, 0.5 * std::log((x + 1) / (x - 1))), "number", "The number with this hyperbolic cotangent"});
    add({"DEGREES", "s", 1, 1, ONE(Value::num(x * 180 / M_PI)), "radians", "Radians as degrees"});
    add({"RADIANS", "s", 1, 1, ONE(Value::num(x * M_PI / 180)), "degrees", "Degrees as radians"});
    add({"INT", "s", 1, 1, ONE(Value::num(floorOf(x))), "number", "Down to a whole number"});
    add({"TRUNC", "ss", 1, 2, [](Call &c) { return Value::num(roundTo(c.num(0), int(qBound(-400.0, c.num(1), 400.0)), -1)); }, "number, digits", "Cut off after so many digits"});
    add({"ROUND", "ss", 2, 2, [](Call &c) { return Value::num(roundTo(c.num(0), int(qBound(-400.0, c.num(1), 400.0)), 0)); }, "number, digits", "Rounded to so many digits"});
    add({"ROUNDUP", "ss", 2, 2, [](Call &c) { return Value::num(roundTo(c.num(0), int(qBound(-400.0, c.num(1), 400.0)), 1)); }, "number, digits", "Rounded away from nought"});
    add({"ROUNDDOWN", "ss", 2, 2, [](Call &c) { return Value::num(roundTo(c.num(0), int(qBound(-400.0, c.num(1), 400.0)), -1)); }, "number, digits", "Rounded towards nought"});
    add({"MROUND", "ss", 2, 2, [](Call &c) {
             const double x = c.num(0), m = c.num(1);
             if (m == 0 || x == 0) return Value::num(0);
             if ((x < 0) != (m < 0)) return Value::error("#NUM!");
             return Value::num(roundTo(x / m, 0, 0) * m);
         }, "number, multiple", "Rounded to the nearest multiple"});
    add({"CEILING", "ss", 1, 2, [](Call &c) { return ceiling(c, true); }, "number, multiple", "Up to the next multiple"});
    add({"FLOOR", "ss", 1, 2, [](Call &c) { return ceiling(c, false); }, "number, multiple", "Down to the next multiple"});
    add({"CEILING.MATH", "sss", 1, 3, [](Call &c) { return ceilingMath(c, true, false); }, "number, multiple, away from 0", "Up to the next multiple"});
    add({"FLOOR.MATH", "sss", 1, 3, [](Call &c) { return ceilingMath(c, false, false); }, "number, multiple, towards 0", "Down to the next multiple"});
    for (const char *n : {"CEILING.PRECISE", "ISO.CEILING"})
        add({n, "ss", 1, 2, [](Call &c) { return ceilingMath(c, true, true); }, "number, multiple", "Up to the next multiple, whatever the sign"});
    add({"FLOOR.PRECISE", "ss", 1, 2, [](Call &c) { return ceilingMath(c, false, true); }, "number, multiple", "Down to the next multiple, whatever the sign"});
    add({"EVEN", "s", 1, 1, ONE(Value::num((x < 0 ? -2 : 2) * ceilOf(std::fabs(x) / 2))), "number", "Away from nought to an even number"});
    add({"ODD", "s", 1, 1, ONE(Value::num((x < 0 ? -1 : 1) * (2 * ceilOf((qMax(std::fabs(x), 1.0) - 1) / 2) + 1))), "number", "Away from nought to an odd number"});
    add({"MOD", "ss", 2, 2, [](Call &c) {
             const double x = c.num(0), y = c.num(1);
             if (y == 0) return Value::error("#DIV/0!");
             const double q = x / y;
             if (std::fabs(q) > 1e13) return Value::error("#NUM!");
             if (nearly(q, std::round(q))) return Value::num(0);
             double r = x - y * std::floor(q);
             return Value::num(r);
         }, "number, divisor", "What is left after dividing"});
    add({"QUOTIENT", "ss", 2, 2, [](Call &c) { const double y = c.num(1); return y == 0 ? Value::error("#DIV/0!") : Value::num(std::trunc(c.num(0) / y)); }, "number, divisor", "How often it goes in"});
    add({"GCD", "(a)", 1, -1, [](Call &c) { double g = 0; for (double x : c.numbers(0)) { x = std::floor(x); if (x < 0 || x > 9e15) return c.fail("#NUM!"); g = gcd(g, x); } return Value::num(g); }, "number, …", "The largest that divides them all"});
    add({"LCM", "(a)", 1, -1, [](Call &c) { double l = 1; for (double x : c.numbers(0)) { x = std::floor(x); if (x < 0) return c.fail("#NUM!"); if (x == 0) return Value::num(0); l = l / gcd(l, x) * x; if (l > 9e15) return c.fail("#NUM!"); } return Value::num(l); }, "number, …", "The smallest they all divide"});
    add({"FACT", "s", 1, 1, ONE(factorial(x, false)), "number", "The factorial"});
    add({"FACTDOUBLE", "s", 1, 1, ONE(factorial(x, true)), "number", "Every second number down, multiplied"});
    add({"COMBIN", "ss", 2, 2, [](Call &c) { return choose(c.num(0), c.num(1)); }, "of, how many", "Ways to pick, in any order"});
    add({"COMBINA", "ss", 2, 2, [](Call &c) { const double n = std::floor(c.num(0)), k = std::floor(c.num(1)); if (n < 0 || k < 0 || (n == 0 && k > 0)) return Value::error("#NUM!"); return n == 0 ? Value::num(1) : choose(n + k - 1, k); }, "of, how many", "Ways to pick, putting each back"});
    add({"PERMUT", "ss", 2, 2, [](Call &c) {
             const double n = std::floor(c.num(0)), k = std::floor(c.num(1));
             if (n <= 0 || k < 0 || k > n) return Value::error("#NUM!");
             double r = 1;
             for (double i = 0; i < k && std::isfinite(r); ++i) r *= n - i;
             return Value::num(r);
         }, "of, how many", "Ways to pick, in order"});
    add({"PERMUTATIONA", "ss", 2, 2, [](Call &c) { const double n = std::floor(c.num(0)), k = std::floor(c.num(1)); return n < 0 || k < 0 ? Value::error("#NUM!") : Value::num(std::pow(n, k)); }, "of, how many", "Ways to pick in order, putting each back"});
    add({"MULTINOMIAL", "(a)", 1, -1, [](Call &c) {
             double s = 0, r = 1;
             for (double x : c.numbers(0)) { x = std::floor(x); if (x < 0) return c.fail("#NUM!"); if (x > 1e5) return c.fail("#NUM!"); for (double i = 1; i <= x; ++i) { s += 1; r = r * s / i; } }
             return Value::num(r < 1e15 ? std::round(r) : r);
         }, "number, …", "Ways to part a set into groups"});
    add({"SERIESSUM", "sssa", 4, 4, [](Call &c) {
             const double x = c.num(0), n = c.num(1), m = c.num(2);
             double s = 0, i = 0;
             for (const double k : c.numbers(3)) s += k * std::pow(x, n + m * i++);
             return Value::num(s);
         }, "x, first power, step, factors", "A power series"});
    add({"RAND", "", 0, 0, [](Call &) { return Value::num(QRandomGenerator::global()->generateDouble()); }, "", "Some number from 0 up to 1", Restless});
    add({"RANDBETWEEN", "ss", 2, 2, [](Call &c) {
             const double lo = std::ceil(c.num(0)), hi = std::floor(c.num(1));
             if (hi < lo) return Value::error("#NUM!");
             return Value::num(lo + std::floor(QRandomGenerator::global()->generateDouble() * (hi - lo + 1)));
         }, "from, to", "Some whole number between two", Restless});
    add({"RANDARRAY", "sssss", 0, 5, [](Call &c) {
             Value out = blockOf(c.whole(0, 1), c.whole(1, 1));
             if (out.isError()) return out;
             const double lo = c.num(2), hi = c.num(3, 1);
             const bool whole = c.yes(4);
             if (hi < lo) return Value::error("#VALUE!");
             for (Value &v : *out.cells) { const double r = QRandomGenerator::global()->generateDouble(); v = Value::num(whole ? std::ceil(lo) + std::floor(r * (std::floor(hi) - std::ceil(lo) + 1)) : lo + r * (hi - lo)); }
             return out;
         }, "rows, columns, from, to, whole", "A block of random numbers", Restless | NoLift});
    add({"SEQUENCE", "ssss", 1, 4, [](Call &c) {
             Value out = blockOf(c.whole(0, 1), c.whole(1, 1));
             if (out.isError()) return out;
             const double from = c.num(2, 1), step = c.num(3, 1);
             double i = 0;
             for (Value &v : *out.cells) v = Value::num(from + step * i++);
             return out;
         }, "rows, columns, first, step", "Counts through a block", NoLift});
    add({"MMULT", "AA", 2, 2, [](Call &c) {
             std::vector<double> a, b;
             int ar = 0, ac = 0, br = 0, bc = 0;
             if (!matrix(c, 0, &a, &ar, &ac) || !matrix(c, 1, &b, &br, &bc)) return Value();
             if (ac != br || qint64(ar) * bc * ac > 200000000) return Value::error("#VALUE!");
             Value out = blockOf(ar, bc);
             if (out.isError()) return out;
             for (int r = 0; r < ar; ++r)
                 for (int k = 0; k < bc; ++k) {
                     double s = 0;
                     for (int i = 0; i < ac; ++i) s += a[size_t(r * ac + i)] * b[size_t(i * bc + k)];
                     out.at(r, k) = Value::num(s);
                 }
             return out;
         }, "block, block", "The product of two matrices"});
    add({"MDETERM", "A", 1, 1, [](Call &c) {
             std::vector<double> a;
             int r = 0, k = 0;
             if (!matrix(c, 0, &a, &r, &k)) return Value();
             return r != k || r > 400 ? Value::error("#VALUE!") : Value::num(solve(a, r, nullptr));
         }, "block", "The determinant of a matrix"});
    add({"MINVERSE", "A", 1, 1, [](Call &c) {
             std::vector<double> a, inv;
             int r = 0, k = 0;
             if (!matrix(c, 0, &a, &r, &k)) return Value();
             if (r != k || r > 400) return Value::error("#VALUE!");
             if (solve(a, r, &inv) == 0) return Value::error("#NUM!");
             Value out = blockOf(r, r);
             for (int i = 0; i < r * r; ++i) (*out.cells)[i] = Value::num(inv[size_t(i)]);
             return out;
         }, "block", "The inverse of a matrix"});
    add({"MUNIT", "s", 1, 1, [](Call &c) {
             const qint64 n = c.whole(0);
             Value out = n < 1 ? Value::error("#VALUE!") : blockOf(n, n);
             if (out.isError()) return out;
             for (int r = 0; r < n; ++r) for (int k = 0; k < n; ++k) out.at(r, k) = Value::num(r == k);
             return out;
         }, "size", "The unit matrix", NoLift});
    add({"ROMAN", "ss", 1, 2, [](Call &c) {
             QString s;
             const Value how = c.one(1);
             const int loose = how.kind == Value::Bool ? (how.n ? 0 : 4) : int(c.whole(1));
             if (loose < 0 || loose > 4 || !romanOf(int(qBound(-1.0, c.num(0), 5000.0)), loose, &s)) return Value::error("#VALUE!");
             return Value::text(s);
         }, "number, how short", "In Roman numerals"});
    add({"ARABIC", "s", 1, 1, [](Call &c) {
             QString s = c.text(0).trimmed().toUpper();
             const bool minus = s.startsWith(u'-');
             if (minus) s = s.mid(1);
             if (s.size() > 255) return Value::error("#VALUE!");
             int sum = 0, last = 0;
             for (int i = int(s.size()) - 1; i >= 0; --i) {
                 const int at = int(QLatin1String("IVXLCDM").indexOf(s[i]));
                 if (at < 0) return Value::error("#VALUE!");
                 static const int worth[] = {1, 5, 10, 50, 100, 500, 1000};
                 const int v = worth[at];
                 sum += v < last ? -v : v;
                 last = qMax(last, v);
             }
             return Value::num(minus ? -sum : sum);
         }, "text", "Roman numerals as a number"});
    add({"BASE", "sss", 2, 3, [](Call &c) {
             const double x = std::floor(c.num(0));
             const qint64 b = c.whole(1), least = c.whole(2);
             if (x < 0 || x >= 9007199254740992.0 || b < 2 || b > 36 || least < 0 || least > 255) return Value::error("#NUM!");
             return Value::text(QString::number(qulonglong(x), int(b)).toUpper().rightJustified(int(least), u'0'));
         }, "number, base, digits", "Written in another base, from 2 to 36"});
    add({"DECIMAL", "ss", 2, 2, [](Call &c) {
             QString s = c.text(0).trimmed();
             const qint64 b = c.whole(1);
             if (b < 2 || b > 36) return Value::error("#NUM!");
             if (b == 16 && s.startsWith(QLatin1String("0x"), Qt::CaseInsensitive)) s = s.mid(2);
             if (s.size() > 255) return Value::error("#VALUE!");
             double v = 0;
             for (const QChar ch : s) {
                 const int d = ch.isDigit() ? ch.digitValue() : ch.unicode() < 128 && ch.isLetter() ? ch.toUpper().unicode() - u'A' + 10 : 99;
                 if (d >= b) return Value::error("#NUM!");
                 v = v * double(b) + d;
             }
             return Value::num(v);
         }, "text, base", "A number written in another base"});
    add({"BIN2DEC", "s", 1, 1, rebase<2, 10>, "number", "Binary as decimal"});
    add({"BIN2HEX", "ss", 1, 2, rebase<2, 16>, "number, digits", "Binary as hexadecimal"});
    add({"BIN2OCT", "ss", 1, 2, rebase<2, 8>, "number, digits", "Binary as octal"});
    add({"DEC2BIN", "ss", 1, 2, rebase<10, 2>, "number, digits", "Decimal as binary, from −512 to 511"});
    add({"DEC2HEX", "ss", 1, 2, rebase<10, 16>, "number, digits", "Decimal as hexadecimal"});
    add({"DEC2OCT", "ss", 1, 2, rebase<10, 8>, "number, digits", "Decimal as octal"});
    add({"HEX2BIN", "ss", 1, 2, rebase<16, 2>, "number, digits", "Hexadecimal as binary"});
    add({"HEX2DEC", "s", 1, 1, rebase<16, 10>, "number", "Hexadecimal as decimal"});
    add({"HEX2OCT", "ss", 1, 2, rebase<16, 8>, "number, digits", "Hexadecimal as octal"});
    add({"OCT2BIN", "ss", 1, 2, rebase<8, 2>, "number, digits", "Octal as binary"});
    add({"OCT2DEC", "s", 1, 1, rebase<8, 10>, "number", "Octal as decimal"});
    add({"OCT2HEX", "ss", 1, 2, rebase<8, 16>, "number, digits", "Octal as hexadecimal"});
    add({"BITAND", "ss", 2, 2, [](Call &c) { return bits(c, 0); }, "number, number", "The bits both have"});
    add({"BITOR", "ss", 2, 2, [](Call &c) { return bits(c, 1); }, "number, number", "The bits either has"});
    add({"BITXOR", "ss", 2, 2, [](Call &c) { return bits(c, 2); }, "number, number", "The bits only one has"});
    add({"BITLSHIFT", "ss", 2, 2, [](Call &c) { return bits(c, 3); }, "number, by", "The bits moved to the left"});
    add({"BITRSHIFT", "ss", 2, 2, [](Call &c) { return bits(c, 4); }, "number, by", "The bits moved to the right"});
    add({"DELTA", "ss", 1, 2, [](Call &c) { return Value::num(c.num(0) == c.num(1)); }, "number, number", "1 if they are equal, else 0"});
    add({"GESTEP", "ss", 1, 2, [](Call &c) { return Value::num(c.num(0) >= c.num(1)); }, "number, step", "1 from the step on, else 0"});
}
