#include "SheetCall.h"

#include <QDateTime>
#include <QRegularExpression>

#include <cmath>

/* Logic, text and dates. */

// ── logic ───────────────────────────────────────────────────────────────────
/** 0 for all, 1 for any, 2 for an odd number of them. */
static Value tests(Call &c, int how)
{
    struct Take : World::Visitor {
        int yes = 0, no = 0;
        Value bad;
        void at(int, int, Value::Kind k, double n, const QString &s) override
        {
            if (k == Value::Number || k == Value::Bool) (n != 0 ? yes : no)++;
            else if (k == Value::Error && !bad.isError()) { bad.kind = k; bad.s = s; }
        }
    } t;
    for (int i = 0; i < c.count(); ++i) {
        const Arg &a = c.a[size_t(i)];
        if (a.isRef) c.w.each(a.ref, t);
        else if (a.v.kind == Value::Array) for (const Value &v : *a.v.cells) t.at(0, 0, v.kind, v.n, v.s);
        else if (!a.missing) (c.yes(i) ? t.yes : t.no)++;
        else ++t.no;
    }
    if (t.bad.isError()) return t.bad;
    if (!t.yes && !t.no) return Value::error("#VALUE!");
    return Value::boolean(how == 0 ? !t.no : how == 1 ? t.yes > 0 : t.yes % 2);
}

template<int K> static Value isKind(Call &c)
{
    const Value v = c.one(0);
    switch (K) {
    case 0: return Value::boolean(v.kind == Value::Empty);
    case 1: return Value::boolean(v.isError());
    case 2: return Value::boolean(v.isError() && v.s != QLatin1String("#N/A"));
    case 3: return Value::boolean(v.isError() && v.s == QLatin1String("#N/A"));
    case 4: return Value::boolean(v.kind == Value::Number);
    case 5: return Value::boolean(v.kind == Value::Text);
    case 6: return Value::boolean(v.kind != Value::Text);
    case 7: return Value::boolean(v.kind == Value::Bool);
    }
    return {};
}
static Value isOdd(Call &c, bool odd)
{
    const Value v = c.one(0);
    if (v.kind == Value::Bool) return c.fail("#VALUE!");
    return Value::boolean((std::fmod(std::trunc(std::fabs(c.num(0))), 2) != 0) == odd);
}

// ── text ────────────────────────────────────────────────────────────────────
static Value words(const QString &s)
{
    return s.size() > 32767 ? Value::error("#VALUE!") : Value::text(s);
}

static Value textJoin(Call &c, int from, const QString &between, bool skip)
{
    QString out;
    bool first = true;
    for (int i = from; i < c.count(); ++i) {
        const Area a = c.area(i);
        if (c.failed) return {};
        for (int r = 0; r < (skip ? a.fullRows : a.rows); ++r)
            for (int k = 0; k < (skip ? a.fullCols : a.cols); ++k) {
                const Value v = a.at(r, k);
                if (v.isError()) return v;
                const QString s = toText(v);
                if (skip && s.isEmpty()) continue;
                if (!first) out += between;
                first = false;
                out += s;
                if (out.size() > 32767) return Value::error("#VALUE!");
            }
    }
    return Value::text(out);
}

static Value findIn(Call &c, bool wild)
{
    const QString what = c.text(0), in = c.text(1);
    const qint64 from = c.whole(2, 1);
    if (c.failed) return {};
    if (from < 1 || from > in.size() + 1) return Value::error("#VALUE!");
    if (!wild) {
        const auto at = in.indexOf(what, from - 1);
        return at < 0 ? Value::error("#VALUE!") : Value::num(double(at + 1));
    }
    QString re;
    for (int i = 0; i < what.size(); ++i) {
        if (what[i] == u'~' && i + 1 < what.size() && (what[i + 1] == u'*' || what[i + 1] == u'?' || what[i + 1] == u'~')) re += QRegularExpression::escape(what.mid(++i, 1));
        else if (what[i] == u'*') re += QLatin1String(".*?");
        else if (what[i] == u'?') re += u'.';
        else re += QRegularExpression::escape(what.mid(i, 1));
    }
    const auto m = QRegularExpression(re, QRegularExpression::CaseInsensitiveOption | QRegularExpression::DotMatchesEverythingOption).match(in, from - 1);
    return m.hasMatch() ? Value::num(double(m.capturedStart() + 1)) : Value::error("#VALUE!");
}

/** What there is before or after the nth time something stands in a text. */
static Value beside(Call &c, bool after)
{
    const QString s = c.text(0), d = c.text(1);
    const qint64 n = c.whole(2, 1);
    const auto cs = c.num(3) != 0 ? Qt::CaseInsensitive : Qt::CaseSensitive;
    const bool toEnd = c.num(4) != 0;
    if (c.failed) return {};
    if (n == 0) return Value::error("#VALUE!");
    if (d.isEmpty()) return Value::text(after == (n > 0) ? s : QString());
    qsizetype at = n > 0 ? -d.size() : s.size();
    for (qint64 i = 0; i < std::llabs(n); ++i) {
        if (n > 0) at = s.indexOf(d, at + d.size(), cs);
        else at = at <= 0 ? -1 : s.lastIndexOf(d, at - 1, cs);
        if (at < 0) {
            if (toEnd && i == std::llabs(n) - 1) return Value::text(after == (n > 0) ? QString() : s);
            return c.has(5) ? c.one(5) : Value::error("#N/A");
        }
    }
    return Value::text(after ? s.mid(at + d.size()) : s.left(at));
}

static QStringList splitBy(const QString &s, const QStringList &by, bool skip, Qt::CaseSensitivity cs)
{
    QStringList out;
    qsizetype from = 0;
    for (qsizetype i = 0; i <= s.size();) {
        qsizetype len = 0;
        if (i < s.size())
            for (const QString &d : by)
                if (!d.isEmpty() && d.size() > len && QStringView(s).mid(i).startsWith(d, cs)) len = d.size();
        if (i == s.size() || len) {
            if (!skip || i > from) out << s.mid(from, i - from);
            i += qMax<qsizetype>(len, 1);
            from = i;
        } else {
            ++i;
        }
    }
    return out;
}

static Value textSplit(Call &c)
{
    const QString s = c.text(0);
    const auto list = [&](int i) {
        QStringList l;
        if (!c.has(i)) return l;
        const Area a = c.area(i);
        for (int r = 0; r < a.fullRows; ++r) for (int k = 0; k < a.fullCols; ++k) l << toText(a.at(r, k));
        return l;
    };
    const QStringList cols = list(1), rows = list(2);
    const bool skip = c.yes(3);
    const auto cs = c.num(4) != 0 ? Qt::CaseInsensitive : Qt::CaseSensitive;
    if (c.failed) return {};
    if (cols.isEmpty() && rows.isEmpty()) return Value::error("#VALUE!");
    QList<QStringList> all;
    qsizetype wide = 0;
    for (const QString &l : rows.isEmpty() ? QStringList{s} : splitBy(s, rows, skip, cs)) {
        all << (cols.isEmpty() ? QStringList{l} : splitBy(l, cols, skip, cs));
        wide = qMax(wide, all.last().size());
    }
    Value out = blockOf(all.size(), wide);
    if (out.isError()) return out;
    for (int r = 0; r < out.rows; ++r)
        for (int k = 0; k < out.cols; ++k)
            out.at(r, k) = k < all[r].size() ? Value::text(all[r][k]) : c.has(5) ? c.one(5) : Value::error("#N/A");
    return out;
}

static QRegularExpression pattern(Call &c, int i, int flag)
{
    QRegularExpression re(c.text(i), c.num(flag) != 0 ? QRegularExpression::CaseInsensitiveOption : QRegularExpression::NoPatternOption);
    if (!re.isValid()) c.fail("#VALUE!");
    return re;
}

static Value thousands(Call &c, const QString &sign)
{
    const double x = c.num(0);
    const int d = int(qBound(qint64(-127), c.whole(1, 2), qint64(127)));
    const bool plain = sign.isEmpty() && c.yes(2);
    if (c.failed) return {};
    const double k = std::pow(10.0, d);
    const double a = std::floor(std::fabs(x) * k * (1 + 4e-16) + 0.5) / k;
    QString s = show(Value::num(a), (plain ? QStringLiteral("0") : QStringLiteral("#,##0")) + (d > 0 ? u'.' + QString(d, u'0') : QString()));
    if (x >= 0 || a == 0) return Value::text(sign + s);
    return Value::text(sign.isEmpty() ? u'-' + s : u'(' + sign + s + u')');
}

static Value numberValue(Call &c)
{
    QString s = c.text(0);
    const QString dot = c.text(1, QStringLiteral(".")).left(1), group = c.text(2, QStringLiteral(",")).left(1);
    if (c.failed) return {};
    s.remove(QRegularExpression(QStringLiteral("\\s")));
    if (s.isEmpty()) return Value::num(0);
    int percent = 0;
    while (s.endsWith(u'%')) { s.chop(1); ++percent; }
    const auto at = s.indexOf(dot);
    if (at >= 0 && s.indexOf(group, at) >= 0) return Value::error("#VALUE!");
    s.remove(group);
    s.replace(dot, QStringLiteral("."));
    bool ok = false;
    const double v = s.toDouble(&ok);
    return ok ? Value::num(v / std::pow(100.0, percent)) : Value::error("#VALUE!");
}

// ── dates ───────────────────────────────────────────────────────────────────
static constexpr double LAST_DAY = 2958465;     // the end of 9999

struct Day { int y, m, d; };
static bool day(Call &c, int i, Day *d, double otherwise = 0)
{
    const double v = c.num(i, otherwise);
    if (c.failed) return false;
    if (v < 0 || v >= LAST_DAY + 1) { c.fail("#NUM!"); return false; }
    fromDateNumber(v, &d->y, &d->m, &d->d);
    return true;
}
static double asDay(Call &c, int i)
{
    const double v = std::floor(c.num(i));
    if (v < 0 || v > LAST_DAY) c.fail("#NUM!");
    return v;
}
static int monthLength(int y, int m) { return QDate(y, m, 1).daysInMonth(); }
static double moveMonths(Day d, qint64 by, bool toEnd)
{
    const qint64 all = qint64(d.y) * 12 + d.m - 1 + by;
    const int y = int(all / 12), m = int(all % 12) + 1;
    if (all < 0 || y < 1899 || y > 9999) return -1;
    return dateNumber(y, m, toEnd ? monthLength(y, m) : qMin(d.d, monthLength(y, m)));
}

/** Which days of the week are free, Monday first. */
static bool freeDays(Call &c, int i, bool *off)
{
    if (!c.has(i)) { off[5] = off[6] = true; return true; }
    const Value v = c.one(i);
    if (v.kind == Value::Text) {
        if (v.s.size() != 7) { c.fail("#VALUE!"); return false; }
        for (int k = 0; k < 7; ++k) {
            if (v.s[k] != u'0' && v.s[k] != u'1') { c.fail("#VALUE!"); return false; }
            off[k] = v.s[k] == u'1';
        }
        return true;
    }
    const qint64 n = c.whole(i);
    if (n >= 1 && n <= 7) { off[(n + 4) % 7] = off[(n + 5) % 7] = true; return true; }
    if (n >= 11 && n <= 17) { off[(n - 11 + 6) % 7] = true; return true; }
    c.fail("#NUM!");
    return false;
}
static int weekdayOf(double v) { return int(std::fmod(std::floor(v) + 5, 7)); }     // Monday 0

static Value workDays(Call &c, bool count, bool intl)
{
    bool off[7] = {};
    double from = asDay(c, 0);
    const double second = count ? asDay(c, 1) : std::trunc(c.num(1));
    if (intl) { if (!freeDays(c, 2, off)) return {}; } else off[5] = off[6] = true;
    QSet<qint64> holidays;
    if (c.has(intl ? 3 : 2))
        for (const double h : c.numbers(intl ? 3 : 2, intl ? 3 : 2)) holidays.insert(qint64(std::floor(h)));
    if (c.failed) return {};
    const auto free = [&](double d) { return off[weekdayOf(d)] || holidays.contains(qint64(d)); };
    if (count) {
        double a = qMin(from, second), b = qMax(from, second);
        int n = 0;
        for (double d = a; d <= b; ++d) n += !free(d);
        return Value::num(from <= second ? n : -n);
    }
    int open = 0;
    for (const bool o : off) open += !o;
    if (!open) return Value::error("#VALUE!");
    if (std::fabs(second) > 3e6) return Value::error("#NUM!");
    for (double left = std::fabs(second); left > 0;) {
        from += second < 0 ? -1 : 1;
        if (from < 0 || from > LAST_DAY) return Value::error("#NUM!");
        if (!free(from)) --left;
    }
    return Value::num(from);
}

static double days360(Day a, Day b, bool european)
{
    if (european) {
        a.d = qMin(a.d, 30), b.d = qMin(b.d, 30);
    } else {
        if (a.d == monthLength(a.y, a.m) && (a.d == 31 || a.m == 2)) a.d = 30;
        if (b.d == 31) { if (a.d < 30) { b.d = 1; ++b.m; } else b.d = 30; }
    }
    return (b.y - a.y) * 360.0 + (b.m - a.m) * 30 + (b.d - a.d);
}

static Value yearFraction(Call &c)
{
    double a = asDay(c, 0), b = asDay(c, 1);
    const qint64 how = c.whole(2);
    if (c.failed) return {};
    if (how < 0 || how > 4) return Value::error("#NUM!");
    if (a > b) std::swap(a, b);
    Day x, y;
    fromDateNumber(a, &x.y, &x.m, &x.d);
    fromDateNumber(b, &y.y, &y.m, &y.d);
    const auto leap = [](int yy) { return QDate::isLeapYear(yy); };
    switch (how) {
    case 0: {
        const auto endOfFeb = [](Day d) { return d.m == 2 && d.d == monthLength(d.y, 2); };
        Day p = x, q = y;
        if (endOfFeb(p) && endOfFeb(q)) q.d = 30;
        if (endOfFeb(p)) p.d = 30;
        if (q.d == 31 && p.d >= 30) q.d = 30;
        if (p.d == 31) p.d = 30;
        return Value::num(((q.y - p.y) * 360.0 + (q.m - p.m) * 30 + (q.d - p.d)) / 360);
    }
    case 1: {
        if (y.y == x.y || (y.y == x.y + 1 && (x.m > y.m || (x.m == y.m && x.d >= y.d)))) {
            double year = 365;
            if (x.y == y.y) year = leap(x.y) ? 366 : 365;
            else if ((leap(x.y) && (x.m < 3)) || (leap(y.y) && (y.m > 2 || (y.m == 2 && y.d == 29)))) year = 366;
            return Value::num((b - a) / year);
        }
        double sum = 0;
        for (int i = x.y; i <= y.y; ++i) sum += leap(i) ? 366 : 365;
        return Value::num((b - a) / (sum / (y.y - x.y + 1)));
    }
    case 2: return Value::num((b - a) / 360);
    case 3: return Value::num((b - a) / 365);
    default: return Value::num(days360(x, y, true) / 360);
    }
}

static Value dateDif(Call &c)
{
    Day a, b;
    const double x = asDay(c, 0), y = asDay(c, 1);
    if (!day(c, 0, &a) || !day(c, 1, &b)) return {};
    const QString unit = c.text(2).toUpper();
    if (x > y) return Value::error("#NUM!");
    const int months = (b.y - a.y) * 12 + b.m - a.m - (b.d < a.d);
    if (unit == QLatin1String("D")) return Value::num(y - x);
    if (unit == QLatin1String("M")) return Value::num(months);
    if (unit == QLatin1String("Y")) return Value::num(months / 12);
    if (unit == QLatin1String("YM")) return Value::num(months % 12);
    if (unit == QLatin1String("MD")) {
        if (b.d >= a.d) return Value::num(b.d - a.d);
        return Value::num(y - dateNumber(b.m == 1 ? b.y - 1 : b.y, b.m == 1 ? 12 : b.m - 1, a.d));
    }
    if (unit == QLatin1String("YD")) {
        double from = dateNumber(b.y, a.m, a.d);
        if (from > y) from = dateNumber(b.y - 1, a.m, a.d);
        return Value::num(y - from);
    }
    return Value::error("#NUM!");
}

static Value dateText(Call &c, bool date)
{
    const Value v = c.one(0);
    if (v.isError()) return v;
    QString f;
    const Value u = v.kind == Value::Text ? understand(v.s, &f) : Value();
    if (u.kind != Value::Number || (f != QLatin1String("yyyy-mm-dd") && f != QLatin1String("yyyy-mm-dd hh:mm") && !f.startsWith(QLatin1String("hh")) && !isDateFormat(f)))
        return Value::error("#VALUE!");
    return Value::num(date ? std::floor(u.n) : u.n - std::floor(u.n));
}

static double now()
{
    const QDateTime t = QDateTime::currentDateTime();
    return dateNumber(t.date().year(), t.date().month(), t.date().day()) + t.time().msecsSinceStartOfDay() / 86400000.0;
}

static Value weekNumber(Call &c)
{
    Day d;
    if (!day(c, 0, &d)) return {};
    const qint64 how = c.whole(1, 1);
    if (how == 21) return Value::num(QDate(d.y, d.m, d.d).weekNumber());
    int first = -1;                                 // the day a week begins with, Monday 0
    if (how == 1 || how == 17) first = 6;
    else if (how == 2) first = 0;
    else if (how >= 11 && how <= 16) first = int(how - 11);
    if (first < 0) return Value::error("#NUM!");
    const double newYear = dateNumber(d.y, 1, 1), v = asDay(c, 0);
    return Value::num(std::floor((v - newYear + (weekdayOf(newYear) - first + 7) % 7) / 7) + 1);
}

template<int K> static Value clockPart(Call &c)
{
    const double v = c.num(0);
    if (v < 0) return Value::error("#NUM!");
    const int s = int(std::lround((v - std::floor(v)) * 86400)) % 86400;
    return Value::num(K == 0 ? s / 3600 : K == 1 ? s / 60 % 60 : s % 60);
}

void addWords(FnTable &t)
{
    const auto add = [&t](Fn f) { t.push_back(f); };
    add({"AND", "(a)", 1, -1, [](Call &c) { return tests(c, 0); }, "test, …", "True if all of them are"});
    add({"OR", "(a)", 1, -1, [](Call &c) { return tests(c, 1); }, "test, …", "True if one of them is"});
    add({"XOR", "(a)", 1, -1, [](Call &c) { return tests(c, 2); }, "test, …", "True if an odd number of them is"});
    add({"NOT", "s", 1, 1, [](Call &c) { return Value::boolean(!c.yes(0)); }, "test", "The other way round"});
    add({"TRUE", "", 0, 0, [](Call &) { return Value::boolean(true); }, "", "True"});
    add({"FALSE", "", 0, 0, [](Call &) { return Value::boolean(false); }, "", "False"});
    add({"ISBLANK", "s", 1, 1, isKind<0>, "value", "Whether a cell is empty", TakesErrors});
    add({"ISERROR", "s", 1, 1, isKind<1>, "value", "Whether it is an error", TakesErrors});
    add({"ISERR", "s", 1, 1, isKind<2>, "value", "Whether it is an error other than #N/A", TakesErrors});
    add({"ISNA", "s", 1, 1, isKind<3>, "value", "Whether it is #N/A", TakesErrors});
    add({"ISNUMBER", "s", 1, 1, isKind<4>, "value", "Whether it is a number", TakesErrors});
    add({"ISTEXT", "s", 1, 1, isKind<5>, "value", "Whether it is text", TakesErrors});
    add({"ISNONTEXT", "s", 1, 1, isKind<6>, "value", "Whether it is anything but text", TakesErrors});
    add({"ISLOGICAL", "s", 1, 1, isKind<7>, "value", "Whether it is TRUE or FALSE", TakesErrors});
    add({"ISEVEN", "s", 1, 1, [](Call &c) { return isOdd(c, false); }, "number", "Whether it is even"});
    add({"ISODD", "s", 1, 1, [](Call &c) { return isOdd(c, true); }, "number", "Whether it is odd"});
    add({"ISREF", "a", 1, 1, [](Call &c) { return Value::boolean(c.a[0].isRef); }, "value", "Whether it is a place in the book", TakesErrors});
    add({"ISFORMULA", "r", 1, 1, [](Call &c) { return Value::boolean(!c.w.formulaAt(c.a[0].ref.sheet, c.a[0].ref.r1, c.a[0].ref.c1).isEmpty()); }, "cell", "Whether there is a formula in it"});
    add({"FORMULATEXT", "r", 1, 1, [](Call &c) { const QString f = c.w.formulaAt(c.a[0].ref.sheet, c.a[0].ref.r1, c.a[0].ref.c1); return f.isEmpty() ? Value::error("#N/A") : Value::text(u'=' + f); }, "cell", "The formula in it, as text"});
    add({"N", "s", 1, 1, [](Call &c) { const Value v = c.one(0); return v.isError() ? v : Value::num(v.kind == Value::Number || v.kind == Value::Bool ? v.n : 0); }, "value", "Numbers as they are, all else as 0"});
    add({"NA", "", 0, 0, [](Call &) { return Value::error("#N/A"); }, "", "“Not there”, as an error"});
    add({"TYPE", "a", 1, 1, [](Call &c) {
             if (c.a[0].isRef ? c.a[0].ref.r1 != c.a[0].ref.r2 || c.a[0].ref.c1 != c.a[0].ref.c2 : c.a[0].v.kind == Value::Array) return Value::num(64);
             const Value v = c.one(0);
             return Value::num(v.kind == Value::Text ? 2 : v.kind == Value::Bool ? 4 : v.isError() ? 16 : 1);
         }, "value", "1 number, 2 text, 4 true or false, 16 error, 64 block", TakesErrors});
    add({"ERROR.TYPE", "s", 1, 1, [](Call &c) {
             const Value v = c.one(0);
             static const QStringList all{QStringLiteral("#NULL!"), QStringLiteral("#DIV/0!"), QStringLiteral("#VALUE!"), QStringLiteral("#REF!"), QStringLiteral("#NAME?"), QStringLiteral("#NUM!"), QStringLiteral("#N/A"), QString(), QStringLiteral("#SPILL!")};
             const auto at = v.isError() ? all.indexOf(v.s) : -1;
             return at < 0 ? Value::error("#N/A") : Value::num(double(at + 1));
         }, "error", "Which error it is, by number", TakesErrors});

    add({"LEN", "s", 1, 1, [](Call &c) { return Value::num(double(c.text(0).size())); }, "text", "How many letters it has"});
    add({"LEFT", "ss", 1, 2, [](Call &c) { const qint64 n = c.whole(1, 1); return n < 0 ? Value::error("#VALUE!") : Value::text(c.text(0).left(n)); }, "text, how many", "The first letters"});
    add({"RIGHT", "ss", 1, 2, [](Call &c) { const qint64 n = c.whole(1, 1); return n < 0 ? Value::error("#VALUE!") : Value::text(c.text(0).right(n)); }, "text, how many", "The last letters"});
    add({"MID", "sss", 3, 3, [](Call &c) { const qint64 at = c.whole(1), n = c.whole(2); return at < 1 || n < 0 ? Value::error("#VALUE!") : Value::text(c.text(0).mid(at - 1, n)); }, "text, from, how many", "Letters from the middle"});
    add({"UPPER", "s", 1, 1, [](Call &c) { return Value::text(c.text(0).toUpper()); }, "text", "In capitals"});
    add({"LOWER", "s", 1, 1, [](Call &c) { return Value::text(c.text(0).toLower()); }, "text", "In small letters"});
    add({"PROPER", "s", 1, 1, [](Call &c) {
             QString s = c.text(0).toLower();
             bool start = true;
             for (QChar &ch : s) { if (start) ch = ch.toUpper(); start = !ch.isLetter(); }
             return Value::text(s);
         }, "text", "Each Word With A Capital"});
    add({"TRIM", "s", 1, 1, [](Call &c) { return Value::text(c.text(0).split(u' ', Qt::SkipEmptyParts).join(u' ')); }, "text", "Without spare spaces"});
    add({"CLEAN", "s", 1, 1, [](Call &c) { QString s; for (const QChar ch : c.text(0)) if (ch.unicode() >= 32) s += ch; return Value::text(s); }, "text", "Without what cannot be printed"});
    add({"CONCAT", "(a)", 1, -1, [](Call &c) { return textJoin(c, 0, {}, true); }, "text, …", "One after the other"});
    add({"CONCATENATE", "(s)", 1, -1, [](Call &c) { QString s; for (int i = 0; i < c.count(); ++i) s += c.text(i); return words(s); }, "text, …", "One after the other"});
    add({"TEXTJOIN", "ss(a)", 3, -1, [](Call &c) { const QString d = c.text(0); const bool skip = c.yes(1, true); return c.failed ? Value() : textJoin(c, 2, d, skip); }, "between, skip empty, text, …", "Joined, with something in between"});
    add({"TEXT", "ss", 2, 2, [](Call &c) {
             Value v = c.one(0);
             const QString f = c.text(1);
             if (v.kind == Value::Empty) v = Value::num(0);
             if (v.kind == Value::Text) { const Value u = understand(v.s); if (u.kind == Value::Number) v = u; }
             if (f.isEmpty()) return Value::text(QString());
             return Value::text(show(v, f));
         }, "value, format", "Written as the format says, like \"0.00\" or \"yyyy-mm-dd\""});
    add({"VALUE", "s", 1, 1, [](Call &c) { const Value v = c.one(0); if (v.kind == Value::Bool || (v.kind == Value::Text && v.s.trimmed().isEmpty())) return Value::error("#VALUE!"); return Value::num(c.num(0)); }, "text", "A number that is written as text"});
    add({"NUMBERVALUE", "sss", 1, 3, numberValue, "text, decimal sign, group sign", "A number written the way of another country"});
    add({"FIXED", "sss", 1, 3, [](Call &c) { return thousands(c, {}); }, "number, digits, no commas", "As text with so many digits"});
    add({"DOLLAR", "ss", 1, 2, [](Call &c) { return thousands(c, QStringLiteral("$")); }, "number, digits", "As text with a dollar sign"});
    add({"T", "s", 1, 1, [](Call &c) { const Value v = c.one(0); return v.kind == Value::Text ? v : Value::text({}); }, "value", "Text as it is, all else as nothing"});
    add({"EXACT", "ss", 2, 2, [](Call &c) { return Value::boolean(c.text(0) == c.text(1)); }, "text, text", "Whether they are the same to the letter"});
    add({"FIND", "sss", 2, 3, [](Call &c) { return findIn(c, false); }, "what, in, from", "Where something stands in a text"});
    add({"SEARCH", "sss", 2, 3, [](Call &c) { return findIn(c, true); }, "what, in, from", "Like FIND; capitals do not matter, and * and ? stand for anything"});
    add({"SUBSTITUTE", "ssss", 3, 4, [](Call &c) {
             QString s = c.text(0);
             const QString a = c.text(1), b = c.text(2);
             const qint64 which = c.whole(3);
             if (c.has(3) && which < 1) return Value::error("#VALUE!");
             if (a.isEmpty()) return Value::text(s);
             if (!c.has(3)) {
                 if (s.count(a) * qMax<qsizetype>(0, b.size() - a.size()) + s.size() > 32767) return Value::error("#VALUE!");
                 return Value::text(s.replace(a, b));
             }
             qsizetype at = -a.size();
             for (qint64 i = 0; i < which; ++i) if ((at = s.indexOf(a, at + a.size())) < 0) return Value::text(s);
             return words(s.replace(at, a.size(), b));
         }, "text, old, new, which", "Something in a text put in place of something else"});
    add({"REPLACE", "ssss", 4, 4, [](Call &c) { const qint64 at = c.whole(1), n = c.whole(2); if (at < 1 || n < 0) return Value::error("#VALUE!"); const QString s = c.text(0); return words(s.left(at - 1) + c.text(3) + s.mid(at - 1 + n)); }, "text, from, how many, new", "Letters by their place put in place of others"});
    add({"REPT", "ss", 2, 2, [](Call &c) { const qint64 n = c.whole(1); const QString s = c.text(0); if (n < 0 || double(n) * double(s.size()) > 32767) return Value::error("#VALUE!"); return Value::text(s.repeated(n)); }, "text, times", "The same again and again"});
    add({"CHAR", "s", 1, 1, [](Call &c) { const qint64 n = c.whole(0); return n < 1 || n > 255 ? Value::error("#VALUE!") : Value::text(QString(QChar(ushort(n)))); }, "number", "The letter with this number"});
    add({"CODE", "s", 1, 1, [](Call &c) { const QString s = c.text(0); return s.isEmpty() ? Value::error("#VALUE!") : Value::num(s[0].unicode() < 256 ? s[0].unicode() : 63); }, "text", "The number of its first letter"});
    add({"UNICHAR", "s", 1, 1, [](Call &c) { const qint64 n = c.whole(0); if (n < 1 || n > 0x10ffff || (n >= 0xd800 && n < 0xe000)) return Value::error("#VALUE!"); const char32_t u = char32_t(n); return Value::text(QString::fromUcs4(&u, 1)); }, "number", "The sign with this Unicode number"});
    add({"UNICODE", "s", 1, 1, [](Call &c) { const auto u = c.text(0).toUcs4(); return u.isEmpty() ? Value::error("#VALUE!") : Value::num(u[0]); }, "text", "The Unicode number of its first sign"});
    add({"TEXTBEFORE", "ssssss", 2, 6, [](Call &c) { return beside(c, false); }, "text, sign, which, any case, to the end, if none", "What stands before something"});
    add({"TEXTAFTER", "ssssss", 2, 6, [](Call &c) { return beside(c, true); }, "text, sign, which, any case, to the end, if none", "What stands after something"});
    add({"TEXTSPLIT", "saasss", 2, 6, textSplit, "text, between columns, between rows, skip empty, any case, filler", "A text taken apart into cells"});
    add({"REGEXTEST", "sss", 2, 3, [](Call &c) { const auto re = pattern(c, 1, 2); return Value::boolean(re.match(c.text(0)).hasMatch()); }, "text, pattern, any case", "Whether a regular expression fits"});
    add({"REGEXEXTRACT", "ssss", 2, 4, [](Call &c) {
             const auto re = pattern(c, 1, 3);
             const QString s = c.text(0);
             const qint64 how = c.whole(2);
             if (c.failed) return Value();
             if (how == 1) {
                 QStringList all;
                 for (auto i = re.globalMatch(s); i.hasNext() && all.size() < 32767;) all << i.next().captured();
                 Value out = blockOf(all.size(), 1);
                 if (all.isEmpty()) return Value::error("#N/A");
                 for (int r = 0; r < out.rows; ++r) out.at(r, 0) = Value::text(all[r]);
                 return out;
             }
             const auto m = re.match(s);
             if (!m.hasMatch()) return Value::error("#N/A");
             if (how != 2) return Value::text(m.captured());
             const int n = re.captureCount();
             Value out = n ? blockOf(1, n) : Value::error("#N/A");
             for (int k = 0; k < n; ++k) out.at(0, k) = Value::text(m.captured(k + 1));
             return out;
         }, "text, pattern, 0 first · 1 all · 2 groups, any case", "What a regular expression finds"});
    add({"REGEXREPLACE", "sssss", 3, 5, [](Call &c) {
             const auto re = pattern(c, 1, 4);
             QString s = c.text(0), by = c.text(2);
             if (c.failed) return Value();
             by.replace(QRegularExpression(QStringLiteral("\\$(\\d)")), QStringLiteral("\\\\1"));
             const qint64 which = c.whole(3);
             if (which > 0) {
                 auto i = re.globalMatch(s);
                 for (qint64 k = 1; i.hasNext(); ++k) { const auto m = i.next(); if (k == which) return words(s.left(m.capturedStart()) + m.captured().replace(re, by) + s.mid(m.capturedEnd())); }
                 return Value::text(s);
             }
             return words(s.replace(re, by));
         }, "text, pattern, new, which, any case", "What a regular expression finds put in place of something else"});

    add({"TODAY", "", 0, 0, [](Call &) { return Value::num(std::floor(now())); }, "", "The date", Restless});
    add({"NOW", "", 0, 0, [](Call &) { return Value::num(now()); }, "", "The date and the time", Restless});
    add({"DATE", "sss", 3, 3, [](Call &c) {
             double y = std::floor(c.num(0));
             const double m = std::floor(c.num(1)), d = std::floor(c.num(2));
             if (y >= 0 && y < 1900) y += 1900;
             if (y < 0 || y > 9999 || std::fabs(m) > 1e5 || std::fabs(d) > 4e6) return Value::error("#NUM!");
             const double v = dateNumber(int(y), int(m), int(d));
             return v < 0 || v > LAST_DAY ? Value::error("#NUM!") : Value::num(v);
         }, "year, month, day", "A date"});
    add({"TIME", "sss", 3, 3, [](Call &c) { const double s = std::floor(c.num(0)) * 3600 + std::floor(c.num(1)) * 60 + std::floor(c.num(2)); return s < 0 ? Value::error("#NUM!") : Value::num(std::fmod(s, 86400) / 86400); }, "hour, minute, second", "A time of day"});
    add({"DATEVALUE", "s", 1, 1, [](Call &c) { return dateText(c, true); }, "text", "A date that is written as text"});
    add({"TIMEVALUE", "s", 1, 1, [](Call &c) { return dateText(c, false); }, "text", "A time that is written as text"});
    add({"YEAR", "s", 1, 1, [](Call &c) { Day d; return day(c, 0, &d) ? Value::num(d.y) : Value(); }, "date", "The year of a date"});
    add({"MONTH", "s", 1, 1, [](Call &c) { Day d; return day(c, 0, &d) ? Value::num(d.m) : Value(); }, "date", "The month of a date"});
    add({"DAY", "s", 1, 1, [](Call &c) { Day d; return day(c, 0, &d) ? Value::num(d.d) : Value(); }, "date", "The day of a date"});
    add({"HOUR", "s", 1, 1, clockPart<0>, "time", "The hour of a time"});
    add({"MINUTE", "s", 1, 1, clockPart<1>, "time", "The minute of a time"});
    add({"SECOND", "s", 1, 1, clockPart<2>, "time", "The second of a time"});
    add({"DAYS", "ss", 2, 2, [](Call &c) { return Value::num(asDay(c, 0) - asDay(c, 1)); }, "end, start", "How many days lie between"});
    add({"DAYS360", "sss", 2, 3, [](Call &c) { Day a, b; if (!day(c, 0, &a) || !day(c, 1, &b)) return Value(); return Value::num(days360(a, b, c.yes(2))); }, "start, end, european", "Days between, in a year of twelve months of 30"});
    add({"EDATE", "ss", 2, 2, [](Call &c) { Day d; if (!day(c, 0, &d)) return Value(); const double v = moveMonths(d, qint64(std::trunc(qBound(-2e5, c.num(1), 2e5))), false); return v < 0 ? Value::error("#NUM!") : Value::num(v); }, "date, months", "The same day some months on"});
    add({"EOMONTH", "ss", 2, 2, [](Call &c) { Day d; if (!day(c, 0, &d)) return Value(); const double v = moveMonths(d, qint64(std::trunc(qBound(-2e5, c.num(1), 2e5))), true); return v < 0 ? Value::error("#NUM!") : Value::num(v); }, "date, months", "The last day of a month"});
    add({"WEEKDAY", "ss", 1, 2, [](Call &c) {
             const int d = weekdayOf(asDay(c, 0));          // Monday 0
             const qint64 how = c.whole(1, 1);
             if (how == 1 || how == 17) return Value::num((d + 1) % 7 + 1);
             if (how == 2 || how == 11) return Value::num(d + 1);
             if (how == 3) return Value::num(d);
             if (how >= 12 && how <= 16) return Value::num((d - int(how - 11) + 7) % 7 + 1);
             return Value::error("#NUM!");
         }, "date, how", "Which day of the week; 2 counts from Monday"});
    add({"WEEKNUM", "ss", 1, 2, weekNumber, "date, how", "Which week of the year; 21 is the ISO one"});
    add({"ISOWEEKNUM", "s", 1, 1, [](Call &c) { Day d; return day(c, 0, &d) ? Value::num(QDate(d.y, d.m, d.d).weekNumber()) : Value(); }, "date", "Which week of the year, after ISO 8601"});
    add({"NETWORKDAYS", "ssa", 2, 3, [](Call &c) { return workDays(c, true, false); }, "start, end, holidays", "How many working days"});
    add({"NETWORKDAYS.INTL", "sssa", 2, 4, [](Call &c) { return workDays(c, true, true); }, "start, end, weekend, holidays", "How many working days, with another weekend"});
    add({"WORKDAY", "ssa", 2, 3, [](Call &c) { return workDays(c, false, false); }, "start, days, holidays", "The date so many working days on"});
    add({"WORKDAY.INTL", "sssa", 2, 4, [](Call &c) { return workDays(c, false, true); }, "start, days, weekend, holidays", "The date so many working days on, with another weekend"});
    add({"YEARFRAC", "sss", 2, 3, yearFraction, "start, end, how", "Years between, as a fraction"});
    add({"DATEDIF", "sss", 3, 3, dateDif, "start, end, \"y\" \"m\" \"d\"", "Whole years, months or days between"});
}
