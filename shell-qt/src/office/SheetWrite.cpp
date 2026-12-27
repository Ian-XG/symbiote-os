#include "SheetXlsx.h"

#include "Zip.h"

#include <QLocale>

#include <algorithm>
#include <cmath>

QString functionInFile(const QString &name)
{
    static const QSet<QString> sheets{"FILTER", "SORT"}, later = [] {
        QSet<QString> s;
        for (const QString &x : QStringLiteral("ACOT ACOTH AGGREGATE ARABIC BASE BETA.DIST BETA.INV BINOM.DIST BINOM.DIST.RANGE BINOM.INV BITAND BITLSHIFT BITOR BITRSHIFT BITXOR BYCOL BYROW CEILING.MATH CEILING.PRECISE "
            "CHISQ.DIST CHISQ.DIST.RT CHISQ.INV CHISQ.INV.RT CHISQ.TEST CHOOSECOLS CHOOSEROWS COMBINA CONCAT CONFIDENCE.NORM CONFIDENCE.T COT COTH COVARIANCE.P COVARIANCE.S CSC CSCH DAYS DECIMAL DROP ENCODEURL ERF.PRECISE "
            "ERFC.PRECISE EXPAND EXPON.DIST F.DIST F.DIST.RT F.INV F.INV.RT F.TEST FLOOR.MATH FLOOR.PRECISE FORECAST.LINEAR FORMULATEXT GAMMA GAMMA.DIST GAMMA.INV GAMMALN.PRECISE GAUSS HSTACK HYPGEOM.DIST IFNA IFS ISFORMULA ISO.CEILING "
            "ISOMITTED ISOWEEKNUM LAMBDA LET LOGNORM.DIST LOGNORM.INV MAKEARRAY MAP MAXIFS MINIFS MODE.MULT MODE.SNGL MUNIT NEGBINOM.DIST NORM.DIST NORM.INV NORM.S.DIST NORM.S.INV NUMBERVALUE PDURATION PERCENTILE.EXC PERCENTILE.INC "
            "PERCENTRANK.EXC PERCENTRANK.INC PERMUTATIONA PHI POISSON.DIST QUARTILE.EXC QUARTILE.INC RANK.AVG RANK.EQ RANDARRAY REDUCE RRI SCAN SEC SECH SEQUENCE SHEET SHEETS SKEW.P SORTBY STDEV.P STDEV.S SWITCH T.DIST T.DIST.2T T.DIST.RT T.INV T.INV.2T T.TEST TAKE "
            "TEXTAFTER TEXTBEFORE TEXTJOIN TEXTSPLIT TOCOL TOROW UNICHAR UNICODE UNIQUE VALUETOTEXT VAR.P VAR.S VSTACK WEIBULL.DIST WRAPCOLS WRAPROWS XLOOKUP XMATCH XOR Z.TEST").split(u' '))
            s.insert(x);
        return s;
    }();
    return sheets.contains(name) ? QStringLiteral("_xlfn._xlws.") + name : later.contains(name) ? QStringLiteral("_xlfn.") + name : name;
}

namespace {

/** For text and attributes, without the characters XML has no place for. */
QByteArray esc(const QString &s)
{
    const auto hex = [](const QString &x) { bool ok = false; x.toUShort(&ok, 16); return ok; };
    QString out;
    out.reserve(s.size() + 8);
    for (int i = 0; i < s.size(); ++i) {
        const ushort c = s[i].unicode();
        if (c == '&') out += QLatin1String("&amp;");
        else if (c == '<') out += QLatin1String("&lt;");
        else if (c == '>') out += QLatin1String("&gt;");
        else if (c == '"') out += QLatin1String("&quot;");
        else if (c == '\n') out += QLatin1String("&#10;");
        else if ((c < 32 && c != '\t') || c == 0xfffe || c == 0xffff
                 || (QChar::isHighSurrogate(c) && !(i + 1 < s.size() && s[i + 1].isLowSurrogate()))
                 || (QChar::isLowSurrogate(c) && !(i && s[i - 1].isHighSurrogate())))
            out += QStringLiteral("_x%1_").arg(c, 4, 16, QLatin1Char('0')).toUpper().replace(QLatin1String("_X"), QLatin1String("_x"));
        else if (c == '_' && i + 6 < s.size() && s[i + 1] == u'x' && s[i + 6] == u'_' && hex(s.mid(i + 2, 4))) out += QLatin1String("_x005F_");
        else out += s[i];
    }
    return out.toUtf8();
}
QByteArray num(double v) { return QByteArray::number(v, 'g', QLocale::FloatingPointShortest); }
QByteArray rgb(quint32 c) { return QByteArray::number(c | 0xff000000u, 16).toUpper(); }
QByteArray boxes(const QList<Box> &l)
{
    QStringList s;
    for (const Box &b : l) s << boxText(b);
    return s.join(u' ').toLatin1();
}
const QByteArray HEAD("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n");
const QByteArray MAIN("xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"");
const QByteArray RELS("http://schemas.openxmlformats.org/officeDocument/2006/relationships/");

struct Writer
{
    SheetCore &book;
    QList<Zip::Part> parts;
    QByteArray types;
    QList<Style> looks;

    struct Links {
        QByteArray all;
        int n = 0;
        QByteArray add(const char *type, const QString &to, bool outside = false)
        {
            const QByteArray id = "rId" + QByteArray::number(++n);
            all += "<Relationship Id=\"" + id + "\" Type=\"" + RELS + type + "\" Target=\"" + esc(to) + (outside ? "\" TargetMode=\"External\"/>" : "\"/>");
            return id;
        }
        QByteArray bytes() const { return HEAD + "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + all + "</Relationships>"; }
    };

    /* Other programs take the fill of a chart whose colours are left to them
       from here. Without it they draw its bars and slices with none at all. */
    static QByteArray theme()
    {
        const auto same = [](const QByteArray &x) { return x + x + x; };
        const QByteArray own = "<a:schemeClr val=\"phClr\"/>", fill = "<a:solidFill>" + own + "</a:solidFill>";
        QByteArray c;
        static const char *const names[] = {"lt2", "dk2", "accent1", "accent2", "accent3", "accent4", "accent5", "accent6", "hlink", "folHlink"};
        static const char *const inks[] = {"E7E6E6", "44546A", "257DE0", "F47230", "00B894", "F2A600", "EE7FAC", "008A17", "0563C1", "954F72"};
        QByteArray order[10];
        for (int i = 0; i < 10; ++i) order[i] = QByteArray("<a:") + names[i] + "><a:srgbClr val=\"" + inks[i] + "\"/></a:" + names[i] + '>';
        c = order[1] + order[0];
        for (int i = 2; i < 10; ++i) c += order[i];
        const QByteArray font = "<a:latin typeface=\"Calibri\"/><a:ea typeface=\"\"/><a:cs typeface=\"\"/>";
        return HEAD + "<a:theme xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" name=\"Plain\"><a:themeElements><a:clrScheme name=\"Plain\"><a:dk1><a:sysClr val=\"windowText\" lastClr=\"000000\"/></a:dk1><a:lt1><a:sysClr val=\"window\" lastClr=\"FFFFFF\"/></a:lt1>" + c
            + "</a:clrScheme><a:fontScheme name=\"Plain\"><a:majorFont>" + font + "</a:majorFont><a:minorFont>" + font + "</a:minorFont></a:fontScheme><a:fmtScheme name=\"Plain\"><a:fillStyleLst>" + same(fill)
            + "</a:fillStyleLst><a:lnStyleLst>" + same("<a:ln w=\"9525\">" + fill + "<a:prstDash val=\"solid\"/></a:ln>") + "</a:lnStyleLst><a:effectStyleLst>" + same("<a:effectStyle><a:effectLst/></a:effectStyle>")
            + "</a:effectStyleLst><a:bgFillStyleLst>" + same(fill) + "</a:bgFillStyleLst></a:fmtScheme></a:themeElements></a:theme>";
    }
    void part(const QString &name, const QByteArray &bytes, const char *type = nullptr)
    {
        parts << Zip::Part{name, bytes};
        if (type) types += "<Override PartName=\"/" + name.toLatin1() + "\" ContentType=\"application/vnd.openxmlformats-officedocument." + type + "+xml\"/>";
    }

    /** A formula as other programs know it. */
    QByteArray formula(const QString &f) const
    {
        const QList<Piece> all = pieces(f);
        QString out;
        int from = 0;
        for (int i = 0; i < all.size(); ++i) {
            const Piece &p = all[i];
            const QStringView is = QStringView(f).mid(p.from, p.to - p.from);
            QString now;
            if (p.kind == Piece::Function) now = functionInFile(is.toString().toUpper());
            else if (p.kind == Piece::Name && !book.names.contains(QStringLiteral("0 ") + is.toString().toUpper())) {
                bool own = false;
                for (const SheetP &s : book.sheets) own = own || book.names.contains(QString::number(s->id) + u' ' + is.toString().toUpper());
                if (own || is.compare(u"TRUE", Qt::CaseInsensitive) == 0 || is.compare(u"FALSE", Qt::CaseInsensitive) == 0 || !f.contains(QLatin1String("LET("), Qt::CaseInsensitive)) continue;
                now = QStringLiteral("_xlpm.") + is.toString();
            } else if (p.kind == Piece::Reference && i + 1 < all.size() && all[i + 1].kind == Piece::Operator && QStringView(f).mid(all[i + 1].from, 1) == u"#") {
                now = QStringLiteral("_xlfn.ANCHORARRAY(%1)").arg(is);
                out += QStringView(f).mid(from, p.from - from);
                out += now;
                from = all[++i].to;
                continue;
            } else {
                continue;
            }
            out += QStringView(f).mid(from, p.from - from);
            out += now;
            from = p.to;
        }
        out += QStringView(f).mid(from);
        return esc(out);
    }

    static QByteArray font(const Style &s, const QString &name, double size, bool dxf)
    {
        QByteArray f = "<font>";
        if (s.bold) f += "<b/>";
        if (s.italic) f += "<i/>";
        if (s.strike) f += "<strike/>";
        if (s.underline) f += s.underline > 1 ? "<u val=\"double\"/>" : "<u/>";
        if (!dxf) f += "<sz val=\"" + num(s.size > 0 ? s.size : size) + "\"/>";
        if (s.ink) f += "<color rgb=\"" + rgb(s.ink) + "\"/>";
        else if (!dxf) f += "<color auto=\"1\"/>";
        if (!dxf) f += "<name val=\"" + esc(s.font.isEmpty() ? name : s.font) + "\"/>";
        return f + "</font>";
    }
    static QByteArray border(const Style &s)
    {
        static const char *names[] = {"", "thin", "medium", "thick", "dashed", "dotted", "double", "hair"};
        const auto one = [](const char *side, const Edge &e) -> QByteArray {
            if (!e.kind) return QByteArray("<") + side + "/>";
            return QByteArray("<") + side + " style=\"" + names[e.kind] + "\"><color " + (e.color ? "rgb=\"" + rgb(e.color) + "\"" : QByteArray("auto=\"1\"")) + "/></" + side + ">";
        };
        return "<border>" + one("left", s.left) + one("right", s.right) + one("top", s.top) + one("bottom", s.bottom) + "</border>";
    }

    QByteArray styles() const
    {
        struct Table {
            QHash<QByteArray, int> at;
            QByteArray all;
            int of(const QByteArray &x) { const auto i = at.constFind(x); if (i != at.constEnd()) return *i; const int n = int(at.size()); at.insert(x, n); all += x; return n; }
        } fonts, fills, borders;
        QHash<QString, int> formats;
        QByteArray xfs, own;
        fonts.of(font({}, book.font, book.size, false));
        fills.of("<fill><patternFill patternType=\"none\"/></fill>");
        fills.of("<fill><patternFill patternType=\"gray125\"/></fill>");
        borders.of("<border><left/><right/><top/><bottom/></border>");
        const auto format = [&](const QString &f) {
            if (f.isEmpty()) return 0;
            if (const int k = knownFormats().key(f, -1); k > 0) return k;
            const auto i = formats.constFind(f);
            if (i != formats.constEnd()) return *i;
            const int n = 164 + int(formats.size());
            formats.insert(f, n);
            own += "<numFmt numFmtId=\"" + QByteArray::number(n) + "\" formatCode=\"" + esc(f) + "\"/>";
            return n;
        };
        for (int i = 0; i < book.styleCount(); ++i) {
            const Style &s = book.style(i);
            const int n = format(s.format), f = fonts.of(font(s, book.font, book.size, false)), b = borders.of(border(s));
            const int l = s.fill ? fills.of("<fill><patternFill patternType=\"solid\"><fgColor rgb=\"" + rgb(s.fill) + "\"/><bgColor indexed=\"64\"/></patternFill></fill>") : 0;
            xfs += "<xf numFmtId=\"" + QByteArray::number(n) + "\" fontId=\"" + QByteArray::number(f) + "\" fillId=\"" + QByteArray::number(l) + "\" borderId=\"" + QByteArray::number(b) + "\" xfId=\"0\"";
            if (n) xfs += " applyNumberFormat=\"1\"";
            if (f) xfs += " applyFont=\"1\"";
            if (l) xfs += " applyFill=\"1\"";
            if (b) xfs += " applyBorder=\"1\"";
            static const char *h[] = {"", "left", "center", "right", "fill", "justify", "centerContinuous"}, *v[] = {"", "center", "top"};
            QByteArray a;
            if (s.h) a += QByteArray(" horizontal=\"") + h[s.h] + '"';
            if (s.v) a += QByteArray(" vertical=\"") + v[s.v] + '"';
            if (s.turn) a += " textRotation=\"" + QByteArray::number(s.turn < 0 ? 90 - s.turn : s.turn) + '"';
            if (s.wrap) a += " wrapText=\"1\"";
            if (s.indent) a += " indent=\"" + QByteArray::number(s.indent) + '"';
            xfs += a.isEmpty() ? QByteArray("/>") : " applyAlignment=\"1\"><alignment" + a + "/></xf>";
        }
        QByteArray dxf;
        for (const Style &s : looks) {
            dxf += "<dxf>" + font(s, {}, 0, true);
            if (!s.format.isEmpty()) dxf += "<numFmt numFmtId=\"" + QByteArray::number(format(s.format)) + "\" formatCode=\"" + esc(s.format) + "\"/>";
            if (s.fill) dxf += "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"" + rgb(s.fill) + "\"/><bgColor rgb=\"" + rgb(s.fill) + "\"/></patternFill></fill>";
            if (s.left.kind || s.right.kind || s.top.kind || s.bottom.kind) dxf += border(s);
            dxf += "</dxf>";
        }
        const auto n = [](int k) { return " count=\"" + QByteArray::number(k) + "\">"; };
        return HEAD + "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
            + (own.isEmpty() ? QByteArray() : "<numFmts" + n(int(formats.size())) + own + "</numFmts>")
            + "<fonts" + n(int(fonts.at.size())) + fonts.all + "</fonts><fills" + n(int(fills.at.size())) + fills.all + "</fills><borders" + n(int(borders.at.size())) + borders.all + "</borders>"
            + "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs><cellXfs" + n(book.styleCount()) + xfs + "</cellXfs>"
            + "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles><dxfs" + n(int(looks.size())) + dxf + "</dxfs></styleSheet>";
    }

    static QByteArray columns(const Meta &m)
    {
        QSet<int> all;
        for (auto i = m.widths.begin(); i != m.widths.end(); ++i) all.insert(i.key());
        for (auto i = m.hiddenCols.begin(); i != m.hiddenCols.end(); ++i) all.insert(i.key());
        for (auto i = m.colStyles.begin(); i != m.colStyles.end(); ++i) all.insert(i.key());
        QList<int> v(all.begin(), all.end());
        std::sort(v.begin(), v.end());
        QByteArray out;
        const auto same = [&](int a, int b) { return m.widths.value(a, m.colWidth) == m.widths.value(b, m.colWidth) && m.hiddenCols.value(a) == m.hiddenCols.value(b) && m.colStyles.value(a) == m.colStyles.value(b); };
        for (int i = 0; i < v.size();) {
            int e = i;
            while (e + 1 < v.size() && v[e + 1] == v[e] + 1 && same(v[e + 1], v[i])) ++e;
            out += "<col min=\"" + QByteArray::number(v[i] + 1) + "\" max=\"" + QByteArray::number(v[e] + 1) + "\" width=\"" + num(m.widths.value(v[i], m.colWidth) / 7) + '"';
            if (const int s = m.colStyles.value(v[i])) out += " style=\"" + QByteArray::number(s) + '"';
            if (m.hiddenCols.value(v[i])) out += " hidden=\"1\"";
            out += m.widths.contains(v[i]) ? " customWidth=\"1\"/>" : "/>";
            i = e + 1;
        }
        return out.isEmpty() ? out : "<cols>" + out + "</cols>";
    }

    QHash<QString, int> stringAt;
    QByteArray stringAll;
    int stringUses = 0;
    bool dynamic = false;

    void cells(const SheetData &s, QByteArray &out)
    {
        // By row, though they are kept by column.
        const Meta &m = s.meta;
        int rows = 0, cols = 0;
        s.used(&rows, &cols, true);
        for (const auto *q : {&m.heights, &m.grown}) if (!q->isEmpty()) rows = qMax(rows, q->lastKey() + 1);
        if (!m.hiddenRows.isEmpty()) rows = qMax(rows, m.hiddenRows.lastKey() + 1);
        if (!m.rowStyles.isEmpty()) rows = qMax(rows, m.rowStyles.lastKey() + 1);
        std::vector<QByteArray> names;
        for (int c = 0; c < cols; ++c) names.push_back(columnName(c).toLatin1());
        std::vector<const SheetData::Chunk *> now(static_cast<size_t>(cols));
        for (int r = 0; r < rows; ++r) {
            if (r % SheetData::DEEP == 0)
                for (int c = 0; c < cols; ++c) now[size_t(c)] = s.chunkOf(r, c);
            const QByteArray rn = QByteArray::number(r + 1);
            QByteArray row;
            if (const int k = m.rowStyles.value(r)) row += " s=\"" + QByteArray::number(k) + "\" customFormat=\"1\"";
            if (m.heights.contains(r)) row += " ht=\"" + num(m.heights[r] * 3 / 4) + "\" customHeight=\"1\"";
            else if (m.grown.contains(r)) row += " ht=\"" + num(m.grown[r] * 3 / 4) + '"';
            if (m.hiddenRows.value(r)) row += " hidden=\"1\"";
            bool open = !row.isEmpty();
            if (open) out += "<row r=\"" + rn + '"' + row + '>';
            for (int c = 0; c < cols; ++c) {
                if (!now[size_t(c)]) continue;
                const Cell &x = now[size_t(c)]->cells[r % SheetData::DEEP];
                if (x.blank()) continue;
                if (!open) { out += "<row r=\"" + rn + "\">"; open = true; }
                out += "<c r=\"" + names[size_t(c)] + rn + '"';
                if (x.style >= 0) out += " s=\"" + QByteArray::number(x.style) + '"';
                QByteArray f;
                if (x.f) {
                    const Formula &g = *x.f;
                    const QByteArray t = formula(book.formulaText(g, r, c));
                    if (g.fixedRows) {
                        f = "<f t=\"array\" ref=\"" + boxText({r, c, r + g.fixedRows - 1, c + g.fixedCols - 1}).toLatin1() + "\">" + t + "</f>";
                    } else if (!g.implicit && (g.arrays || g.rows > 1 || g.cols > 1 || g.blocked)) {
                        out += " cm=\"1\"";
                        dynamic = true;
                        f = "<f t=\"array\" ref=\"" + boxText({r, c, r + g.rows - 1, c + g.cols - 1}).toLatin1() + "\">" + t + "</f>";
                    } else {
                        f = "<f>" + t + "</f>";
                    }
                }
                switch (x.kind) {
                case Value::Number: out += '>' + f + "<v>" + num(x.n) + "</v></c>"; break;
                case Value::Bool: out += " t=\"b\">" + f + (x.n ? "<v>1</v></c>" : "<v>0</v></c>"); break;
                case Value::Error: {
                    // Others have no word for some of them.
                    static const QSet<QString> known{"#NULL!", "#DIV/0!", "#VALUE!", "#REF!", "#NAME?", "#NUM!", "#N/A"};
                    out += " t=\"e\">" + f + "<v>" + (known.contains(x.s) ? x.s.toLatin1() : QByteArray("#VALUE!")) + "</v></c>";
                    break;
                }
                case Value::Text:
                    if (x.f) {
                        out += " t=\"str\">" + f + "<v>" + esc(x.s) + "</v></c>";
                    } else {
                        auto i = stringAt.constFind(x.s);
                        if (i == stringAt.constEnd()) {
                            i = stringAt.insert(x.s, int(stringAt.size()));
                            stringAll += (x.s.isEmpty() || x.s[0].isSpace() || x.s.back().isSpace() || x.s.contains(u'\n') ? "<si><t xml:space=\"preserve\">" : "<si><t>") + esc(x.s) + "</t></si>";
                        }
                        ++stringUses;
                        out += " t=\"s\"><v>" + QByteArray::number(*i) + "</v></c>";
                    }
                    break;
                default: out += f.isEmpty() ? QByteArray("/>") : '>' + f + "</c>";
                }
            }
            if (open) out += "</row>";
        }
    }

    int look(const Style &s)
    {
        int i = int(looks.indexOf(s));
        if (i < 0) { i = int(looks.size()); looks << s; }
        return i;
    }

    QByteArray rule(const Rule &r, int priority)
    {
        static const char *kinds[] = {"cellIs", "containsText", "notContainsText", "beginsWith", "endsWith", "containsBlanks", "notContainsBlanks", "containsErrors", "notContainsErrors",
                                      "top10", "aboveAverage", "duplicateValues", "uniqueValues", "expression", "colorScale", "dataBar"};
        QByteArray o = QByteArray("<cfRule type=\"") + kinds[r.kind] + "\" priority=\"" + QByteArray::number(priority) + '"';
        const QByteArray at = boxText({r.where[0].r1, r.where[0].c1, r.where[0].r1, r.where[0].c1}).toLatin1();
        QByteArray in;
        if (r.kind != Rule::Scale && r.kind != Rule::Bar) o += " dxfId=\"" + QByteArray::number(look(r.look)) + '"';
        if (r.stop) o += " stopIfTrue=\"1\"";
        const QByteArray words = esc(r.a.value(0)), quoted = "&quot;" + esc(QString(r.a.value(0)).replace(u'"', QLatin1String("\"\""))) + "&quot;", size = QByteArray::number(r.a.value(0).size());
        switch (r.kind) {
        case Rule::Compare: o += " operator=\"" + esc(r.op) + '"'; for (const QString &a : r.a) in += "<formula>" + formula(a) + "</formula>"; break;
        case Rule::Formula: for (const QString &a : r.a) in += "<formula>" + formula(a) + "</formula>"; break;
        case Rule::Contains: o += " operator=\"containsText\" text=\"" + words + '"'; in = "<formula>NOT(ISERROR(SEARCH(" + quoted + ',' + at + ")))</formula>"; break;
        case Rule::NotContains: o += " operator=\"notContains\" text=\"" + words + '"'; in = "<formula>ISERROR(SEARCH(" + quoted + ',' + at + "))</formula>"; break;
        case Rule::Begins: o += " operator=\"beginsWith\" text=\"" + words + '"'; in = "<formula>LEFT(" + at + ',' + size + ")=" + quoted + "</formula>"; break;
        case Rule::Ends: o += " operator=\"endsWith\" text=\"" + words + '"'; in = "<formula>RIGHT(" + at + ',' + size + ")=" + quoted + "</formula>"; break;
        case Rule::Blank: in = "<formula>LEN(TRIM(" + at + "))=0</formula>"; break;
        case Rule::NotBlank: in = "<formula>LEN(TRIM(" + at + "))&gt;0</formula>"; break;
        case Rule::Errors: in = "<formula>ISERROR(" + at + ")</formula>"; break;
        case Rule::NoErrors: in = "<formula>NOT(ISERROR(" + at + "))</formula>"; break;
        case Rule::Top: o += " rank=\"" + QByteArray::number(r.rank) + '"'; if (r.percent) o += " percent=\"1\""; if (r.bottom) o += " bottom=\"1\""; break;
        case Rule::Average: if (r.bottom) o += " aboveAverage=\"0\""; break;
        case Rule::Scale: case Rule::Bar: {
            QByteArray a, b;
            for (const Rule::Stop &s : r.stops) {
                if (s.type != QLatin1String("color")) a += "<cfvo type=\"" + esc(s.type) + (s.value.isEmpty() ? QByteArray("\"/>") : "\" val=\"" + esc(s.value) + "\"/>");
                if (r.kind == Rule::Scale || s.type == QLatin1String("color")) b += "<color rgb=\"" + rgb(s.color) + "\"/>";
            }
            in = r.kind == Rule::Scale ? "<colorScale>" + a + b + "</colorScale>" : "<dataBar>" + a + b + "</dataBar>";
            break;
        }
        default: break;
        }
        return in.isEmpty() ? o + "/>" : o + '>' + in + "</cfRule>";
    }

    // ── charts ─────────────────────────────────────────────────
    QByteArray source(const char *tag, const QString &f, bool text, const SheetData &s)
    {
        if (f.isEmpty()) return {};
        Value v = book.ask(f, s, 0, 0);
        QByteArray points;
        int n = 1;
        const auto one = [&](int i, const Value &x) {
            if (x.kind == Value::Empty || x.kind == Value::Error) return;
            points += "<c:pt idx=\"" + QByteArray::number(i) + "\"><c:v>" + (x.kind == Value::Number ? num(x.n) : text ? esc(show(x, {})) : QByteArray("0")) + "</c:v></c:pt>";
        };
        if (v.kind == Value::Array) {
            n = qMin(int(v.cells->size()), 20000);
            for (int i = 0; i < n; ++i) one(i, v.cells->at(i));
        } else {
            one(0, v);
        }
        const QByteArray k = text ? "str" : "num";
        return QByteArray("<c:") + tag + "><c:" + k + "Ref><c:f>" + formula(f) + "</c:f><c:" + k + "Cache>" + (text ? "" : "<c:formatCode>General</c:formatCode>")
            + "<c:ptCount val=\"" + QByteArray::number(n) + "\"/>" + points + "</c:" + k + "Cache></c:" + k + "Ref></c:" + tag + '>';
    }
    static QByteArray title(const QString &t)
    {
        return t.isEmpty() ? QByteArray() : "<c:title><c:tx><c:rich><a:bodyPr/><a:p><a:r><a:rPr lang=\"en-US\"/><a:t>" + esc(t) + "</a:t></a:r></a:p></c:rich></c:tx><c:overlay val=\"0\"/></c:title>";
    }

    QByteArray chart(const Chart &c, const SheetData &s)
    {
        const bool round = c.kind == Chart::Pie || c.kind == Chart::Ring, points = c.kind == Chart::Points;
        static const char *tags[] = {"barChart", "barChart", "lineChart", "areaChart", "pieChart", "doughnutChart", "scatterChart"};
        const QByteArray tag = tags[c.kind], group = c.percent ? "percentStacked" : c.stacked ? "stacked" : c.kind == Chart::Columns || c.kind == Chart::Bars ? "clustered" : "standard";
        QByteArray o = HEAD + "<c:chartSpace xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><c:roundedCorners val=\"0\"/><c:chart>";
        o += title(c.title) + "<c:autoTitleDeleted val=\"" + (c.title.isEmpty() ? "1" : "0") + "\"/><c:plotArea><c:layout/><c:" + tag + '>';
        if (c.kind == Chart::Columns || c.kind == Chart::Bars) o += QByteArray("<c:barDir val=\"") + (c.kind == Chart::Bars ? "bar" : "col") + "\"/>";
        if (points) o += QByteArray("<c:scatterStyle val=\"") + (c.smooth ? "smoothMarker" : "lineMarker") + "\"/>";
        else if (!round) o += "<c:grouping val=\"" + group + "\"/>";
        o += round ? "<c:varyColors val=\"1\"/>" : "<c:varyColors val=\"0\"/>";
        for (int i = 0; i < c.lines.size(); ++i) {
            const ChartLine &l = c.lines[i];
            o += "<c:ser><c:idx val=\"" + QByteArray::number(i) + "\"/><c:order val=\"" + QByteArray::number(i) + "\"/>";
            if (l.name.startsWith(u'=')) o += source("tx", l.name.mid(1), true, s);
            else if (!l.name.isEmpty()) o += "<c:tx><c:v>" + esc(l.name) + "</c:v></c:tx>";
            const QByteArray fill = l.color ? "<a:solidFill><a:srgbClr val=\"" + rgb(l.color).right(6) + "\"/></a:solidFill>" : QByteArray();
            if (points && !c.joined) o += "<c:spPr><a:ln w=\"19050\"><a:noFill/></a:ln></c:spPr>";
            else if (l.color) o += (c.kind == Chart::Lines || points ? "<c:spPr><a:ln w=\"28575\">" + fill + "</a:ln></c:spPr>" : "<c:spPr>" + fill + "</c:spPr>");
            if (c.kind == Chart::Columns || c.kind == Chart::Bars) o += "<c:invertIfNegative val=\"0\"/>";
            if (c.kind == Chart::Lines || points) o += (c.marks || (points && !c.joined)) ? "<c:marker><c:symbol val=\"circle\"/><c:size val=\"6\"/><c:spPr>" + (l.color ? fill : "<a:solidFill><a:schemeClr val=\"accent" + QByteArray::number(i % 6 + 1) + "\"/></a:solidFill>") + "</c:spPr></c:marker>" : "<c:marker><c:symbol val=\"none\"/></c:marker>";
            if (points) {
                o += source("xVal", l.x, false, s) + source("yVal", l.y, false, s) + "<c:smooth val=\"" + (c.smooth ? "1" : "0") + "\"/>";
            } else {
                o += source("cat", l.x, true, s) + source("val", l.y, false, s);
                if (c.kind == Chart::Lines) o += QByteArray("<c:smooth val=\"") + (c.smooth ? "1" : "0") + "\"/>";
            }
            o += "</c:ser>";
        }
        if (c.labels) o += "<c:dLbls><c:showLegendKey val=\"0\"/><c:showVal val=\"1\"/><c:showCatName val=\"0\"/><c:showSerName val=\"0\"/><c:showPercent val=\"0\"/><c:showBubbleSize val=\"0\"/></c:dLbls>";
        if (c.kind == Chart::Columns || c.kind == Chart::Bars) o += QByteArray("<c:gapWidth val=\"60\"/>") + (c.stacked ? "<c:overlap val=\"100\"/>" : "");
        if (c.kind == Chart::Lines) o += "<c:marker val=\"1\"/>";
        if (round) o += c.kind == Chart::Ring ? "<c:firstSliceAng val=\"0\"/><c:holeSize val=\"62\"/>" : "<c:firstSliceAng val=\"0\"/>";
        else o += "<c:axId val=\"111\"/><c:axId val=\"112\"/>";
        o += "</c:" + tag + '>';
        if (!round) {
            const bool side = c.kind == Chart::Bars;
            const auto axis = [&](bool cat, const char *id, const char *other, const char *where, const QString &t, bool lines) {
                return QByteArray(cat ? "<c:catAx>" : "<c:valAx>") + "<c:axId val=\"" + id + "\"/><c:scaling><c:orientation val=\"" + (cat && side ? "maxMin" : "minMax") + "\"/></c:scaling><c:delete val=\"0\"/><c:axPos val=\"" + where + "\"/>"
                    + (lines ? "<c:majorGridlines/>" : "") + title(t) + "<c:numFmt formatCode=\"General\" sourceLinked=\"" + (cat ? "0" : "1") + "\"/><c:majorTickMark val=\"none\"/><c:minorTickMark val=\"none\"/><c:tickLblPos val=\"low\"/><c:crossAx val=\"" + other + "\"/><c:crosses val=\"autoZero\"/>"
                    + (cat ? "<c:auto val=\"1\"/></c:catAx>" : "</c:valAx>");
            };
            o += axis(!points, "111", "112", side ? "l" : "b", c.xTitle, false) + axis(false, "112", "111", side ? "b" : "l", c.yTitle, c.grid);
        }
        o += "</c:plotArea>";
        if (!c.legend.isEmpty()) o += "<c:legend><c:legendPos val=\"" + esc(c.legend) + "\"/><c:overlay val=\"0\"/></c:legend>";
        return o + "<c:plotVisOnly val=\"1\"/><c:dispBlanksAs val=\"gap\"/></c:chart></c:chartSpace>";
    }

    int charts = 0, drawings = 0;

    void sheet(int index)
    {
        const SheetData &s = *book.sheets[size_t(index)];
        const Meta &m = s.meta;
        Links links;
        QByteArray o = HEAD + "<worksheet " + MAIN + "><sheetPr>" + (m.tab ? "<tabColor rgb=\"" + rgb(m.tab) + "\"/>" : QByteArray()) + "<pageSetUpPr fitToPage=\"" + (m.fitWide ? "1" : "0") + "\"/></sheetPr>";
        o += "<sheetViews><sheetView" + QByteArray(m.grid ? "" : " showGridLines=\"0\"") + (index == book.shownSheet ? " tabSelected=\"1\"" : "") + (m.zoom != 1 ? " zoomScale=\"" + QByteArray::number(int(std::lround(m.zoom * 100))) + '"' : QByteArray()) + " workbookViewId=\"0\">";
        if (m.freezeRows || m.freezeCols)
            o += "<pane" + (m.freezeCols ? " xSplit=\"" + QByteArray::number(m.freezeCols) + '"' : QByteArray()) + (m.freezeRows ? " ySplit=\"" + QByteArray::number(m.freezeRows) + '"' : QByteArray())
                + " topLeftCell=\"" + (columnName(m.freezeCols) + QString::number(m.freezeRows + 1)).toLatin1() + "\" activePane=\"" + (m.freezeRows && m.freezeCols ? "bottomRight" : m.freezeRows ? "bottomLeft" : "topRight") + "\" state=\"frozen\"/>";
        o += "</sheetView></sheetViews><sheetFormatPr defaultColWidth=\"" + num(m.colWidth / 7) + "\" defaultRowHeight=\"" + num(m.rowHeight * 3 / 4) + (m.rowHeight != 20 ? "\" customHeight=\"1\"/>" : "\"/>");
        o += columns(m) + "<sheetData>";
        cells(s, o);
        o += "</sheetData>";
        if (m.filter.on) {
            o += "<autoFilter ref=\"" + boxText(m.filter.box).toLatin1() + "\">";
            for (auto i = m.filter.columns.begin(); i != m.filter.columns.end(); ++i) {
                o += "<filterColumn colId=\"" + QByteArray::number(i.key()) + "\">";
                if (i->some) {
                    o += QByteArray("<filters") + (i->blanks ? " blank=\"1\">" : ">");
                    for (const QString &v : i->values) o += "<filter val=\"" + esc(v) + "\"/>";
                    o += "</filters>";
                } else if (i->top) {
                    o += QByteArray("<top10 top=\"") + (i->bottom ? "0" : "1") + "\" percent=\"" + (i->percent ? "1" : "0") + "\" val=\"" + QByteArray::number(i->top) + "\"/>";
                } else if (!i->op1.isEmpty()) {
                    o += QByteArray("<customFilters") + (i->both && !i->op2.isEmpty() ? " and=\"1\">" : ">") + "<customFilter operator=\"" + esc(i->op1) + "\" val=\"" + esc(i->v1) + "\"/>";
                    if (!i->op2.isEmpty()) o += "<customFilter operator=\"" + esc(i->op2) + "\" val=\"" + esc(i->v2) + "\"/>";
                    o += "</customFilters>";
                }
                o += "</filterColumn>";
            }
            o += "</autoFilter>";
        }
        if (!m.merges.isEmpty()) {
            o += "<mergeCells count=\"" + QByteArray::number(m.merges.size()) + "\">";
            for (const Box &b : m.merges) o += "<mergeCell ref=\"" + boxText(b).toLatin1() + "\"/>";
            o += "</mergeCells>";
        }
        int priority = 0;
        for (const Rule &r : m.rules) o += "<conditionalFormatting sqref=\"" + boxes(r.where) + "\">" + rule(r, ++priority) + "</conditionalFormatting>";
        if (!m.checks.isEmpty()) {
            o += "<dataValidations count=\"" + QByteArray::number(m.checks.size()) + "\">";
            for (const Check &c : m.checks) {
                o += "<dataValidation";
                const auto put = [&](const char *n, const QString &v) { if (!v.isEmpty()) o += QByteArray(" ") + n + "=\"" + esc(v) + '"'; };
                put("type", c.type); put("errorStyle", c.style); put("operator", c.op);
                if (c.blank) o += " allowBlank=\"1\"";
                if (!c.arrow) o += " showDropDown=\"1\"";
                if (c.asks) o += " showInputMessage=\"1\"";
                if (c.warns) o += " showErrorMessage=\"1\"";
                put("errorTitle", c.title); put("error", c.words); put("promptTitle", c.askTitle); put("prompt", c.ask);
                o += " sqref=\"" + boxes(c.where) + "\">" + (c.a.isEmpty() ? QByteArray() : "<formula1>" + formula(c.a) + "</formula1>") + (c.b.isEmpty() ? QByteArray() : "<formula2>" + formula(c.b) + "</formula2>") + "</dataValidation>";
            }
            o += "</dataValidations>";
        }
        if (!m.links.isEmpty()) {
            o += "<hyperlinks>";
            for (auto i = m.links.begin(); i != m.links.end(); ++i) {
                const QByteArray at = (columnName(int(i.key() & 0x3fff)) + QString::number((i.key() >> 14) + 1)).toLatin1();
                if (i->startsWith(u'#')) o += "<hyperlink ref=\"" + at + "\" location=\"" + esc(i->mid(1)) + "\"/>";
                else o += "<hyperlink ref=\"" + at + "\" r:id=\"" + links.add("hyperlink", *i, true) + "\"/>";
            }
            o += "</hyperlinks>";
        }
        if (m.printGrid) o += "<printOptions gridLines=\"1\"/>";
        o += "<pageMargins left=\"0.7\" right=\"0.7\" top=\"0.75\" bottom=\"0.75\" header=\"0.3\" footer=\"0.3\"/><pageSetup paperSize=\"9\" orientation=\"" + QByteArray(m.across ? "landscape" : "portrait") + (m.fitWide ? "\" fitToHeight=\"0\"/>" : "\"/>");
        if (!m.charts.isEmpty()) {
            const QByteArray n = QByteArray::number(++drawings);
            o += "<drawing r:id=\"" + links.add("drawing", QStringLiteral("../drawings/drawing%1.xml").arg(drawings)) + "\"/>";
            Links own;
            QByteArray d = HEAD + "<xdr:wsDr xmlns:xdr=\"http://schemas.openxmlformats.org/drawingml/2006/spreadsheetDrawing\" xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\">";
            for (const Chart &c : m.charts) {
                const auto corner = [](int cc, double x, int r, double y) {
                    return "<xdr:col>" + QByteArray::number(cc) + "</xdr:col><xdr:colOff>" + QByteArray::number(qint64(x * 9525)) + "</xdr:colOff><xdr:row>" + QByteArray::number(r) + "</xdr:row><xdr:rowOff>" + QByteArray::number(qint64(y * 9525)) + "</xdr:rowOff>";
                };
                part(QStringLiteral("xl/charts/chart%1.xml").arg(++charts), chart(c, s), "drawingml.chart");
                d += "<xdr:twoCellAnchor><xdr:from>" + corner(c.c1, c.x1, c.r1, c.y1) + "</xdr:from><xdr:to>" + corner(c.c2, c.x2, c.r2, c.y2) + "</xdr:to><xdr:graphicFrame macro=\"\"><xdr:nvGraphicFramePr><xdr:cNvPr id=\"" + QByteArray::number(charts + 1) + "\" name=\"Chart "
                    + QByteArray::number(charts) + "\"/><xdr:cNvGraphicFramePr/></xdr:nvGraphicFramePr><xdr:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"0\" cy=\"0\"/></xdr:xfrm><a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/chart\"><c:chart xmlns:c=\"http://schemas.openxmlformats.org/drawingml/2006/chart\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" r:id=\""
                    + own.add("chart", QStringLiteral("../charts/chart%1.xml").arg(charts)) + "\"/></a:graphicData></a:graphic></xdr:graphicFrame><xdr:clientData/></xdr:twoCellAnchor>";
            }
            part(QStringLiteral("xl/drawings/drawing%1.xml").arg(drawings), d + "</xdr:wsDr>", "drawing");
            part(QStringLiteral("xl/drawings/_rels/drawing%1.xml.rels").arg(QString::fromLatin1(n)), own.bytes());
        }
        o += "</worksheet>";
        const QString name = QStringLiteral("sheet%1.xml").arg(index + 1);
        part(QStringLiteral("xl/worksheets/") + name, o, "spreadsheetml.worksheet");
        if (links.n) part(QStringLiteral("xl/worksheets/_rels/") + name + QStringLiteral(".rels"), links.bytes());
    }

    QByteArray all()
    {
        Links links;
        QByteArray w = HEAD + "<workbook " + MAIN + "><bookViews><workbookView activeTab=\"" + QByteArray::number(qBound(0, book.shownSheet, int(book.sheets.size()) - 1)) + "\"/></bookViews><sheets>";
        for (int i = 0; i < int(book.sheets.size()); ++i) {
            sheet(i);
            const Meta &m = book.sheets[size_t(i)]->meta;
            w += "<sheet name=\"" + esc(m.name) + "\" sheetId=\"" + QByteArray::number(i + 1) + (m.hidden ? "\" state=\"hidden" : "") + "\" r:id=\"" + links.add("worksheet", QStringLiteral("worksheets/sheet%1.xml").arg(i + 1)) + "\"/>";
        }
        w += "</sheets>";
        QByteArray names;
        for (int i = 0; i < int(book.sheets.size()); ++i) {
            const Meta &m = book.sheets[size_t(i)]->meta;
            Ref q;
            q.sheet = m.name;
            q.block = q.ar1 = q.ar2 = q.ac1 = q.ac2 = true;
            const QByteArray local = " localSheetId=\"" + QByteArray::number(i) + '"';
            if (m.filter.on) {
                q.r1 = m.filter.box.r1, q.r2 = m.filter.box.r2, q.c1 = m.filter.box.c1, q.c2 = m.filter.box.c2;
                names += "<definedName name=\"_xlnm._FilterDatabase\"" + local + " hidden=\"1\">" + esc(refText(q)) + "</definedName>";
            }
            if (m.repeatRows)
                names += "<definedName name=\"_xlnm.Print_Titles\"" + local + '>' + esc(refText(q).section(u'!', 0, -2)) + "!$1:$" + QByteArray::number(m.repeatRows) + "</definedName>";
        }
        for (auto i = book.names.begin(); i != book.names.end(); ++i) {
            names += "<definedName name=\"" + esc(book.nameText.value(i.key(), i.key().section(u' ', 1))) + '"';
            for (int k = 0; k < int(book.sheets.size()); ++k)
                if (i->sheet && book.sheets[size_t(k)]->id == i->sheet) names += " localSheetId=\"" + QByteArray::number(k) + '"';
            names += (i->hidden ? " hidden=\"1\">" : ">") + formula(i->means) + "</definedName>";
        }
        if (!names.isEmpty()) w += "<definedNames>" + names + "</definedNames>";
        w += "<calcPr calcId=\"191029\" fullCalcOnLoad=\"1\"/></workbook>";
        parts << Zip::Part{QStringLiteral("xl/theme/theme1.xml"), theme()};
        types += "<Override PartName=\"/xl/theme/theme1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.theme+xml\"/>";
        links.add("theme", QStringLiteral("theme/theme1.xml"));
        part(QStringLiteral("xl/styles.xml"), styles(), "spreadsheetml.styles");
        links.add("styles", QStringLiteral("styles.xml"));
        part(QStringLiteral("xl/sharedStrings.xml"), HEAD + "<sst xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" count=\"" + QByteArray::number(stringUses) + "\" uniqueCount=\"" + QByteArray::number(stringAt.size()) + "\">" + stringAll + "</sst>", "spreadsheetml.sharedStrings");
        links.add("sharedStrings", QStringLiteral("sharedStrings.xml"));
        if (dynamic) {
            // Says of array formulas that they take the room they need.
            part(QStringLiteral("xl/metadata.xml"), HEAD + "<metadata xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:xda=\"http://schemas.microsoft.com/office/spreadsheetml/2017/dynamicarray\"><metadataTypes count=\"1\"><metadataType name=\"XLDAPR\" minSupportedVersion=\"120000\" copy=\"1\" pasteAll=\"1\" pasteValues=\"1\" merge=\"1\" splitFirst=\"1\" rowColShift=\"1\" clearFormats=\"1\" clearComments=\"1\" assign=\"1\" coerce=\"1\" cellMeta=\"1\"/></metadataTypes>"
                "<futureMetadata name=\"XLDAPR\" count=\"1\"><bk><extLst><ext uri=\"{bdbb8cdc-fa1e-496e-a857-3c3f30c029c3}\"><xda:dynamicArrayProperties fDynamic=\"1\" fCollapsed=\"0\"/></ext></extLst></bk></futureMetadata><cellMetadata count=\"1\"><bk><rc t=\"1\" v=\"0\"/></bk></cellMetadata></metadata>", "spreadsheetml.sheetMetadata");
            links.add("sheetMetadata", QStringLiteral("metadata.xml"));
        }
        part(QStringLiteral("xl/_rels/workbook.xml.rels"), links.bytes());
        part(QStringLiteral("xl/workbook.xml"), w, "spreadsheetml.sheet.main");
        Links top;
        top.add("officeDocument", QStringLiteral("xl/workbook.xml"));
        QList<Zip::Part> out{{QStringLiteral("[Content_Types].xml"), HEAD + "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/>" + types + "</Types>"},
                             {QStringLiteral("_rels/.rels"), top.bytes()}};
        return Zip::pack(out + parts);
    }
};

} // namespace

QByteArray writeXlsx(SheetCore &book, QString *why)
{
    if (book.sheets.empty()) {
        *why = QStringLiteral("There is nothing to save");
        return {};
    }
    Writer w{book, {}, {}, {}, {}, {}, 0, false, 0, 0};
    return w.all();
}
