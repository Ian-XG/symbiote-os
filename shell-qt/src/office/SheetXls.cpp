#include "Ole.h"
#include "SheetXlsx.h"

#include <QFile>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <cmath>
#include <cstring>

/* .xls, of Excel 97 to 2003: [MS-CFB] and [MS-XLS]. Only to be read; saving goes
 * to an .xlsx. */

static constexpr qint64 MOST_CELLS = 5000000, MOST_CHUNKS = 200000;

namespace {

/** By number, and with how many they take where that is always the same. */
QPair<QString, int> functionOf(int i)
{
    static const QHash<int, QPair<QString, int>> all = [] {
        QHash<int, QPair<QString, int>> h;
        for (const QString &w : QStringLiteral(
            "0COUNT 1IF 2ISNA:1 3ISERROR:1 4SUM 5AVERAGE 6MIN 7MAX 8ROW 9COLUMN 10NA:0 11NPV 12STDEV 13DOLLAR 14FIXED 15SIN:1 16COS:1 17TAN:1 18ATAN:1 19PI:0 20SQRT:1 21EXP:1 22LN:1 23LOG10:1 24ABS:1 25INT:1 26SIGN:1 "
            "27ROUND:2 28LOOKUP 29INDEX 30REPT:2 31MID:3 32LEN:1 33VALUE:1 34TRUE:0 35FALSE:0 36AND 37OR 38NOT:1 39MOD:2 40DCOUNT:3 41DSUM:3 42DAVERAGE:3 43DMIN:3 44DMAX:3 45DSTDEV:3 46VAR 47DVAR:3 48TEXT:2 49LINEST 50TREND "
            "51LOGEST 52GROWTH 56PV 57FV 58NPER 59PMT 60RATE 61MIRR:3 62IRR 63RAND:0 64MATCH 65DATE:3 66TIME:3 67DAY:1 68MONTH:1 69YEAR:1 70WEEKDAY 71HOUR:1 72MINUTE:1 73SECOND:1 74NOW:0 75AREAS:1 76ROWS:1 77COLUMNS:1 78OFFSET "
            "82SEARCH 83TRANSPOSE:1 86TYPE:1 97ATAN2:2 98ASIN:1 99ACOS:1 100CHOOSE 101HLOOKUP 102VLOOKUP 105ISREF:1 109LOG 111CHAR:1 112LOWER:1 113UPPER:1 114PROPER:1 115LEFT 116RIGHT 117EXACT:2 118TRIM:1 119REPLACE:4 120SUBSTITUTE "
            "121CODE:1 124FIND 125CELL 126ISERR:1 127ISTEXT:1 128ISNUMBER:1 129ISBLANK:1 130T:1 131N:1 140DATEVALUE:1 141TIMEVALUE:1 142SLN:3 143SYD:4 144DDB 148INDIRECT 162CLEAN:1 163MDETERM:1 164MINVERSE:1 165MMULT:2 167IPMT "
            "168PPMT 169COUNTA 183PRODUCT 184FACT:1 189DPRODUCT:3 190ISNONTEXT:1 193STDEVP 194VARP 195DSTDEVP:3 196DVARP:3 197TRUNC 198ISLOGICAL:1 199DCOUNTA:3 204USDOLLAR 205FINDB 206SEARCHB 207REPLACEB:4 208LEFTB 209RIGHTB "
            "210MIDB:3 211LENB:1 212ROUNDUP:2 213ROUNDDOWN:2 214ASC:1 215DBCS:1 216RANK 219ADDRESS 220DAYS360 221TODAY:0 222VDB 227MEDIAN 228SUMPRODUCT 229SINH:1 230COSH:1 231TANH:1 232ASINH:1 233ACOSH:1 234ATANH:1 235DGET:3 "
            "244INFO:1 247DB 252FREQUENCY:2 261ERROR.TYPE:1 269AVEDEV 270BETADIST 271GAMMALN:1 272BETAINV 273BINOMDIST:4 274CHIDIST:2 275CHIINV:2 276COMBIN:2 277CONFIDENCE:3 278CRITBINOM:3 279EVEN:1 280EXPONDIST:3 281FDIST:3 "
            "282FINV:3 283FISHER:1 284FISHERINV:1 285FLOOR:2 286GAMMADIST:4 287GAMMAINV:3 288CEILING:2 289HYPGEOMDIST:4 290LOGNORMDIST:3 291LOGINV:3 292NEGBINOMDIST:3 293NORMDIST:4 294NORMSDIST:1 295NORMINV:3 296NORMSINV:1 "
            "297STANDARDIZE:3 298ODD:1 299PERMUT:2 300POISSON:3 301TDIST:3 302WEIBULL:4 303SUMXMY2:2 304SUMX2MY2:2 305SUMX2PY2:2 306CHITEST:2 307CORREL:2 308COVAR:2 309FORECAST:3 310FTEST:2 311INTERCEPT:2 312PEARSON:2 313RSQ:2 "
            "314STEYX:2 315SLOPE:2 316TTEST:4 317PROB 318DEVSQ 319GEOMEAN 320HARMEAN 321SUMSQ 322KURT 323SKEW 324ZTEST 325LARGE:2 326SMALL:2 327QUARTILE:2 328PERCENTILE:2 329PERCENTRANK 330MODE 331TRIMMEAN:2 332TINV:2 "
            "336CONCATENATE 337POWER:2 342RADIANS:1 343DEGREES:1 344SUBTOTAL 345SUMIF 346COUNTIF:2 347COUNTBLANK:1 350ISPMT:4 354ROMAN 358GETPIVOTDATA 359HYPERLINK 360PHONETIC:1 361AVERAGEA 362MAXA 363MINA 364STDEVPA 365VARPA "
            "366STDEVA 367VARA").split(u' ')) {
            int k = 0;
            while (w[k].isDigit()) ++k;
            h.insert(w.left(k).toInt(), {w.mid(k).section(u':', 0, 0), w.contains(u':') ? w.section(u':', 1).toInt() : -1});
        }
        return h;
    }();
    return all.value(i, {QString(), -1});
}

QString errorOf(int code)
{
    switch (code) {
    case 0x00: return QStringLiteral("#NULL!");
    case 0x07: return QStringLiteral("#DIV/0!");
    case 0x0f: return QStringLiteral("#VALUE!");
    case 0x17: return QStringLiteral("#REF!");
    case 0x1d: return QStringLiteral("#NAME?");
    case 0x24: return QStringLiteral("#NUM!");
    default: return QStringLiteral("#N/A");
    }
}
QString number(double d) { return QString::number(d, 'g', QLocale::FloatingPointShortest).toUpper(); }
QString colName(int c) { QString s; for (++c; c > 0; c = (c - 1) / 26) s.prepend(QChar(u'A' + (c - 1) % 26)); return s; }
QString inQuotes(const QString &n)
{
    static const QRegularExpression easy(QStringLiteral("\\A[\\p{L}_][\\p{L}\\p{N}_]*\\z")), cell(QStringLiteral("\\A[A-Za-z]{1,3}[0-9]+\\z"));
    return easy.match(n).hasMatch() && !cell.match(n).hasMatch() ? n : u'\'' + QString(n).replace(u'\'', QLatin1String("''")) + u'\'';
}

struct Reader
{
    SheetCore &book;
    QStringList *losses;
    QByteArray all;
    struct Sheet { QString name; quint32 at; int kind; bool hidden; };
    QList<Sheet> sheets;
    QList<Style> fonts;
    QHash<int, QString> formats;
    QList<quint32> palette;
    std::vector<int> xfs;
    QList<QByteArray> rawXfs;
    QStringList strings;
    struct Named { QString name; int sheet; bool hidden, built; QByteArray tokens; };
    QList<Named> names;
    struct Other { bool own = false; QStringList names; };
    QList<Other> others;
    struct Via { int book, first, last; };
    QList<Via> via;
    bool d1904 = false;
    qint64 cells = 0;
    QString trouble;

    void lose(const char *what) { const QString w = QLatin1String(what); if (!losses->contains(w)) *losses << w; }

    quint32 color(int i) const
    {
        static const quint32 first[] = {0, 0xffffff, 0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0xff00ff, 0x00ffff};
        static const quint32 usual[] = {0, 0xffffff, 0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0xff00ff, 0x00ffff,
            0x800000, 0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xc0c0c0, 0x808080, 0x9999ff, 0x993366, 0xffffcc, 0xccffff, 0x660066, 0xff8080, 0x0066cc, 0xccccff,
            0x000080, 0xff00ff, 0xffff00, 0x00ffff, 0x800080, 0x800000, 0x008080, 0x0000ff, 0x00ccff, 0xccffff, 0xccffcc, 0xffff99, 0x99ccff, 0xff99cc, 0xcc99ff, 0xffcc99,
            0x3366ff, 0x33cccc, 0x99cc00, 0xffcc00, 0xff9900, 0xff6600, 0x666699, 0x969696, 0x003366, 0x339966, 0x003300, 0x333300, 0x993300, 0x993366, 0x333399, 0x333333};
        if (i < 0 || i > 63) return 0;
        return 0xff000000u | (i < 8 ? first[i] : i - 8 < palette.size() ? palette[i - 8] : usual[i - 8]);
    }
    quint32 ink(int i) const { const quint32 c = color(i); return c == 0xff000000u ? 0 : c; }

    void looks()
    {
        const Style base = fonts.value(0);
        if (!base.font.isEmpty()) book.font = base.font;
        if (base.size > 0) book.size = base.size;
        for (const QByteArray &b : std::as_const(rawXfs)) {
            At a(b);
            const int f = a.u16(), number = a.u16();
            a.u16();
            const int align = a.u8(), turn = a.u8(), indent = a.u8();
            a.u8();
            const quint32 b1 = a.u32(), b2 = a.u32();
            const int fills = a.u16();
            Style s = fonts.value(f > 4 ? f - 1 : f);
            if (s.ink) s.ink = ink(int(s.ink) - 1);
            if (s.font == base.font) s.font.clear();
            if (s.size == base.size) s.size = 0;
            s.format = formats.contains(number) ? formats.value(number) : knownFormats().value(number);
            if (s.format.compare(QLatin1String("General"), Qt::CaseInsensitive) == 0) s.format.clear();
            static const Style::H hs[] = {Style::General, Style::Left, Style::Center, Style::Right, Style::Fill, Style::Justify, Style::Across, Style::Justify};
            s.h = hs[align & 7];
            s.wrap = align & 8;
            const int v = align >> 4 & 7;
            s.v = v == 0 ? Style::Top : v == 2 ? Style::Bottom : Style::Middle;
            s.turn = qint16(turn == 255 ? 255 : turn > 90 && turn <= 180 ? 90 - turn : qMin(turn, 90));
            s.indent = indent & 15;
            const auto edge = [&](int kind, int c) {
                static const Edge::Kind ks[] = {Edge::None, Edge::Thin, Edge::Medium, Edge::Dashed, Edge::Dotted, Edge::Thick, Edge::Double, Edge::Hair};
                Edge e;
                e.kind = kind < 8 ? ks[kind] : Edge::Dashed;
                if (e.kind != Edge::None) e.color = ink(c);
                return e;
            };
            s.left = edge(b1 & 15, b1 >> 16 & 127), s.right = edge(b1 >> 4 & 15, b1 >> 23 & 127);
            s.top = edge(b1 >> 8 & 15, b2 & 127), s.bottom = edge(b1 >> 12 & 15, b2 >> 7 & 127);
            if (b1 >> 30 && (b2 >> 21 & 15)) lose("Diagonal lines");
            const int pattern = b2 >> 26 & 63;
            if (pattern) { s.fill = color(fills & 127); if (pattern > 1) lose("Hatched fills"); if (!s.fill) s.fill = 0xffffffffu; }
            xfs.push_back(s == Style() ? -1 : book.styleId(s));
        }
    }
    int styleAt(int xf) const { return xf >= 0 && xf < int(xfs.size()) ? xfs[size_t(xf)] : -1; }

    // ── formulas ───────────────────────────────────────────────
    QString sheetOf(int i, bool *ok) const
    {
        const Via v = i >= 0 && i < via.size() ? via[i] : Via{-1, -1, -1};
        *ok = v.book >= 0 && v.book < others.size() && others[v.book].own && v.first >= 0 && v.first < sheets.size() && v.last >= v.first && v.last < sheets.size();
        if (!*ok) return {};
        const auto name = [&](int k) { return book.sheets[size_t(k)]->meta.name; };
        return v.first == v.last ? inQuotes(name(v.first)) + u'!' : u'\'' + name(v.first) + u':' + name(v.last) + QLatin1String("'!");
    }
    /** A cell, where a mark says which of its two numbers move along when it is copied. */
    static QString cell(int r, int c, int R, int C, bool carried)
    {
        const bool rowMoves = c & 0x8000, colMoves = c & 0x4000;
        int col = c & 0x3fff;
        if (carried && rowMoves) r = (R + qint16(r)) & 0xffff;
        if (carried && colMoves) col = (C + qint8(col & 255)) & 255;
        return (colMoves ? QString() : QStringLiteral("$")) + colName(col) + (rowMoves ? QString() : QStringLiteral("$")) + QString::number(r + 1);
    }
    static QString area(int r1, int r2, int c1, int c2, int R, int C, bool carried)
    {
        const QString d = QStringLiteral("$");
        if (!(carried && (c1 & 0x8000)) && r1 == 0 && r2 == 0xffff)
            return (c1 & 0x4000 ? QString() : d) + colName(carried && (c1 & 0x4000) ? (C + qint8(c1 & 255)) & 255 : c1 & 0x3fff) + u':' + (c2 & 0x4000 ? QString() : d) + colName(carried && (c2 & 0x4000) ? (C + qint8(c2 & 255)) & 255 : c2 & 0x3fff);
        if (!(carried && (c1 & 0x4000)) && (c1 & 0x3fff) == 0 && (c2 & 0x3fff) == 255)
            return (c1 & 0x8000 ? QString() : d) + QString::number((carried && (c1 & 0x8000) ? (R + qint16(r1)) & 0xffff : r1) + 1) + u':' + (c2 & 0x8000 ? QString() : d) + QString::number((carried && (c2 & 0x8000) ? (R + qint16(r2)) & 0xffff : r2) + 1);
        return cell(r1, c1, R, C, carried) + u':' + cell(r2, c2, R, C, carried);
    }
    /** As it is typed. Empty if there is something in it that has no place here. */
    QString formula(const QByteArray &tokens, const QByteArray &extra, int R, int C, bool carried = false) const
    {
        At t(tokens), x(extra);
        QStringList s;
        const auto pop = [&] { return s.isEmpty() ? QString() : s.takeLast(); };
        bool fine = true;
        qint64 length = 0;
        while (!t.end() && fine) {
            const int raw = t.u8(), k = raw < 0x20 ? raw : (raw & 0x1f) | 0x20;
            static const char *const two[] = {"+", "-", "*", "/", "^", "&", "<", "<=", "=", ">=", ">", "<>", " ", ",", ":"};
            if (k >= 0x03 && k <= 0x11) {
                const QString b = pop(), a = pop();
                fine = !a.isEmpty() && !b.isEmpty();
                s << a + QLatin1String(two[k - 3]) + b;
            } else if (k == 0x12 || k == 0x13) s << (k == 0x12 ? u'+' : u'-') + pop();
            else if (k == 0x14) s << pop() + u'%';
            else if (k == 0x15) s << u'(' + pop() + u')';
            else if (k == 0x16) s << QStringLiteral(" ");
            else if (k == 0x17) s << u'"' + t.string(true).replace(u'"', QLatin1String("\"\"")) + u'"';
            else if (k == 0x19) {
                const int how = t.u8(), data = t.u16();
                if (how & 0x04) t.skip(2 * (data + 1));
                else if (how & 0x10) s << QLatin1String("SUM(") + pop() + u')';
            } else if (k == 0x1c) s << errorOf(t.u8());
            else if (k == 0x1d) s << (t.u8() ? QStringLiteral("TRUE") : QStringLiteral("FALSE"));
            else if (k == 0x1e) s << QString::number(t.u16());
            else if (k == 0x1f) s << number(t.f64());
            else if (k == 0x20) {
                t.skip(7);
                const int cols = x.u8() + 1, rows = x.u16() + 1;
                QString a = QStringLiteral("{");
                for (int r = 0; r < rows && x.ok(); ++r)
                    for (int c = 0; c < cols && x.ok(); ++c) {
                        if (r || c) a += c ? u',' : u';';
                        const int type = x.u8();
                        if (type == 1) a += number(x.f64());
                        else if (type == 2) a += u'"' + x.string(false).replace(u'"', QLatin1String("\"\"")) + u'"';
                        else if (type == 4) { a += x.u8() ? QLatin1String("TRUE") : QLatin1String("FALSE"); x.skip(7); }
                        else if (type == 0x10) { a += errorOf(x.u8()); x.skip(7); }
                        else { a += QLatin1String("\"\""); x.skip(8); }
                    }
                fine = x.ok();
                s << a + u'}';
            } else if (k == 0x21 || k == 0x22) {
                int n = k == 0x22 ? t.u8() & 0x7f : 0;
                const int i = t.u16() & 0x7fff;
                const auto f = functionOf(i);
                if (k == 0x21) { n = f.second; fine = n >= 0; }
                fine = fine && n <= s.size() && (i == 255 ? n > 0 : !f.first.isEmpty());
                if (!fine) break;
                QStringList a;
                for (; n > 0; --n) a.prepend(pop());
                QString name = i == 255 ? a.takeFirst() : f.first;
                if (name.startsWith(QLatin1String("_xlfn."))) name.remove(0, name.startsWith(QLatin1String("_xlfn._xlws.")) ? 12 : 6);
                // What was left out on purpose is a place between two commas, and one alone is nothing.
                if (a.size() == 1 && a[0] == QLatin1String(" ")) a[0].clear();
                s << name + u'(' + a.join(u',').remove(QRegularExpression(QStringLiteral("(?<=,) (?=,|$)|^ (?=,)"))) + u')';
            } else if (k == 0x23) {
                const int i = t.u16();
                t.skip(2);
                fine = i > 0 && i <= names.size();
                s << (fine ? names[i - 1].name : QString());
            } else if (k == 0x24 || k == 0x2c) { const int r = t.u16(), c = t.u16(); s << cell(r, c, R, C, carried && k == 0x2c); }
            else if (k == 0x25 || k == 0x2d) { const int r1 = t.u16(), r2 = t.u16(), c1 = t.u16(), c2 = t.u16(); s << area(r1, r2, c1, c2, R, C, carried && k == 0x2d); }
            else if (k >= 0x26 && k <= 0x28) t.skip(6);
            else if (k == 0x29) t.skip(2);
            else if (k == 0x2a || k == 0x2b) { t.skip(k == 0x2a ? 4 : 8); s << QStringLiteral("#REF!"); }
            else if (k == 0x39) {
                const int i = t.u16(), n = t.u16();
                t.skip(2);
                const Via v = i < via.size() ? via[i] : Via{-1, 0, 0};
                fine = v.book >= 0 && v.book < others.size() && n > 0;
                if (!fine) break;
                if (others[v.book].own) { fine = n <= names.size(); s << (fine ? names[n - 1].name : QString()); }
                else { s << others[v.book].names.value(n - 1); fine = !s.last().isEmpty(); }
            } else if (k == 0x3a) { const QString on = sheetOf(t.u16(), &fine); const int r = t.u16(), c = t.u16(); s << on + cell(r, c, R, C, carried); }
            else if (k == 0x3b) { const QString on = sheetOf(t.u16(), &fine); const int r1 = t.u16(), r2 = t.u16(), c1 = t.u16(), c2 = t.u16(); s << on + area(r1, r2, c1, c2, R, C, carried); }
            else if (k == 0x3c || k == 0x3d) { t.skip(k == 0x3c ? 6 : 10); s << QStringLiteral("#REF!"); }
            else fine = false;
            if (!s.isEmpty() && (length = s.last().size()) > 40000) fine = false;
        }
        return fine && t.ok() && s.size() == 1 ? s[0].trimmed() : QString();
    }

    // ── what goes for all of it ────────────────────────────────
    /** The texts go on from one record to the next, and each says again how wide its letters are. */
    void texts(const QList<At> &parts)
    {
        int p = 0;
        At a = parts.value(0);
        a.skip(4);
        const quint32 count = a.u32();
        const auto next = [&] { if (++p >= parts.size()) return false; a = parts[p]; return true; };
        const auto pass = [&](qint64 n) { while (n > 0) { const qint64 k = qMin<qint64>(n, a.n - a.i); a.i += k; n -= k; if (n > 0 && !next()) return false; } return true; };
        for (quint32 i = 0; i < count && i < quint32(MOST_CELLS); ++i) {
            if (a.end() && !next()) return;
            int left = a.u16(), flags = a.u8();
            const int runs = flags & 8 ? a.u16() : 0;
            const quint32 spoken = flags & 4 ? a.u32() : 0;
            if (!a.ok()) return;
            QString s;
            while (left > 0) {
                const int k = int(qMin<qint64>(left, (a.n - a.i) / (flags & 1 ? 2 : 1)));
                s += a.chars(k, flags & 1);
                left -= k;
                if (left > 0) { if (!next()) return; flags = a.u8(); if (a.n < 2) return; }
            }
            if (runs) lose("Different looks within one cell");
            strings << s;
            if (!pass(4 * qint64(runs) + spoken)) return;
        }
    }

    template<class F> bool records(quint32 from, F f)
    {
        At a(all);
        a.i = from;
        int deep = 0;
        while (a.has(4)) {
            const int id = a.u16(), len = a.u16();
            const At body = a.part(len);
            if (!a.ok()) return false;
            if (id == 0x809) { if (deep++) lose("Charts"); }
            else if (id == 0x0a) { if (--deep <= 0) return true; }
            else if (deep > 1) continue;            // a chart inside a sheet
            if (!f(id, body)) return false;
        }
        return false;
    }

    QString globals()
    {
        QString why;
        QList<At> texts_;
        int last = 0;
        const auto bytes = [](At &a) { return QByteArray(reinterpret_cast<const char *>(a.d) + qMin(a.i, a.n), qMax<qsizetype>(0, a.n - a.i)); };
        const bool whole = records(0, [&](int id, At a) {
            if (id == 0x3c) { if (last == 0xfc) texts_ << a; return true; }
            last = id;
            switch (id) {
            case 0x809: if (a.u16() != 0x0600) { why = QStringLiteral("It is from before Excel 97, and that cannot be read here"); return false; } break;
            case 0x2f: why = QStringLiteral("It is locked with a password, and cannot be read here"); return false;
            case 0x22: d1904 = a.u16() == 1; break;
            case 0x3d: a.skip(10); book.shownSheet = a.u16(); break;
            case 0x85: {
                Sheet s;
                s.at = a.u32(), s.hidden = a.u8() & 3, s.kind = a.u8(), s.name = a.string(true);
                if (sheets.size() > 1000) { why = QStringLiteral("There is more in it than can be opened here"); return false; }
                sheets << s;
                break;
            }
            case 0x31: {
                Style s;
                s.size = qBound(1.0, a.u16() / 20.0, 409.0);
                const int how = a.u16(), c = a.u16(), heavy = a.u16();
                a.u16();
                const int under = a.u8();
                a.skip(3);
                s.italic = how & 2, s.strike = how & 8, s.bold = heavy >= 600, s.underline = (under & 3) == 1 ? 1 : (under & 3) == 2 ? 2 : 0;
                s.ink = c < 64 ? quint32(c) + 1 : 0;        // told apart when the palette is known
                s.font = a.string(true).left(80);
                fonts << s;
                break;
            }
            case 0x41e: { const int i = a.u16(); formats.insert(i, a.string(false).left(255)); break; }
            case 0xe0: if (rawXfs.size() < 70000) rawXfs << bytes(a); break;
            case 0x92: { const int n = a.u16(); for (int i = 0; i < n && i < 56 && a.has(4); ++i) { const quint32 c = a.u32(); palette << ((c & 255) << 16 | (c & 0xff00) | (c >> 16 & 255)); } break; }
            case 0xfc: texts_ << a; break;
            case 0x1ae: { Other o; a.u16(); const int k = a.u16(); o.own = k == 0x0401 && a.n == 4; others << o; break; }
            case 0x23: { a.skip(6); if (!others.isEmpty()) others.last().names << a.string(true); break; }
            case 0x17: { const int n = a.u16(); for (int i = 0; i < n && a.has(6); ++i) { Via v; v.book = a.u16(), v.first = a.u16(), v.last = a.u16(); via << v; } break; }
            case 0x18: {
                const int how = a.u16();
                a.u8();
                const int len = a.u8(), k = a.u16();
                a.u16();
                const int on = a.u16();
                a.skip(4);
                Named n;
                n.name = a.chars(len, a.u8() & 1), n.sheet = on, n.hidden = how & 1, n.built = how & 0x20;
                const At body = a.part(k);
                n.tokens = QByteArray(reinterpret_cast<const char *>(body.d), body.n);
                names << n;
                break;
            }
            case 0xd3: lose("Macros. They were not run"); break;
            case 0x12: if (a.u16()) lose("The protection of sheets"); break;
            case 0xd5: lose("Pivot tables: their cells stay as they are"); break;
            }
            return true;
        });
        if (!why.isEmpty()) return why;
        if (!whole || sheets.isEmpty()) return QStringLiteral("The file is damaged");
        texts(texts_);
        return {};
    }

    // ── a sheet ────────────────────────────────────────────────
    struct Waiting { int r, c, xf; Value v; QByteArray tokens, extra; };
    struct Shared { Box box; QByteArray tokens, extra; bool array; };

    void put(SheetData &s, int r, int c, int xf, const Value &v)
    {
        if (r >= MAX_ROWS || c >= MAX_COLS) return;
        const int style = styleAt(xf);
        if (v.kind == Value::Empty && style < 0) return;
        if (++cells > MOST_CELLS || s.count > MOST_CHUNKS) { trouble = QStringLiteral("There is more in it than can be opened here"); return; }
        Value w = v;
        if (d1904 && w.kind == Value::Number && style >= 0 && isDateFormat(book.style(style).format)) w.n += 1462;
        book.putRaw(s, r, c, Content::of(w, style));
    }
    static double rk(quint32 v)
    {
        double d;
        if (v & 2) d = qint32(v) >> 2;
        else { const quint64 b = quint64(v & 0xfffffffcu) << 32; std::memcpy(&d, &b, 8); }
        return v & 1 ? d / 100 : d;
    }

    bool sheet(int at, SheetData &s)
    {
        Meta &m = s.meta;
        QList<Waiting> waiting;
        QHash<quint32, Shared> shared;
        const auto key = [](int r, int c) { return quint32(r) << 8 | quint32(c & 255); };
        bool awaits = false, frozen = false;
        // The letters are counted in the width of a zero, and a few pixels are round them.
        const auto px = [](double chars) { return std::floor(qBound(0.0, chars, 255.0) * 7 + 0.5); };
        m.widths.clear();
        const bool fine = records(sheets[at].at, [&](int id, At a) {
            switch (id) {
            case 0x208: {
                const int r = a.u16();
                a.skip(4);
                const int h = a.u16();
                a.skip(4);
                const quint32 how = a.u32();
                if (r >= MAX_ROWS) break;
                if (!(h & 0x8000) && h) (how & 0x40 ? m.heights : m.grown).insert(r, std::round(qMin(h & 0x7fff, 8180) / 15.0));
                if (how & 0x20) m.hiddenRows.insert(r, Meta::ByHand);
                if (how & 7) lose("Groups of rows and columns");
                if (how & 0x80) if (const int k = styleAt(how >> 16 & 0xfff); k >= 0) m.rowStyles.insert(r, k);
                break;
            }
            case 0x7d: {
                const int c1 = a.u16(), c2 = a.u16(), w = a.u16(), xf = a.u16(), how = a.u16();
                if (how >> 8 & 7) lose("Groups of rows and columns");
                for (int c = c1; c <= qMin(c2, 255); ++c) {
                    if (px(w / 256.0) != m.colWidth) m.widths.insert(c, px(w / 256.0));
                    if (how & 1) m.hiddenCols.insert(c, Meta::ByHand);
                    if (const int k = styleAt(xf); k >= 0) m.colStyles.insert(c, k);
                }
                break;
            }
            case 0x55: m.colWidth = std::ceil((px(a.u16()) + 5) / 8) * 8; break;
            case 0x99: m.colWidth = px(a.u16() / 256.0); break;
            case 0x225: { a.u16(); const int h = a.u16(); if (h > 0) m.rowHeight = std::round(qBound(60, h, 8180) / 15.0); break; }
            case 0x23e: { const int how = a.u16(); m.grid = how & 2; frozen = how & 8; break; }
            case 0x41: if (frozen) { m.freezeCols = qBound(0, int(a.u16()), 255); m.freezeRows = qBound(0, int(a.u16()), 1000); } break;
            case 0xa0: { const int n = a.u16(), d = a.u16(); if (n && d) m.zoom = qBound(0.25, double(n) / d, 4.0); break; }
            case 0xe5: { const int n = a.u16(); for (int i = 0; i < n && a.has(8); ++i) { Box b; b.r1 = a.u16(), b.r2 = a.u16(), b.c1 = a.u16(), b.c2 = a.u16(); if (b.r2 >= b.r1 && b.c2 >= b.c1 && b.c2 < MAX_COLS && (b.rows() > 1 || b.cols() > 1) && m.merges.size() < 100000) m.merges << b; } break; }
            case 0xfd: { const int r = a.u16(), c = a.u16(), xf = a.u16(); put(s, r, c, xf, Value::text(strings.value(int(a.u32())))); break; }
            case 0x204: { const int r = a.u16(), c = a.u16(), xf = a.u16(); put(s, r, c, xf, Value::text(a.string(false))); break; }
            case 0x203: { const int r = a.u16(), c = a.u16(), xf = a.u16(); const double d = a.f64(); if (std::isfinite(d)) put(s, r, c, xf, Value::num(d)); break; }
            case 0x27e: { const int r = a.u16(), c = a.u16(), xf = a.u16(); put(s, r, c, xf, Value::num(rk(a.u32()))); break; }
            case 0xbd: { const int r = a.u16(); int c = a.u16(); while (a.has(8)) { const int xf = a.u16(); put(s, r, c++, xf, Value::num(rk(a.u32()))); } break; }
            case 0x201: { const int r = a.u16(), c = a.u16(); put(s, r, c, a.u16(), {}); break; }
            case 0xbe: { const int r = a.u16(); int c = a.u16(); while (a.has(4)) put(s, r, c++, a.u16(), {}); break; }
            case 0x205: { const int r = a.u16(), c = a.u16(), xf = a.u16(), v = a.u8(); put(s, r, c, xf, a.u8() ? Value::error(errorOf(v).toLatin1().constData()) : Value::boolean(v)); break; }
            case 0x06: {
                Waiting w;
                w.r = a.u16(), w.c = a.u16(), w.xf = a.u16();
                const At was = a.part(8);
                awaits = false;
                if (was.n == 8 && was.d[6] == 0xff && was.d[7] == 0xff) {
                    if (was.d[0] == 0) awaits = true;
                    else if (was.d[0] == 1) w.v = Value::boolean(was.d[2]);
                    else if (was.d[0] == 2) w.v = Value::error(errorOf(was.d[2]).toLatin1().constData());
                    else w.v = Value::text(QString());
                } else { At k = was; const double d = k.f64(); if (std::isfinite(d)) w.v = Value::num(d); }
                a.skip(6);
                const At t = a.part(a.u16());
                w.tokens = QByteArray(reinterpret_cast<const char *>(t.d), t.n);
                if (a.ok()) w.extra = QByteArray(reinterpret_cast<const char *>(a.d) + a.i, a.n - a.i);
                if (waiting.size() < MOST_CELLS && w.r < MAX_ROWS && w.c < MAX_COLS) waiting << w;
                break;
            }
            case 0x207: if (awaits && !waiting.isEmpty()) waiting.last().v = Value::text(a.string(false)); awaits = false; break;
            case 0x4bc: case 0x221: {
                Shared k;
                k.array = id == 0x221;
                k.box.r1 = a.u16(), k.box.r2 = a.u16(), k.box.c1 = a.u8(), k.box.c2 = a.u8();
                a.skip(k.array ? 6 : 2);
                const At t = a.part(a.u16());
                k.tokens = QByteArray(reinterpret_cast<const char *>(t.d), t.n);
                if (a.ok()) k.extra = QByteArray(reinterpret_cast<const char *>(a.d) + a.i, a.n - a.i);
                if (!waiting.isEmpty()) shared.insert(key(waiting.last().r, waiting.last().c), k);
                if (k.array) shared.insert(key(k.box.r1, k.box.c1), k);
                break;
            }
            case 0x1b8: link(a, m); break;
            case 0xa1: a.skip(10); m.across = !(a.u16() & 2); break;
            case 0x81: m.fitWide = a.u16() & 0x100; break;
            case 0x1c: lose("Comments on cells"); break;
            case 0x1b0: lose("Some looks that depend on the value"); break;
            case 0x1be: lose("What may be typed into cells"); break;
            case 0x9d: m.filter.on = true; break;
            case 0x9e: lose("Some filters: what they hide stays hidden"); break;
            case 0x12: if (a.u16()) lose("The protection of sheets"); break;
            case 0x5d: { a.skip(4); const int kind = a.u16(); if (kind == 8) lose("Pictures"); else if (kind != 0x19 && kind != 5 && kind != 0x14) lose("Drawn shapes and text boxes"); break; }
            case 0x862: { a.skip(16); const int c = int(a.u32() & 127); if (c >= 8 && c < 64) m.tab = color(c); break; }
            }
            return trouble.isEmpty();
        });
        if (!trouble.isEmpty()) return true;
        QList<Box> filled;
        for (const Waiting &w : std::as_const(waiting)) {
            QString f;
            const Shared *from = nullptr;
            if (w.tokens.size() == 5 && uchar(w.tokens[0]) == 0x01) {
                At t(w.tokens);
                t.skip(1);
                const int r = t.u16(), c = t.u16();
                const auto i = shared.constFind(key(r, c));
                if (i != shared.constEnd()) { from = &*i; f = formula(i->tokens, i->extra, w.r, w.c, !i->array); }
            } else f = formula(w.tokens, w.extra, w.r, w.c);
            const int style = styleAt(w.xf);
            if (f == QLatin1String("TRUE()") || f == QLatin1String("FALSE()") || f == QLatin1String("TRUE") || f == QLatin1String("FALSE")) { put(s, w.r, w.c, w.xf, Value::boolean(f.startsWith(u'T'))); continue; }
            if (from && from->array && !(w.r == from->box.r1 && w.c == from->box.c1)) { if (style >= 0) book.putRaw(s, w.r, w.c, Content::of({}, style)); continue; }
            if (f.isEmpty()) { lose("Formulas that are not understood: their last values stay"); put(s, w.r, w.c, w.xf, w.v); continue; }
            if (++cells > MOST_CELLS || s.count > MOST_CHUNKS) { trouble = QStringLiteral("There is more in it than can be opened here"); return true; }
            Content y = Content::formula(f, style);
            y.implicit = !(from && from->array);
            if (from && from->array) y.fixedRows = from->box.rows(), y.fixedCols = from->box.cols();
            y.last = std::make_shared<Value>(w.v);
            book.putRaw(s, w.r, w.c, y);
            if (const Cell *z = s.at(w.r, w.c); z && z->f && !z->f->t->ast) {
                lose("Formulas that are not understood: their last values stay");
                book.putRaw(s, w.r, w.c, Content::of(w.v, style));
            }
        }
        return fine;
    }

    static void link(At a, Meta &m)
    {
        const int r1 = a.u16();
        a.u16();
        const int c1 = a.u16();
        a.u16();
        a.skip(20);
        const quint32 how = a.u32();
        const auto words = [&] { const quint32 n = a.u32(); return n < 40000 ? a.chars(int(n), true).remove(QChar(u'\0')) : QString(); };
        if (how & 0x10) words();
        if (how & 0x80) words();
        QString to;
        if (how & 0x01) {
            if (how & 0x100) to = words();
            else {
                const At kind = a.part(16);
                if (kind.n == 16 && kind.d[0] == 0xe0) { const quint32 n = a.u32(); if (n < 80000) { to = a.chars(int(n / 2), true); to.truncate(qMax(0, to.indexOf(QChar(u'\0')) < 0 ? int(to.size()) : int(to.indexOf(QChar(u'\0'))))); } }
                else if (kind.n == 16) { a.u16(); const quint32 n = a.u32(); if (n < 40000) to = a.chars(int(n), false).remove(QChar(u'\0')); }
            }
        }
        if (to.isEmpty() && (how & 0x08)) { const QString in = words(); if (!in.isEmpty()) to = u'#' + in; }
        if (!to.isEmpty() && a.ok() && r1 < MAX_ROWS && c1 < MAX_COLS && m.links.size() < 100000) m.links.insert(quint64(r1) << 14 | quint64(c1), to.left(2000));
    }

    QString read()
    {
        if (const QString why = globals(); !why.isEmpty()) return why;
        looks();
        for (const Sheet &o : std::as_const(sheets)) {
            const SheetP s = book.addRaw(book.badSheetName(o.name).isEmpty() ? o.name : book.freeSheetName(QStringLiteral("Sheet")));
            s->meta.hidden = o.hidden;
        }
        for (const Named &n : std::as_const(names)) {
            const int on = n.sheet > 0 && n.sheet <= sheets.size() ? book.sheets[size_t(n.sheet - 1)]->id : 0;
            const QString f = formula(n.tokens, {}, 0, 0);
            if (n.built) {
                const int what = n.name.isEmpty() ? 0 : n.name[0].unicode();
                const QString last = f.section(u'!', -1).remove(u'$');
                if (what == 7 && on && last.section(u':', 0, 0) == QLatin1String("1")) book.byId(on)->meta.repeatRows = qBound(0, last.section(u':', 1).toInt(), 100);
                else if (what == 6) lose("The part of a sheet set aside for printing");
                else if (what == 13 && on) book.byId(on)->meta.filter.box = boxesOf(last).value(0);
                continue;
            }
            if (f.isEmpty() || n.name.startsWith(QLatin1String("_xl"))) continue;
            const QString k = QString::number(on) + u' ' + n.name.toUpper();
            book.names.insert(k, {f, on, n.hidden});
            book.nameText.insert(k, n.name);
        }
        for (int i = 0; i < sheets.size(); ++i) {
            if (sheets[i].kind) { lose("Sheets that are nothing but a chart, a macro or a dialogue"); continue; }
            SheetData &s = *book.sheets[size_t(i)];
            if (!sheet(i, s)) return QStringLiteral("The file is damaged");
            if (!trouble.isEmpty()) return trouble;
            if (s.meta.filter.box.rows() < 2) s.meta.filter = {};
        }
        // Those that are no sheets here were only needed while the others were counted.
        for (int i = int(sheets.size()) - 1; i >= 0; --i)
            if (sheets[i].kind && book.sheets.size() > 1) { book.sheets[size_t(i)]->meta.hidden = true; if (book.shownSheet == i) book.shownSheet = 0; }
        if (d1904) lose("Days counted from 1904 are counted from 1900, and say the same");
        if (std::all_of(book.sheets.begin(), book.sheets.end(), [](const SheetP &s) { return s->meta.hidden; })) book.sheets[0]->meta.hidden = false;
        return {};
    }
};

} // namespace

QString readXls(const QString &path, SheetCore &book, QStringList *losses)
{
    book.clear();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return f.errorString();
    if (f.size() > (400 << 20)) return QStringLiteral("The file is too large to open here");
    QString why;
    const QByteArray file = f.readAll();
    Reader r{book, losses, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, false, 0, {}};
    // A new book with a password is put into one of these too.
    r.all = oleStream(file, {QStringLiteral("EncryptedPackage")}, &why);
    if (why.isEmpty()) return QStringLiteral("It is locked with a password, and cannot be read here");
    r.all = oleStream(file, {QStringLiteral("Workbook")}, &why);
    if (!why.isEmpty() && !oleStream(file, {QStringLiteral("Book")}, &why).isEmpty()) why = QStringLiteral("It is from before Excel 97, and that cannot be read here");
    if (why.isEmpty()) why = r.read();
    if (!why.isEmpty()) {
        book.clear();
        return why;
    }
    book.changedAll();
    book.recalc();
    return {};
}
