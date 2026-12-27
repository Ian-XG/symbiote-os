#include "SheetCall.h"

#include <algorithm>
#include <cmath>
#include <map>

using Numbers = std::vector<double>;

static double mean(const Numbers &v) { return tidySum(v) / double(v.size()); }

static Value spreadOf(const Numbers &v, bool sample, bool root)
{
    const size_t least = sample ? 2 : 1;
    if (v.size() < least) return Value::error("#DIV/0!");
    const double m = mean(v);
    Numbers d;
    d.reserve(v.size());
    for (const double x : v) d.push_back((x - m) * (x - m));
    const double r = tidySum(d) / double(v.size() - (sample ? 1 : 0));
    return Value::num(root ? std::sqrt(r) : r);
}

/** Two lines of numbers of the same length; what is not a pair of numbers is left out. */
static bool pairs(Call &c, int i, int j, Numbers *x, Numbers *y)
{
    const Area a = c.area(i), b = c.area(j);
    if (c.failed) return false;
    if (qint64(a.rows) * a.cols != qint64(b.rows) * b.cols) { c.fail("#N/A"); return false; }
    const bool same = a.cols == b.cols;
    const qint64 n = same ? qint64(qMin(a.fullRows, b.fullRows)) * a.cols : qint64(a.rows) * a.cols;
    if (n > 40000000) { c.fail("#NUM!"); return false; }
    for (qint64 k = 0; k < n; ++k) {
        const Value p = a.at(int(k / a.cols), int(k % a.cols)), q = b.at(int(k / b.cols), int(k % b.cols));
        if (p.isError() || q.isError()) { c.fail(p.isError() ? p : q); return false; }
        if (p.kind != Value::Number || q.kind != Value::Number) continue;
        x->push_back(p.n);
        y->push_back(q.n);
    }
    return true;
}

struct Fit { double n = 0, mx = 0, my = 0, sxx = 0, syy = 0, sxy = 0; };
static Fit fit(const Numbers &x, const Numbers &y)
{
    Fit f;
    f.n = double(x.size());
    if (x.empty()) return f;
    f.mx = mean(x), f.my = mean(y);
    for (size_t i = 0; i < x.size(); ++i) {
        f.sxx += (x[i] - f.mx) * (x[i] - f.mx);
        f.syy += (y[i] - f.my) * (y[i] - f.my);
        f.sxy += (x[i] - f.mx) * (y[i] - f.my);
    }
    return f;
}

template<int K> static Value related(Call &c)
{
    Numbers y, x;
    const int from = K == 9 ? 1 : 0;
    if (!pairs(c, from, from + 1, &y, &x)) return {};
    const Fit f = fit(x, y);
    if (f.n < 1) return Value::error("#DIV/0!");
    const auto over = [](double a, double b) { return b == 0 ? Value::error("#DIV/0!") : Value::num(a / b); };
    switch (K) {
    case 0: return f.sxx == 0 || f.syy == 0 ? Value::error("#DIV/0!") : Value::num(f.sxy / std::sqrt(f.sxx * f.syy));
    case 1: return f.sxx == 0 || f.syy == 0 ? Value::error("#DIV/0!") : Value::num(f.sxy * f.sxy / (f.sxx * f.syy));
    case 2: return Value::num(f.sxy / f.n);
    case 3: return over(f.sxy, f.n - 1);
    case 4: return over(f.sxy, f.sxx);
    case 5: return f.sxx == 0 ? Value::error("#DIV/0!") : Value::num(f.my - f.sxy / f.sxx * f.mx);
    case 6: return f.n < 3 || f.sxx == 0 ? Value::error("#DIV/0!") : Value::num(std::sqrt(qMax(0.0, f.syy - f.sxy * f.sxy / f.sxx) / (f.n - 2)));
    case 9: { const double at = c.num(0); return f.sxx == 0 ? Value::error("#DIV/0!") : Value::num(f.my + f.sxy / f.sxx * (at - f.mx)); }
    }
    return {};
}

/** TREND and GROWTH, and LINEST with one row of answers. */
static Value trend(Call &c, bool grows)
{
    const Area ya = c.area(0);
    Numbers y = c.numbers(0, 0), x = c.has(1) ? c.numbers(1, 1) : Numbers();
    if (c.failed) return {};
    if (!c.has(1)) for (size_t i = 0; i < y.size(); ++i) x.push_back(double(i + 1));
    const Area at = c.area(c.has(2) ? 2 : c.has(1) ? 1 : 0);
    if (x.size() != y.size() || x.empty()) return Value::error("#REF!");
    if (grows) for (double &v : y) { if (v <= 0) return Value::error("#NUM!"); v = std::log(v); }
    const bool withB = c.yes(3, true);
    double m = 0, b = 0;
    const Fit f = fit(x, y);
    if (withB) { m = f.sxx == 0 ? 0 : f.sxy / f.sxx; b = f.my - m * f.mx; }
    else { double xy = 0, xx = 0; for (size_t i = 0; i < x.size(); ++i) { xy += x[i] * y[i]; xx += x[i] * x[i]; } m = xx == 0 ? 0 : xy / xx; }
    Value out = blockOf(at.rows, at.cols);
    if (out.isError()) return out;
    for (int i = 0; i < out.cells->size(); ++i) {
        const double v = !c.has(1) && !c.has(2) ? double(i + 1) : at.at(i / at.cols, i % at.cols).n;
        (*out.cells)[i] = Value::num(grows ? std::exp(b + m * v) : b + m * v);
    }
    return out;
}

static Value linest(Call &c)
{
    Numbers y = c.numbers(0, 0), x = c.has(1) ? c.numbers(1, 1) : Numbers();
    if (c.failed) return {};
    if (!c.has(1)) for (size_t i = 0; i < y.size(); ++i) x.push_back(double(i + 1));
    if (x.size() != y.size() || x.size() < 2) return Value::error("#REF!");
    const bool withB = c.yes(2, true), more = c.yes(3);
    const Fit f = fit(x, y);
    double m = 0, b = 0, sxx = f.sxx, sse = 0, sst = f.syy;
    if (withB) { if (f.sxx == 0) return Value::error("#NUM!"); m = f.sxy / f.sxx; b = f.my - m * f.mx; }
    else { double xy = 0; sxx = sst = 0; for (size_t i = 0; i < x.size(); ++i) { xy += x[i] * y[i]; sxx += x[i] * x[i]; sst += y[i] * y[i]; } if (sxx == 0) return Value::error("#NUM!"); m = xy / sxx; }
    Value out = blockOf(more ? 5 : 1, 2);
    out.at(0, 0) = Value::num(m), out.at(0, 1) = Value::num(b);
    if (!more) return out;
    double sx2 = 0;
    for (size_t i = 0; i < x.size(); ++i) { const double e = y[i] - b - m * x[i]; sse += e * e; sx2 += x[i] * x[i]; }
    const double df = f.n - (withB ? 2 : 1), s2 = df > 0 ? sse / df : 0, ssr = sst - sse;
    out.at(1, 0) = Value::num(std::sqrt(s2 / sxx));
    out.at(1, 1) = withB ? Value::num(std::sqrt(s2 * sx2 / (f.n * f.sxx))) : Value::error("#N/A");
    out.at(2, 0) = Value::num(sst == 0 ? 1 : ssr / sst), out.at(2, 1) = Value::num(std::sqrt(s2));
    out.at(3, 0) = s2 == 0 ? Value::error("#NUM!") : Value::num(ssr / s2), out.at(3, 1) = Value::num(df);
    out.at(4, 0) = Value::num(ssr), out.at(4, 1) = Value::num(sse);
    return out;
}

/** The p-th part of sorted numbers, with the ends counted in or not. */
static Value quantile(Numbers v, double p, bool open)
{
    if (v.empty() || p < 0 || p > 1) return Value::error("#NUM!");
    std::sort(v.begin(), v.end());
    const double n = double(v.size()), at = open ? p * (n + 1) - 1 : p * (n - 1);
    if (at < -1e-12 || at > n - 1 + 1e-12) return Value::error("#NUM!");
    const size_t lo = size_t(qMax(0.0, std::floor(at + 1e-12)));
    const double f = qMax(0.0, at - double(lo));
    return Value::num(lo + 1 < v.size() ? v[lo] + f * (v[lo + 1] - v[lo]) : v[lo]);
}

static Value rank(Call &c, bool average)
{
    const double x = c.num(0);
    const bool rising = c.num(2) != 0;
    const Numbers v = c.numbers(1, 1);
    int before = 0, same = 0;
    for (const double y : v) { if (nearly(x, y)) ++same; else if (rising ? y < x : y > x) ++before; }
    if (c.failed) return {};
    if (!same) return Value::error("#N/A");
    return Value::num(before + 1 + (average ? (same - 1) / 2.0 : 0));
}

static Value percentRank(Call &c, bool open)
{
    Numbers v = c.numbers(0, 0);
    const double x = c.num(1);
    const qint64 digits = c.whole(2, 3);
    if (c.failed) return {};
    if (digits < 1 || digits > 15) return Value::error("#NUM!");
    std::sort(v.begin(), v.end());
    if (v.empty()) return Value::error("#NUM!");
    if (x < v.front() || x > v.back()) return Value::error("#N/A");
    const size_t at = size_t(std::lower_bound(v.begin(), v.end(), x) - v.begin());
    double r = double(at);
    if (v[at] != x) r = double(at - 1) + (x - v[at - 1]) / (v[at] - v[at - 1]);
    const double p = open ? (r + 1) / double(v.size() + 1) : v.size() == 1 ? 1 : r / double(v.size() - 1);
    const double k = std::pow(10.0, double(digits));
    return Value::num(std::floor(p * k * (1 + 1e-15)) / k);
}

static Value mode(Call &c, bool many)
{
    const Numbers v = c.numbers(0);
    if (c.failed) return {};
    std::map<double, int> count;
    int most = 1;
    for (const double x : v) most = qMax(most, ++count[x]);
    if (most < 2) return Value::error("#N/A");
    Numbers out;
    for (const double x : v) if (count[x] == most) { out.push_back(x); count[x] = 0; if (!many) return Value::num(x); }
    Value o = blockOf(qint64(out.size()), 1);
    for (size_t i = 0; i < out.size(); ++i) o.at(int(i), 0) = Value::num(out[i]);
    return o;
}

static Value frequency(Call &c)
{
    const Numbers v = c.numbers(0, 0);
    Numbers b = c.numbers(1, 1);
    if (c.failed) return {};
    Numbers sorted = b;
    std::sort(sorted.begin(), sorted.end());
    std::vector<double> n(sorted.size() + 1);
    for (const double x : v) ++n[size_t(std::lower_bound(sorted.begin(), sorted.end(), x) - sorted.begin())];
    Value out = blockOf(qint64(b.size()) + 1, 1);
    if (out.isError()) return out;
    // In the order the limits were given in; one given twice counts once.
    std::vector<bool> used(sorted.size());
    for (size_t i = 0; i < b.size(); ++i) {
        const size_t at = size_t(std::lower_bound(sorted.begin(), sorted.end(), b[i]) - sorted.begin());
        out.at(int(i), 0) = Value::num(used[at] ? 0 : n[at]);
        used[at] = true;
    }
    out.at(int(b.size()), 0) = Value::num(n.back());
    return out;
}

// ── distributions ───────────────────────────────────────────────────────────
static double phi(double x) { return std::exp(-x * x / 2) / std::sqrt(2 * M_PI); }
static double normal(double x) { return 0.5 * std::erfc(-x / M_SQRT2); }

/** The inverse of the normal distribution: a rational guess, then made exact. */
static double normalInverse(double p)
{
    const double t = std::sqrt(-2 * std::log(p < 0.5 ? p : 1 - p));
    double x = t - (2.515517 + 0.802853 * t + 0.010328 * t * t) / (1 + 1.432788 * t + 0.189269 * t * t + 0.001308 * t * t * t);
    if (p < 0.5) x = -x;
    for (int i = 0; i < 8; ++i) {
        const double e = (x < 0 ? normal(x) - p : (1 - p) - normal(-x)) / phi(x);
        const double step = e / (1 + x * e / 2);
        x -= step;
        if (std::fabs(step) < 1e-16 * std::fabs(x)) break;
    }
    return x;
}

/** The incomplete gamma function, from below. */
static double gammaP(double a, double x)
{
    if (x <= 0) return 0;
    const double k = std::exp(-x + a * std::log(x) - std::lgamma(a));
    if (x < a + 1) {
        double term = 1 / a, sum = term;
        for (int i = 1; i < 10000; ++i) { term *= x / (a + i); sum += term; if (std::fabs(term) < std::fabs(sum) * 1e-17) break; }
        return sum * k;
    }
    double b = x + 1 - a, cc = 1e300, d = 1 / b, h = d;
    for (int i = 1; i < 10000; ++i) {
        const double an = -i * (i - a);
        b += 2;
        d = an * d + b; if (std::fabs(d) < 1e-300) d = 1e-300;
        cc = b + an / cc; if (std::fabs(cc) < 1e-300) cc = 1e-300;
        d = 1 / d;
        const double del = d * cc;
        h *= del;
        if (std::fabs(del - 1) < 1e-16) break;
    }
    return 1 - k * h;
}

/** The incomplete beta function, by its continued fraction. */
static double betaI(double x, double a, double b)
{
    if (x <= 0) return 0;
    if (x >= 1) return 1;
    if (x > (a + 1) / (a + b + 2)) return 1 - betaI(1 - x, b, a);
    const double k = std::exp(std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b) + a * std::log(x) + b * std::log1p(-x)) / a;
    double c = 1, d = 1 - (a + b) * x / (a + 1);
    if (std::fabs(d) < 1e-300) d = 1e-300;
    d = 1 / d;
    double h = d;
    for (int m = 1; m < 10000; ++m) {
        for (const double an : {m * (b - m) * x / ((a + 2 * m - 1) * (a + 2 * m)), -(a + m) * (a + b + m) * x / ((a + 2 * m) * (a + 2 * m + 1))}) {
            d = 1 + an * d; if (std::fabs(d) < 1e-300) d = 1e-300;
            c = 1 + an / c; if (std::fabs(c) < 1e-300) c = 1e-300;
            d = 1 / d;
            h *= d * c;
        }
        if (std::fabs(d * c - 1) < 1e-16) break;
    }
    return k * h;
}

static double studentT(double t, double df)         // from below
{
    const double p = 0.5 * betaI(df / (df + t * t), df / 2, 0.5);
    return t > 0 ? 1 - p : p;
}

/** Where a rising function reaches p. */
template<class F> static double reach(F f, double p, double lo, double hi)
{
    while (f(hi) < p && hi < 1e300) hi = hi * 2 + 1;
    for (int i = 0; i < 400 && hi - lo > 1e-15 * std::fabs(hi); ++i) {
        const double mid = (lo + hi) / 2;
        if (mid == lo || mid == hi) break;
        (f(mid) < p ? lo : hi) = mid;
    }
    return (lo + hi) / 2;
}

static double logChoose(double n, double k) { return std::lgamma(n + 1) - std::lgamma(k + 1) - std::lgamma(n - k + 1); }
static double binomialAt(double k, double n, double p)
{
    if (p == 0) return k == 0;
    if (p == 1) return k == n;
    return std::exp(logChoose(n, k) + k * std::log(p) + (n - k) * std::log1p(-p));
}

/** Counts of what there is, for COUNT, COUNTA, COUNTBLANK, MAX and MIN. */
struct Tally : World::Visitor {
    qint64 numbers = 0, full = 0, empty = 0;
    double least = INFINITY, most = -INFINITY;
    Value bad;
    bool all = false;
    void at(int, int, Value::Kind k, double n, const QString &s) override
    {
        if (k == Value::Empty) return;
        ++full;
        if (k == Value::Text && s.isEmpty()) ++empty;
        if (k == Value::Number) ++numbers;
        if (k == Value::Error && !bad.isError()) { bad.kind = k; bad.s = s; }
        if (all && k == Value::Text) n = 0;
        else if (k != Value::Number && !(all && k == Value::Bool)) return;
        least = qMin(least, n), most = qMax(most, n);
    }
    void take(Call &c, bool lenient)
    {
        for (const Arg &a : c.a) {
            if (a.isRef) c.w.each(a.ref, *this);
            else if (a.v.kind == Value::Array) for (const Value &v : *a.v.cells) at(0, 0, v.kind, v.n, v.s);
            else {
                double n = 0;
                Value why;
                if (a.missing) at(0, 0, Value::Number, 0, {});
                else if (a.v.isError()) at(0, 0, a.v.kind, 0, a.v.s);
                else if (toNumber(a.v, &n, &why)) at(0, 0, Value::Number, n, {});
                else if (lenient) ++full;
                else if (!bad.isError()) bad = why;
            }
        }
    }
};
template<bool Most, bool All> static Value extreme(Call &c)
{
    Tally t;
    t.all = All;
    t.take(c, false);
    if (t.bad.isError()) return t.bad;
    const double r = Most ? t.most : t.least;
    return Value::num(std::isfinite(r) ? r : 0);
}

static bool good(Call &c, bool test) { if (!test) c.fail("#NUM!"); return !c.failed; }

void addStatistics(FnTable &t)
{
    const auto add = [&t](Fn f) { t.push_back(f); };
    const auto also = [&t](const char *name) { Fn f = t.back(); f.name = name; t.push_back(f); };
    add({"AVERAGE", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0); return v.empty() ? c.failed ? Value() : Value::error("#DIV/0!") : Value::num(mean(v)); }, "number, …", "The mean of them"});
    add({"AVERAGEA", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0, -1, true); return v.empty() ? c.failed ? Value() : Value::error("#DIV/0!") : Value::num(mean(v)); }, "value, …", "The mean, with text as 0 and TRUE as 1"});
    add({"COUNT", "(a)", 1, -1, [](Call &c) { Tally n; n.take(c, true); return Value::num(double(n.numbers)); }, "value, …", "How many numbers there are", TakesErrors});
    add({"COUNTA", "(a)", 1, -1, [](Call &c) { Tally n; n.take(c, true); return Value::num(double(n.full)); }, "value, …", "How many cells are not empty", TakesErrors});
    add({"COUNTBLANK", "r", 1, 1, [](Call &c) { Tally n; n.take(c, true); const Area a = c.area(0); return Value::num(double(qint64(a.rows) * a.cols - n.full + n.empty)); }, "block", "How many cells are empty", TakesErrors});
    add({"MAX", "(a)", 1, -1, extreme<true, false>, "number, …", "The largest"});
    add({"MIN", "(a)", 1, -1, extreme<false, false>, "number, …", "The smallest"});
    add({"MAXA", "(a)", 1, -1, extreme<true, true>, "value, …", "The largest, with text as 0 and TRUE as 1"});
    add({"MINA", "(a)", 1, -1, extreme<false, true>, "value, …", "The smallest, with text as 0 and TRUE as 1"});
    add({"MEDIAN", "(a)", 1, -1, [](Call &c) { return quantile(c.numbers(0), 0.5, false); }, "number, …", "The one in the middle"});
    add({"MODE", "(a)", 1, -1, [](Call &c) { return mode(c, false); }, "number, …", "The most frequent"});
    also("MODE.SNGL");
    add({"MODE.MULT", "(a)", 1, -1, [](Call &c) { return mode(c, true); }, "number, …", "All that are the most frequent"});
    add({"LARGE", "as", 2, 2, [](Call &c) { Numbers v = c.numbers(0, 0); const double k = std::ceil(c.num(1)); if (!good(c, k >= 1 && k <= double(v.size()))) return Value(); std::sort(v.begin(), v.end()); return Value::num(v[v.size() - size_t(k)]); }, "block, which", "The second largest, the third …"});
    add({"SMALL", "as", 2, 2, [](Call &c) { Numbers v = c.numbers(0, 0); const double k = std::floor(c.num(1)); if (!good(c, k >= 1 && k <= double(v.size()))) return Value(); std::sort(v.begin(), v.end()); return Value::num(v[size_t(k) - 1]); }, "block, which", "The second smallest, the third …"});
    add({"PERCENTILE", "as", 2, 2, [](Call &c) { return quantile(c.numbers(0, 0), c.num(1), false); }, "block, part", "What so large a part of them lies below"});
    also("PERCENTILE.INC");
    add({"PERCENTILE.EXC", "as", 2, 2, [](Call &c) { return quantile(c.numbers(0, 0), c.num(1), true); }, "block, part", "The same, without the ends"});
    add({"QUARTILE", "as", 2, 2, [](Call &c) { const double q = std::floor(c.num(1)); return q < 0 || q > 4 ? Value::error("#NUM!") : quantile(c.numbers(0, 0), q / 4, false); }, "block, quarter", "What one, two or three quarters lie below"});
    also("QUARTILE.INC");
    add({"QUARTILE.EXC", "as", 2, 2, [](Call &c) { const double q = std::floor(c.num(1)); return q <= 0 || q >= 4 ? Value::error("#NUM!") : quantile(c.numbers(0, 0), q / 4, true); }, "block, quarter", "The same, without the ends"});
    add({"PERCENTRANK", "ass", 2, 3, [](Call &c) { return percentRank(c, false); }, "block, number, digits", "How large a part lies below a number"});
    also("PERCENTRANK.INC");
    add({"PERCENTRANK.EXC", "ass", 2, 3, [](Call &c) { return percentRank(c, true); }, "block, number, digits", "The same, without the ends"});
    add({"RANK", "sas", 2, 3, [](Call &c) { return rank(c, false); }, "number, block, rising", "Its place among the others, 1 for the largest"});
    also("RANK.EQ");
    add({"RANK.AVG", "sas", 2, 3, [](Call &c) { return rank(c, true); }, "number, block, rising", "The same, with the mean for equals"});
    add({"STDEV", "(a)", 1, -1, [](Call &c) { return spreadOf(c.numbers(0), true, true); }, "number, …", "The standard deviation of a sample"});
    also("STDEV.S");
    add({"STDEVP", "(a)", 1, -1, [](Call &c) { return spreadOf(c.numbers(0), false, true); }, "number, …", "The standard deviation of all there are"});
    also("STDEV.P");
    add({"STDEVA", "(a)", 1, -1, [](Call &c) { return spreadOf(c.numbers(0, -1, true), true, true); }, "value, …", "The same as STDEV, with text as 0"});
    add({"STDEVPA", "(a)", 1, -1, [](Call &c) { return spreadOf(c.numbers(0, -1, true), false, true); }, "value, …", "The same as STDEV.P, with text as 0"});
    add({"VAR", "(a)", 1, -1, [](Call &c) { return spreadOf(c.numbers(0), true, false); }, "number, …", "The variance of a sample"});
    also("VAR.S");
    add({"VARP", "(a)", 1, -1, [](Call &c) { return spreadOf(c.numbers(0), false, false); }, "number, …", "The variance of all there are"});
    also("VAR.P");
    add({"VARA", "(a)", 1, -1, [](Call &c) { return spreadOf(c.numbers(0, -1, true), true, false); }, "value, …", "The same as VAR, with text as 0"});
    add({"VARPA", "(a)", 1, -1, [](Call &c) { return spreadOf(c.numbers(0, -1, true), false, false); }, "value, …", "The same as VAR.P, with text as 0"});
    add({"DEVSQ", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0); if (v.empty()) return Value::error("#NUM!"); const double m = mean(v); double s = 0; for (const double x : v) s += (x - m) * (x - m); return Value::num(s); }, "number, …", "The squares of the distances from the mean"});
    add({"AVEDEV", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0); if (v.empty()) return Value::error("#NUM!"); const double m = mean(v); double s = 0; for (const double x : v) s += std::fabs(x - m); return Value::num(s / double(v.size())); }, "number, …", "The mean distance from the mean"});
    add({"GEOMEAN", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0); double s = 0; for (const double x : v) { if (x <= 0) return Value::error("#NUM!"); s += std::log(x); } return v.empty() ? Value::error("#NUM!") : Value::num(std::exp(s / double(v.size()))); }, "number, …", "The geometric mean"});
    add({"HARMEAN", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0); double s = 0; for (const double x : v) { if (x <= 0) return Value::error("#NUM!"); s += 1 / x; } return v.empty() ? Value::error("#NUM!") : Value::num(double(v.size()) / s); }, "number, …", "The harmonic mean"});
    add({"TRIMMEAN", "as", 2, 2, [](Call &c) { Numbers v = c.numbers(0, 0); const double p = c.num(1); if (!good(c, p >= 0 && p < 1 && !v.empty())) return Value(); std::sort(v.begin(), v.end()); const size_t cut = size_t(double(v.size()) * p / 2); return Value::num(mean(Numbers(v.begin() + long(cut), v.end() - long(cut)))); }, "block, part", "The mean without the ends"});
    add({"SKEW", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0); const double n = double(v.size()); if (n < 3) return Value::error("#DIV/0!"); const double m = mean(v), s = spreadOf(v, true, true).n; if (s == 0) return Value::error("#DIV/0!"); double k = 0; for (const double x : v) k += std::pow((x - m) / s, 3); return Value::num(k * n / ((n - 1) * (n - 2))); }, "number, …", "How far it leans to one side"});
    add({"SKEW.P", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0); const double n = double(v.size()); if (n < 3) return Value::error("#DIV/0!"); const double m = mean(v), s = spreadOf(v, false, true).n; if (s == 0) return Value::error("#DIV/0!"); double k = 0; for (const double x : v) k += std::pow((x - m) / s, 3); return Value::num(k / n); }, "number, …", "The same, of all there are"});
    add({"KURT", "(a)", 1, -1, [](Call &c) { const Numbers v = c.numbers(0); const double n = double(v.size()); if (n < 4) return Value::error("#DIV/0!"); const double m = mean(v), s = spreadOf(v, true, true).n; if (s == 0) return Value::error("#DIV/0!"); double k = 0; for (const double x : v) k += std::pow((x - m) / s, 4); return Value::num(k * n * (n + 1) / ((n - 1) * (n - 2) * (n - 3)) - 3 * (n - 1) * (n - 1) / ((n - 2) * (n - 3))); }, "number, …", "How heavy its ends are"});
    add({"STANDARDIZE", "sss", 3, 3, [](Call &c) { const double s = c.num(2); return s <= 0 ? Value::error("#NUM!") : Value::num((c.num(0) - c.num(1)) / s); }, "number, mean, deviation", "How many deviations from the mean"});
    add({"FREQUENCY", "AA", 2, 2, frequency, "block, limits", "How many lie between the limits"});
    add({"CORREL", "AA", 2, 2, related<0>, "block, block", "How closely two lines go together"});
    also("PEARSON");
    add({"RSQ", "AA", 2, 2, related<1>, "y, x", "The square of the correlation"});
    add({"COVAR", "AA", 2, 2, related<2>, "block, block", "The covariance"});
    also("COVARIANCE.P");
    add({"COVARIANCE.S", "AA", 2, 2, related<3>, "block, block", "The covariance of a sample"});
    add({"SLOPE", "AA", 2, 2, related<4>, "y, x", "How steep the line through the points is"});
    add({"INTERCEPT", "AA", 2, 2, related<5>, "y, x", "Where the line through the points begins"});
    add({"STEYX", "AA", 2, 2, related<6>, "y, x", "How far the points are from their line"});
    add({"FORECAST", "sAA", 3, 3, related<9>, "x, known y, known x", "Where the line through the points will be"});
    also("FORECAST.LINEAR");
    add({"TREND", "AAAs", 1, 4, [](Call &c) { return trend(c, false); }, "known y, known x, new x, with offset", "Points on the line through others"});
    add({"GROWTH", "AAAs", 1, 4, [](Call &c) { return trend(c, true); }, "known y, known x, new x, with offset", "Points on the curve through others"});
    add({"LINEST", "AAss", 1, 4, linest, "known y, known x, with offset, more", "The line through points: slope and offset"});

    add({"NORM.DIST", "ssss", 4, 4, [](Call &c) { const double s = c.num(2), x = (c.num(0) - c.num(1)) / s; if (!good(c, s > 0)) return Value(); return Value::num(c.yes(3) ? normal(x) : phi(x) / s); }, "x, mean, deviation, up to x", "The normal distribution"});
    also("NORMDIST");
    add({"NORM.INV", "sss", 3, 3, [](Call &c) { const double p = c.num(0), s = c.num(2); if (!good(c, p > 0 && p < 1 && s > 0)) return Value(); return Value::num(c.num(1) + s * normalInverse(p)); }, "part, mean, deviation", "The normal distribution backwards"});
    also("NORMINV");
    add({"NORM.S.DIST", "ss", 2, 2, [](Call &c) { const double x = c.num(0); return Value::num(c.yes(1) ? normal(x) : phi(x)); }, "x, up to x", "The normal distribution around 0"});
    add({"NORMSDIST", "s", 1, 1, [](Call &c) { return Value::num(normal(c.num(0))); }, "x", "The normal distribution around 0"});
    add({"NORM.S.INV", "s", 1, 1, [](Call &c) { const double p = c.num(0); return good(c, p > 0 && p < 1) ? Value::num(normalInverse(p)) : Value(); }, "part", "The same backwards"});
    also("NORMSINV");
    add({"LOGNORM.DIST", "ssss", 4, 4, [](Call &c) { const double x = c.num(0), s = c.num(2); if (!good(c, x > 0 && s > 0)) return Value(); const double z = (std::log(x) - c.num(1)) / s; return Value::num(c.yes(3) ? normal(z) : phi(z) / (s * x)); }, "x, mean, deviation, up to x", "The lognormal distribution"});
    add({"PHI", "s", 1, 1, [](Call &c) { return Value::num(phi(c.num(0))); }, "x", "The density of the normal distribution"});
    add({"GAUSS", "s", 1, 1, [](Call &c) { return Value::num(normal(c.num(0)) - 0.5); }, "x", "The part between the mean and x deviations"});
    add({"ERF", "ss", 1, 2, [](Call &c) { return Value::num(c.has(1) ? std::erf(c.num(1)) - std::erf(c.num(0)) : std::erf(c.num(0))); }, "from, to", "The error function"});
    add({"ERF.PRECISE", "s", 1, 1, [](Call &c) { return Value::num(std::erf(c.num(0))); }, "x", "The error function"});
    add({"ERFC", "s", 1, 1, [](Call &c) { return Value::num(std::erfc(c.num(0))); }, "x", "One less the error function"});
    also("ERFC.PRECISE");
    add({"GAMMA", "s", 1, 1, [](Call &c) { const double x = c.num(0); return x <= 0 && x == std::floor(x) ? Value::error("#NUM!") : Value::num(std::tgamma(x)); }, "x", "The gamma function"});
    add({"GAMMALN", "s", 1, 1, [](Call &c) { const double x = c.num(0); return good(c, x > 0) ? Value::num(std::lgamma(x)) : Value(); }, "x", "The logarithm of the gamma function"});
    also("GAMMALN.PRECISE");
    add({"FISHER", "s", 1, 1, [](Call &c) { const double x = c.num(0); return good(c, std::fabs(x) < 1) ? Value::num(std::atanh(x)) : Value(); }, "x", "The Fisher transformation"});
    add({"FISHERINV", "s", 1, 1, [](Call &c) { return Value::num(std::tanh(c.num(0))); }, "y", "The same backwards"});
    add({"BINOM.DIST", "ssss", 4, 4, [](Call &c) {
             const double k = std::floor(c.num(0)), n = std::floor(c.num(1)), p = c.num(2);
             if (!good(c, k >= 0 && k <= n && p >= 0 && p <= 1)) return Value();
             if (!c.yes(3)) return Value::num(binomialAt(k, n, p));
             return Value::num(k >= n ? 1 : betaI(1 - p, n - k, k + 1));
         }, "successes, tries, chance, up to", "The binomial distribution"});
    also("BINOMDIST");
    add({"BINOM.INV", "sss", 3, 3, [](Call &c) {
             const double n = std::floor(c.num(0)), p = c.num(1), a = c.num(2);
             if (!good(c, n >= 0 && n < 1e7 && p > 0 && p < 1 && a > 0 && a < 1)) return Value();
             double sum = 0;
             for (double k = 0; k <= n; ++k) if ((sum += binomialAt(k, n, p)) >= a) return Value::num(k);
             return Value::num(n);
         }, "tries, chance, part", "The fewest successes for a part"});
    also("CRITBINOM");
    add({"POISSON.DIST", "sss", 3, 3, [](Call &c) { const double k = std::floor(c.num(0)), m = c.num(1); if (!good(c, k >= 0 && m >= 0)) return Value(); return Value::num(c.yes(2) ? 1 - gammaP(k + 1, m) : m == 0 ? k == 0 : std::exp(k * std::log(m) - m - std::lgamma(k + 1))); }, "events, mean, up to", "The Poisson distribution"});
    also("POISSON");
    add({"EXPON.DIST", "sss", 3, 3, [](Call &c) { const double x = c.num(0), l = c.num(1); if (!good(c, x >= 0 && l > 0)) return Value(); return Value::num(c.yes(2) ? -std::expm1(-l * x) : l * std::exp(-l * x)); }, "x, rate, up to x", "The exponential distribution"});
    also("EXPONDIST");
    add({"WEIBULL.DIST", "ssss", 4, 4, [](Call &c) { const double x = c.num(0), a = c.num(1), b = c.num(2); if (!good(c, x >= 0 && a > 0 && b > 0)) return Value(); const double z = std::pow(x / b, a); return Value::num(c.yes(3) ? -std::expm1(-z) : a / b * std::pow(x / b, a - 1) * std::exp(-z)); }, "x, shape, scale, up to x", "The Weibull distribution"});
    also("WEIBULL");
    add({"GAMMA.DIST", "ssss", 4, 4, [](Call &c) { const double x = c.num(0), a = c.num(1), b = c.num(2); if (!good(c, x >= 0 && a > 0 && b > 0)) return Value(); return Value::num(c.yes(3) ? gammaP(a, x / b) : std::exp((a - 1) * std::log(x) - x / b - a * std::log(b) - std::lgamma(a))); }, "x, shape, scale, up to x", "The gamma distribution"});
    also("GAMMADIST");
    add({"CHISQ.DIST", "sss", 3, 3, [](Call &c) { const double x = c.num(0), k = std::floor(c.num(1)); if (!good(c, x >= 0 && k >= 1)) return Value(); return Value::num(c.yes(2) ? gammaP(k / 2, x / 2) : std::exp((k / 2 - 1) * std::log(x) - x / 2 - k / 2 * M_LN2 - std::lgamma(k / 2))); }, "x, freedom, up to x", "The chi-squared distribution"});
    add({"CHISQ.DIST.RT", "ss", 2, 2, [](Call &c) { const double x = c.num(0), k = std::floor(c.num(1)); return good(c, x >= 0 && k >= 1) ? Value::num(1 - gammaP(k / 2, x / 2)) : Value(); }, "x, freedom", "The chi-squared distribution, above x"});
    also("CHIDIST");
    add({"CHISQ.INV", "ss", 2, 2, [](Call &c) { const double p = c.num(0), k = std::floor(c.num(1)); if (!good(c, p >= 0 && p < 1 && k >= 1)) return Value(); return Value::num(reach([k](double x) { return gammaP(k / 2, x / 2); }, p, 0, k + 10)); }, "part, freedom", "The same backwards"});
    add({"CHISQ.INV.RT", "ss", 2, 2, [](Call &c) { const double p = c.num(0), k = std::floor(c.num(1)); if (!good(c, p > 0 && p <= 1 && k >= 1)) return Value(); return Value::num(reach([k](double x) { return gammaP(k / 2, x / 2); }, 1 - p, 0, k + 10)); }, "part, freedom", "The same backwards, from above"});
    also("CHIINV");
    add({"T.DIST", "sss", 3, 3, [](Call &c) { const double x = c.num(0), k = std::floor(c.num(1)); if (!good(c, k >= 1)) return Value(); return Value::num(c.yes(2) ? studentT(x, k) : std::exp(std::lgamma((k + 1) / 2) - std::lgamma(k / 2) - 0.5 * std::log(k * M_PI) - (k + 1) / 2 * std::log1p(x * x / k))); }, "x, freedom, up to x", "Student's distribution"});
    add({"T.DIST.RT", "ss", 2, 2, [](Call &c) { const double x = c.num(0), k = std::floor(c.num(1)); return good(c, k >= 1) ? Value::num(1 - studentT(x, k)) : Value(); }, "x, freedom", "Student's distribution, above x"});
    add({"T.DIST.2T", "ss", 2, 2, [](Call &c) { const double x = c.num(0), k = std::floor(c.num(1)); return good(c, k >= 1 && x >= 0) ? Value::num(betaI(k / (k + x * x), k / 2, 0.5)) : Value(); }, "x, freedom", "Student's distribution, both ends"});
    add({"TDIST", "sss", 3, 3, [](Call &c) { const double x = c.num(0), k = std::floor(c.num(1)), n = std::floor(c.num(2)); return good(c, k >= 1 && x >= 0 && (n == 1 || n == 2)) ? Value::num(betaI(k / (k + x * x), k / 2, 0.5) * n / 2) : Value(); }, "x, freedom, ends", "Student's distribution"});
    add({"T.INV", "ss", 2, 2, [](Call &c) { const double p = c.num(0), k = std::floor(c.num(1)); if (!good(c, p > 0 && p < 1 && k >= 1)) return Value(); const double q = qMax(p, 1 - p), x = reach([k](double v) { return studentT(v, k); }, q, 0, 10); return Value::num(p == 0.5 ? 0 : p < 0.5 ? -x : x); }, "part, freedom", "The same backwards"});
    add({"T.INV.2T", "ss", 2, 2, [](Call &c) { const double p = c.num(0), k = std::floor(c.num(1)); if (!good(c, p > 0 && p <= 1 && k >= 1)) return Value(); return Value::num(p == 1 ? 0 : reach([k](double v) { return 1 - betaI(k / (k + v * v), k / 2, 0.5); }, 1 - p, 0, 10)); }, "part, freedom", "The same backwards, both ends"});
    also("TINV");
    add({"F.DIST", "ssss", 4, 4, [](Call &c) { const double x = c.num(0), a = std::floor(c.num(1)), b = std::floor(c.num(2)); if (!good(c, x >= 0 && a >= 1 && b >= 1)) return Value(); if (c.yes(3)) return Value::num(betaI(a * x / (a * x + b), a / 2, b / 2)); return Value::num(std::exp(a / 2 * std::log(a) + b / 2 * std::log(b) + (a / 2 - 1) * std::log(x) - (a + b) / 2 * std::log(b + a * x) + std::lgamma((a + b) / 2) - std::lgamma(a / 2) - std::lgamma(b / 2))); }, "x, freedom 1, freedom 2, up to x", "The F distribution"});
    add({"F.DIST.RT", "sss", 3, 3, [](Call &c) { const double x = c.num(0), a = std::floor(c.num(1)), b = std::floor(c.num(2)); return good(c, x >= 0 && a >= 1 && b >= 1) ? Value::num(1 - betaI(a * x / (a * x + b), a / 2, b / 2)) : Value(); }, "x, freedom 1, freedom 2", "The F distribution, above x"});
    also("FDIST");
    add({"BETA.DIST", "ssssss", 4, 6, [](Call &c) { const double a = c.num(1), b = c.num(2), lo = c.num(4), hi = c.num(5, 1), x = (c.num(0) - lo) / (hi - lo); if (!good(c, a > 0 && b > 0 && hi > lo && x >= 0 && x <= 1)) return Value(); return Value::num(c.yes(3) ? betaI(x, a, b) : std::exp(std::lgamma(a + b) - std::lgamma(a) - std::lgamma(b) + (a - 1) * std::log(x) + (b - 1) * std::log1p(-x)) / (hi - lo)); }, "x, alpha, beta, up to x, from, to", "The beta distribution"});
    add({"HYPGEOM.DIST", "sssss", 5, 5, [](Call &c) {
             const double k = std::floor(c.num(0)), n = std::floor(c.num(1)), m = std::floor(c.num(2)), all = std::floor(c.num(3));
             if (!good(c, k >= 0 && n > 0 && n <= all && m > 0 && m <= all && k <= qMin(n, m) && k >= qMax(0.0, n - all + m))) return Value();
             const auto at = [&](double i) { return std::exp(logChoose(m, i) + logChoose(all - m, n - i) - logChoose(all, n)); };
             if (!c.yes(4)) return Value::num(at(k));
             double s = 0;
             for (double i = qMax(0.0, n - all + m); i <= k; ++i) s += at(i);
             return Value::num(s);
         }, "successes, drawn, good ones, all, up to", "Drawing without putting back"});
    add({"CONFIDENCE.NORM", "sss", 3, 3, [](Call &c) { const double a = c.num(0), s = c.num(1), n = std::floor(c.num(2)); return good(c, a > 0 && a < 1 && s > 0 && n >= 1) ? Value::num(-normalInverse(a / 2) * s / std::sqrt(n)) : Value(); }, "doubt, deviation, how many", "How far off a mean may be"});
    also("CONFIDENCE");
}
