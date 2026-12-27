#include "SheetXlsx.h"

#include "Zip.h"

#include <QRegularExpression>
#include <QXmlStreamReader>

#include <cmath>

static constexpr qint64 MOST_CELLS = 5000000;
static constexpr qint64 MOST_CHUNKS = 200000;           // about half a gigabyte
static constexpr int MOST_SHEETS = 1000, MOST_STYLES = 70000;

const QMap<int, QString> &knownFormats()
{
    static const QMap<int, QString> all{
        {1, "0"}, {2, "0.00"}, {3, "#,##0"}, {4, "#,##0.00"},
        {5, "\"$\"#,##0_);(\"$\"#,##0)"}, {6, "\"$\"#,##0_);[Red](\"$\"#,##0)"}, {7, "\"$\"#,##0.00_);(\"$\"#,##0.00)"}, {8, "\"$\"#,##0.00_);[Red](\"$\"#,##0.00)"},
        {9, "0%"}, {10, "0.00%"}, {11, "0.00E+00"}, {12, "# ?/?"}, {13, "# ?\?/??"}, {14, "m/d/yyyy"}, {15, "d-mmm-yy"}, {16, "d-mmm"}, {17, "mmm-yy"},
        {18, "h:mm AM/PM"}, {19, "h:mm:ss AM/PM"}, {20, "h:mm"}, {21, "h:mm:ss"}, {22, "m/d/yyyy h:mm"},
        {37, "#,##0_);(#,##0)"}, {38, "#,##0_);[Red](#,##0)"}, {39, "#,##0.00_);(#,##0.00)"}, {40, "#,##0.00_);[Red](#,##0.00)"},
        {41, "_(* #,##0_);_(* (#,##0);_(* \"-\"_);_(@_)"}, {42, "_(\"$\"* #,##0_);_(\"$\"* (#,##0);_(\"$\"* \"-\"_);_(@_)"},
        {43, "_(* #,##0.00_);_(* (#,##0.00);_(* \"-\"?\?_);_(@_)"}, {44, "_(\"$\"* #,##0.00_);_(\"$\"* (#,##0.00);_(\"$\"* \"-\"?\?_);_(@_)"},
        {45, "mm:ss"}, {46, "[h]:mm:ss"}, {47, "mm:ss.0"}, {48, "##0.0E+0"}, {49, "@"}};
    return all;
}

namespace {

struct Xml : QXmlStreamReader
{
    explicit Xml(const QByteArray &b) : QXmlStreamReader(b) {}
    /** The next beginning or end of an element. False at the end, or if there are entities of its own. */
    bool go()
    {
        while (!atEnd())
            switch (readNext()) {
            case StartElement: case EndElement: return true;
            case DTD: raiseError(QStringLiteral("No")); return false;
            default: break;
            }
        return false;
    }
    bool in(const char *n) const { return isStartElement() && name() == QLatin1String(n); }
    bool out(const char *n) const { return isEndElement() && name() == QLatin1String(n); }
    QString get(const char *n) const { return attributes().value(QLatin1String(n)).toString(); }
    bool on(const char *n, bool if_ = false) const
    {
        const auto v = attributes().value(QLatin1String(n));
        return v.isEmpty() ? if_ : v == QLatin1String("1") || v == QLatin1String("true") || v == QLatin1String("on");
    }
    int whole(const char *n, int if_ = 0) const { bool ok; const int v = attributes().value(QLatin1String(n)).toInt(&ok); return ok ? v : if_; }
    double num(const char *n, double if_ = 0) const { bool ok; const double v = attributes().value(QLatin1String(n)).toDouble(&ok); return ok && std::isfinite(v) ? v : if_; }
    QString rel() const { return attributes().value(QLatin1String("http://schemas.openxmlformats.org/officeDocument/2006/relationships"), QLatin1String("id")).toString(); }
    QString words() { return readElementText(SkipChildElements); }
};

/** "_x000D_" stands for a character XML has no place for. */
QString plain(QString s)
{
    for (int i = int(s.indexOf(QLatin1String("_x"))); i >= 0; i = int(s.indexOf(QLatin1String("_x"), i + 1)))
        if (i + 6 < s.size() && s[i + 6] == u'_') {
            bool ok = false;
            const ushort c = s.mid(i + 2, 4).toUShort(&ok, 16);
            if (ok) s.replace(i, 7, QChar(c));
        }
    return s.left(32767);
}

struct Table { QString sheet; Box box; int heads = 1, totals = 0; QStringList columns; };

struct Reader
{
    SheetCore &book;
    QStringList *losses;
    Zip zip;
    QList<quint32> theme;
    QStringList strings;
    std::vector<int> xfs;                   // style ids of the book
    QList<Style> looks;                     // of conditional formats
    QHash<QString, Table> tables;           // by name in small letters
    bool dynamic = false, d1904 = false;
    qint64 cells = 0, chunks = 0;
    QString trouble;
    bool linked = false;

    void lose(const QString &what) { if (!losses->contains(what)) *losses << what; }

    static quint32 tinted(quint32 c, double t)
    {
        const auto one = [t](int v) { return qBound(0, int(std::lround(t < 0 ? v * (1 + t) : v + (255 - v) * t)), 255); };
        return 0xff000000u | quint32(one(c >> 16 & 255)) << 16 | quint32(one(c >> 8 & 255)) << 8 | quint32(one(c & 255));
    }
    quint32 color(const Xml &x) const
    {
        bool ok = false;
        const double tint = qBound(-1.0, x.num("tint"), 1.0);
        if (const QString rgb = x.get("rgb"); !rgb.isEmpty()) {
            const quint32 v = rgb.right(6).toUInt(&ok, 16);
            return ok ? tinted(v, tint) : 0;
        }
        const int t = x.whole("theme", -1);
        if (t >= 0) {
            if (t == 1 && !tint) return 0;                  // the ink of the page
            return t < theme.size() ? tinted(theme[t], tint) : 0;
        }
        static const quint32 old[] = {0, 0xffffff, 0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0xff00ff, 0x00ffff, 0, 0xffffff, 0xff0000, 0x00ff00, 0x0000ff, 0xffff00, 0xff00ff, 0x00ffff,
            0x800000, 0x008000, 0x000080, 0x808000, 0x800080, 0x008080, 0xc0c0c0, 0x808080, 0x9999ff, 0x993366, 0xffffcc, 0xccffff, 0x660066, 0xff8080, 0x0066cc, 0xccccff,
            0x000080, 0xff00ff, 0xffff00, 0x00ffff, 0x800080, 0x800000, 0x008080, 0x0000ff, 0x00ccff, 0xccffff, 0xccffcc, 0xffff99, 0x99ccff, 0xff99cc, 0xcc99ff, 0xffcc99,
            0x3366ff, 0x33cccc, 0x99cc00, 0xffcc00, 0xff9900, 0xff6600, 0x666699, 0x969696, 0x003366, 0x339966, 0x003300, 0x333300, 0x993300, 0x993366, 0x333399, 0x333333};
        const int i = x.whole("indexed", -1);
        return i >= 0 && i < 64 ? 0xff000000u | old[i] : 0;
    }

    void readTheme(const QByteArray &b)
    {
        Xml x(b);
        QHash<QString, quint32> by;
        QString now;
        static const QStringList order{"lt1", "dk1", "lt2", "dk2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};
        while (x.go()) {
            if (x.out("clrScheme")) break;
            if (!x.isStartElement()) continue;
            if (order.contains(x.name().toString())) now = x.name().toString();
            else if (x.in("srgbClr") && !now.isEmpty()) by.insert(now, x.get("val").toUInt(nullptr, 16));
            else if (x.in("sysClr") && !now.isEmpty()) by.insert(now, x.get("lastClr").toUInt(nullptr, 16));
        }
        static const quint32 usual[] = {0xffffff, 0, 0xe7e6e6, 0x44546a, 0x4472c4, 0xed7d31, 0xa5a5a5, 0xffc000, 0x5b9bd5, 0x70ad47, 0x0563c1, 0x954f72};
        for (int i = 0; i < 12; ++i) theme << by.value(order[i], usual[i]);
    }

    static Edge::Kind edgeKind(const QString &s)
    {
        if (s == QLatin1String("thin")) return Edge::Thin;
        if (s.startsWith(QLatin1String("medium"))) return s.contains(QLatin1String("ash")) ? Edge::Dashed : Edge::Medium;
        if (s == QLatin1String("thick")) return Edge::Thick;
        if (s == QLatin1String("double")) return Edge::Double;
        if (s == QLatin1String("hair")) return Edge::Hair;
        if (s == QLatin1String("dotted")) return Edge::Dotted;
        return s.isEmpty() || s == QLatin1String("none") ? Edge::None : Edge::Dashed;
    }

    void font(Xml &x, Style *s)
    {
        while (x.go() && !x.out("font")) {
            if (!x.isStartElement()) continue;
            if (x.in("b")) s->bold = x.on("val", true);
            else if (x.in("i")) s->italic = x.on("val", true);
            else if (x.in("strike")) s->strike = x.on("val", true);
            else if (x.in("u")) s->underline = x.get("val") == QLatin1String("none") ? 0 : x.get("val").startsWith(QLatin1String("double")) ? 2 : 1;
            else if (x.in("sz")) s->size = qBound(1.0, x.num("val", 11), 409.0);
            else if (x.in("name")) s->font = x.get("val").left(80);
            else if (x.in("color")) s->ink = color(x);
        }
    }
    quint32 fill(Xml &x, bool dxf)
    {
        quint32 fg = 0, bg = 0;
        QString kind;
        while (x.go() && !x.out("fill")) {
            if (x.in("patternFill")) kind = x.get("patternType");
            else if (x.in("fgColor")) fg = color(x);
            else if (x.in("bgColor")) bg = color(x);
            else if (x.in("gradientFill")) { kind = QStringLiteral("solid"); lose(QStringLiteral("Fills that run from one colour to another")); }
            else if (x.in("color") && !fg) fg = color(x);
        }
        if (dxf) return bg ? bg : fg;
        if (kind.isEmpty() || kind == QLatin1String("none") || kind == QLatin1String("gray125")) return 0;
        if (kind != QLatin1String("solid")) lose(QStringLiteral("Hatched fills"));
        return fg ? fg : kind == QLatin1String("solid") ? 0xff000000u : 0;
    }
    void border(Xml &x, Style *s)
    {
        Edge *now = nullptr;
        while (x.go() && !x.out("border")) {
            if (!x.isStartElement()) continue;
            if (x.in("left") || x.in("start")) now = &s->left;
            else if (x.in("right") || x.in("end")) now = &s->right;
            else if (x.in("top")) now = &s->top;
            else if (x.in("bottom")) now = &s->bottom;
            else if (x.in("color")) { if (now) now->color = color(x); continue; }
            else { if (x.in("diagonal") && !x.get("style").isEmpty()) lose(QStringLiteral("Diagonal lines")); now = nullptr; continue; }
            now->kind = edgeKind(x.get("style"));
        }
    }
    static void align(const Xml &x, Style *s)
    {
        const QString h = x.get("horizontal"), v = x.get("vertical");
        s->h = h == QLatin1String("left") ? Style::Left : h.startsWith(QLatin1String("center")) ? (h.size() > 6 ? Style::Across : Style::Center) : h == QLatin1String("right") ? Style::Right
            : h == QLatin1String("fill") ? Style::Fill : h == QLatin1String("justify") || h == QLatin1String("distributed") ? Style::Justify : Style::General;
        s->v = v == QLatin1String("top") ? Style::Top : v == QLatin1String("center") || v == QLatin1String("justify") || v == QLatin1String("distributed") ? Style::Middle : Style::Bottom;
        s->wrap = x.on("wrapText");
        s->indent = quint8(qBound(0, x.whole("indent"), 50));
        const int t = x.whole("textRotation");
        s->turn = qint16(t == 255 ? 255 : t > 90 && t <= 180 ? 90 - t : qBound(0, t, 90));
    }

    void readStyles(const QByteArray &b)
    {
        Xml x(b);
        QHash<int, QString> formats;
        QList<Style> fonts, borders;
        QList<quint32> fills;
        QString part;
        const auto format = [&](int id) { return formats.contains(id) ? formats[id] : knownFormats().value(id); };
        while (x.go()) {
            if (!x.isStartElement()) continue;
            if (x.in("fonts") || x.in("fills") || x.in("borders") || x.in("cellXfs") || x.in("cellStyleXfs") || x.in("dxfs") || x.in("numFmts")) { part = x.name().toString(); continue; }
            if (x.in("numFmt") && part == QLatin1String("numFmts")) {
                const QString f = x.get("formatCode").left(255);
                formats.insert(x.whole("numFmtId"), f.compare(QLatin1String("general"), Qt::CaseInsensitive) ? f : QString());
            } else if (x.in("font") && part == QLatin1String("fonts") && fonts.size() < MOST_STYLES) {
                Style s;
                font(x, &s);
                fonts << s;
            } else if (x.in("fill") && part == QLatin1String("fills") && fills.size() < MOST_STYLES) {
                fills << fill(x, false);
            } else if (x.in("border") && part == QLatin1String("borders") && borders.size() < MOST_STYLES) {
                Style s;
                border(x, &s);
                borders << s;
            } else if (x.in("xf") && part == QLatin1String("cellXfs") && int(xfs.size()) < MOST_STYLES) {
                Style s = fonts.value(x.whole("fontId"));
                if (!fonts.isEmpty()) {
                    // What the whole book is written in needs not be said each time.
                    if (s.font == fonts[0].font) s.font.clear();
                    if (s.size == fonts[0].size) s.size = 0;
                }
                s.format = format(x.whole("numFmtId"));
                s.fill = fills.value(x.whole("fillId"));
                const Style e = borders.value(x.whole("borderId"));
                s.left = e.left, s.right = e.right, s.top = e.top, s.bottom = e.bottom;
                while (x.go() && !x.out("xf"))
                    if (x.in("alignment")) align(x, &s);
                xfs.push_back(book.styleId(s));
            } else if (x.in("dxf") && part == QLatin1String("dxfs") && looks.size() < MOST_STYLES) {
                Style s;
                while (x.go() && !x.out("dxf")) {
                    if (x.in("font")) font(x, &s);
                    else if (x.in("fill")) s.fill = fill(x, true);
                    else if (x.in("border")) border(x, &s);
                    else if (x.in("numFmt")) s.format = x.get("formatCode").left(255);
                }
                looks << s;
            }
        }
        if (!fonts.isEmpty()) {
            book.font = fonts[0].font.isEmpty() ? book.font : fonts[0].font;
            book.size = fonts[0].size > 0 ? fonts[0].size : 11;
        }
    }

    QString text(Xml &x, const char *end)
    {
        // The runs of it one after the other; how it is spoken is left out.
        QString all, look, first;
        int runs = 0;
        bool differ = false;
        while (x.go() && !x.out(end)) {
            if (x.in("t")) all += x.words();
            else if (x.in("rPh")) x.skipCurrentElement();
            else if (x.in("r")) { ++runs; look.clear(); }
            else if (x.in("rPr")) {
                while (x.go() && !x.out("rPr"))
                    if (x.isStartElement() && (x.in("b") || x.in("i") || x.in("u") || x.in("strike") || x.in("color") || x.in("vertAlign")))
                        look += x.name().toString() + x.get("val") + x.get("rgb") + x.get("theme");
            } else continue;
            if (runs == 1) first = look;
            else if (runs > 1 && look != first) differ = true;
        }
        if (differ) lose(QStringLiteral("Different looks within one cell"));
        return plain(all);
    }

    void readStrings(const QByteArray &b)
    {
        Xml x(b);
        while (x.go())
            if (x.in("si") && strings.size() < MOST_CELLS) strings << text(x, "si");
    }

    void readTable(const QByteArray &b, const QString &sheet)
    {
        Xml x(b);
        Table t;
        t.sheet = sheet;
        QString name;
        while (x.go()) {
            if (x.in("table")) {
                name = x.get("displayName").toLower();
                t.box = boxesOf(x.get("ref")).value(0);
                t.heads = x.whole("headerRowCount", 1), t.totals = x.whole("totalsRowCount");
            } else if (x.in("tableColumn") && t.columns.size() < MAX_COLS) {
                t.columns << plain(x.get("name")).toLower();
            }
        }
        if (!name.isEmpty()) tables.insert(name, t);
        lose(QStringLiteral("Tables: their cells stay, as plain ones"));
    }

    /** Table[Column] as the cells it means. False if that cannot be told. */
    bool untable(QString *f, const QString &sheet, int r, int c) const
    {
        if (tables.isEmpty() && !f->contains(u'[')) return true;
        QString out;
        const QString &s = *f;
        for (int i = 0; i < s.size();) {
            if (s[i] == u'"' || s[i] == u'\'') {
                int e = int(s.indexOf(s[i], i + 1));
                if (e < 0) e = int(s.size()) - 1;
                out += s.mid(i, e + 1 - i);
                i = e + 1;
                continue;
            }
            const auto part = [&](int k) { return k < s.size() && (s[k].isLetterOrNumber() || s[k] == u'_' || s[k] == u'.' || s[k] == u'\\'); };
            int e = i;
            while (part(e)) ++e;
            const Table *t = nullptr;
            if (e > i) {
                const auto k = tables.constFind(s.mid(i, e - i).toLower());
                if (k == tables.constEnd() || (e < s.size() && (s[e] == u'(' || s[e] == u'!'))) {
                    if (e < s.size() && s[e] == u'[') return false;
                    out += s.mid(i, e - i);
                    i = e;
                    continue;
                }
                t = &*k;
            } else if (s[i] == u'[') {
                for (const Table &k : tables)
                    if (k.sheet == sheet && k.box.has(r, c)) t = &k;
                if (!t) return false;
            } else {
                out += s[i++];
                continue;
            }
            QStringList items;
            bool here = false, span = false;
            if (e < s.size() && s[e] == u'[') {
                int depth = 0, k = e;
                QString now;
                for (; k < s.size(); ++k) {
                    if (s[k] == u'\'' && k + 1 < s.size()) { now += s[++k]; continue; }
                    if (s[k] == u'[') { ++depth; continue; }
                    if (s[k] == u']') { if (!now.trimmed().isEmpty()) items << now.trimmed().toLower(); now.clear(); if (!--depth) break; continue; }
                    if (s[k] == u'@' && depth == 1) { here = true; continue; }
                    if (depth == 1 && s[k] == u',') continue;
                    if (depth == 1 && s[k] == u':') { span = true; continue; }
                    now += s[k];
                }
                if (depth) return false;
                e = k + 1;
            }
            bool heads = false, data = false, totals = false;
            int c1 = -1, c2 = -1;
            for (const QString &it : items) {
                if (it == QLatin1String("#all")) heads = data = totals = true;
                else if (it == QLatin1String("#data")) data = true;
                else if (it == QLatin1String("#headers")) heads = true;
                else if (it == QLatin1String("#totals")) totals = true;
                else if (it == QLatin1String("#this row")) here = true;
                else {
                    const int k = int(t->columns.indexOf(it));
                    if (k < 0) return false;
                    if (c1 < 0) c1 = k;
                    c2 = k;
                }
            }
            Q_UNUSED(span);
            if (c1 < 0) { c1 = 0; c2 = t->box.cols() - 1; }
            if (!heads && !totals) data = true;
            const int top = t->box.r1 + t->heads, end = t->box.r2 - t->totals;
            Ref q;
            q.r1 = here ? r : heads ? t->box.r1 : data ? top : end + 1;
            q.r2 = here ? r : totals ? t->box.r2 : data ? end : top - 1;
            q.c1 = t->box.c1 + qMin(c1, c2), q.c2 = t->box.c1 + qMax(c1, c2);
            q.ar1 = q.ar2 = !here;
            q.ac1 = q.ac2 = true;
            if (q.r1 > q.r2 || q.c2 >= MAX_COLS) return false;
            q.block = q.r1 != q.r2 || q.c1 != q.c2;
            if (t->sheet != sheet) q.sheet = t->sheet;
            out += refText(q);
            i = e;
        }
        *f = out;
        return true;
    }

    /** A formula as it is written here, or nothing if it cannot be. */
    QString formula(QString f, const QString &sheet, int r, int c)
    {
        static const QRegularExpression other(QStringLiteral("\\[\\d+\\]"));
        if (f.contains(other)) {
            lose(QStringLiteral("Links to other files: the numbers they gave stay"));
            linked = true;
            return {};
        }
        if (f.size() > 32768) return {};
        if (f.contains(QLatin1String("_xl"))) {
            static const QRegularExpression anchor(QStringLiteral("_xlfn\\.ANCHORARRAY\\(([^()]*)\\)")), single(QStringLiteral("_xlfn\\.SINGLE\\(([^()]*)\\)"));
            f.replace(anchor, QStringLiteral("\\1#"));
            f.replace(single, QStringLiteral("\\1"));
            f.remove(QLatin1String("_xlpm."));
            static const QRegularExpression mark(QStringLiteral("_xlfn\\.(?:_xlws\\.)?([A-Za-z0-9.]+)"));
            QString out;
            int from = 0;
            for (auto i = mark.globalMatch(f); i.hasNext();) {
                const auto m = i.next();
                out += QStringView(f).mid(from, m.capturedStart() - from);
                out += knownFunction(m.captured(1).toUpper()) ? m.captured(1) : m.captured(0);
                from = int(m.capturedEnd());
            }
            f = out + f.mid(from);
        }
        if (!untable(&f, sheet, r, c)) return {};
        return f;
    }

    static double px(double chars) { return std::floor(qBound(0.0, chars, 255.0) * 7 + 0.5); }

    void rule(Xml &x, const QList<Box> &where, Meta *m)
    {
        static const QHash<QString, Rule::Kind> kinds{{"cellIs", Rule::Compare}, {"containsText", Rule::Contains}, {"notContainsText", Rule::NotContains}, {"beginsWith", Rule::Begins}, {"endsWith", Rule::Ends},
            {"containsBlanks", Rule::Blank}, {"notContainsBlanks", Rule::NotBlank}, {"containsErrors", Rule::Errors}, {"notContainsErrors", Rule::NoErrors}, {"top10", Rule::Top}, {"aboveAverage", Rule::Average},
            {"duplicateValues", Rule::Twice}, {"uniqueValues", Rule::Once}, {"expression", Rule::Formula}, {"colorScale", Rule::Scale}, {"dataBar", Rule::Bar}};
        Rule r;
        r.where = where;
        const QString type = x.get("type"), words = x.get("text");
        const bool known = kinds.contains(type);
        r.kind = kinds.value(type);
        if (r.kind == Rule::Compare) r.op = x.get("operator");
        r.rank = x.whole("rank", 10);
        r.percent = x.on("percent"), r.bottom = x.on("bottom"), r.stop = x.on("stopIfTrue");
        if (r.kind == Rule::Average) r.bottom = !x.on("aboveAverage", true);
        r.look = looks.value(x.whole("dxfId", -1));
        const int order = x.whole("priority");
        int colors = 0;
        while (x.go() && !x.out("cfRule")) {
            if (x.in("formula") && r.a.size() < 3) r.a << formula(x.words(), m->name, 0, 0);
            else if (x.in("cfvo") && r.stops.size() < 3) r.stops << Rule::Stop{x.get("type"), x.get("val"), 0};
            else if (x.in("color")) { if (r.kind == Rule::Bar) r.stops << Rule::Stop{QStringLiteral("color"), {}, color(x)}; else if (colors < r.stops.size()) r.stops[colors++].color = color(x); }
        }
        if (r.kind == Rule::Contains || r.kind == Rule::NotContains || r.kind == Rule::Begins || r.kind == Rule::Ends) r.a = {words};
        if (!known || where.isEmpty()) { lose(QStringLiteral("Some looks that depend on the value")); return; }
        order_ << order;
        const int at = int(std::upper_bound(order_.begin(), order_.end() - 1, order) - order_.begin());
        order_.removeLast();
        order_.insert(at, order);
        m->rules.insert(at, r);
    }
    QList<int> order_;

    void readSheet(const QByteArray &b, SheetData &s, const QHash<QString, Rel> &rels)
    {
        Xml x(b);
        Meta &m = s.meta;
        order_.clear();
        int row = -1, col = -1;
        QHash<int, QPair<QString, QPair<int, int>>> shared;
        QString type, value, f, fType;
        int xf = 0, fSi = -1;
        bool hasValue = false, hasF = false, cm = false;
        Box fBox;
        QList<Box> filled;                  // by array formulas, whose cells need not be read
        static const QMap<int, QString> none;
        while (x.go()) {
            if (x.isEndElement()) {
                if (x.name() != QLatin1String("c") || row < 0 || col < 0) continue;
                const int style = xf > 0 && xf < int(xfs.size()) ? xfs[size_t(xf)] : -1;
                Content y;
                Value v;
                if (hasValue || type == QLatin1String("inlineStr")) {
                    if (type == QLatin1String("s")) v = Value::text(strings.value(value.toInt()));
                    else if (type == QLatin1String("str") || type == QLatin1String("inlineStr")) v = Value::text(plain(value));
                    else if (type == QLatin1String("b")) v = Value::boolean(value.toInt() != 0);
                    else if (type == QLatin1String("e")) v = Value::error(value.toLatin1().constData());
                    else if (type == QLatin1String("d")) v = understand(value.left(40).replace(u'T', u' '));
                    else { bool ok; const double n = value.toDouble(&ok); if (ok && std::isfinite(n)) v = Value::num(n); else if (!value.isEmpty()) v = Value::text(value); }
                    if (d1904 && v.kind == Value::Number && style >= 0 && isDateFormat(book.style(style).format)) v.n += 1462;
                }
                if (hasF && fSi >= 0) {
                    if (!f.isEmpty()) shared.insert(fSi, {f, {row, col}});
                    else if (const auto i = shared.constFind(fSi); i != shared.constEnd()) f = SheetCore::carried(i->first, row - i->second.first, col - i->second.second);
                }
                linked = false;
                if (hasF && !f.isEmpty()) f = formula(f, m.name, row, col);
                if (!hasF)
                    for (const Box &k : filled) if (k.has(row, col)) v = {};
                if (!hasF && v.kind == Value::Empty && style < 0) continue;
                if (++cells > MOST_CELLS || chunks > MOST_CHUNKS) { trouble = QStringLiteral("There is more in it than can be opened here"); return; }
                if (hasF && !f.isEmpty() && fType != QLatin1String("dataTable")) {
                    if (fType == QLatin1String("array") && (fBox.rows() > 1 || fBox.cols() > 1)) {
                        filled.erase(std::remove_if(filled.begin(), filled.end(), [row](const Box &k) { return k.r2 < row; }), filled.end());
                        if (filled.size() < 1000) filled << fBox;
                    }
                    const bool array = fType == QLatin1String("array") && !(cm && dynamic);
                    const int rows = array ? qMin(fBox.rows(), MAX_ROWS - row) : 0, wide = array ? qMin(fBox.cols(), MAX_COLS - col) : 0;
                    Content y = Content::formula(f, style);
                    y.implicit = fType != QLatin1String("array");
                    y.fixedRows = qint64(rows) * wide > 200000 ? 1 : rows, y.fixedCols = qint64(rows) * wide > 200000 ? 1 : wide;
                    y.last = std::make_shared<Value>(v);
                    const qint64 was = s.count;
                    book.putRaw(s, row, col, y);
                    chunks += s.count - was;
                    // What no program could read here must not be written for others either.
                    if (const Cell *z = s.at(row, col); z && z->f && !z->f->t->ast) {
                        lose(QStringLiteral("Formulas that are not understood: their last values stay"));
                        book.putRaw(s, row, col, Content::of(v, style));
                    }
                    continue;
                }
                if (hasF && !linked) lose(QStringLiteral("Formulas that are not understood: their last values stay"));
                const qint64 was = s.count;
                book.putRaw(s, row, col, Content::of(v, style));
                chunks += s.count - was;
                continue;
            }
            const QStringView n = x.name();
            if (n == QLatin1String("c")) {
                const QString ref = x.get("r");
                if (ref.isEmpty()) ++col;
                else {
                    int i = 0, k = 0, rr = 0;
                    for (; i < ref.size() && ref[i] >= u'A' && ref[i] <= u'Z' && k < 100000; ++i) k = k * 26 + ref[i].unicode() - 'A' + 1;
                    for (; i < ref.size() && ref[i].isDigit() && rr < 100000000; ++i) rr = rr * 10 + ref[i].digitValue();
                    col = k - 1, row = rr - 1;
                }
                if (row < 0 || row >= MAX_ROWS || col < 0 || col >= MAX_COLS) { trouble = QStringLiteral("The file is damaged"); return; }
                type = x.get("t");
                xf = x.whole("s");
                cm = x.whole("cm") > 0;
                value.clear(); f.clear(); fType.clear();
                fSi = -1;
                hasValue = hasF = false;
            } else if (n == QLatin1String("v")) {
                value = x.words();
                hasValue = true;
            } else if (n == QLatin1String("is")) {
                value = text(x, "is");
            } else if (n == QLatin1String("f")) {
                hasF = true;
                fType = x.get("t");
                if (fType == QLatin1String("shared")) fSi = x.whole("si", -1);
                fBox = boxesOf(x.get("ref")).value(0, Box{row, col, row, col});
                f = x.words().trimmed();
                if (f.startsWith(u'=')) f.remove(0, 1);
            } else if (n == QLatin1String("row")) {
                row = x.whole("r", row + 2) - 1;
                col = -1;
                if (row < 0 || row >= MAX_ROWS) { trouble = QStringLiteral("The file is damaged"); return; }
                if (const double h = x.num("ht", -1); h >= 0) (x.on("customHeight") ? m.heights : m.grown).insert(row, std::round(qMin(h, 409.0) * 4 / 3));
                if (x.on("hidden")) m.hiddenRows.insert(row, Meta::ByHand);
                if (x.on("customFormat")) if (const int k = x.whole("s"); k > 0 && k < int(xfs.size())) m.rowStyles.insert(row, xfs[size_t(k)]);
                if (x.whole("outlineLevel")) lose(QStringLiteral("Groups of rows and columns"));
            } else if (n == QLatin1String("sheetFormatPr")) {
                if (x.num("defaultRowHeight") > 0) m.rowHeight = std::round(qBound(4.0, x.num("defaultRowHeight"), 409.0) * 4 / 3);
                if (x.num("defaultColWidth") > 0) m.colWidth = px(x.num("defaultColWidth"));
            } else if (n == QLatin1String("col")) {
                const int a = qBound(1, x.whole("min", 1), MAX_COLS), e = qBound(a, x.whole("max", a), MAX_COLS);
                const int k = x.whole("style");
                const double w = px(x.num("width", 9.14));
                if (x.whole("outlineLevel")) lose(QStringLiteral("Groups of rows and columns"));
                for (int c = a - 1; c < e; ++c) {
                    if (!x.get("width").isEmpty() && w != m.colWidth) m.widths.insert(c, w);
                    if (x.on("hidden")) m.hiddenCols.insert(c, Meta::ByHand);
                    if (k > 0 && k < int(xfs.size())) m.colStyles.insert(c, xfs[size_t(k)]);
                }
            } else if (n == QLatin1String("tabColor")) {
                m.tab = color(x);
            } else if (n == QLatin1String("pageSetUpPr")) {
                m.fitWide = x.on("fitToPage");
            } else if (n == QLatin1String("sheetView")) {
                m.grid = x.on("showGridLines", true);
                m.zoom = qBound(0.25, x.num("zoomScale", 100) / 100, 4.0);
            } else if (n == QLatin1String("pane")) {
                if (x.get("state").startsWith(QLatin1String("frozen"))) {
                    m.freezeCols = qBound(0, int(x.num("xSplit")), 1000);
                    m.freezeRows = qBound(0, int(x.num("ySplit")), 1000);
                }
            } else if (n == QLatin1String("mergeCell")) {
                const Box k = boxesOf(x.get("ref")).value(0);
                if ((k.rows() > 1 || k.cols() > 1) && m.merges.size() < 100000) m.merges << k;
            } else if (n == QLatin1String("autoFilter")) {
                m.filter = {};
                const QList<Box> on = boxesOf(x.get("ref"));
                m.filter.on = !on.isEmpty();
                m.filter.box = on.value(0);
                int at = -1;
                while (x.go() && !x.out("autoFilter")) {
                    if (!x.isStartElement()) continue;
                    Filter::Column none, &c = at < 0 ? none : m.filter.columns[at];
                    if (x.in("filterColumn")) at = qBound(0, x.whole("colId"), MAX_COLS);
                    else if (x.in("filters")) { c.some = true; c.blanks = x.on("blank"); }
                    else if (x.in("filter")) c.values << x.get("val");
                    else if (x.in("customFilters")) c.both = x.on("and");
                    else if (x.in("customFilter")) { (c.op1.isEmpty() ? c.op1 : c.op2) = x.get("operator").isEmpty() ? QStringLiteral("equal") : x.get("operator"); (c.v1.isEmpty() ? c.v1 : c.v2) = x.get("val"); }
                    else if (x.in("top10")) { c.top = x.whole("val", 10); c.percent = x.on("percent"); c.bottom = !x.on("top", true); }
                    else lose(QStringLiteral("Some filters: what they hide stays hidden"));
                }
                for (auto i = m.hiddenRows.begin(); m.filter.columns.size() && i != m.hiddenRows.end(); ++i)
                    if (i.key() > m.filter.box.r1 && i.key() <= m.filter.box.r2) i.value() = Meta::ByFilter;
            } else if (n == QLatin1String("conditionalFormatting")) {
                const QList<Box> where = boxesOf(x.get("sqref"));
                if (!x.attributes().hasAttribute(QLatin1String("sqref"))) {
                    // An addition for newer programs. Of bars it repeats what was said before.
                    while (x.go() && !x.out("conditionalFormatting"))
                        if (x.in("cfRule") && x.get("type") != QLatin1String("dataBar")) lose(QStringLiteral("Some looks that depend on the value"));
                    continue;
                }
                while (x.go() && !x.out("conditionalFormatting"))
                    if (x.in("cfRule") && m.rules.size() < 2000) rule(x, where, &m);
            } else if (n == QLatin1String("dataValidation")) {
                Check c;
                c.where = boxesOf(x.get("sqref"));
                c.type = x.get("type"), c.op = x.get("operator"), c.style = x.get("errorStyle");
                c.blank = x.on("allowBlank"), c.arrow = !x.on("showDropDown"), c.warns = x.on("showErrorMessage"), c.asks = x.on("showInputMessage");
                c.title = plain(x.get("errorTitle")), c.words = plain(x.get("error")), c.askTitle = plain(x.get("promptTitle")), c.ask = plain(x.get("prompt"));
                while (x.go() && !x.out("dataValidation"))
                    if (x.in("formula1")) c.a = formula(x.words(), m.name, 0, 0);
                    else if (x.in("formula2")) c.b = formula(x.words(), m.name, 0, 0);
                if (!c.where.isEmpty() && m.checks.size() < 2000) m.checks << c;
            } else if (n == QLatin1String("hyperlink")) {
                const Box k = boxesOf(x.get("ref")).value(0);
                const Rel q = rels.value(x.rel());
                const QString to = q.target.isEmpty() ? (x.get("location").isEmpty() ? QString() : u'#' + x.get("location")) : q.target;
                if (!to.isEmpty() && m.links.size() < 100000) m.links.insert(quint64(k.r1) << 14 | quint64(k.c1), to.left(2000));
            } else if (n == QLatin1String("pageSetup")) {
                m.across = x.get("orientation") == QLatin1String("landscape");
            } else if (n == QLatin1String("printOptions")) {
                m.printGrid = x.on("gridLines");
            } else if (n == QLatin1String("sheetProtection")) {
                if (x.on("sheet")) lose(QStringLiteral("The protection of sheets"));
            } else if (n == QLatin1String("headerFooter")) {
                if (x.go() && x.isStartElement()) lose(QStringLiteral("Headers and footers for printing"));
            } else if (n == QLatin1String("rowBreaks") || n == QLatin1String("colBreaks")) {
                lose(QStringLiteral("Page breaks set by hand"));
            } else if (n == QLatin1String("sparklineGroups")) {
                lose(QStringLiteral("Small charts inside cells"));
                x.skipCurrentElement();
            } else if (n == QLatin1String("extLst") || n == QLatin1String("sheetPr") || n == QLatin1String("sheetViews")) {
                continue;
            } else if (n == QLatin1String("legacyDrawing") || n == QLatin1String("oleObjects") || n == QLatin1String("controls")) {
                if (n != QLatin1String("legacyDrawing")) lose(QStringLiteral("Things from other programs put into a sheet"));
            }
        }
        if (x.hasError()) trouble = QStringLiteral("The file is damaged");
    }

    quint32 schemed(const QString &v) const
    {
        static const QStringList order{"lt1", "dk1", "lt2", "dk2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6"};
        const int i = int(order.indexOf(v == QLatin1String("tx1") ? QStringLiteral("dk1") : v == QLatin1String("bg1") ? QStringLiteral("lt1") : v));
        return i >= 0 && i < theme.size() ? 0xff000000u | theme[i] : 0;
    }

    bool readChart(const QByteArray &b, Chart *c, const QString &sheet)
    {
        Xml x(b);
        QStringList path;
        c->legend.clear();
        bool known = false, first = true, joined = true;
        int kinds = 0, axis = 0;
        ChartLine now;
        const auto in = [&](const char *n) { return path.contains(QLatin1String(n)); };
        QString title;
        while (x.go()) {
            if (x.isEndElement()) {
                if (x.name() == QLatin1String("ser") && c->lines.size() < 250) { if (!now.y.isEmpty()) c->lines << now; now = {}; }
                if (x.name() == QLatin1String("title")) {
                    if (!in("plotArea")) c->title = title.trimmed();
                    else (axis == 1 ? c->xTitle : c->yTitle) = title.trimmed();
                    title.clear();
                }
                if (!path.isEmpty()) path.removeLast();
                continue;
            }
            const QString n = x.name().toString();
            const QString v = x.get("val");
            if (path.size() > 60) return false;
            path << n;
            if (n.endsWith(QLatin1String("Chart")) && path.size() > 1 && path[path.size() - 2] == QLatin1String("plotArea")) {
                static const QHash<QString, Chart::Kind> all{{"barChart", Chart::Columns}, {"bar3DChart", Chart::Columns}, {"lineChart", Chart::Lines}, {"line3DChart", Chart::Lines}, {"areaChart", Chart::Areas}, {"area3DChart", Chart::Areas},
                    {"pieChart", Chart::Pie}, {"pie3DChart", Chart::Pie}, {"ofPieChart", Chart::Pie}, {"doughnutChart", Chart::Ring}, {"scatterChart", Chart::Points}};
                if (++kinds > 1) { lose(QStringLiteral("Charts of several kinds in one become one kind")); continue; }
                if (n.contains(QLatin1String("3D"))) lose(QStringLiteral("Depth in charts"));
                known = all.contains(n);
                c->kind = all.value(n);
                c->grid = false;
            } else if (n == QLatin1String("barDir") && v == QLatin1String("bar")) c->kind = Chart::Bars;
            else if (n == QLatin1String("grouping")) { c->stacked = v == QLatin1String("stacked") || v == QLatin1String("percentStacked"); c->percent = v == QLatin1String("percentStacked"); }
            else if (n == QLatin1String("smooth") && in("ser")) c->smooth = v != QLatin1String("0");
            else if (n == QLatin1String("symbol") && in("ser")) c->marks = v != QLatin1String("none");
            else if (n == QLatin1String("noFill") && in("ln") && in("ser") && !in("marker")) joined = false;
            else if (n == QLatin1String("showVal") && v == QLatin1String("1")) c->labels = true;
            else if (n == QLatin1String("majorGridlines")) c->grid = true;
            else if (n == QLatin1String("catAx") || n == QLatin1String("dateAx")) axis = 1;
            else if (n == QLatin1String("valAx")) { axis = c->kind == Chart::Points && first ? 1 : 2; first = false; }
            else if (n == QLatin1String("trendline")) { lose(QStringLiteral("Trend lines in charts")); }
            else if (n == QLatin1String("legendPos")) c->legend = v.left(1) == QLatin1String("t") ? (v == QLatin1String("tr") ? QStringLiteral("r") : v) : v;
            else if (n == QLatin1String("legend")) c->legend = QStringLiteral("r");
            else if ((n == QLatin1String("srgbClr") || n == QLatin1String("schemeClr")) && in("ser") && in("spPr") && !in("dPt") && !now.color
                     // Dots without a line have their colour in the marks; one of the theme is no choice of anybody's there.
                     && (!in("marker") || (c->kind == Chart::Points && !joined && n[1] == u'r')))
                now.color = n[1] == u'r' ? 0xff000000u | v.toUInt(nullptr, 16) : schemed(v);
            else if (n == QLatin1String("t") || n == QLatin1String("f") || (n == QLatin1String("v") && in("tx") && !in("strCache"))) {
                const QString words = x.words();
                path.removeLast();
                if (n == QLatin1String("t")) { if (in("title")) title += words; }
                else if (n == QLatin1String("v")) { if (in("ser") && now.name.isEmpty()) now.name = words; else if (in("title")) title += words; }
                else {
                    const QString f = u'=' + formula(words, sheet, 0, 0);
                    if (in("tx")) { if (in("ser")) now.name = f; }
                    else if (in("cat") || in("xVal")) now.x = f.mid(1);
                    else if (in("val") || in("yVal")) now.y = f.mid(1);
                }
            }
        }
        c->joined = joined;
        return known && !c->lines.isEmpty();
    }

    void readDrawing(const QString &part, SheetData &s)
    {
        const auto rels = relsOf(zip, part);
        Xml x(zip.file(part));
        Chart c;
        bool from = true;
        int things = 0;
        double wide = 0, high = 0;
        while (x.go()) {
            if (x.isEndElement()) continue;
            const double emu = 9525;
            if (x.name().endsWith(QLatin1String("Anchor"))) { c = {}; things = 0; wide = high = 0; from = true; }
            else if (x.in("from")) from = true;
            else if (x.in("to")) from = false;
            else if (x.in("ext") && !x.get("cx").isEmpty() && !wide) { wide = x.num("cx") / emu; high = x.num("cy") / emu; c.c2 = -1; c.x2 = wide; c.y2 = high; }
            else if (x.in("col")) (from ? c.c1 : c.c2) = qBound(0, x.words().toInt(), MAX_COLS - 1);
            else if (x.in("row")) (from ? c.r1 : c.r2) = qBound(0, x.words().toInt(), MAX_ROWS - 1);
            else if (x.in("colOff")) (from ? c.x1 : c.x2) = qBound(0.0, x.words().toDouble() / emu, 4000.0);
            else if (x.in("rowOff")) (from ? c.y1 : c.y2) = qBound(0.0, x.words().toDouble() / emu, 4000.0);
            else if (x.in("chart") && !x.rel().isEmpty()) {
                const QString to = rels.value(x.rel()).target;
                if (c.c2 < 0) {
                    // Only its size is told: about so many cells.
                    c.c2 = c.c1 + int(wide / s.meta.colWidth), c.r2 = c.r1 + int(high / s.meta.rowHeight);
                    c.x2 = std::fmod(wide, s.meta.colWidth), c.y2 = std::fmod(high, s.meta.rowHeight);
                }
                if (s.meta.charts.size() < 200 && readChart(zip.file(to), &c, s.meta.name)) { c.id = int(s.meta.charts.size()) + 1; s.meta.charts << c; }
                else lose(QStringLiteral("Charts of a kind that is not known here"));
            } else if (x.in("pic")) lose(QStringLiteral("Pictures"));
            else if ((x.in("sp") || x.in("cxnSp")) && !things++) lose(QStringLiteral("Drawn shapes and text boxes"));
        }
    }

    QString all(const QString &path)
    {
        if (const QString why = zip.open(path); !why.isEmpty()) return why;
        QString main;
        const auto top = relsOf(zip, QString());
        for (const Rel &r : top)
            if (r.type == QLatin1String("officeDocument")) main = r.target;
        if (main.isEmpty() || !zip.has(main)) return QStringLiteral("There is no workbook in this file");
        const auto rels = relsOf(zip, main);
        QString styles;
        struct One { QString name, part; bool hidden; };
        QList<One> list;
        struct Def { QString name, text; int sheet; bool hidden; };
        QList<Def> defs;
        for (const Rel &r : rels) {
            if (r.type == QLatin1String("theme")) readTheme(zip.file(r.target));
            else if (r.type == QLatin1String("styles")) styles = r.target;
            else if (r.type == QLatin1String("sharedStrings")) readStrings(zip.file(r.target));
            else if (r.type == QLatin1String("sheetMetadata")) dynamic = zip.file(r.target).contains("XLDAPR");
            else if (r.type == QLatin1String("vbaProject")) lose(QStringLiteral("Macros. They were not run"));
            else if (r.type == QLatin1String("pivotCacheDefinition")) lose(QStringLiteral("Pivot tables: their cells stay as they are"));
        }
        if (theme.isEmpty()) readTheme({});
        if (!styles.isEmpty()) readStyles(zip.file(styles));
        Xml x(zip.file(main));
        while (x.go()) {
            if (x.in("sheet")) {
                const Rel r = rels.value(x.rel());
                if (r.type == QLatin1String("worksheet")) list << One{x.get("name"), r.target, x.get("state").endsWith(QLatin1String("idden"))};
                else lose(QStringLiteral("Sheets that are nothing but a chart, a macro or a dialogue"));
                if (list.size() > MOST_SHEETS) return QStringLiteral("There is more in it than can be opened here");
            } else if (x.in("workbookPr")) d1904 = x.on("date1904");
            else if (x.in("workbookView")) book.shownSheet = x.whole("activeTab");
            else if (x.in("workbookProtection") && (x.on("lockStructure") || x.on("lockWindows"))) lose(QStringLiteral("The protection of sheets"));
            else if (x.in("definedName") && defs.size() < 20000) {
                Def d{x.get("name"), {}, x.whole("localSheetId", -1), x.on("hidden")};
                d.text = x.words();
                defs << d;
            }
        }
        if (x.hasError() || list.isEmpty()) return QStringLiteral("The file is damaged");
        if (d1904) lose(QStringLiteral("Days counted from 1904 are counted from 1900, and say the same"));
        QList<QHash<QString, Rel>> own;
        for (const One &o : list) {
            const SheetP s = book.addRaw(book.badSheetName(o.name).isEmpty() ? o.name : book.freeSheetName(QStringLiteral("Sheet")));
            s->meta.hidden = o.hidden;
            own << relsOf(zip, o.part);
            for (const Rel &r : own.last()) {
                if (r.type == QLatin1String("table")) readTable(zip.file(r.target), s->meta.name);
                else if (r.type.endsWith(QLatin1String("omments"))) lose(QStringLiteral("Comments on cells"));
                else if (r.type == QLatin1String("slicer")) lose(QStringLiteral("Buttons for filtering"));
            }
        }
        QMap<QString, Name> names;
        for (const Def &d : defs) {
            const int on = d.sheet >= 0 && d.sheet < list.size() ? book.sheets[size_t(d.sheet)]->id : 0;
            if (d.name.startsWith(QLatin1String("_xlnm."))) {
                if (d.name == QLatin1String("_xlnm.Print_Titles") && on) {
                    const QString last = d.text.section(u'!', -1).remove(u'$');
                    if (last.section(u':', 0, 0) == QLatin1String("1")) book.byId(on)->meta.repeatRows = qBound(0, last.section(u':', 1).toInt(), 100);
                } else if (d.name == QLatin1String("_xlnm.Print_Area")) lose(QStringLiteral("The part of a sheet set aside for printing"));
                continue;
            }
            const QString f = formula(d.text, QString(), 0, 0);
            if (f.isEmpty()) continue;
            const QString k = QString::number(on) + u' ' + d.name.toUpper();
            names.insert(k, {f, on, d.hidden});
            book.nameText.insert(k, d.name);
        }
        book.names = names;
        for (int i = 0; i < list.size(); ++i) {
            SheetData &s = *book.sheets[size_t(i)];
            if (!zip.has(list[i].part)) return QStringLiteral("The file is damaged");
            readSheet(zip.file(list[i].part), s, own[i]);
            if (!trouble.isEmpty()) return trouble;
            for (const Rel &r : own[i])
                if (r.type == QLatin1String("drawing")) readDrawing(r.target, s);
        }
        const auto view = [&] { for (const SheetP &s : book.sheets) if (!s->meta.hidden) return true; return false; };
        if (!view()) book.sheets[0]->meta.hidden = false;
        return {};
    }
};

} // namespace

QString readXlsx(const QString &path, SheetCore &book, QStringList *losses)
{
    book.clear();
    Reader r{book, losses, {}, {}, {}, {}, {}, {}, false, false, 0, 0, {}, false, {}};
    const QString why = r.all(path);
    if (!why.isEmpty()) {
        book.clear();
        return why;
    }
    book.changedAll();
    book.recalc();
    return {};
}
