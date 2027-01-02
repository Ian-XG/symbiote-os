#include "SheetXlsx.h"

#include "Iwa.h"

#include <QDate>
#include <QRegularExpression>

#include <cmath>

/* .numbers, only to be read: saving goes to an .xlsx. In one of these a sheet
 * is a page with tables on it; here each table is a sheet. */

namespace {

/** "EEEE, d 'de' MMMM" as it is written here. */
QString dateCode(const QString &f)
{
    QString out;
    for (qsizetype i = 0; i < f.size() && out.size() < 200;) {
        const QChar c = f[i];
        if (c == u'\'') {
            QString t;
            for (++i; i < f.size(); ++i) {
                if (f[i] == u'\'') { if (i + 1 < f.size() && f[i + 1] == u'\'') ++i; else break; }
                t += f[i];
            }
            ++i;
            out += t.isEmpty() ? QStringLiteral("'") : u'"' + t.remove(u'"') + u'"';
            continue;
        }
        qsizetype n = 1;
        while (i + n < f.size() && f[i + n] == c) ++n;
        i += n;
        switch (c.unicode()) {
        case 'y': case 'u': out += n == 2 ? "yy" : "yyyy"; break;
        case 'M': case 'L': out += QString(qMin<qsizetype>(n, 4), u'm'); break;
        case 'd': out += n > 1 ? "dd" : "d"; break;
        case 'E': case 'c': case 'e': out += n > 3 ? "dddd" : "ddd"; break;
        case 'H': case 'h': case 'k': case 'K': out += n > 1 ? "hh" : "h"; break;
        case 'm': out += n > 1 ? "mm" : "m"; break;
        case 's': out += n > 1 ? "ss" : "s"; break;
        case 'S': out += QString(qMin<qsizetype>(n, 3), u'0'); break;
        case 'a': out += "AM/PM"; break;
        default: if (!c.isLetter()) out += QString(n, c == u'"' ? u' ' : c);
        }
    }
    return out.trimmed();
}

QString codeOf(const Msg &f, const IwaCell &cell)
{
    const int kind = f.whole(1);
    if (cell.kind == IwaCell::Time) return QStringLiteral("[h]:mm:ss");
    if (cell.kind == IwaCell::Date) {
        const QString c = dateCode(f.str(14));
        return !c.isEmpty() ? c : std::fmod(cell.n, 86400) == 0 ? QStringLiteral("yyyy-mm-dd") : QStringLiteral("yyyy-mm-dd hh:mm");
    }
    if (cell.kind != IwaCell::Number) return {};
    // 253 is as many as it takes.
    const int places = f.whole(2, 253);
    const bool any = places > 30;
    const QString whole = f.flag(5) ? QStringLiteral("#,##0") : QStringLiteral("0");
    QString n = any ? whole + (kind == 257 ? QStringLiteral(".00") : f.flag(5) ? QStringLiteral(".###") : QString()) : places ? whole + u'.' + QString(places, u'0') : whole;
    switch (kind) {
    case 256: if (any && !f.flag(5)) return {}; break;
    case 257: {
        static const QHash<QString, QString> signs{{"EUR", "€"}, {"USD", "$"}, {"GBP", "£"}, {"JPY", "¥"}, {"CNY", "¥"}, {"MXN", "$"}, {"ARS", "$"}, {"COP", "$"}, {"CLP", "$"}, {"CAD", "$"}, {"AUD", "$"}, {"BRL", "R$"}, {"INR", "₹"}, {"KRW", "₩"}, {"PEN", "S/"}};
        const QString code = f.str(3).left(3);
        n = code == QLatin1String("EUR") ? n + QStringLiteral(" \"€\"") : u'"' + signs.value(code, code + u' ') + u'"' + n;
        break;
    }
    case 258: n = (any ? QStringLiteral("0.##") : n) + u'%'; break;
    case 259: return (any ? QStringLiteral("0.00") : places ? QStringLiteral("0.") + QString(places, u'0') : QStringLiteral("0")) + QStringLiteral("E+00");
    case 262: return QStringLiteral("# ?\?/??");
    default: return {};
    }
    const int below = f.whole(4);
    if (below == 1) n += QStringLiteral(";[Red]-") + n;
    else if (below == 2) n += QStringLiteral(";(") + n + u')';
    else if (below == 3) n += QStringLiteral(";[Red](") + n + u')';
    return n;
}

/** What a function is called, by the number it has in the file. Empty: not known. */
QString functionName(int id)
{
    static const struct { int from; const char *names; } some[] = {
        {1, "ABS ACCRINT ACCRINTM ACOS ACOSH ADDRESS AND AREAS ASIN ASINH ATAN ATAN2 ATANH AVEDEV AVERAGE AVERAGEA CEILING CHAR CHOOSE CLEAN CODE COLUMN COLUMNS "
             "COMBIN CONCATENATE CONFIDENCE CORREL COS COSH COUNT COUNTA COUNTBLANK COUNTIF COUPDAYBS COUPDAYS COUPDAYSNC COUPNUM COVAR DATE DATEDIF DAY DB DDB "
             "DEGREES DISC DOLLAR EDATE EVEN EXACT EXP FACT FALSE FIND FIXED FLOOR FORECAST FV GCD HLOOKUP HOUR HYPERLINK IF INDEX INDIRECT INT INTERCEPT IPMT IRR "
             "ISBLANK ISERROR ISEVEN ISODD ISPMT LARGE LCM LEFT LEN LN LOG LOG10 LOOKUP LOWER MATCH MAX MAXA MEDIAN MID MIN MINA MINUTE MIRR MOD MODE MONTH MROUND "
             "NOT NOW NPER NPV ODD OFFSET OR PERCENTILE PI PMT POISSON POWER PPMT PRICE PRICEDISC PRICEMAT PROB PRODUCT PROPER PV QUOTIENT RADIANS RAND RANDBETWEEN "
             "RANK RATE REPLACE REPT RIGHT ROMAN ROUND ROUNDDOWN ROUNDUP ROW ROWS SEARCH SECOND SIGN SIN SINH SLN SLOPE SMALL SQRT STDEV STDEVA STDEVP STDEVPA "
             "SUBSTITUTE SUMIF SUMPRODUCT SUMSQ SYD T TAN TANH TIME TIMEVALUE TODAY TRIM TRUE TRUNC UPPER VALUE VAR VARA VARP VARPA VDB VLOOKUP WEEKDAY YEAR SUM"},
        {185, "EFFECT NOMINAL NORMDIST NORMSDIST NORMINV NORMSINV YIELD YIELDDISC YIELDMAT BONDDURATION BONDMDURATION ERF ERFC STANDARDIZE INTRATE RECEIVED CUMIPMT "
             "CUMPRINC EOMONTH WORKDAY MONTHNAME WEEKNUM DUR2HOURS DUR2MINUTES DUR2SECONDS DUR2DAYS DUR2WEEKS DURATION EXPONDIST YEARFRAC ZTEST SUMX2MY2 SUMX2PY2 "
             "SUMXMY2 SQRTPI TRANSPOSE DEVSQ FREQUENCY DELTA FACTDOUBLE GESTEP PERCENTRANK GAMMALN DATEVALUE GAMMADIST GAMMAINV SUMIFS AVERAGEIFS COUNTIFS AVERAGEIF "
             "IFERROR DAYNAME BESSELJ BESSELY LOGNORMDIST LOGINV TDIST BINOMDIST NEGBINOMDIST FDIST PERMUT CHIDIST CHITEST TTEST QUARTILE MULTINOMIAL CRITBINOM "
             "BASETONUM NUMTOBASE TINV CONVERT CHIINV FINV BETADIST BETAINV NETWORKDAYS DAYS360 HARMEAN GEOMEAN DEC2HEX DEC2BIN DEC2OCT BIN2HEX BIN2DEC BIN2OCT "
             "OCT2BIN OCT2DEC OCT2HEX HEX2BIN HEX2DEC HEX2OCT LINEST DUR2MILLISECONDS STRIPDURATION"},
        {280, "INTERSECT.RANGES"},
        {285, "UNION.RANGES SERIESSUM POLYNOMIAL WEIBULL CONFIDENCE.T COVARIANCE.S MODE.MULT PERCENTILE.EXC PERCENTRANK.EXC QUARTILE.EXC RANK.AVG "
             "FIND.CASEINSENSITIVE PLAINTEXT STOCK STOCKH CURRENCY CURRENCYH CURRENCYCONVERT CURRENCYCODE ISNUMBER ISTEXT ISDATE"},
        {309, "MAXIFS MINIFS XIRR XNPV IFS XLOOKUP XMATCH SUBTOTAL COUNTMATCHES TEXTBEFORE TEXTBETWEEN TEXTAFTER REGEX REFERENCE.NAME FORMULATEXT REGEX.EXTRACT "
             "GETPIVOTDATA"},
        {328, "TEXTJOIN CONCAT BITAND BITOR BITXOR BITLSHIFT BITRSHIFT ISOWEEKNUM SWITCH"},
        {338, "SEQUENCE"},
        {341, "ARRAYTOTEXT FILTER SORT SORTBY UNIQUE RANDARRAY TEXTSPLIT TOCOL TOROW TAKE DROP EXPAND CHOOSEROWS CHOOSECOLS HSTACK VSTACK WRAPCOLS WRAPROWS MDETERM "
             "MINVERSE MMULT MUNIT LET LAMBDA MAKEARRAY MAP REDUCE SCAN BYROW BYCOL ISOMITTED LAMBDA.APPLY ISNUMBERORDATE ACOT ACOTH COT COTH CSC CSCH SEC SECH XOR "
             "COMBINA GAMMA"},
        {386, "FISHER FISHERINV PERMUTATIONA DAYS PEARSON RSQ"},
    };
    static const QHash<int, QString> all = [] {
        QHash<int, QString> h;
        for (const auto &k : some) { int i = k.from; for (const QString &n : QString::fromLatin1(k.names).split(u' ')) h.insert(i++, n); }
        return h;
    }();
    return all.value(id);
}

/** One of Numbers as a sheet here: what its formulas are written with. */
struct Place { quint64 table = 0; QString sheet; QByteArray key; int rows = 0, cols = 0, headRows = 0, headCols = 0, footRows = 0; bool hidden = false; };

/** Formulas are kept as what there is to be done, in order, each thing taking
 *  from a pile what the ones before it have put there. */
struct Formula
{
    const QVector<Place> &places;
    const Place &here;
    int row, col;
    bool restless = false;                      // gives something else each time

    struct Item { QString text; int place = -1; int r1 = -1, c1 = -1, r2 = -1, c2 = -1; bool ar1 = false, ac1 = false, ar2 = false, ac2 = false, block = false; };
    QVector<Item> pile;

    /** A block of cells. A whole column has no heads or feet of the table in it. */
    QString said(const Item &i) const
    {
        if (i.place < 0) return i.text;
        const Place &p = i.place == int(places.size()) ? here : places[i.place];
        const auto one = [](int r, int c, bool ar, bool ac) {
            QString l;
            for (int n = c + 1; n > 0; n = (n - 1) / 26) l.prepend(QChar(u'A' + (n - 1) % 26));
            return (ac ? QStringLiteral("$") : QString()) + l + (ar ? QStringLiteral("$") : QString()) + QString::number(r + 1);
        };
        Item q = i;
        if (q.r1 < 0) q.r1 = p.headRows, q.r2 = qMax(p.headRows, p.rows - p.footRows - 1), q.ar1 = q.ar2 = q.block = true;
        if (q.c1 < 0) q.c1 = p.headCols, q.c2 = qMax(p.headCols, p.cols - 1), q.ac1 = q.ac2 = q.block = true;
        const QString sheet = p.table == here.table ? QString() : u'\'' + QString(p.sheet).replace(u'\'', QStringLiteral("''")) + QStringLiteral("'!");
        return sheet + one(q.r1, q.c1, q.ar1, q.ac1) + (q.block ? u':' + one(q.r2, q.c2, q.ar2, q.ac2) : QString());
    }
    /** As it is written in a formula, all its digits. */
    static QString number(const Msg &n)
    {
        if (n.has(42) && n.has(43)) {
            uchar b[16];
            const quint64 low = n.num(42), high = n.num(43);
            for (int i = 0; i < 8; ++i) b[i] = uchar(low >> (8 * i)), b[8 + i] = uchar(high >> (8 * i));
            return QString::number(iwaDecimal(b), 'g', 15);
        }
        return QString::number(n.real(4), 'g', 15);
    }
    bool where(const Msg &n, Item *i)
    {
        i->place = int(places.size());
        if (const Msg other = n.at(28).at(1); other.there()) {
            const QByteArray key = QByteArray::number(quint64(other.num(5)) << 32 | quint32(other.num(4)), 16) + '-' + QByteArray::number(quint64(other.num(3)) << 32 | quint32(other.num(2)), 16);
            for (int k = 0; k < places.size(); ++k) if (!key.isEmpty() && places[k].key == key) { i->place = k; return true; }
            return false;
        }
        return true;
    }
    bool block(const Msg &n, Item *i)
    {
        if (!where(n, i)) return false;
        const Msg tract = n.at(40), fixed = n.at(33);
        bool ok = true;
        // Without one of them it is all there is that way, which is the largest number.
        const auto end = [&](bool absolute, const Msg &a, const Msg &r, int from, quint64 all, bool last) {
            const Msg &m = absolute || !r.there() ? a : r;
            if (!m.there()) { ok = false; return -1; }
            const quint64 raw = last && m.has(2) ? m.num(2) : m.num(1);
            if (&m == &a) return raw == all ? -1 : int(qMin<quint64>(raw, 10000000));
            return from + int(qBound(qint64(-10000000), qint64(raw), qint64(10000000)));
        };
        i->block = true;
        i->ar1 = fixed.flag(1), i->ac1 = fixed.flag(2), i->ar2 = fixed.flag(3), i->ac2 = fixed.flag(4);
        i->r1 = end(i->ar1, tract.at(4), tract.at(2), row, 0x7fffffff, false), i->r2 = end(i->ar2, tract.at(4), tract.at(2), row, 0x7fffffff, true);
        i->c1 = end(i->ac1, tract.at(3), tract.at(1), col, 0x7fff, false), i->c2 = end(i->ac2, tract.at(3), tract.at(1), col, 0x7fff, true);
        return ok && (i->r1 < 0) == (i->r2 < 0) && (i->c1 < 0) == (i->c2 < 0);
    }
    bool cell(const Msg &n, Item *i)
    {
        if (!where(n, i)) return false;
        const auto at = [](const Msg &m, int from) {
            const quint64 raw = m.num(1);
            const qint64 v = qint64(raw >> 1) ^ -qint64(raw & 1);
            return int(qBound(qint64(-1), (m.flag(2) ? 0 : from) + v, qint64(10000000)));
        };
        const Msg r = n.at(27), c = n.at(26);
        if (!r.there() && !c.there()) return false;
        if (r.there() && (i->r1 = i->r2 = at(r, row)) < 0) return false;
        if (c.there() && (i->c1 = i->c2 = at(c, col)) < 0) return false;
        i->ar1 = i->ar2 = r.flag(2), i->ac1 = i->ac2 = c.flag(2);
        return true;
    }
    bool call(const QString &name, int n)
    {
        if (n < 0 || n > pile.size()) return false;
        QStringList args;
        for (auto i = pile.cend() - n; i != pile.cend(); ++i) args << said(*i);
        pile.resize(pile.size() - n);
        static const QHash<QString, QString> others{{"BONDDURATION", "DURATION"}, {"BONDMDURATION", "MDURATION"}, {"NUMTOBASE", "BASE"}, {"BASETONUM", "DECIMAL"}, {"FIND.CASEINSENSITIVE", "SEARCH"}, {"ISNUMBERORDATE", "ISNUMBER"}};
        // A length of time is a part of a day here.
        static const QHash<QString, QString> times{{"DUR2WEEKS", "/7"}, {"DUR2DAYS", "*1"}, {"DUR2HOURS", "*24"}, {"DUR2MINUTES", "*1440"}, {"DUR2SECONDS", "*86400"}, {"DUR2MILLISECONDS", "*86400000"}};
        static const QStringList restless_{"TODAY", "NOW", "RAND", "RANDBETWEEN", "RANDARRAY"};
        restless |= restless_.contains(name);
        QString t;
        if (times.contains(name) && n == 1) t = u'(' + args[0] + u')' + times[name];
        else if (name == QLatin1String("DURATION")) {
            static const char *const parts[] = {"*7", "", "/24", "/1440", "/86400", "/86400000"};
            QStringList sum;
            for (int i = 0; i < n && i < 6; ++i) if (!args[i].isEmpty()) sum << u'(' + args[i] + u')' + QLatin1String(parts[i]);
            t = u'(' + sum.join(u'+') + u')';
        } else if (name == QLatin1String("PLAINTEXT") && n == 1) t = u'(' + args[0] + u')';
        else if (name == QLatin1String("MONTHNAME") && n == 1) t = QStringLiteral("TEXT(DATE(2000,%1,1),\"mmmm\")").arg(args[0]);
        else if (name == QLatin1String("DAYNAME") && n == 1) t = QStringLiteral("TEXT(%1,\"dddd\")").arg(args[0]);
        else t = others.value(name, name) + u'(' + args.join(u',') + u')';
        pile << Item{t};
        return t.size() < 8192;
    }
    bool steps(const Msg &nodes, int deep = 0)
    {
        static const QHash<int, QString> signs{{1, "+"}, {2, "-"}, {3, "*"}, {4, "/"}, {5, "^"}, {6, "&"}, {7, ">"}, {8, ">="}, {9, "<"}, {10, "<="}, {11, "="}, {12, "<>"}};
        for (const Msg &n : nodes.all(1)) {
            const int type = n.whole(1);
            if (pile.size() > 2000) return false;
            if (const QString sign = signs.value(type); !sign.isEmpty()) {
                if (pile.size() < 2) return false;
                const QString b = said(pile.takeLast()), a = said(pile.takeLast());
                if (a.size() + b.size() > 8192) return false;
                pile << Item{a + sign + b};
                continue;
            }
            Item i;
            switch (type) {
            case 13: case 14: case 15: if (pile.isEmpty()) return false; i.text = said(pile.takeLast()); i.text = type == 15 ? i.text + u'%' : (type == 13 ? u'-' : u'+') + i.text; pile << i; break;
            case 16: { const QString f = functionName(n.whole(2)); if (f.isEmpty() || !call(f, n.whole(3))) return false; break; }
            case 17: i.text = number(n); pile << i; break;
            case 18: i.text = n.flag(5) ? QStringLiteral("TRUE") : QStringLiteral("FALSE"); pile << i; break;
            case 23: i.text = n.flag(10) ? QStringLiteral("TRUE") : QStringLiteral("FALSE"); pile << i; break;
            case 19: i.text = u'"' + n.str(6).left(4000).replace(u'"', QStringLiteral("\"\"")) + u'"'; pile << i; break;
            case 20: {
                const double days = 36892 + n.real(7) / 86400;
                const QDate d = QDate(2001, 1, 1).addDays(qint64(std::floor(qBound(-1e7, days - 36892, 1e7))));
                i.text = QStringLiteral("DATE(%1,%2,%3)").arg(d.year()).arg(d.month()).arg(d.day());
                if (const double part = days - std::floor(days); part > 1e-9) i.text = u'(' + i.text + u'+' + QString::number(part, 'g', 15) + u')';
                pile << i;
                break;
            }
            case 22: pile << i; break;
            case 24: {
                const int across = n.whole(11), down = n.whole(12), all = across > 0 && down > 0 && across < 1000 && down < 1000 ? across * down : 0;
                if (!all || all > pile.size()) return false;
                QStringList lines;
                for (int r = 0; r < down; ++r) { QStringList l; for (int c = 0; c < across; ++c) l << said(pile[pile.size() - all + r * across + c]); lines << l.join(u','); }
                pile.resize(pile.size() - all);
                i.text = u'{' + lines.join(u';') + u'}';
                pile << i;
                break;
            }
            case 25: {
                const int k = n.whole(13);
                if (k < 1 || k > pile.size()) return false;
                QStringList l;
                for (auto q = pile.cend() - k; q != pile.cend(); ++q) l << said(*q);
                pile.resize(pile.size() - k);
                i.text = u'(' + l.join(u',') + u')';
                pile << i;
                break;
            }
            case 26: if (deep > 20 || !steps(n.at(14), deep + 1)) return false; break;
            case 32: case 33: case 34: case 35: break;      // spaces, and where a part begins and ends
            case 29: case 45: {
                if (pile.size() < 2) return false;
                const Item b = pile.takeLast(), a = pile.takeLast();
                if (a.place < 0 || b.place < 0) { i.text = said(a) + u':' + said(b); pile << i; break; }
                i = a, i.block = true;
                i.r2 = b.r2, i.c2 = b.c2, i.ar2 = b.ar2, i.ac2 = b.ac2;
                if ((i.r1 < 0) != (i.r2 < 0) || (i.c1 < 0) != (i.c2 < 0)) return false;
                pile << i;
                break;
            }
            case 36: if (!cell(n, &i)) return false; pile << i; break;
            case 67: if (!block(n, &i)) return false; pile << i; break;
            case 30: case 46: i.text = QStringLiteral("#REF!"); pile << i; break;
            default: return false;
            }
        }
        return true;
    }
    /** Empty if it does something that cannot be written here. */
    QString all(const Msg &formula)
    {
        if (!steps(formula.at(1)) || pile.size() != 1) return {};
        return said(pile[0]);
    }
};

constexpr char SOME[] = "Some formulas: what they gave stays, as plain values";

bool same(const Value &a, const Value &b)
{
    if (a.kind == Value::Error || b.kind == Value::Error) return a.kind == b.kind;
    const auto none = [](const Value &v) { return v.kind == Value::Empty || (v.kind == Value::Text && v.s.isEmpty()); };
    if (none(a) || none(b)) return none(a) && none(b);
    if (a.kind != b.kind) return false;
    if (a.kind == Value::Text) return a.s == b.s;
    return std::abs(a.n - b.n) <= 1e-9 * qMax(1., qMax(std::abs(a.n), std::abs(b.n)));
}

struct Reader
{
    SheetCore &book;
    QStringList *losses;
    Iwa file;
    qint64 cells = 0;
    QVector<Place> places;
    struct Kept { SheetData *sheet; int r, c, style; Value was; };
    QVector<Kept> worked;

    void lose(const char *what) { const QString w = QLatin1String(what); if (!losses->contains(w)) *losses << w; }

    static Edge edge(const IwaStroke &k)
    {
        Edge e;
        if (k.width <= 0) return e;
        e.kind = k.dashed ? Edge::Dashed : k.width < 0.4 ? Edge::Hair : k.width < 1.5 ? Edge::Thin : k.width < 2.5 ? Edge::Medium : Edge::Thick;
        e.color = !k.ink.isValid() || k.ink.rgb() == 0xff000000u ? 0 : k.ink.rgb() | 0xff000000u;
        return e;
    }

    QString table(const IwaTable &t, const Place &place, SheetData &s)
    {
        Meta &m = s.meta;
        for (int c = 0; c < t.cols; ++c) if (const double w = std::round(t.widths[c] * 96 / 72); w != m.colWidth) m.widths.insert(c, qMin(w, 2000.));
        for (int r = 0; r < t.rows; ++r) if (const double h = std::round(t.heights[r] * 96 / 72); h != m.rowHeight) m.heights.insert(r, qBound(4., h, 546.));
        for (const int r : t.hiddenRows) m.hiddenRows.insert(r, Meta::ByHand);
        for (const int c : t.hiddenCols) m.hiddenCols.insert(c, Meta::ByHand);
        if (t.keepsHead) m.freezeRows = qMin(t.headRows, 5);
        for (const IwaTable::Join &j : t.joins) m.merges << Box{j.r, j.c, j.r + j.down - 1, j.c + j.across - 1};
        QHash<Style, int> ids;
        const auto id = [&](const Style &y) { if (y == Style()) return -1; const auto i = ids.constFind(y); return i != ids.cend() ? *i : *ids.insert(y, book.styleId(y)); };
        const auto sided = [&](quint64 key, Style *y) {
            const auto i = t.sides.constFind(key);
            if (i != t.sides.cend()) y->left = edge(i->at[0]), y->top = edge(i->at[1]), y->right = edge(i->at[2]), y->bottom = edge(i->at[3]);
        };
        for (auto i = t.cells.cbegin(); i != t.cells.cend(); ++i) {
            const int r = int(i.key() >> 32), c = int(i.key() & 0xffffffff);
            const IwaCell &x = *i;
            if (++cells > 5000000) return QStringLiteral("There is more in it than can be opened here");
            Style y;
            const IwaLook &l = !x.rich.isEmpty() && !x.rich[0].runs.isEmpty() ? x.rich[0].runs[0].look : x.p->look;
            y.format = codeOf(x.format ? *x.format : Msg(), x).left(255);
            if (l.font != book.font) y.font = l.font;
            if (l.size != book.size) y.size = qBound(1., l.size, 409.);
            y.bold = l.bold, y.italic = l.italic, y.strike = l.strike, y.underline = quint8(l.under);
            if (l.ink.isValid() && l.ink.rgb() != 0xff000000u) y.ink = l.ink.rgb() | 0xff000000u;
            if (x.fill.isValid() && x.fill.alpha() > 0 && (x.fill.rgb() | 0xff000000u) != 0xffffffffu) y.fill = x.fill.rgb() | 0xff000000u;
            y.h = x.p->align == 0 ? Style::Left : x.p->align == 1 ? Style::Right : x.p->align == 2 ? Style::Center : x.p->align == 3 ? Style::Justify : Style::General;
            y.v = x.anchor == 0 ? Style::Top : x.anchor == 1 ? Style::Middle : Style::Bottom;
            y.wrap = x.kind == IwaCell::Text && x.wrap;
            sided(i.key(), &y);
            Value v;
            switch (x.kind) {
            case IwaCell::Number: v = Value::num(x.n); break;
            // Days since the last one of 1899, which is how they are counted here.
            case IwaCell::Date: v = Value::num(36892 + x.n / 86400); break;
            case IwaCell::Time: v = Value::num(x.n / 86400); break;
            case IwaCell::Bool: v = Value::boolean(x.n != 0); break;
            case IwaCell::Text: if (const QString w = x.said(); !w.isEmpty()) v = Value::text(w.left(32767)); break;
            case IwaCell::Error: v = Value::error("#VALUE!"); break;
            case IwaCell::Empty: break;
            }
                for (const IwaBlock &b : x.rich) for (const IwaRun &q : b.runs) {
                    if (!q.link.isEmpty() && m.links.size() < 100000 && !m.links.contains(quint64(r) << 14 | quint64(c))) m.links.insert(quint64(r) << 14 | quint64(c), q.link.left(2000));
                    if (!(q.look == l)) lose("Different looks within one cell");
                }
            const int k = id(y);
            if (x.formula) {
                Formula f{places, place, r, c, false, {}};
                const QString text = f.all(t.formulas.value(x.formula));
                QString why;
                if (!text.isEmpty() && book.parse(text, &why)) {
                    Content y = Content::formula(text, k);
                    y.implicit = true;
                    book.putRaw(s, r, c, y);
                    if (!f.restless) worked << Kept{&s, r, c, k, v};
                    continue;
                }
                lose(SOME);
            }
            if (v.kind != Value::Empty || k >= 0) book.putRaw(s, r, c, Content::of(v, k));
        }
        for (auto i = t.sides.cbegin(); i != t.sides.cend(); ++i) {
            if (t.cells.contains(i.key())) continue;
            Style y;
            sided(i.key(), &y);
            if (!(y == Style())) book.putRaw(s, int(i.key() >> 32), int(i.key() & 0xffffffff), Content::of({}, id(y)));
        }
        return {};
    }

    QString all(const QString &path)
    {
        if (const QString why = file.open(path); !why.isEmpty()) return why;
        // 1 is the document, which lists its sheets; 2 is one, with its name and what is on it.
        Msg doc;
        for (const quint64 id : file.of(1)) if (!file.get(id).refs(1).isEmpty() && file.type(file.get(id).refs(1).first()) == 2) doc = file.get(id);
        if (!doc.there()) return QStringLiteral("There is no workbook in this file");
        for (const quint64 id : doc.refs(1)) {
            const Msg page = file.get(id);
            const QString name = page.str(1).simplified();
            QVector<quint64> tables;
            QVector<std::pair<quint64, int>> todo;
            const QVector<quint64> on = page.refs(2);
            for (auto i = on.crbegin(); i != on.crend(); ++i) todo << std::pair(*i, 0);
            while (!todo.isEmpty()) {
                const auto [thing, deep] = todo.takeLast();
                switch (file.type(thing)) {
                case Iwa::Table: tables << thing; break;
                case Iwa::Group: if (deep < 8) for (const quint64 k : file.get(thing).refs(2)) todo << std::pair(k, deep + 1); break;
                case Iwa::Chart: lose("Charts"); break;
                case Iwa::Image: case Iwa::Movie: lose("Pictures"); break;
                case Iwa::Shape: lose("Shapes and text boxes"); break;
                default: break;
                }
            }
            for (const quint64 k : std::as_const(tables)) {
                if (places.size() > 1000) return QStringLiteral("There is more in it than can be opened here");
                QString why;
                const IwaTable t = file.table(k, &why, false);
                if (!why.isEmpty()) { lose("Some tables, which could not be read"); continue; }
                // A name for a sheet has less room than one here.
                QString called = tables.size() > 1 ? name + QStringLiteral(" - ") + t.name : name;
                called.remove(QRegularExpression(QStringLiteral("[\\[\\]*?:/\\\\]")));
                while (called.startsWith(u'\'')) called.remove(0, 1);
                while (called.endsWith(u'\'')) called.chop(1);
                called = called.simplified().left(31).trimmed();
                if (!book.badSheetName(called).isEmpty()) called = book.freeSheetName(called.isEmpty() ? QStringLiteral("Sheet") : called.left(27));
                book.addRaw(called)->meta.hidden = page.flag(25);
                places << Place{k, called, t.key, t.rows, t.cols, t.headRows, t.headCols, t.footRows, false};
            }
        }
        for (int i = 0; i < places.size(); ++i) {
            QString why;
            const IwaTable t = file.table(places[i].table, &why);
            if (!why.isEmpty()) return why;
            if (t.old) return QStringLiteral("It was made with an old version of Numbers. Open it once on the Mac and save it, or export it to Excel");
            if (const IwaLook &l = t.usual.look; !i && !l.font.isEmpty()) book.font = l.font, book.size = qBound(1., l.size, 409.);
            if (why = table(t, places[i], *book.sheets[size_t(i)]); !why.isEmpty()) return why;
        }
        if (book.sheets.empty()) return QStringLiteral("There are no tables in this file");
        if (std::all_of(book.sheets.begin(), book.sheets.end(), [](const SheetP &s) { return s->meta.hidden; })) book.sheets[0]->meta.hidden = false;
        return {};
    }
};

} // namespace

QString readNumbers(const QString &path, SheetCore &book, QStringList *losses)
{
    book.clear();
    Reader r{book, losses, {}, 0, {}, {}};
    const QString why = r.all(path);
    if (!why.isEmpty()) {
        book.clear();
        return why;
    }
    book.changedAll();
    book.recalc(true);
    // Only the formulas stay that give here what they gave there.
    bool other = false;
    for (const Reader::Kept &k : std::as_const(r.worked)) {
        const Cell *x = k.sheet->at(k.r, k.c);
        if (!x || same(x->value(), k.was)) continue;
        other = true;
        book.putRaw(*k.sheet, k.r, k.c, Content::of(k.was, k.style));
    }
    if (other) {
        r.lose(SOME);
        book.changedAll();
        book.recalc(true);
    }
    return {};
}
