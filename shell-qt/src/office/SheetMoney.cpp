#include "SheetCall.h"

#include <cmath>

/* Loans, savings and what things are worth over time. Money that is paid out
 * is negative, as in every spreadsheet. */

static double growth(double rate, double n) { return std::pow(1 + rate, n); }

static double payment(double rate, double n, double pv, double fv, bool early)
{
    if (rate == 0) return -(pv + fv) / n;
    const double g = growth(rate, n);
    return -(pv * g + fv) * rate / ((g - 1) * (early ? 1 + rate : 1));
}
static double future(double rate, double n, double pmt, double pv, bool early)
{
    if (rate == 0) return -(pv + pmt * n);
    const double g = growth(rate, n);
    return -(pv * g + pmt * (early ? 1 + rate : 1) * (g - 1) / rate);
}
/** The interest in the payment number `per`. */
static double interest(double rate, double per, double n, double pv, double fv, bool early)
{
    const double pmt = payment(rate, n, pv, fv, early);
    if (per == 1) return early ? 0 : -pv * rate;
    const double left = future(rate, early ? per - 2 : per - 1, pmt, pv, early);
    return early ? (left - pmt) * rate : left * rate;
}

/** Where f is nought, near `x`. */
template<class F> static bool root(F f, double x, double *out)
{
    // Newton's way first, with the slope measured.
    double r = x;
    for (int i = 0; i < 100; ++i) {
        const double y = f(r), h = qMax(1e-7, std::fabs(r) * 1e-7), d = (f(r + h) - f(r - h)) / (2 * h);
        if (!std::isfinite(y) || !std::isfinite(d) || d == 0) break;
        const double next = r - y / d;
        if (next <= -1) { r = (r - 1) / 2; continue; }
        if (std::fabs(next - r) < 1e-13 * qMax(1.0, std::fabs(next))) { *out = next; return true; }
        r = next;
    }
    // Then between two points where the sign changes.
    double a = -0.999999, fa = f(a);
    for (double b = -0.99; b < 1e6; b = b < 1 ? b + 0.01 : b * 1.1) {
        const double fb = f(b);
        if (std::isfinite(fa) && std::isfinite(fb) && (fa < 0) != (fb < 0)) {
            double lo = a, hi = b;
            for (int i = 0; i < 200; ++i) {
                const double mid = (lo + hi) / 2;
                ((f(mid) < 0) == (fa < 0) ? lo : hi) = mid;
            }
            *out = (lo + hi) / 2;
            return true;
        }
        a = b, fa = fb;
    }
    return false;
}

static Value irr(Call &c)
{
    const auto v = c.numbers(0, 0);
    const double guess = c.num(1, 0.1);
    if (c.failed) return {};
    bool plus = false, minus = false;
    for (const double x : v) { plus = plus || x > 0; minus = minus || x < 0; }
    if (!plus || !minus) return Value::error("#NUM!");
    double r = 0;
    const auto worth = [&](double k) { double s = 0; for (size_t i = v.size(); i-- > 0;) s = s / (1 + k) + v[i]; return s; };
    return root(worth, guess, &r) ? Value::num(r) : Value::error("#NUM!");
}

static bool dated(Call &c, int i, std::vector<double> *v, std::vector<double> *d)
{
    *v = c.numbers(i, i);
    *d = c.numbers(i + 1, i + 1);
    if (!c.failed && (v->size() != d->size() || v->empty())) c.fail("#NUM!");
    if (!c.failed) for (double &x : *d) { x = std::floor(x); if (x < std::floor((*d)[0])) c.fail("#NUM!"); }
    return !c.failed;
}

static Value balance(Call &c, bool twice)
{
    const double cost = c.num(0), salvage = c.num(1), life = c.num(2), per = c.num(3);
    if (c.failed) return {};
    if (cost < 0 || salvage < 0 || life <= 0 || per <= 0) return Value::error("#NUM!");
    if (twice) {
        const double f = c.num(4, 2);
        if (per > life || f <= 0) return Value::error("#NUM!");
        const double rate = qMin(1.0, f / life);
        const double before = cost * std::pow(1 - rate, per - 1);
        const double now = rate >= 1 ? (per == 1 ? cost : 0) : before * rate;
        return Value::num(qMax(0.0, qMin(now, before - salvage)));
    }
    const double month = std::floor(c.num(4, 12));
    if (month < 1 || month > 12 || per > life + 1 || (per == life + 1 && month == 12)) return Value::error("#NUM!");
    if (cost == 0) return Value::num(0);
    const double rate = std::floor((1 - std::pow(salvage / cost, 1 / life)) * 1000 + 0.5) / 1000;
    double all = cost * rate * month / 12;
    if (std::floor(per) == 1) return Value::num(all);
    for (int i = 2; i <= qMin(std::floor(per), std::floor(life)); ++i) {
        const double d = (cost - all) * rate;
        if (i == int(per)) return Value::num(d);
        all += d;
    }
    return Value::num((cost - all) * rate * (12 - month) / 12);
}

static Value cumulative(Call &c, bool ofInterest)
{
    const double rate = c.num(0), n = c.num(1), pv = c.num(2);
    const qint64 from = c.whole(3), to = c.whole(4);
    const bool early = c.num(5) != 0;
    if (c.failed) return {};
    if (rate <= 0 || n <= 0 || pv <= 0 || from < 1 || to < from || double(to) > n || to > 1000000) return Value::error("#NUM!");
    const double pmt = payment(rate, n, pv, 0, early);
    double s = 0;
    for (qint64 i = from; i <= to; ++i) { const double k = interest(rate, double(i), n, pv, 0, early); s += ofInterest ? k : pmt - k; }
    return Value::num(s);
}

void addMoney(FnTable &t)
{
    const auto add = [&t](Fn f) { t.push_back(f); };
    add({"PMT", "sssss", 3, 5, [](Call &c) { const double n = c.num(1); return n == 0 ? Value::error("#NUM!") : Value::num(payment(c.num(0), n, c.num(2), c.num(3), c.num(4) != 0)); }, "rate, payments, loan, left over, at start", "What is paid each time for a loan"});
    add({"PV", "sssss", 3, 5, [](Call &c) {
             const double r = c.num(0), n = c.num(1), p = c.num(2), fv = c.num(3);
             if (r == 0) return Value::num(-(fv + p * n));
             const double g = growth(r, n);
             return Value::num(-(fv + p * (c.num(4) != 0 ? 1 + r : 1) * (g - 1) / r) / g);
         }, "rate, payments, each, at the end, at start", "What later payments are worth now"});
    add({"FV", "sssss", 3, 5, [](Call &c) { return Value::num(future(c.num(0), c.num(1), c.num(2), c.num(3), c.num(4) != 0)); }, "rate, payments, each, at first, at start", "What payments will have grown to"});
    add({"NPER", "sssss", 3, 5, [](Call &c) {
             const double r = c.num(0), p = c.num(1), pv = c.num(2), fv = c.num(3);
             if (r == 0) return p == 0 ? Value::error("#NUM!") : Value::num(-(pv + fv) / p);
             const double q = p * (c.num(4) != 0 ? 1 + r : 1), a = (q - fv * r) / (q + pv * r);
             return a <= 0 || r <= -1 ? Value::error("#NUM!") : Value::num(std::log(a) / std::log1p(r));
         }, "rate, each, loan, left over, at start", "How many payments it takes"});
    add({"RATE", "ssssss", 3, 6, [](Call &c) {
             const double n = c.num(0), p = c.num(1), pv = c.num(2), fv = c.num(3);
             const bool early = c.num(4) != 0;
             double r = 0;
             if (c.failed) return Value();
             if (n <= 0 || !root([&](double k) { return std::fabs(k) < 1e-11 ? pv + p * n + fv : -future(k, n, p, pv, early) + fv; }, c.num(5, 0.1), &r)) return Value::error("#NUM!");
             return Value::num(std::fabs(r) < 1e-12 ? 0 : r);
         }, "payments, each, loan, left over, at start, guess", "The interest rate of a loan"});
    add({"IPMT", "ssssss", 4, 6, [](Call &c) { const double per = c.num(1), n = c.num(2); return per < 1 || per >= n + 1 ? Value::error("#NUM!") : Value::num(interest(c.num(0), per, n, c.num(3), c.num(4), c.num(5) != 0)); }, "rate, which, payments, loan, left over, at start", "The interest in one payment"});
    add({"PPMT", "ssssss", 4, 6, [](Call &c) { const double r = c.num(0), per = c.num(1), n = c.num(2), pv = c.num(3), fv = c.num(4); const bool e = c.num(5) != 0; return per < 1 || per >= n + 1 ? Value::error("#NUM!") : Value::num(payment(r, n, pv, fv, e) - interest(r, per, n, pv, fv, e)); }, "rate, which, payments, loan, left over, at start", "What one payment takes off the loan"});
    add({"ISPMT", "ssss", 4, 4, [](Call &c) { const double n = c.num(2); return n == 0 ? Value::error("#DIV/0!") : Value::num(c.num(3) * c.num(0) * (c.num(1) / n - 1)); }, "rate, which, payments, loan", "The interest when equal parts are paid back"});
    add({"CUMIPMT", "ssssss", 6, 6, [](Call &c) { return cumulative(c, true); }, "rate, payments, loan, first, last, at start", "The interest in several payments"});
    add({"CUMPRINC", "ssssss", 6, 6, [](Call &c) { return cumulative(c, false); }, "rate, payments, loan, first, last, at start", "What several payments take off the loan"});
    add({"NPV", "s(a)", 2, -1, [](Call &c) { const double r = c.num(0); if (r == -1) return Value::error("#DIV/0!"); const auto v = c.numbers(1); double s = 0, g = 1; for (const double x : v) s += x / (g *= 1 + r); return Value::num(s); }, "rate, money, …", "What money that comes each year is worth now"});
    add({"XNPV", "saa", 3, 3, [](Call &c) { std::vector<double> v, d; const double r = c.num(0); if (!dated(c, 1, &v, &d)) return Value(); if (r <= -1) return Value::error("#NUM!"); double s = 0; for (size_t i = 0; i < v.size(); ++i) s += v[i] / std::pow(1 + r, (d[i] - d[0]) / 365); return Value::num(s); }, "rate, money, dates", "What money on certain days is worth now"});
    add({"IRR", "as", 1, 2, irr, "money, guess", "The rate at which money that comes each year pays off"});
    add({"XIRR", "aas", 2, 3, [](Call &c) {
             std::vector<double> v, d;
             if (!dated(c, 0, &v, &d)) return Value();
             bool plus = false, minus = false;
             for (const double x : v) { plus = plus || x > 0; minus = minus || x < 0; }
             if (!plus || !minus) return Value::error("#NUM!");
             double r = 0;
             const auto worth = [&](double k) { double s = 0; for (size_t i = 0; i < v.size(); ++i) s += v[i] / std::pow(1 + k, (d[i] - d[0]) / 365); return s; };
             return root(worth, c.num(2, 0.1), &r) ? Value::num(r) : Value::error("#NUM!");
         }, "money, dates, guess", "The rate at which money on certain days pays off"});
    add({"MIRR", "ass", 3, 3, [](Call &c) {
             const auto v = c.numbers(0, 0);
             const double fin = c.num(1), re = c.num(2), n = double(v.size());
             double in = 0, out = 0;
             for (size_t i = 0; i < v.size(); ++i) (v[i] > 0 ? in : out) += v[i] / std::pow(1 + (v[i] > 0 ? re : fin), double(i));
             if (in == 0 || out == 0 || n < 2) return Value::error("#DIV/0!");
             return Value::num(std::pow(-in * std::pow(1 + re, n - 1) / out, 1 / (n - 1)) - 1);
         }, "money, borrowed at, invested at", "The same, with two rates"});
    add({"EFFECT", "ss", 2, 2, [](Call &c) { const double r = c.num(0), n = std::floor(c.num(1)); return r <= 0 || n < 1 ? Value::error("#NUM!") : Value::num(std::pow(1 + r / n, n) - 1); }, "rate, times a year", "The yearly rate with interest on interest"});
    add({"NOMINAL", "ss", 2, 2, [](Call &c) { const double r = c.num(0), n = std::floor(c.num(1)); return r <= 0 || n < 1 ? Value::error("#NUM!") : Value::num((std::pow(1 + r, 1 / n) - 1) * n); }, "rate, times a year", "The yearly rate without interest on interest"});
    add({"RRI", "sss", 3, 3, [](Call &c) { const double n = c.num(0), a = c.num(1), b = c.num(2); return n <= 0 || a == 0 ? Value::error("#NUM!") : Value::num(std::pow(b / a, 1 / n) - 1); }, "periods, from, to", "The rate that makes one of the other"});
    add({"PDURATION", "sss", 3, 3, [](Call &c) { const double r = c.num(0), a = c.num(1), b = c.num(2); return r <= 0 || a <= 0 || b <= 0 ? Value::error("#NUM!") : Value::num(std::log(b / a) / std::log1p(r)); }, "rate, from, to", "How long that takes"});
    add({"FVSCHEDULE", "sa", 2, 2, [](Call &c) { double v = c.num(0); for (const double r : c.numbers(1, 1)) v *= 1 + r; return Value::num(v); }, "money, rates", "What it grows to with changing rates"});
    add({"SLN", "sss", 3, 3, [](Call &c) { const double n = c.num(2); return n == 0 ? Value::error("#DIV/0!") : Value::num((c.num(0) - c.num(1)) / n); }, "cost, at the end, years", "What it loses each year, in equal parts"});
    add({"SYD", "ssss", 4, 4, [](Call &c) { const double n = c.num(2), p = c.num(3); return n < 1 || p < 1 || p > n ? Value::error("#NUM!") : Value::num((c.num(0) - c.num(1)) * (n - p + 1) * 2 / (n * (n + 1))); }, "cost, at the end, years, which", "What it loses in one year, less each time"});
    add({"DB", "sssss", 4, 5, [](Call &c) { return balance(c, false); }, "cost, at the end, years, which, months", "What it loses in one year, by a fixed part"});
    add({"DDB", "sssss", 4, 5, [](Call &c) { return balance(c, true); }, "cost, at the end, years, which, factor", "The same, twice as fast"});
    add({"DOLLARDE", "ss", 2, 2, [](Call &c) { const double x = c.num(0), f = std::floor(c.num(1)); if (f < 0) return Value::error("#NUM!"); if (f < 1) return Value::error("#DIV/0!"); const double w = std::trunc(x); return Value::num(w + (x - w) * std::pow(10, std::ceil(std::log10(f))) / f); }, "price, fraction", "A price in 16ths or 32nds as a decimal"});
    add({"DOLLARFR", "ss", 2, 2, [](Call &c) { const double x = c.num(0), f = std::floor(c.num(1)); if (f < 0) return Value::error("#NUM!"); if (f < 1) return Value::error("#DIV/0!"); const double w = std::trunc(x); return Value::num(w + (x - w) * f / std::pow(10, std::ceil(std::log10(f)))); }, "price, fraction", "A decimal price in 16ths or 32nds"});
}
