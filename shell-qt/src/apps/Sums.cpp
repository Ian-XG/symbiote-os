#include "Sums.h"
#include "Real.h"

#include <QRegularExpression>
#include <QtEndian>

#include <utility>
#include <vector>

namespace {

struct Wrong {
    QString why;
    bool unfinished = false;
};

/** What both kinds have in common: precedence, brackets and where it went wrong. */
template <typename T>
class Reader
{
public:
    explicit Reader(QString s) : s(std::move(s)) {}
    virtual ~Reader() = default;

    T all()
    {
        const T v = level(0);
        gap();
        if (i < s.size())
            throw Wrong{QStringLiteral("What is \"%1\"?").arg(s.mid(i, 8))};
        return v;
    }

protected:
    virtual int levels() const = 0;
    /** An operator of this level at i, taken; or nothing. */
    virtual QString op(int level) = 0;
    virtual T apply(const QString &op, T a, T b) = 0;
    virtual T unary() = 0;

    T level(int n)
    {
        if (n == levels())
            return unary();
        T a = level(n + 1);
        for (;;) {
            gap();
            const QString o = op(n);
            if (o.isEmpty())
                return a;
            a = apply(o, a, level(n + 1));
        }
    }
    void gap() { while (i < s.size() && s[i].isSpace()) ++i; }
    bool take(const char *t)
    {
        gap();
        const QString want = QString::fromUtf8(t);
        if (!QStringView(s).mid(i).startsWith(want))
            return false;
        i += want.size();
        return true;
    }
    void deeper()
    {
        if (++depth > 200)
            throw Wrong{QStringLiteral("Too many brackets")};
    }
    void close()
    {
        gap();
        // Left open at the end is still being typed, and it is clear what was meant.
        if (i < s.size() && !take(")"))
            throw Wrong{QStringLiteral("A bracket is missing")};
        --depth;
    }
    [[noreturn]] void missing()
    {
        gap();
        if (i >= s.size())
            throw Wrong{QStringLiteral("Something is missing at the end"), true};
        throw Wrong{QStringLiteral("What is \"%1\"?").arg(s.mid(i, 8))};
    }
    QString word()
    {
        const qsizetype from = i;
        while (i < s.size() && (s[i].isLetter() || (i > from && s[i].isDigit())))
            ++i;
        return s.mid(from, i - from).toLower();
    }

    QString s;
    qsizetype i = 0;
    int depth = 0;
};

class Decimal : public Reader<Real>
{
public:
    Decimal(const QString &s, Real ans, bool degrees) : Reader(s), ans(ans), degrees(degrees) {}

protected:
    int levels() const override { return 2; }
    QString op(int n) override
    {
        if (n == 0)
            return take("+") ? "+" : take("-") ? "-" : QString();
        if (take("*")) return QStringLiteral("*");
        if (take("/")) return QStringLiteral("/");
        gap();
        // "2pi" and "3(4+1)" are written like that on paper.
        if (i < s.size() && (s[i] == '(' || s[i].isLetter() || s[i] == QChar(0x221a))) {
            if (QStringView(s).mid(i).startsWith(QLatin1String("mod"))) {
                i += 3;
                return QStringLiteral("m");
            }
            return QStringLiteral("*");
        }
        return {};
    }
    Real apply(const QString &o, Real a, Real b) override
    {
        const bool part = std::exchange(percent, false);
        if (o == "+" || o == "-") {
            // 100 + 10% is 110, as on every calculator on a counter.
            if (part)
                b = b * a;
            if (o == "-")
                b = -b;
            const Real sum = a + b;
            // 1 - 0.9 - 0.1 is nothing, and not what the last bit made of it.
            return sum.under(a, 32) ? Real(0) : sum;
        }
        if (o == "*") return a * b;
        if (b == 0)
            throw Wrong{QStringLiteral("Nothing can be divided by zero")};
        if (o != "m")
            return a / b;
        if (a.vast(100000) || b.vast(100000))
            throw Wrong{QStringLiteral("Too large for that")};
        return a.whole().with(mpfr_fmod, b.whole());
    }
    Real unary() override
    {
        gap();
        if (take("-")) { deeper(); const Real v = -unary(); --depth; return v; }
        if (take("+")) { deeper(); const Real v = unary(); --depth; return v; }
        return power();
    }
    Real power()
    {
        Real a = atom();
        bool part = false;
        for (;;) {
            if (take("!")) { a = factorial(a); part = false; }
            else if (take("%")) { a = a / 100; part = true; }
            else break;
        }
        if (take("^")) {                        // from the right: 2^3^2 is 2^9
            deeper();
            a = raised(a, unary());
            --depth;
            part = false;
        }
        percent = part;
        return a;
    }
    static Real raised(const Real &a, const Real &b)
    {
        bool whole = false;
        const Real n = b.whole(&whole);
        if (a.zero() && b < 0)
            throw Wrong{QStringLiteral("Nothing can be divided by zero")};
        if (a < 0 && !whole) {
            // The third root of -8 is -2, and those of -4 are not here.
            bool odd = false;
            const Real r = (Real(1) / b).whole(&odd);
            if (odd && !r.vast(1000) && !(r / 2 == (r / 2).with([](mpfr_ptr o, mpfr_srcptr x, mpfr_rnd_t) { return mpfr_floor(o, x); })))
                return -((-a).with(mpfr_pow, b));
            throw Wrong{QStringLiteral("That has no value")};
        }
        return a.with(mpfr_pow, n);
    }
    static Real factorial(const Real &a)
    {
        bool whole = false;
        const Real n = a.whole(&whole);
        if (n < 0 || !whole)
            throw Wrong{QStringLiteral("Only whole numbers have a factorial")};
        if (n > 100000)
            throw Wrong{QStringLiteral("Too large to write down")};
        Real r;
        mpfr_fac_ui(r.v, mpfr_get_ui(n.v, MPFR_RNDN), MPFR_RNDN);
        return r;
    }
    Real atom()
    {
        gap();
        if (i >= s.size())
            missing();
        if (take("(")) {
            deeper();
            const Real v = level(0);
            close();
            return v;
        }
        if (s[i].isDigit() || s[i] == '.') {
            const qsizetype from = i;
            while (i < s.size() && (s[i].isDigit() || s[i] == '.' || s[i] == ','))
                ++i;
            const QString body = s.mid(from, i - from);
            if (body.contains(',')) {
                // 1,234.5 is how it is shown. 1,5 would become fifteen.
                static const QRegularExpression thousands(QStringLiteral("^\\d{1,3}(,\\d{3})+(\\.\\d*)?$"));
                if (!thousands.match(body).hasMatch())
                    throw Wrong{QStringLiteral("Decimals go after a point: 1.5"), i >= s.size()};
            }
            if (i + 1 < s.size() && s[i] == 'e'
                && (s[i + 1].isDigit() || (i + 2 < s.size() && (s[i + 1] == '-' || s[i + 1] == '+') && s[i + 2].isDigit()))) {
                i += 2;
                while (i < s.size() && s[i].isDigit())
                    ++i;
            }
            bool ok = false;
            const Real v = Real::read(s.mid(from, i - from).remove(','), &ok);
            if (!ok)
                throw Wrong{QStringLiteral("\"%1\" is not a number").arg(s.mid(from, i - from))};
            return v;
        }
        if (take("√")) {
            deeper();
            const Real v = root(unary());
            --depth;
            return v;
        }
        if (!s[i].isLetter())
            missing();
        const QString w = word();
        if (w == "pi" || w == "π") return Real::pi();
        if (w == "e") return Real(1).with(mpfr_exp);
        if (w == "ans") return ans;
        static const QStringList known{"sqrt", "sin", "cos", "tan", "asin", "acos", "atan", "ln", "log", "log2",
                                       "abs", "exp", "cbrt", "sinh", "cosh", "tanh", "asinh", "acosh", "atanh", "floor", "ceil", "round"};
        if (!known.contains(w))
            throw Wrong{QStringLiteral("What is \"%1\"?").arg(w), i >= s.size()};
        deeper();
        Real v;
        if (take("(")) {
            v = level(0);
            close();
        } else {
            v = unary();
            --depth;
        }
        if (w == "sqrt") return root(v);
        if (w == "sin" || w == "cos" || w == "tan") {
            if (v.vast(degrees ? 4000 : 900))
                throw Wrong{QStringLiteral("Too large for an angle")};
            // In degrees the round ones come out round: sin 30 is a half.
            const Real sin = degrees ? v.turn(mpfr_sinu) : tidy(v.with(mpfr_sin), v);
            if (w == "sin") return sin;
            const Real cos = degrees ? v.turn(mpfr_cosu) : tidy(v.with(mpfr_cos), v);
            if (w == "cos") return cos;
            if (cos.zero())
                throw Wrong{QStringLiteral("The tangent has no value there")};
            return degrees ? v.turn(mpfr_tanu) : sin / cos;
        }
        if (w == "asin" || w == "acos") {
            if (v.abs() > 1)
                throw Wrong{QStringLiteral("Only from -1 to 1 has one")};
            if (degrees) return w == "asin" ? v.turn(mpfr_asinu) : v.turn(mpfr_acosu);
            return w == "asin" ? v.with(mpfr_asin) : v.with(mpfr_acos);
        }
        if (w == "atan") return degrees ? v.turn(mpfr_atanu) : v.with(mpfr_atan);
        if (w == "abs") return v.abs();
        if (w == "cbrt") return v.with(mpfr_cbrt);
        if (w == "sinh") return v.with(mpfr_sinh);
        if (w == "cosh") return v.with(mpfr_cosh);
        if (w == "tanh") return v.with(mpfr_tanh);
        if (w == "asinh") return v.with(mpfr_asinh);
        if (w == "acosh") return v.with(mpfr_acosh);
        if (w == "atanh") return v.with(mpfr_atanh);
        if (w == "exp") return v.with(mpfr_exp);
        const auto to = [&](int (*f)(mpfr_ptr, mpfr_srcptr)) { Real r; f(r.v, v.whole().v); return r; };
        if (w == "floor") return to(mpfr_floor);
        if (w == "ceil") return to(mpfr_ceil);
        if (w == "round") return to(mpfr_round);
        if (v <= 0)
            throw Wrong{QStringLiteral("Only what is above zero has a logarithm")};
        return w == "ln" ? v.with(mpfr_log) : w == "log2" ? v.with(mpfr_log2) : v.with(mpfr_log10);
    }
    static Real root(const Real &v)
    {
        if (v < 0)
            throw Wrong{QStringLiteral("Nothing times itself is below zero")};
        return v.with(mpfr_sqrt);
    }
/** The sine of pi is nothing, and pi has more digits than there are here. */
    static Real tidy(const Real &r, const Real &of) { return of.abs() > 1 && r.under(of, 32) ? Real(0) : r; }

    Real ans;
    bool degrees;
    bool percent = false;       // the last thing read was "10%", and nothing more
};

class Bits : public Reader<quint64>
{
public:
    Bits(const QString &s, quint64 ans, int width, int base)
        : Reader(s), ans(ans), width(width), base(base), mask(width >= 64 ? ~quint64(0) : (quint64(1) << width) - 1) {}

protected:
    int levels() const override { return 6; }
    QString op(int n) override
    {
        switch (n) {
        case 0: return take("|") || takeWord("or") ? "|" : QString();
        case 1: return take("^") || takeWord("xor") ? "^" : QString();
        case 2: return take("&") || takeWord("and") ? "&" : QString();
        case 3: return take("<<") ? "<<" : take(">>") ? ">>" : takeWord("rol") ? "rol" : takeWord("ror") ? "ror" : QString();
        case 4: return take("+") ? "+" : take("-") ? "-" : QString();
        default: return take("*") ? "*" : take("/") ? "/" : take("%") || takeWord("mod") ? "%" : QString();
        }
    }
    bool takeWord(const char *w)
    {
        gap();
        const qsizetype n = qsizetype(qstrlen(w));
        if (s.mid(i, n).compare(QLatin1String(w), Qt::CaseInsensitive) != 0
            || (i + n < s.size() && s[i + n].isLetterOrNumber()))
            return false;
        i += n;
        return true;
    }
    quint64 apply(const QString &o, quint64 a, quint64 b) override
    {
        if ((o == "/" || o == "%") && b == 0)
            throw Wrong{QStringLiteral("Nothing can be divided by zero")};
        if (o == "rol" || o == "ror") {
            const int by = int(o == "rol" ? b % width : (width - b % width) % width);
            return (by ? a << by | a >> (width - by) : a) & mask;
        }
        const quint64 v = o == "|" ? a | b : o == "^" ? a ^ b : o == "&" ? a & b
            : o == "<<" ? (b >= 64 ? 0 : a << b) : o == ">>" ? (b >= 64 ? 0 : a >> b)
            : o == "+" ? a + b : o == "-" ? a - b : o == "*" ? a * b : o == "/" ? a / b : a % b;
        return v & mask;
    }
    quint64 unary() override
    {
        if (take("~") || takeWord("not")) { deeper(); const quint64 v = ~unary() & mask; --depth; return v; }
        if (takeWord("swap")) {
            deeper();
            const quint64 v = qbswap(unary()) >> (64 - width);
            --depth;
            return v;
        }
        if (take("-")) { deeper(); const quint64 v = (0 - unary()) & mask; --depth; return v; }
        if (take("(")) {
            deeper();
            const quint64 v = level(0);
            close();
            return v;
        }
        gap();
        if (i >= s.size())
            missing();
        if (takeWord("ans"))
            return ans & mask;
        if (s[i] == '\'' && i + 2 < s.size() && s[i + 2] == '\'') {
            i += 3;
            return s[i - 2].unicode() & mask;
        }
        const qsizetype from = i;
        while (i < s.size() && (s[i].isLetterOrNumber() || s[i] == '_' || s[i] == '.'))
            ++i;
        QString t = s.mid(from, i - from).remove('_');
        if (t.isEmpty()) {
            i = from;
            missing();
        }
        if (t.count('.') == 3) {                // 192.168.1.1
            quint64 v = 0;
            for (const QString &part : t.split('.')) {
                bool ok = false;
                const uint n = part.toUInt(&ok);
                if (!ok || n > 255)
                    throw Wrong{QStringLiteral("\"%1\" is not an address").arg(t)};
                v = v << 8 | n;
            }
            return fits(v, t);
        }
        const QString low = t.toLower();
        // In hexadecimal 0b1 is a number like any other.
        const int said = low.startsWith("0x") ? 16 : low.startsWith("0b") && base != 16 ? 2 : low.startsWith("0o") ? 8 : 0;
        const QString digits = said ? low.mid(2) : low;
        if (digits.isEmpty())
            throw Wrong{QStringLiteral("Something is missing at the end"), i >= s.size()};
        bool ok = false;
        const quint64 v = digits.toULongLong(&ok, said ? said : base);
        if (!ok)
            throw Wrong{QStringLiteral("\"%1\" is not a whole number in %2").arg(t, base == 16 ? QStringLiteral("hexadecimal")
                : base == 8 ? QStringLiteral("octal") : base == 2 ? QStringLiteral("binary") : QStringLiteral("decimal"))};
        return fits(v, t);
    }
    quint64 fits(quint64 v, const QString &t) const
    {
        if (v & ~mask)
            throw Wrong{QStringLiteral("%1 does not fit in %2 bits").arg(t).arg(width)};
        return v;
    }

    quint64 ans;
    int width, base;
    quint64 mask;
};

QString plain(QString s)
{
    return s.replace(QChar(0x00d7), '*').replace(QChar(0x00f7), '/').replace(QChar(0x2212), '-')
            .replace(QLatin1String("**"), QLatin1String("^"))
            .replace(QChar(0x00b2), QLatin1String("^2")).replace(QChar(0x00b3), QLatin1String("^3"));
}

/** 1234567.891 as 1,234,567.891 */
QString grouped(QString s)
{
    if (s.contains('e'))
        return s;
    const qsizetype first = s.startsWith('-') ? 1 : 0;
    qsizetype dot = s.indexOf('.');
    for (qsizetype i = (dot < 0 ? s.size() : dot) - 3; i > first; i -= 3)
        s.insert(i, ',');
    return s;
}

QVariantMap answer(const Real &v, int digits)
{
    if (v.nan())
        throw Wrong{QStringLiteral("That has no value")};
    if (v.inf())
        throw Wrong{QStringLiteral("Too large to write down")};
    const QString t = v.text(qBound(6, digits, 50));
    return {{"ok", true}, {"text", t}, {"grouped", grouped(t)}, {"exact", v.text(310)}, {"error", ""}};
}

/** How many of the first unit it is, as a fraction: these are all defined, none measured. */
struct Unit { const char *id, *name, *of; };
struct Kind { const char *id, *name; std::vector<Unit> units; };
Real sizeOf(const Unit &u)
{
    const QString t = QString::fromLatin1(u.of);
    if (t == QLatin1String("turn/2pi"))
        return Real(180) / Real::pi();
    const Real a = Real::read(t.section('/', 0, 0));
    return t.contains('/') ? a / Real::read(t.section('/', 1)) : a;
}
const std::vector<Kind> &kindsOf()
{
    static const std::vector<Kind> all{
        {"data", "Data", {{"bit", "Bits", "0.125"}, {"B", "Bytes", "1"}, {"kB", "kB", "1e3"}, {"KiB", "KiB", "1024"}, {"MB", "MB", "1e6"},
            {"MiB", "MiB", "1048576"}, {"GB", "GB", "1e9"}, {"GiB", "GiB", "1073741824"}, {"TB", "TB", "1e12"}, {"TiB", "TiB", "1099511627776.0"}}},
        {"rate", "Data rate", {{"bps", "bit/s", "1"}, {"kbps", "kbit/s", "1e3"}, {"Mbps", "Mbit/s", "1e6"}, {"Gbps", "Gbit/s", "1e9"},
            {"kBps", "kB/s", "8e3"}, {"MBps", "MB/s", "8e6"}, {"MiBps", "MiB/s", "8388608"}, {"GBps", "GB/s", "8e9"}}},
        {"length", "Length", {{"mm", "Millimetres", "0.001"}, {"cm", "Centimetres", "0.01"}, {"m", "Metres", "1"}, {"km", "Kilometres", "1000"},
            {"in", "Inches", "0.0254"}, {"ft", "Feet", "0.3048"}, {"yd", "Yards", "0.9144"}, {"mi", "Miles", "1609.344"}, {"nmi", "Nautical miles", "1852"}}},
        {"mass", "Weight", {{"mg", "Milligrams", "1e-6"}, {"g", "Grams", "0.001"}, {"kg", "Kilograms", "1"}, {"t", "Tonnes", "1000"},
            {"oz", "Ounces", "0.028349523125"}, {"lb", "Pounds", "0.45359237"}, {"st", "Stone", "6.35029318"}}},
        {"heat", "Temperature", {{"C", "Celsius", "1"}, {"F", "Fahrenheit", "1"}, {"K", "Kelvin", "1"}}},
        {"time", "Time", {{"ms", "Milliseconds", "0.001"}, {"s", "Seconds", "1"}, {"min", "Minutes", "60"}, {"h", "Hours", "3600"},
            {"d", "Days", "86400"}, {"w", "Weeks", "604800"}, {"y", "Years", "31557600"}}},
        {"speed", "Speed", {{"mps", "m/s", "1"}, {"kmh", "km/h", "1/3.6"}, {"mph", "mph", "0.44704"}, {"kn", "Knots", "1852/3600"}}},
        {"area", "Area", {{"cm2", "cm²", "1e-4"}, {"m2", "m²", "1"}, {"ha", "Hectares", "1e4"}, {"km2", "km²", "1e6"},
            {"in2", "Square inches", "0.00064516"}, {"ft2", "Square feet", "0.09290304"}, {"ac", "Acres", "4046.8564224"}, {"mi2", "Square miles", "2589988.110336"}}},
        {"volume", "Volume", {{"ml", "Millilitres", "0.001"}, {"l", "Litres", "1"}, {"m3", "m³", "1000"}, {"tsp", "Teaspoons, US", "0.00492892159375"},
            {"tbsp", "Tablespoons, US", "0.01478676478125"}, {"cup", "Cups, US", "0.2365882365"}, {"floz", "Fluid ounces, US", "0.0295735295625"}, {"gal", "Gallons, US", "3.785411784"}}},
        {"pressure", "Pressure", {{"Pa", "Pascal", "1"}, {"kPa", "kPa", "1000"}, {"bar", "Bar", "1e5"}, {"atm", "Atmospheres", "101325"},
            {"psi", "psi", "4.4482216152605/0.00064516"}, {"mmHg", "mmHg", "133.322387415"}}},
        {"energy", "Energy", {{"J", "Joules", "1"}, {"kJ", "kJ", "1000"}, {"cal", "Calories", "4.184"}, {"kcal", "kcal", "4184"},
            {"Wh", "Watt hours", "3600"}, {"kWh", "kWh", "3.6e6"}, {"BTU", "BTU", "1055.05585262"}}},
        {"angle", "Angle", {{"deg", "Degrees", "1"}, {"rad", "Radians", "turn/2pi"}, {"grad", "Gradians", "0.9"}, {"turn", "Turns", "360"}}},
    };
    return all;
}

} // namespace

QVariantMap Sums::decimal(const QString &e, const QString &ans, bool degrees, int digits) const
{
    if (e.trimmed().isEmpty())
        return {{"ok", false}, {"unfinished", true}, {"error", ""}, {"text", ""}};
    try {
        return answer(Decimal(plain(e), Real::read(ans), degrees).all(), digits);
    } catch (const Wrong &w) {
        return {{"ok", false}, {"error", w.why}, {"unfinished", w.unfinished}, {"text", ""}};
    }
}

QVariantMap Sums::bits(const QString &e, const QString &ans, int width, int base) const
{
    if (e.trimmed().isEmpty())
        return {{"ok", false}, {"unfinished", true}, {"error", ""}, {"text", ""}};
    try {
        QString in = e;
        in.replace(QChar(0x00d7), '*').replace(QChar(0x00f7), '/').replace(QChar(0x2212), '-');
        const quint64 v = Bits(in, ans.toULongLong(), width, base).all();
        qint64 s = qint64(v);
        if (width < 64 && v >> (width - 1) & 1)
            s = qint64(v) - (qint64(1) << width);
        const auto grouped = [](const QString &t, int n) {
            QString out;
            for (int i = 0; i < t.size(); ++i) {
                if (i && (t.size() - i) % n == 0)
                    out += ' ';
                out += t[i];
            }
            return out;
        };
        QString chars;
        for (int b = width / 8 - 1; b >= 0; --b) {
            const int c = int(v >> (8 * b) & 255);
            if (c || !chars.isEmpty())
                chars += c >= 32 && c < 127 ? QChar(c) : QChar(0x00b7);
        }
        QString ip;
        if (v <= 0xffffffffULL && width >= 32)
            ip = QStringLiteral("%1.%2.%3.%4").arg(v >> 24).arg(v >> 16 & 255).arg(v >> 8 & 255).arg(v & 255);
        return {{"ok", true}, {"error", ""}, {"text", QString::number(v)}, {"exact", QString::number(v)},
                {"signed", QString::number(s)}, {"hex", grouped(QString::number(v, 16).toUpper(), 4)},
                {"oct", grouped(QString::number(v, 8), 3)},
                {"bin", grouped(QString::number(v, 2).rightJustified(width, '0'), 4)},
                {"ip", ip}, {"chars", chars}};
    } catch (const Wrong &w) {
        return {{"ok", false}, {"error", w.why}, {"unfinished", w.unfinished}, {"text", ""}};
    }
}

QString Sums::inBase(const QString &value, int base) const
{
    return QString::number(value.toULongLong(), base).toUpper();
}

QString Sums::flipped(const QString &value, int bit, int base) const
{
    return QString::number(value.toULongLong() ^ quint64(1) << (bit & 63), base).toUpper();
}

QVariantList Sums::kinds() const
{
    QVariantList out;
    for (const Kind &k : kindsOf())
        out << QVariantMap{{"v", k.id}, {"t", k.name}};
    return out;
}

QVariantList Sums::units(const QString &kind) const
{
    QVariantList out;
    for (const Kind &k : kindsOf())
        if (kind == QLatin1String(k.id))
            for (const Unit &u : k.units)
                out << QVariantMap{{"v", u.id}, {"t", QString::fromUtf8(u.name)}};
    return out;
}

QVariantMap Sums::convert(const QString &value, const QString &kind, const QString &from, const QString &to, int digits) const
{
    const Unit *a = nullptr, *b = nullptr;
    for (const Kind &k : kindsOf())
        if (kind == QLatin1String(k.id))
            for (const Unit &u : k.units) {
                if (from == QLatin1String(u.id)) a = &u;
                if (to == QLatin1String(u.id)) b = &u;
            }
    bool ok = false;
    const Real v = Real::read(value, &ok);
    if (!a || !b || !ok)
        return {{"ok", false}, {"text", ""}, {"grouped", ""}, {"error", ""}};
    try {
        if (kind == QLatin1String("heat")) {
            const Real zero = Real::read("273.15");
            const Real c = from == "F" ? (v - 32) * 5 / 9 : from == "K" ? v - zero : v;
            if (c < -zero && !(c + zero).under(zero, 32))
                throw Wrong{QStringLiteral("Nothing is that cold")};
            return answer(to == "F" ? c * 9 / 5 + 32 : to == "K" ? c + zero : c, digits);
        }
        return answer(a == b ? v : v * sizeOf(*a) / sizeOf(*b), digits);
    } catch (const Wrong &w) {
        return {{"ok", false}, {"text", ""}, {"grouped", ""}, {"error", w.why}};
    }
}
