#include "Value.h"

#include <QDate>
#include <QLocale>
#include <QRegularExpression>
#include <QTime>

#include <cmath>

Value Value::num(double v)
{
    if (!std::isfinite(v))
        return error("#NUM!");
    Value x;
    x.kind = Number;
    x.n = v == 0 ? 0 : v;       // not minus nought
    return x;
}

Value Value::array(int rows, int cols)
{
    Value v;
    v.kind = Array;
    v.rows = rows;
    v.cols = cols;
    v.cells = std::make_shared<QVector<Value>>(rows * cols);
    return v;
}

QString columnName(int c)
{
    QString s;
    for (++c; c > 0; c = (c - 1) / 26)
        s.prepend(QChar(u'A' + (c - 1) % 26));
    return s;
}

int columnOf(const QString &letters)
{
    int c = 0;
    for (const QChar ch : letters) {
        const int k = ch.toUpper().unicode() - u'A';
        if (k < 0 || k > 25 || c > 20000)
            return -1;
        c = c * 26 + k + 1;
    }
    return c - 1;
}

static QString sheetText(const QString &s)
{
    if (s.isEmpty())
        return {};
    static const QRegularExpression simple(QStringLiteral("^[A-Za-z_][A-Za-z0-9_.]*$"));
    static const QRegularExpression likeCell(QStringLiteral("^[A-Za-z]{1,3}[0-9]+$"));
    if (simple.match(s).hasMatch() && !likeCell.match(s).hasMatch())
        return s + u'!';
    return u'\'' + QString(s).replace(u'\'', QStringLiteral("''")) + QStringLiteral("'!");
}

QString refText(const Ref &r)
{
    const auto col = [](int c, bool a) { return (a ? QStringLiteral("$") : QString()) + columnName(c); };
    const auto row = [](int r, bool a) { return (a ? QStringLiteral("$") : QString()) + QString::number(r + 1); };
    QString s = sheetText(r.sheet);
    if (r.wholeCols)
        return s + col(r.c1, r.ac1) + u':' + col(r.c2, r.ac2);
    if (r.wholeRows)
        return s + row(r.r1, r.ar1) + u':' + row(r.r2, r.ar2);
    s += col(r.c1, r.ac1) + row(r.r1, r.ar1);
    if (r.block)
        s += u':' + col(r.c2, r.ac2) + row(r.r2, r.ar2);
    return s;
}

// ── reading a formula ───────────────────────────────────────────────────────
namespace {

struct Token {
    enum Kind { End, Num, Str, Name, RefT, Op, Open, Close, Comma, Err, BraceOpen, BraceClose, Semi, Colon, Hash, Bad } kind = End;
    QString text;
    Ref ref;
    int from = 0, to = 0;
};

struct Lexer {
    const QString s;
    int i = 0;

    bool cellAt(int at, int *end, int *row, int *col, bool *ar, bool *ac) const
    {
        int p = at;
        *ac = p < s.size() && s[p] == u'$';
        p += *ac;
        const int letters = p;
        while (p < s.size() && s[p].unicode() < 128 && s[p].isLetter())
            ++p;
        if (p == letters || p - letters > 3)
            return false;
        *col = columnOf(s.mid(letters, p - letters));
        *ar = p < s.size() && s[p] == u'$';
        p += *ar;
        const int digits = p;
        while (p < s.size() && s[p] >= u'0' && s[p] <= u'9')
            ++p;
        if (p == digits || p - digits > 7)
            return false;
        *row = s.mid(digits, p - digits).toInt() - 1;
        if (*row < 0 || *row >= MAX_ROWS || *col < 0 || *col >= MAX_COLS)
            return false;
        if (p < s.size() && (s[p].isLetterOrNumber() || s[p] == u'_' || s[p] == u'(' || s[p] == u'.'))
            return false;               // LOG10( and names like AB12_x
        *end = p;
        return true;
    }
    /** "A" of A:C or "3" of 3:7. */
    bool lineAt(int at, bool rows, int *end, int *line, bool *a) const
    {
        int p = at;
        *a = p < s.size() && s[p] == u'$';
        p += *a;
        const int from = p;
        while (p < s.size() && (rows ? s[p] >= u'0' && s[p] <= u'9' : s[p].unicode() < 128 && s[p].isLetter()))
            ++p;
        if (p == from || p - from > (rows ? 7 : 3))
            return false;
        *line = rows ? s.mid(from, p - from).toInt() - 1 : columnOf(s.mid(from, p - from));
        *end = p;
        return *line >= 0 && *line < (rows ? MAX_ROWS : MAX_COLS);
    }
    bool refAt(int at, Token *t) const
    {
        Ref r;
        int e = 0;
        if (cellAt(at, &e, &r.r1, &r.c1, &r.ar1, &r.ac1)) {
            r.r2 = r.r1, r.c2 = r.c1, r.ar2 = r.ar1, r.ac2 = r.ac1;
            int e2 = 0;
            if (e < s.size() && s[e] == u':' && cellAt(e + 1, &e2, &r.r2, &r.c2, &r.ar2, &r.ac2)) {
                r.block = true;
                e = e2;
                if (r.r1 > r.r2) { std::swap(r.r1, r.r2); std::swap(r.ar1, r.ar2); }
                if (r.c1 > r.c2) { std::swap(r.c1, r.c2); std::swap(r.ac1, r.ac2); }
            }
        } else {
            bool found = false;
            for (const bool rows : {false, true}) {
                int a = 0, b = 0, e2 = 0;
                bool fa = false, fb = false;
                if (!lineAt(at, rows, &e, &a, &fa) || e >= s.size() || s[e] != u':'
                    || !lineAt(e + 1, rows, &e2, &b, &fb))
                    continue;
                if (e2 < s.size() && (s[e2].isLetterOrNumber() || s[e2] == u'(' || s[e2] == u'_'))
                    continue;
                if (a > b) { std::swap(a, b); std::swap(fa, fb); }
                r.block = true;
                if (rows) { r.wholeRows = true; r.r1 = a; r.r2 = b; r.ar1 = fa; r.ar2 = fb; r.c1 = 0; r.c2 = MAX_COLS - 1; }
                else { r.wholeCols = true; r.c1 = a; r.c2 = b; r.ac1 = fa; r.ac2 = fb; r.r1 = 0; r.r2 = MAX_ROWS - 1; }
                e = e2;
                found = true;
                break;
            }
            if (!found)
                return false;
        }
        t->kind = Token::RefT;
        t->ref = r;
        t->to = e;
        return true;
    }

    Token next()
    {
        while (i < s.size() && s[i].isSpace())
            ++i;
        Token t;
        t.from = i;
        if (i >= s.size()) {
            t.to = i;
            return t;
        }
        const QChar c = s[i];
        const auto done = [&](Token::Kind k, int to) {
            t.kind = k;
            t.to = i = to;
            if (t.text.isEmpty())
                t.text = s.mid(t.from, to - t.from);
            return t;
        };
        if (c == u'"') {
            QString out;
            int p = i + 1;
            for (;; ++p) {
                if (p >= s.size())
                    return done(Token::Bad, p);
                if (s[p] == u'"') {
                    if (p + 1 < s.size() && s[p + 1] == u'"')
                        ++p;
                    else
                        break;
                }
                out += s[p];
            }
            done(Token::Str, p + 1);
            t.text = out;
            return t;
        }
        if (c == u'#') {
            static const char *const all[] = {"#DIV/0!", "#N/A", "#NAME?", "#NULL!", "#NUM!", "#REF!", "#VALUE!", "#CYCLE!", "#SPILL!", "#CALC!"};
            for (const char *e : all)
                if (QStringView(s).mid(i).startsWith(QLatin1String(e), Qt::CaseInsensitive))
                    return done(Token::Err, i + int(qstrlen(e)));
            return done(i && (s[i - 1].isDigit() || s[i - 1] == u')') ? Token::Hash : Token::Bad, i + 1);
        }
        // Before numbers, for 3:7 is rows.
        if (refAt(i, &t)) {
            const int to = t.to;
            return done(Token::RefT, to);
        }
        if (c.isDigit() || (c == u'.' && i + 1 < s.size() && s[i + 1].isDigit())) {
            int p = i;
            while (p < s.size() && (s[p].isDigit() || s[p] == u'.'))
                ++p;
            if (p < s.size() && (s[p] == u'e' || s[p] == u'E')) {
                int q = p + 1;
                if (q < s.size() && (s[q] == u'+' || s[q] == u'-'))
                    ++q;
                if (q < s.size() && s[q].isDigit()) {
                    while (q < s.size() && s[q].isDigit())
                        ++q;
                    p = q;
                }
            }
            return done(Token::Num, p);
        }
        // 'My sheet'!A1 and Sheet2!A1
        int p = i;
        QString sheet;
        if (c == u'\'') {
            for (++p; p < s.size(); ++p) {
                if (s[p] == u'\'') {
                    if (p + 1 < s.size() && s[p + 1] == u'\'')
                        ++p;
                    else
                        break;
                }
                sheet += s[p];
            }
            ++p;
            if (p >= s.size() || s[p] != u'!')
                return done(Token::Bad, qMin(p, int(s.size())));
        } else if (c.isLetter() || c == u'_' || c == u'\\') {
            while (p < s.size() && (s[p].isLetterOrNumber() || s[p] == u'_' || s[p] == u'.' || s[p] == u'?'))
                ++p;
            sheet = s.mid(i, p - i);
        }
        if (p > i) {
            if (p < s.size() && s[p] == u'!') {
                if (refAt(p + 1, &t)) {
                    t.ref.sheet = sheet;
                    return done(Token::RefT, t.to);
                }
                if (QStringView(s).mid(p + 1).startsWith(u"#REF!"))
                    { t.text = QStringLiteral("#REF!"); return done(Token::Err, p + 6); }
                return done(Token::Bad, p + 1);
            }
            return done(Token::Name, p);
        }
        switch (c.unicode()) {
        case u'(': return done(Token::Open, i + 1);
        case u')': return done(Token::Close, i + 1);
        case u'{': return done(Token::BraceOpen, i + 1);
        case u'}': return done(Token::BraceClose, i + 1);
        case u',': return done(Token::Comma, i + 1);
        case u';': return done(Token::Semi, i + 1);
        case u':': return done(Token::Colon, i + 1);
        case u'<':
            if (i + 1 < s.size() && (s[i + 1] == u'=' || s[i + 1] == u'>'))
                return done(Token::Op, i + 2);
            return done(Token::Op, i + 1);
        case u'>':
            if (i + 1 < s.size() && s[i + 1] == u'=')
                return done(Token::Op, i + 2);
            return done(Token::Op, i + 1);
        case u'+': case u'-': case u'*': case u'/': case u'^': case u'&': case u'=': case u'%':
            return done(Token::Op, i + 1);
        }
        return done(Token::Bad, i + 1);
    }
};

struct Parser {
    Lexer lex;
    const std::function<bool(const QString &, QString *)> &named;
    Token t;
    QString why;
    int deep = 0;

    void step() { t = lex.next(); }
    NodeP fail(const QString &w)
    {
        if (why.isEmpty())
            why = w;
        return {};
    }
    static NodeP make(Node::Op op, QList<NodeP> args = {})
    {
        auto n = std::make_shared<Node>();
        n->op = op;
        n->args = std::move(args);
        return n;
    }
    static NodeP constant(const Value &v)
    {
        auto n = make(Node::Const);
        n->value = v;
        return n;
    }

    NodeP compare()
    {
        if (++deep > 200)
            return fail(QStringLiteral("There is too much inside of too much"));
        NodeP a = join();
        while (a && t.kind == Token::Op) {
            Node::Op op;
            if (t.text == QLatin1String("=")) op = Node::Eq;
            else if (t.text == QLatin1String("<>")) op = Node::Ne;
            else if (t.text == QLatin1String("<=")) op = Node::Le;
            else if (t.text == QLatin1String(">=")) op = Node::Ge;
            else if (t.text == QLatin1String("<")) op = Node::Lt;
            else if (t.text == QLatin1String(">")) op = Node::Gt;
            else break;
            step();
            NodeP b = join();
            a = b ? make(op, {a, b}) : NodeP();
        }
        --deep;
        return a;
    }
    NodeP join()
    {
        NodeP a = sum();
        while (a && t.kind == Token::Op && t.text == QLatin1String("&")) {
            step();
            NodeP b = sum();
            a = b ? make(Node::Join, {a, b}) : NodeP();
        }
        return a;
    }
    NodeP sum()
    {
        NodeP a = product();
        while (a && t.kind == Token::Op && (t.text == QLatin1String("+") || t.text == QLatin1String("-"))) {
            const auto op = t.text == QLatin1String("+") ? Node::Add : Node::Sub;
            step();
            NodeP b = product();
            a = b ? make(op, {a, b}) : NodeP();
        }
        return a;
    }
    NodeP product()
    {
        NodeP a = power();
        while (a && t.kind == Token::Op && (t.text == QLatin1String("*") || t.text == QLatin1String("/"))) {
            const auto op = t.text == QLatin1String("*") ? Node::Mul : Node::Div;
            step();
            NodeP b = power();
            a = b ? make(op, {a, b}) : NodeP();
        }
        return a;
    }
    NodeP power()
    {
        NodeP a = unary();
        while (a && t.kind == Token::Op && t.text == QLatin1String("^")) {      // from the left, and after the sign
            step();
            NodeP b = unary();
            a = b ? make(Node::Pow, {a, b}) : NodeP();
        }
        return a;
    }
    NodeP unary()
    {
        if (++deep > 400)
            return fail(QStringLiteral("There is too much inside of too much"));
        NodeP a;
        if (t.kind == Token::Op && (t.text == QLatin1String("-") || t.text == QLatin1String("+"))) {
            const bool minus = t.text == QLatin1String("-");
            step();
            a = unary();
            if (a && minus)
                a = make(Node::Neg, {a});
        } else {
            a = atom();
            while (a && (t.kind == Token::Colon || t.kind == Token::Hash)) {
                const bool span = t.kind == Token::Colon;
                step();
                NodeP b = span ? atom() : NodeP();
                if (span && !b)
                    return b;
                a = span ? make(Node::Span, {a, b}) : make(Node::Spill, {a});
            }
            while (a && t.kind == Token::Op && t.text == QLatin1String("%")) {
                step();
                a = make(Node::Percent, {a});
            }
        }
        --deep;
        return a;
    }
    NodeP atom()
    {
        const Token at = t;
        switch (at.kind) {
        case Token::Num: {
            step();
            bool ok = false;
            const double v = at.text.toDouble(&ok);
            return ok ? constant(Value::num(v)) : fail(QStringLiteral("“%1” is not a number").arg(at.text));
        }
        case Token::Str:
            step();
            return constant(Value::text(at.text));
        case Token::Err: {
            step();
            Value v;
            v.kind = Value::Error;
            v.s = at.text.toUpper();
            return constant(v);
        }
        case Token::RefT: {
            step();
            auto n = make(Node::Cell);
            n->ref = at.ref;
            return n;
        }
        case Token::Open: {
            step();
            NodeP a = compare();
            if (!a)
                return a;
            if (t.kind != Token::Close)
                return fail(QStringLiteral("A bracket is not closed"));
            step();
            return a;
        }
        case Token::BraceOpen: {
            QList<QList<Value>> rows{{}};
            for (;;) {
                step();
                double sign = 1;
                if (t.kind == Token::Op && t.text == QLatin1String("-")) { sign = -1; step(); }
                if (t.kind == Token::Num) rows.last() << Value::num(sign * t.text.toDouble());
                else if (t.kind == Token::Str) rows.last() << Value::text(t.text);
                else if (t.kind == Token::Name) rows.last() << Value::boolean(t.text.compare(QLatin1String("TRUE"), Qt::CaseInsensitive) == 0);
                else return fail(QStringLiteral("Only plain values can be between { and }"));
                step();
                if (t.kind == Token::BraceClose) break;
                if (t.kind == Token::Semi) rows << QList<Value>();
                else if (t.kind != Token::Comma) return fail(QStringLiteral("A { is not closed"));
            }
            step();
            Value v = Value::array(int(rows.size()), int(rows[0].size()));
            for (int r = 0; r < rows.size(); ++r) {
                if (rows[r].size() != rows[0].size())
                    return fail(QStringLiteral("The rows between { and } are not equally long"));
                for (int c = 0; c < rows[r].size(); ++c)
                    v.at(r, c) = rows[r][c];
            }
            return constant(v);
        }
        case Token::Name: {
            step();
            QString name = at.text.toUpper();
            if (t.kind == Token::Open) {
                if (name.startsWith(QLatin1String("_XLFN.")))
                    name = name.mid(name.lastIndexOf(u'.', 6) + 1);
                if (name.startsWith(QLatin1String("_XLWS.")))
                    name = name.mid(6);
                auto n = make(Node::Call);
                n->name = name;
                step();
                if (t.kind == Token::Close) {
                    step();
                    return n;
                }
                for (;;) {
                    if (t.kind == Token::Comma || t.kind == Token::Semi || t.kind == Token::Close) {
                        n->args << make(Node::Missing);
                    } else {
                        NodeP a = compare();
                        if (!a)
                            return a;
                        n->args << a;
                    }
                    if (t.kind == Token::Comma || t.kind == Token::Semi) {
                        step();
                        continue;
                    }
                    if (t.kind == Token::Close) {
                        step();
                        return n;
                    }
                    return fail(t.kind == Token::End ? QStringLiteral("A bracket is not closed")
                                                     : QStringLiteral("There is a comma missing before “%1”").arg(t.text));
                }
            }
            if (name == QLatin1String("TRUE") || name == QLatin1String("FALSE"))
                return constant(Value::boolean(name == QLatin1String("TRUE")));
            QString means;
            if (named && named(at.text, &means) && deep < 20) {
                Parser inner{Lexer{means}, named, {}, {}, deep + 5};
                inner.step();
                if (NodeP a = inner.compare(); a && inner.t.kind == Token::End)
                    return a;
            }
            auto n = make(Node::Name);
            n->name = name;
            return n;
        }
        case Token::End:
            return fail(QStringLiteral("The formula stops too early"));
        default:
            return fail(QStringLiteral("“%1” is not expected there").arg(at.text));
        }
    }
};

} // namespace

NodeP parseFormula(const QString &text, QString *why, const std::function<bool(const QString &, QString *)> &named)
{
    if (text.size() > 32768) {                  // four times what files may have
        if (why)
            *why = QStringLiteral("The formula is too long");
        return {};
    }
    Parser p{Lexer{text}, named, {}, {}, 0};
    p.step();
    NodeP n = p.compare();
    if (n && p.t.kind != Token::End) {
        p.fail(QStringLiteral("“%1” is not expected there").arg(p.t.text));
        n.reset();
    }
    if (why)
        *why = p.why;
    return n;
}

QString rewriteFormula(const QString &text, const std::function<bool(Ref &)> &change)
{
    Lexer lex{text};
    QString out;
    int copied = 0;
    for (;;) {
        const Token t = lex.next();
        if (t.kind == Token::End)
            break;
        if (t.kind != Token::RefT)
            continue;
        out += QStringView(text).mid(copied, t.from - copied);
        Ref r = t.ref;
        out += change(r) ? refText(r) : QStringLiteral("#REF!");
        copied = t.to;
    }
    return out + text.mid(copied);
}

QList<Piece> pieces(const QString &text)
{
    Lexer lex{text};
    QList<Piece> out;
    for (;;) {
        const Token t = lex.next();
        if (t.kind == Token::End)
            return out;
        Piece p{Piece::Operator, t.from, t.to, t.ref};
        switch (t.kind) {
        case Token::Num: p.kind = Piece::Number; break;
        case Token::Str: p.kind = Piece::Text; break;
        case Token::Name: p.kind = t.to < text.size() && text[t.to] == u'(' ? Piece::Function : Piece::Name; break;
        case Token::RefT: p.kind = Piece::Reference; break;
        case Token::Open: case Token::BraceOpen: p.kind = Piece::Open; break;
        case Token::Close: case Token::BraceClose: p.kind = Piece::Close; break;
        case Token::Comma: case Token::Semi: p.kind = Piece::Comma; break;
        case Token::Err: p.kind = Piece::Error; break;
        case Token::Bad: p.kind = Piece::Bad; break;
        default: break;
        }
        out << p;
    }
}

void eachRef(const Node *n, const std::function<void(const Ref &)> &f)
{
    if (n->op == Node::Cell)
        f(n->ref);
    for (const NodeP &a : n->args)
        eachRef(a.get(), f);
}

// ── dates and the look of numbers ───────────────────────────────────────────
double dateNumber(int y, int m, int d)
{
    // Months beyond the twelfth and days beyond the last run on.
    y += (m - 1 >= 0 ? (m - 1) / 12 : -((12 - m) / 12));
    m = ((m - 1) % 12 + 12) % 12 + 1;
    return double(QDate(1899, 12, 30).daysTo(QDate(y, m, 1))) + d - 1;
}

void fromDateNumber(double v, int *y, int *m, int *d)
{
    const QDate at = QDate(1899, 12, 30).addDays(qint64(std::floor(v)));
    *y = at.year(), *m = at.month(), *d = at.day();
}

QString plainNumber(double v)
{
    if (v == std::floor(v) && std::fabs(v) < 1e15)
        return QString::number(v, 'f', 0);
    for (int p = 15; p <= 17; ++p) {
        const QString s = QString::number(v, 'g', p);
        if (s.toDouble() == v || p == 17)
            return s.toUpper();
    }
    return {};
}

Value understand(const QString &typed, QString *format)
{
    const QString t = typed.trimmed();
    if (typed.isEmpty())
        return {};
    if (typed.startsWith(u'\''))
        return Value::text(typed.mid(1));
    if (!t.compare(QLatin1String("true"), Qt::CaseInsensitive) || !t.compare(QLatin1String("false"), Qt::CaseInsensitive))
        return Value::boolean(t[0].toLower() == u't');
    const auto say = [&](const char *f) { if (format) *format = QString::fromLatin1(f); };

    static const QRegularExpression number(QStringLiteral(
        "^([-+]?)([$€£]?)([-+]?)((?:\\d{1,3}(?:,\\d{3})+|\\d+)(?:\\.\\d*)?|\\.\\d+)(?:[eE]([-+]?\\d{1,3}))?\\s*(%?)([€]?)$"));
    if (const auto m = number.match(t); m.hasMatch()) {
        // 007 is somebody's name for something, but 0.5 and 0 are numbers.
        const QString body = m.captured(4);
        double v = QString(body).remove(u',').toDouble();
        if (!m.captured(5).isEmpty())
            v *= std::pow(10.0, m.captured(5).toInt());
        if (m.captured(1) == QLatin1String("-") || m.captured(3) == QLatin1String("-"))
            v = -v;
        const bool some = body.contains(u'.');
        if (!m.captured(6).isEmpty()) {
            v /= 100;
            say(some ? "0.00%" : "0%");
        } else if (!m.captured(2).isEmpty() || !m.captured(7).isEmpty()) {
            if (format) {
                const QString sign = m.captured(2) + m.captured(7);
                *format = sign == QLatin1String("€") ? QStringLiteral("#,##0.00 \"€\"") : QStringLiteral("\"%1\"#,##0.00").arg(sign);
            }
        } else if (body.contains(u',')) {
            say(some ? "#,##0.00" : "#,##0");
        } else if (!m.captured(5).isEmpty()) {
            say("0.00E+00");
        }
        return Value::num(v);
    }
    static const QRegularExpression iso(QStringLiteral("^(\\d{4})-(\\d{1,2})-(\\d{1,2})(?:[ T](\\d{1,2}):(\\d{2})(?::(\\d{2}))?)?$"));
    if (const auto m = iso.match(t); m.hasMatch()) {
        const QDate d(m.captured(1).toInt(), m.captured(2).toInt(), m.captured(3).toInt());
        if (d.isValid()) {
            double v = dateNumber(d.year(), d.month(), d.day());
            if (!m.captured(4).isEmpty()) {
                v += (m.captured(4).toInt() * 3600 + m.captured(5).toInt() * 60 + m.captured(6).toInt()) / 86400.0;
                say("yyyy-mm-dd hh:mm");
            } else {
                say("yyyy-mm-dd");
            }
            return Value::num(v);
        }
    }
    static const QRegularExpression clock(QStringLiteral("^(\\d{1,2}):(\\d{2})(?::(\\d{2}))?$"));
    if (const auto m = clock.match(t); m.hasMatch() && m.captured(1).toInt() < 24 && m.captured(2).toInt() < 60) {
        say(m.captured(3).isEmpty() ? "hh:mm" : "hh:mm:ss");
        return Value::num((m.captured(1).toInt() * 3600 + m.captured(2).toInt() * 60 + m.captured(3).toInt()) / 86400.0);
    }
    return Value::text(typed);
}

/** The part of a format for this value, without what is in quotes for `bare`. */
static QStringList sections(const QString &f)
{
    QStringList out{QString()};
    bool quoted = false;
    for (int i = 0; i < f.size(); ++i) {
        if (f[i] == u'"')
            quoted = !quoted;
        if (f[i] == u'\\' && i + 1 < f.size()) {
            out.last() += f[i];
            out.last() += f[++i];
        } else if (f[i] == u';' && !quoted) {
            out << QString();
        } else {
            out.last() += f[i];
        }
    }
    return out;
}

static QString bare(const QString &f)
{
    QString out;
    bool quoted = false;
    int box = 0;
    for (int i = 0; i < f.size(); ++i) {
        const QChar c = f[i];
        if (c == u'"') { quoted = !quoted; continue; }
        if (quoted) continue;
        if (c == u'\\' || c == u'_' || c == u'*') { ++i; continue; }
        if (c == u'[') {
            const int e = f.indexOf(u']', i);
            const QString in = f.mid(i + 1, e - i - 1).toLower();
            if (in == QLatin1String("h") || in == QLatin1String("hh") || in == QLatin1String("m") || in == QLatin1String("mm") || in == QLatin1String("s") || in == QLatin1String("ss"))
                out += in;
            if (e > i) i = e;
            continue;
        }
        Q_UNUSED(box)
        out += c;
    }
    return out;
}

bool isDateFormat(const QString &format)
{
    if (format.isEmpty() || !format.compare(QLatin1String("general"), Qt::CaseInsensitive))
        return false;
    const QString b = bare(sections(format).first()).toLower();
    for (const QChar c : b)
        if (c == u'y' || c == u'd' || c == u'h' || c == u's' || (c == u'm'))
            return true;
    return false;
}

static QString general(double v)
{
    if (v == 0)
        return QStringLiteral("0");
    const double a = std::fabs(v);
    if (a >= 1e11 || a < 1e-9) {
        if (v == std::floor(v) && a < 1e15)
            return QString::number(v, 'f', 0);
        QString s = QString::number(v, 'E', 5);
        // 1.20000E+15 as 1.2E+15
        const int e = s.indexOf(u'E');
        QString m = s.left(e);
        if (m.contains(u'.')) {
            while (m.endsWith(u'0')) m.chop(1);
            if (m.endsWith(u'.')) m.chop(1);
        }
        return m + s.mid(e);
    }
    QString s = QString::number(v, 'g', 10);
    if (s.contains(u'e')) {
        s = QString::number(v, 'f', 15 - int(std::floor(std::log10(a))) - 6);
        while (s.contains(u'.') && s.endsWith(u'0')) s.chop(1);
    }
    return s;
}

static QString showDate(double v, const QString &f)
{
    // Rounded to the second first, or 12:00 comes out as 11:59.
    double days = std::floor(v);
    int secs = int(std::lround((v - days) * 86400));
    if (secs >= 86400) { secs -= 86400; days += 1; }
    const QDate d = QDate(1899, 12, 30).addDays(qint64(days));
    if (v < 0 || !d.isValid())
        return QStringLiteral("####");
    const int h = secs / 3600, mi = secs / 60 % 60, s = secs % 60;
    const bool half = f.contains(QLatin1String("AM/PM"), Qt::CaseInsensitive) || f.contains(QLatin1String("A/P"), Qt::CaseInsensitive);
    const QLocale en(QLocale::English, QLocale::UnitedStates);
    QString out;
    bool afterHour = false;
    for (int i = 0; i < f.size();) {
        const QChar c = f[i];
        if (c == u'"') {
            const int e = f.indexOf(u'"', i + 1);
            out += f.mid(i + 1, (e < 0 ? f.size() : e) - i - 1);
            i = e < 0 ? int(f.size()) : e + 1;
            continue;
        }
        if (c == u'\\') { out += f.mid(i + 1, 1); i += 2; continue; }
        if (c == u'_' || c == u'*') { i += 2; continue; }
        if (c == u'[') {
            const int e = f.indexOf(u']', i);
            const QString in = f.mid(i + 1, e - i - 1).toLower();
            const qint64 all = qint64(days) * 86400 + secs;
            if (in.startsWith(u'h')) { out += QString::number(all / 3600).rightJustified(in.size(), u'0'); afterHour = true; }
            else if (in.startsWith(u'm') && in.size() < 3) out += QString::number(all / 60).rightJustified(in.size(), u'0');
            else if (in.startsWith(u's')) out += QString::number(all).rightJustified(in.size(), u'0');
            i = e < 0 ? int(f.size()) : e + 1;
            continue;
        }
        if (QStringView(f).mid(i).startsWith(u"AM/PM", Qt::CaseInsensitive)) { out += h < 12 ? QStringLiteral("AM") : QStringLiteral("PM"); i += 5; continue; }
        if (QStringView(f).mid(i).startsWith(u"A/P", Qt::CaseInsensitive)) { out += h < 12 ? QStringLiteral("A") : QStringLiteral("P"); i += 3; continue; }
        const QChar k = c.toLower();
        int n = 1;
        while (i + n < f.size() && f[i + n].toLower() == k)
            ++n;
        const auto two = [&](int x) { return n > 1 ? QString::number(x).rightJustified(2, u'0') : QString::number(x); };
        if (k == u'y') out += n > 2 ? QString::number(d.year()) : QString::number(d.year() % 100).rightJustified(2, u'0');
        else if (k == u'd') out += n > 3 ? en.dayName(d.dayOfWeek()) : n == 3 ? en.dayName(d.dayOfWeek(), QLocale::ShortFormat) : two(d.day());
        else if (k == u'h') { out += two(half ? (h + 11) % 12 + 1 : h); afterHour = true; }
        else if (k == u's') out += two(s);
        else if (k == u'm') {
            // Minutes next to hours or seconds, months anywhere else.
            int j = i + n;
            while (j < f.size() && !f[j].isLetter() && f[j] != u'"') ++j;
            const bool minutes = n < 3 && (afterHour || (j < f.size() && f[j].toLower() == u's'));
            if (minutes) { out += two(mi); afterHour = false; }
            else out += n > 4 ? en.monthName(d.month()).left(1) : n == 4 ? en.monthName(d.month()) : n == 3 ? en.monthName(d.month(), QLocale::ShortFormat) : two(d.month());
        } else out += f.mid(i, n);
        i += n;
    }
    return out;
}

static QString showNumber(double v, const QString &f, bool sign)
{
    if (f.isEmpty() || !f.compare(QLatin1String("general"), Qt::CaseInsensitive))
        return general(v);
    // Of what digits it is made, and what stands before, between and after.
    int whole = 0, places = 0, least = 0, commasBehind = 0, expDigits = 0;
    bool dot = false, commas = false, exponent = false, fraction = false;
    int percent = 0;
    const QString b = bare(f);
    int lastDigit = -1;
    for (int i = 0; i < b.size(); ++i) {
        const QChar c = b[i];
        if (c == u'0' || c == u'#' || c == u'?') {
            if (exponent) { ++expDigits; continue; }
            if (dot) { ++places; if (c == u'0') least = places; }
            else if (c == u'0') ++whole;
            if (commasBehind) { commas = true; commasBehind = 0; }
            lastDigit = i;
        } else if (c == u'.' && !exponent) { dot = true; if (commasBehind) { /* thousands */ } }
        else if (c == u',' && lastDigit >= 0) ++commasBehind;
        else if (c == u'%') ++percent;
        else if ((c == u'E' || c == u'e') && i + 1 < b.size() && (b[i + 1] == u'+' || b[i + 1] == u'-')) { exponent = true; ++i; }
        else if (c == u'/' && lastDigit >= 0) fraction = true;
    }
    places = qMin(places, 30);
    double a = std::fabs(v) * std::pow(100.0, percent) / std::pow(1000.0, commasBehind);
    QString digits, tail;
    if (fraction) {
        const double w = std::floor(a), part = a - w;
        int bn = 0, bd = 1;
        double best = 1;
        const int most = b.contains(QLatin1String("??")) || b.contains(QLatin1String("##")) ? 99 : 9;
        for (int q = 1; q <= most; ++q) {
            const int p = int(std::lround(part * q));
            if (const double e = std::fabs(part - double(p) / q); e < best - 1e-12) { best = e; bn = p; bd = q; }
        }
        digits = QString::number(w + (bn == bd ? 1 : 0), 'f', 0);
        // One without a rest leaves its room, so that they stand under each other.
        const int wide = most > 9 ? 2 : 1;
        if (bn && bn != bd) digits = (w ? digits : QString()) + u' ' + QString::number(bn).rightJustified(wide) + u'/' + QString::number(bd).leftJustified(wide);
        else digits += QString(2 * wide + 2, u' ');
        return (v < 0 && sign ? QStringLiteral("-") : QString()) + digits;
    }
    if (exponent) {
        int e = a > 0 ? int(std::floor(std::log10(a))) : 0;
        double m = a > 0 ? a / std::pow(10.0, e) : 0;
        if (QString::number(m, 'f', places).startsWith(QLatin1String("10"))) { m /= 10; ++e; }
        digits = QString::number(m, 'f', places);
        tail = QStringLiteral("E%1%2").arg(QChar(e < 0 ? u'-' : u'+')).arg(QString::number(std::abs(e)).rightJustified(qMax(expDigits, 1), u'0'));
    } else {
        /* Halves go away from nought, and 1.005 is meant even though the
           nearest number there is lies a hair below it. */
        const double scale = std::pow(10.0, places);
        const double up = a * scale;
        const double r = up < 1e15 ? std::floor(up + 0.5 + up * 1e-15 * 4) / scale : a;
        digits = QString::number(r, 'f', places);
        if (places > least)
            while (digits.section(u'.', 1).size() > least && digits.endsWith(u'0')) digits.chop(1);
        if (digits.endsWith(u'.')) digits.chop(1);
    }
    QString w = digits.section(u'.', 0, 0), p = digits.section(u'.', 1);
    if (!whole && w == QLatin1String("0") && !exponent && (dot || !b.contains(u'0')) ) w.clear();
    w = w.rightJustified(whole, u'0');
    if (commas)
        for (int i = int(w.size()) - 3; i > 0; i -= 3) w.insert(i, u',');
    const QString body = w + (p.isEmpty() ? (dot && places == 0 ? QStringLiteral(".") : QString()) : u'.' + p) + tail;
    const bool nought = QString(digits).remove(u'0').remove(u'.').isEmpty();
    // Now the words round it.
    QString out;
    bool placed = false, quoted = false;
    for (int i = 0; i < f.size(); ++i) {
        const QChar c = f[i];
        if (c == u'"') { quoted = !quoted; continue; }
        if (quoted) { out += c; continue; }
        if (c == u'\\') { out += f.mid(++i, 1); continue; }
        if (c == u'_') { ++i; out += u' '; continue; }
        if (c == u'*') { ++i; continue; }
        if (c == u'[') {
            const int e = f.indexOf(u']', i);
            const QString in = f.mid(i + 1, e - i - 1);
            if (in.startsWith(u'$')) out += in.mid(1).section(u'-', 0, 0);
            if (e > i) i = e;
            continue;
        }
        if (c == u'0' || c == u'#' || c == u'?' || c == u'.' || c == u',' || (exponent && (c == u'E' || c == u'e'))) {
            if (!placed) { out += body; placed = true; }
            if (c == u'E' || c == u'e') ++i;
            continue;
        }
        out += c;
    }
    return (v < 0 && sign && !nought ? QStringLiteral("-") : QString()) + out;
}

QString show(const Value &v, const QString &format)
{
    switch (v.kind) {
    case Value::Empty: return {};
    case Value::Bool: return v.n ? QStringLiteral("TRUE") : QStringLiteral("FALSE");
    case Value::Error: return v.s;
    case Value::Array: return v.cells->isEmpty() ? QString() : show(v.at(0, 0), format);
    case Value::Text: {
        const QStringList s = sections(format);
        const QString f = s.size() > 3 ? s[3] : s[0].contains(u'@') ? s[0] : QString();
        if (f.isEmpty() || !f.contains(u'@'))
            return v.s;
        QString out = f;
        return out.remove(u'"').replace(u'@', v.s);
    }
    case Value::Number: break;
    }
    if (format.isEmpty() || format == QLatin1String("@") || !format.compare(QLatin1String("general"), Qt::CaseInsensitive))
        return general(v.n);
    const QStringList s = sections(format);
    QString f = s[0];
    bool sign = true;
    if (v.n < 0 && s.size() > 1 && !s[1].isEmpty()) { f = s[1]; sign = false; }
    else if (v.n == 0 && s.size() > 2) f = s[2];
    if (isDateFormat(f))
        return showDate(v.n, f);
    if (s.size() > 1 && bare(f).trimmed().isEmpty() && !f.contains(u'"'))
        return {};
    return showNumber(v.n, f, sign);
}
