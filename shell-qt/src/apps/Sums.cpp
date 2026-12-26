#include "Sums.h"

#include <cmath>
#include <limits>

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

class Decimal : public Reader<double>
{
public:
    Decimal(const QString &s, double ans, bool degrees) : Reader(s), ans(ans), degrees(degrees) {}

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
    double apply(const QString &o, double a, double b) override
    {
        if (o == "+") return a + b;
        if (o == "-") return a - b;
        if (o == "*") return a * b;
        if (b == 0)
            throw Wrong{QStringLiteral("Nothing can be divided by zero")};
        return o == "m" ? std::fmod(a, b) : a / b;
    }
    double unary() override
    {
        gap();
        if (take("-")) { deeper(); const double v = -unary(); --depth; return v; }
        if (take("+")) { deeper(); const double v = unary(); --depth; return v; }
        return power();
    }
    double power()
    {
        double a = atom();
        for (;;) {
            if (take("!")) a = factorial(a);
            else if (take("%")) a /= 100;
            else break;
        }
        if (take("^")) {                        // from the right: 2^3^2 is 2^9
            deeper();
            a = std::pow(a, unary());
            --depth;
        }
        return a;
    }
    static double factorial(double a)
    {
        if (a < 0 || a != std::floor(a))
            throw Wrong{QStringLiteral("Only whole numbers have a factorial")};
        return a > 170 ? std::numeric_limits<double>::infinity() : std::round(std::tgamma(a + 1));
    }
    double atom()
    {
        gap();
        if (i >= s.size())
            missing();
        if (take("(")) {
            deeper();
            const double v = level(0);
            close();
            return v;
        }
        if (s[i].isDigit() || s[i] == '.') {
            const qsizetype from = i;
            while (i < s.size() && (s[i].isDigit() || s[i] == '.'))
                ++i;
            if (i + 1 < s.size() && s[i] == 'e'
                && (s[i + 1].isDigit() || (i + 2 < s.size() && (s[i + 1] == '-' || s[i + 1] == '+') && s[i + 2].isDigit()))) {
                i += 2;
                while (i < s.size() && s[i].isDigit())
                    ++i;
            }
            bool ok = false;
            const double v = s.mid(from, i - from).toDouble(&ok);
            if (!ok)
                throw Wrong{QStringLiteral("\"%1\" is not a number").arg(s.mid(from, i - from))};
            return v;
        }
        if (take("√")) {
            deeper();
            const double v = root(unary());
            --depth;
            return v;
        }
        if (!s[i].isLetter())
            missing();
        const QString w = word();
        if (w == "pi" || w == "π") return M_PI;
        if (w == "e") return M_E;
        if (w == "ans") return ans;
        static const QStringList known{"sqrt", "sin", "cos", "tan", "asin", "acos", "atan", "ln", "log", "log2",
                                       "abs", "exp", "floor", "ceil", "round"};
        if (!known.contains(w))
            throw Wrong{QStringLiteral("What is \"%1\"?").arg(w), i >= s.size()};
        deeper();
        double v;
        if (take("(")) {
            v = level(0);
            close();
        } else {
            v = unary();
            --depth;
        }
        const double in = degrees ? v * M_PI / 180 : v, out = degrees ? 180 / M_PI : 1;
        if (w == "sqrt") return root(v);
        // Half a turn is not exactly pi here, and its sine not exactly nothing.
        if (w == "sin") return tidy(std::sin(in));
        if (w == "cos") return tidy(std::cos(in));
        if (w == "tan") {
            if (tidy(std::cos(in)) == 0)
                throw Wrong{QStringLiteral("The tangent has no value there")};
            return tidy(std::tan(in));
        }
        if (w == "asin" || w == "acos") {
            if (std::fabs(v) > 1)
                throw Wrong{QStringLiteral("Only from -1 to 1 has one")};
            return (w == "asin" ? std::asin(v) : std::acos(v)) * out;
        }
        if (w == "atan") return std::atan(v) * out;
        if (w == "abs") return std::fabs(v);
        if (w == "exp") return std::exp(v);
        if (w == "floor") return std::floor(v);
        if (w == "ceil") return std::ceil(v);
        if (w == "round") return std::round(v);
        if (v <= 0)
            throw Wrong{QStringLiteral("Only what is above zero has a logarithm")};
        return w == "ln" ? std::log(v) : w == "log2" ? std::log2(v) : std::log10(v);
    }
    static double root(double v)
    {
        if (v < 0)
            throw Wrong{QStringLiteral("Nothing times itself is below zero")};
        return std::sqrt(v);
    }
    static double tidy(double v) { return std::fabs(v) < 1e-15 ? 0 : v; }

    double ans;
    bool degrees;
};

class Bits : public Reader<quint64>
{
public:
    Bits(const QString &s, quint64 ans, int width)
        : Reader(s), ans(ans), width(width), mask(width >= 64 ? ~quint64(0) : (quint64(1) << width) - 1) {}

protected:
    int levels() const override { return 6; }
    QString op(int n) override
    {
        switch (n) {
        case 0: return take("|") || takeWord("or") ? "|" : QString();
        case 1: return take("^") || takeWord("xor") ? "^" : QString();
        case 2: return take("&") || takeWord("and") ? "&" : QString();
        case 3: return take("<<") ? "<<" : take(">>") ? ">>" : QString();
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
        const quint64 v = o == "|" ? a | b : o == "^" ? a ^ b : o == "&" ? a & b
            : o == "<<" ? (b >= 64 ? 0 : a << b) : o == ">>" ? (b >= 64 ? 0 : a >> b)
            : o == "+" ? a + b : o == "-" ? a - b : o == "*" ? a * b : o == "/" ? a / b : a % b;
        return v & mask;
    }
    quint64 unary() override
    {
        if (take("~") || takeWord("not")) { deeper(); const quint64 v = ~unary() & mask; --depth; return v; }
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
        int base = 10;
        const QString low = t.toLower();
        if (low.startsWith("0x")) base = 16;
        else if (low.startsWith("0b")) base = 2;
        else if (low.startsWith("0o")) base = 8;
        const QString digits = base == 10 ? low : low.mid(2);
        if (digits.isEmpty())
            throw Wrong{QStringLiteral("Something is missing at the end"), i >= s.size()};
        bool ok = false;
        const quint64 v = digits.toULongLong(&ok, base);
        if (!ok)
            throw Wrong{QStringLiteral("\"%1\" is not a whole number of 64 bits. Hexadecimal starts with 0x").arg(t)};
        return fits(v, t);
    }
    quint64 fits(quint64 v, const QString &t) const
    {
        if (v & ~mask)
            throw Wrong{QStringLiteral("%1 does not fit in %2 bits").arg(t).arg(width)};
        return v;
    }

    quint64 ans;
    int width;
    quint64 mask;
};

QString plain(QString s)
{
    return s.replace(QChar(0x00d7), '*').replace(QChar(0x00f7), '/').replace(QChar(0x2212), '-')
            .replace(QLatin1String("**"), QLatin1String("^"));
}

QString shown(double v)
{
    if (v == 0)
        return QStringLiteral("0");
    QString s = QString::number(v, 'g', 12);
    if (std::fabs(v) < 1e15 && std::fabs(v) >= 1e-6 && s.contains('e'))
        s = QString::number(v, 'f', 0);
    return s;
}

} // namespace

QVariantMap Sums::decimal(const QString &e, const QString &ans, bool degrees) const
{
    if (e.trimmed().isEmpty())
        return {{"ok", false}, {"unfinished", true}, {"error", ""}, {"text", ""}};
    try {
        const double v = Decimal(plain(e), ans.toDouble(), degrees).all();
        if (std::isnan(v))
            throw Wrong{QStringLiteral("That has no value")};
        if (std::isinf(v))
            throw Wrong{QStringLiteral("Too large to write down")};
        return {{"ok", true}, {"text", shown(v)}, {"exact", QString::number(v, 'g', 17)}, {"error", ""}};
    } catch (const Wrong &w) {
        return {{"ok", false}, {"error", w.why}, {"unfinished", w.unfinished}, {"text", ""}};
    }
}

QVariantMap Sums::bits(const QString &e, const QString &ans, int width) const
{
    if (e.trimmed().isEmpty())
        return {{"ok", false}, {"unfinished", true}, {"error", ""}, {"text", ""}};
    try {
        QString in = e;
        in.replace(QChar(0x00d7), '*').replace(QChar(0x00f7), '/').replace(QChar(0x2212), '-');
        const quint64 v = Bits(in, ans.toULongLong(), width).all();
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
