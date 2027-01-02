#include "SheetXlsx.h"

#include "Zip.h"

#include <QRegularExpression>
#include <QXmlStreamReader>

#include <cmath>

/* .ods as in ISO 26300, only to be read: saving goes to an .xlsx. */

static constexpr qint64 MOST_CELLS = 5000000, MOST_CHUNKS = 200000;

namespace {

struct Xml : QXmlStreamReader
{
    explicit Xml(const QByteArray &b) : QXmlStreamReader(b) {}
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
    // Every program writes these names with the same beginnings.
    bool in(const char *n) const { return isStartElement() && qualifiedName() == QLatin1String(n); }
    bool out(const char *n) const { return isEndElement() && qualifiedName() == QLatin1String(n); }
    QString get(const char *n) const { return attributes().value(QLatin1String(n)).toString(); }
    int whole(const char *n, int if_) const { bool ok; const int v = attributes().value(QLatin1String(n)).toInt(&ok); return ok ? v : if_; }
};

double pixels(const QString &v)
{
    static const QHash<QString, double> units{{"cm", 96 / 2.54}, {"mm", 96 / 25.4}, {"in", 96}, {"pt", 96 / 72.0}, {"pc", 16}, {"px", 1}};
    return v.size() < 3 ? 0 : qBound(0.0, v.left(v.size() - 2).toDouble() * units.value(v.right(2), 0), 100000.0);
}
quint32 color(const QString &v) { bool ok; const quint32 c = v.mid(1).toUInt(&ok, 16); return ok && v.size() == 7 && v[0] == u'#' ? 0xff000000u | c : 0; }

Edge edge(const QString &v)
{
    Edge e;
    const QStringList p = v.split(u' ', Qt::SkipEmptyParts);
    if (p.size() < 3) return e;
    const double w = pixels(p[0]) * 0.75;
    const QString &k = p[1];
    e.kind = k.startsWith(QLatin1String("double")) ? Edge::Double : k == QLatin1String("dotted") ? Edge::Dotted : k.contains(QLatin1String("dash")) ? Edge::Dashed
           : k == QLatin1String("none") || k == QLatin1String("hidden") ? Edge::None : w < 0.3 ? Edge::Hair : w < 1.3 ? Edge::Thin : w < 2.3 ? Edge::Medium : Edge::Thick;
    e.color = color(p[2]) == 0xff000000u ? 0 : color(p[2]);
    return e;
}

QString quotedSheet(const QString &n)
{
    static const QRegularExpression easy(QStringLiteral("\\A[\\p{L}_][\\p{L}\\p{N}_]*\\z")), cell(QStringLiteral("\\A[A-Za-z]{1,3}[0-9]+\\z"));
    return easy.match(n).hasMatch() && !cell.match(n).hasMatch() ? n : u'\'' + QString(n).replace(u'\'', QLatin1String("''")) + u'\'';
}

struct Reader
{
    SheetCore &book;
    QStringList *losses;
    Zip zip;
    struct Raw { QString parent, data; QHash<QString, QString> p; };
    QHash<QString, Raw> looks;              // "table-cell ce1"
    struct Number { QString code; QList<std::pair<QString, QString>> maps; };
    QHash<QString, Number> numbers;
    QHash<QString, int> ids;
    Style base;
    qint64 cells = 0;
    QString trouble;

    void lose(const char *what) { const QString w = QLatin1String(what); if (!losses->contains(w)) *losses << w; }

    // ── how numbers are written ────────────────────────────────
    static QString literal(const QString &t)
    {
        QString out, held;
        const auto drop = [&] { if (!held.isEmpty()) out += u'"' + held + u'"'; held.clear(); };
        for (const QChar c : t) {
            if (QStringView(u" -/:()").contains(c)) drop(), out += c;
            else if (c == u'"') drop(), out += QLatin1String("\\\"");
            else held += c;
        }
        drop();
        return out;
    }
    void number(Xml &x)
    {
        const QString kind = x.qualifiedName().toString(), name = x.get("style:name");
        const bool runs = x.get("number:truncate-on-overflow") == QLatin1String("false");
        bool first = true;
        Number n;
        while (x.go() && !(x.isEndElement() && x.qualifiedName() == kind)) {
            if (!x.isStartElement()) continue;
            const QString e = x.qualifiedName().toString();
            const bool lang = x.get("number:style") == QLatin1String("long");
            const auto time = [&](const char *one) { QString c = QString::fromLatin1(one).repeated(lang ? 2 : 1); if (runs && first) c = u'[' + c + u']'; first = false; n.code += c; };
            if (e == QLatin1String("number:number")) {
                const int most = qBound(0, x.whole("number:decimal-places", 0), 20), least = qBound(0, x.whole("number:min-decimal-places", most), most), whole = qBound(0, x.whole("number:min-integer-digits", 1), 20);
                if (!x.attributes().hasAttribute(QLatin1String("number:decimal-places")) && kind == QLatin1String("number:number-style") && whole <= 1) { n.code += QLatin1String("General"); continue; }
                if (x.get("number:grouping") == QLatin1String("true")) n.code += QLatin1String("#,##") + (whole ? QString(whole, u'0') : QStringLiteral("#"));
                else n.code += whole ? QString(whole, u'0') : QStringLiteral("#");
                if (most) n.code += u'.' + QString(least, u'0') + QString(most - least, u'#');
                for (double f = x.get("number:display-factor").toDouble(); f >= 1000; f /= 1000) n.code += u',';
            } else if (e == QLatin1String("number:scientific-number")) {
                const int d = qBound(0, x.whole("number:decimal-places", 2), 20);
                n.code += QString(qBound(1, x.whole("number:min-integer-digits", 1), 20), u'0') + (d ? u'.' + QString(d, u'0') : QString()) + QLatin1String("E+") + QString(qBound(1, x.whole("number:min-exponent-digits", 2), 5), u'0');
            } else if (e == QLatin1String("number:fraction")) {
                n.code += QLatin1String("# ") + QString(qBound(1, x.whole("number:min-numerator-digits", 1), 5), u'?') + u'/'
                        + (x.get("number:denominator-value").isEmpty() ? QString(qBound(1, x.whole("number:min-denominator-digits", 1), 5), u'?') : x.get("number:denominator-value").left(6));
            } else if (e == QLatin1String("number:text")) {
                const QString t = x.readElementText(QXmlStreamReader::SkipChildElements);
                n.code += kind == QLatin1String("number:percentage-style") && t.contains(u'%') ? QString(t).replace(u' ', QString()) : literal(t);
            } else if (e == QLatin1String("number:currency-symbol")) n.code += literal(x.readElementText(QXmlStreamReader::SkipChildElements));
            else if (e == QLatin1String("number:text-content")) n.code += u'@';
            else if (e == QLatin1String("number:day")) n.code += lang ? "dd" : "d";
            else if (e == QLatin1String("number:month")) n.code += x.get("number:textual") == QLatin1String("true") ? (lang ? "mmmm" : "mmm") : (lang ? "mm" : "m");
            else if (e == QLatin1String("number:year")) n.code += lang ? "yyyy" : "yy";
            else if (e == QLatin1String("number:day-of-week")) n.code += lang ? "dddd" : "ddd";
            else if (e == QLatin1String("number:hours")) time("h");
            else if (e == QLatin1String("number:minutes")) time("m");
            else if (e == QLatin1String("number:seconds")) { time("s"); if (const int d = qBound(0, x.whole("number:decimal-places", 0), 3)) n.code += u'.' + QString(d, u'0'); }
            else if (e == QLatin1String("number:am-pm")) n.code += QLatin1String("AM/PM");
            else if (e == QLatin1String("style:text-properties")) {
                static const QHash<QString, QString> known{{"#ff0000", "[Red]"}, {"#0000ff", "[Blue]"}, {"#00ff00", "[Green]"}, {"#ffff00", "[Yellow]"}, {"#ff00ff", "[Magenta]"}, {"#00ffff", "[Cyan]"}, {"#ffffff", "[White]"}, {"#000000", "[Black]"}};
                n.code += known.value(x.get("fo:color").toLower());
            } else if (e == QLatin1String("style:map")) n.maps << std::pair(x.get("style:condition").remove(u' '), x.get("style:apply-style-name"));
        }
        if (!name.isEmpty() && kind != QLatin1String("number:boolean-style")) numbers.insert(name, n);
    }
    QString format(const QString &name) const
    {
        const Number n = numbers.value(name);
        const auto at = [&](int i) { return numbers.value(n.maps[i].second).code; };
        QString f = n.code;
        // The one that is named is the last of its parts.
        if (n.maps.size() == 1 && (n.maps[0].first == QLatin1String("value()>=0") || n.maps[0].first == QLatin1String("value()>0"))) f = at(0) + u';' + f;
        else if (n.maps.size() == 2 && n.maps[0].first == QLatin1String("value()>0") && n.maps[1].first == QLatin1String("value()<0")) f = at(0) + u';' + at(1) + u';' + f;
        else if (n.maps.size() == 3 && n.maps[0].first == QLatin1String("value()>0") && n.maps[1].first == QLatin1String("value()<0")) f = at(0) + u';' + at(1) + u';' + at(2) + u';' + f;
        return f == QLatin1String("General") ? QString() : f.left(255);
    }

    // ── looks ──────────────────────────────────────────────────
    void styles(const QByteArray &b)
    {
        Xml x(b);
        QString now;
        while (x.go()) {
            if (x.in("office:body")) return;
            if (x.out("style:style") || x.out("style:default-style")) now.clear();
            if (!x.isStartElement()) continue;
            const QString n = x.qualifiedName().toString();
            if (n == QLatin1String("style:style") || n == QLatin1String("style:default-style")) {
                now = x.get("style:family") + u' ' + x.get("style:name");
                Raw r;
                r.parent = x.get("style:parent-style-name"), r.data = x.get("style:data-style-name");
                looks.insert(now, r);
            } else if (n.startsWith(QLatin1String("number:")) && n.endsWith(QLatin1String("-style"))) number(x);
            else if (!now.isEmpty() && n.endsWith(QLatin1String("-properties"))) {
                for (const auto &a : x.attributes()) looks[now].p.insert(a.qualifiedName().toString(), a.value().toString());
                // Its edges and the like may have parts of their own, which are nobody's style.
                x.skipCurrentElement();
            } else if (!now.isEmpty() && n == QLatin1String("style:map")) lose("Some looks that depend on the value");
        }
    }
    Raw whole(const QString &family, const QString &name) const
    {
        Raw out = looks.value(family + u' ');
        QList<Raw> up;
        for (QString n = name; !n.isEmpty() && up.size() < 20;) {
            const Raw r = looks.value(family + u' ' + n);
            up.prepend(r);
            n = r.parent;
        }
        for (const Raw &r : up) { out.p.insert(r.p); if (!r.data.isEmpty()) out.data = r.data; }
        return out;
    }
    Style styleOf(const QString &name)
    {
        const Raw r = whole(QStringLiteral("table-cell"), name);
        const auto at = [&](const char *k) { return r.p.value(QLatin1String(k)); };
        Style s;
        s.format = format(r.data);
        s.font = at("style:font-name").isEmpty() ? at("fo:font-family").remove(u'\'') : at("style:font-name");
        s.font = s.font.left(80);
        static const QRegularExpression twice(QStringLiteral("(?<=[A-Za-z ])[0-9]$"));        // "Arial1" is Arial, for the second time
        s.font.remove(twice);
        s.size = at("fo:font-size").endsWith(QLatin1String("pt")) ? qBound(1.0, pixels(at("fo:font-size")) * 0.75, 409.0) : 0;
        s.bold = at("fo:font-weight") == QLatin1String("bold") || at("fo:font-weight").toInt() >= 600;
        s.italic = !at("fo:font-style").isEmpty() && at("fo:font-style") != QLatin1String("normal");
        const QString u = at("style:text-underline-style"), k = at("style:text-line-through-style");
        s.underline = u.isEmpty() || u == QLatin1String("none") ? 0 : at("style:text-underline-type") == QLatin1String("double") ? 2 : 1;
        s.strike = !k.isEmpty() && k != QLatin1String("none");
        s.ink = color(at("fo:color")) == 0xff000000u ? 0 : color(at("fo:color"));
        s.fill = color(at("fo:background-color"));
        const Edge all = edge(at("fo:border"));
        const auto side = [&](const char *n) { return at(n).isEmpty() ? all : edge(at(n)); };
        s.left = side("fo:border-left"), s.right = side("fo:border-right"), s.top = side("fo:border-top"), s.bottom = side("fo:border-bottom");
        s.wrap = at("fo:wrap-option") == QLatin1String("wrap");
        const QString h = at("style:text-align-source") == QLatin1String("value-type") ? QString() : at("fo:text-align"), v = at("style:vertical-align");
        s.h = at("style:repeat-content") == QLatin1String("true") ? Style::Fill : h == QLatin1String("center") ? Style::Center : h == QLatin1String("end") || h == QLatin1String("right") ? Style::Right : h == QLatin1String("start") || h == QLatin1String("left") ? Style::Left : h == QLatin1String("justify") ? Style::Justify : Style::General;
        s.v = v == QLatin1String("top") ? Style::Top : v == QLatin1String("middle") ? Style::Middle : Style::Bottom;
        s.indent = quint8(qBound(0, int(std::lround(pixels(at("fo:margin-left")) / 13.3)), 50));
        const int turn = int(at("style:rotation-angle").remove(QLatin1String("deg")).toDouble());
        s.turn = at("style:direction") == QLatin1String("ttb") ? 255 : qint16(turn > 180 ? qMax(-90, turn - 360) : qBound(0, turn, 90));
        return s;
    }
    int idOf(const QString &name)
    {
        if (name.isEmpty() || name == QLatin1String("Default")) return -1;
        const auto i = ids.constFind(name);
        if (i != ids.constEnd()) return *i;
        Style s = styleOf(name);
        if (s.font == base.font) s.font.clear();
        if (s.size == base.size) s.size = 0;
        const int id = s == Style() ? -1 : book.styleId(s);
        ids.insert(name, id);
        return id;
    }

    // ── formulas ───────────────────────────────────────────────
    /** "$'Two words'.$A$1:.B2" as it is written here. Empty if it is in another file, or over several sheets. */
    static QString place(const QString &r)
    {
        QString sheet, out;
        int part = 0;
        for (int i = 0; i <= r.size(); ++part) {
            if (part > 1) return {};
            QString name;
            bool other = false;
            if (i < r.size() && r[i] == u'$' && i + 1 < r.size() && (r[i + 1] == u'\'' || r.indexOf(u'.', i) > i)) ++i;
            if (i < r.size() && r[i] == u'\'') {
                for (++i; i < r.size(); ++i) {
                    if (r[i] == u'\'') { if (i + 1 < r.size() && r[i + 1] == u'\'') ++i; else break; }
                    name += r[i];
                }
                ++i;
                if (i < r.size() && r[i] == u'#') return {};
                if (i >= r.size() || r[i] != u'.') return {};
                other = true, ++i;
            } else {
                const int dot = int(r.indexOf(u'.', i)), colon = int(r.indexOf(u':', i));
                if (dot < 0 || (colon >= 0 && dot > colon)) { if (part == 0) return {}; }
                else { name = r.mid(i, dot - i); other = !name.isEmpty(); i = dot + 1; }
            }
            int e = int(r.indexOf(u':', i));
            if (e < 0) e = int(r.size());
            const QString cell = r.mid(i, e - i);
            if (cell.contains(QLatin1String("#REF!"))) return QStringLiteral("#REF!");
            if (part == 0) { if (other) sheet = name; out = (other ? quotedSheet(name) + u'!' : QString()) + cell; }
            else { if (other && name.compare(sheet, Qt::CaseInsensitive)) return {}; out += u':' + cell; }
            i = e + 1;
        }
        // One cell may be said as a block of one.
        const int cut = int(out.lastIndexOf(u'!')) + 1;
        if (const QString c = out.mid(cut); c.section(u':', 0, 0) == c.section(u':', 1) && c.contains(QRegularExpression(QStringLiteral("[A-Z]\\$?[0-9]")))) out = out.left(cut) + c.section(u':', 0, 0);
        return out;
    }
    QString formula(QString f)
    {
        static const QRegularExpression before(QStringLiteral("\\A([a-z]+):=")), call(QStringLiteral("(?:COM\\.MICROSOFT|LEGACY|ORG\\.OPENOFFICE)\\.(?=[A-Z0-9.]+\\()"));
        const auto m = before.match(f);
        f = m.hasMatch() ? f.mid(m.capturedEnd()) : f.startsWith(u'=') ? f.mid(1) : f;
        if (m.captured(1) == QLatin1String("msoxl")) return f;
        QString out;
        static const QRegularExpression truth(QStringLiteral("(?<![A-Z0-9_.])(TRUE|FALSE)\\($"));
        int braces = 0;
        for (int i = 0; i < f.size(); ++i) {
            const QChar c = f[i];
            if (c == u'"' || c == u'\'') {
                int e = i + 1;
                while (e < f.size() && f[e] != c) ++e;
                out += f.mid(i, e + 1 - i);
                i = e;
            } else if (c == u'[') {
                const int e = int(f.indexOf(u']', i));
                if (e < 0) return {};
                const QString p = place(f.mid(i + 1, e - i - 1));
                if (p.isEmpty()) return {};
                out += p;
                i = e;
            } else if (c == u'{' || c == u'}') { braces += c == u'{' ? 1 : -1; out += c; }
            else if (c == u';') out += u',';
            else if (c == u'|' && braces) out += u';';
            else if (c == u'~') out += u',';
            else if (c == u'!') out += u' ';
            else if (c == u')' && truth.match(out).hasMatch()) out.chop(1);
            else out += c;
        }
        return out.remove(call);
    }

    // ── a sheet ────────────────────────────────────────────────
    struct Put { QString text, link; bool chart = false; };
    void words(Xml &x, Put *to, SheetData &s, int r, int c)
    {
        bool first = true;
        int deep = 0;
        while (!x.atEnd()) {
            const auto t = x.readNext();
            if (t == QXmlStreamReader::DTD) { x.raiseError(QStringLiteral("No")); return; }
            if (t == QXmlStreamReader::Characters) { if (deep) to->text += x.text(); continue; }
            if (t == QXmlStreamReader::EndElement) { if (!deep) return; if (x.qualifiedName() == QLatin1String("text:p") || deep > 1) --deep; else if (!--deep) {} continue; }
            if (t != QXmlStreamReader::StartElement) continue;
            if (x.in("office:annotation")) { lose("Comments on cells"); x.skipCurrentElement(); }
            else if (x.qualifiedName().startsWith(QLatin1String("draw:"))) drawing(x, s, r, c);
            else if (x.qualifiedName().startsWith(QLatin1String("table:"))) x.skipCurrentElement();
            else {
                if (x.in("text:p") && !deep) { if (!first) to->text += u'\n'; first = false; }
                else if (x.in("text:s")) to->text += QString(qBound(1, x.whole("text:c", 1), 1000), u' ');
                else if (x.in("text:tab")) to->text += u'\t';
                else if (x.in("text:line-break")) to->text += u'\n';
                else if (x.in("text:a")) to->link = x.get("xlink:href");
                else if (x.in("text:span")) lose("Different looks within one cell");
                ++deep;
            }
        }
    }
    /** Something lying over the cells: a chart is understood, and the rest is not. */
    void drawing(Xml &x, SheetData &s, int r, int c)
    {
        const QString outer = x.qualifiedName().toString();
        const double wide = pixels(x.get("svg:width")), high = pixels(x.get("svg:height"));
        Chart k;
        k.r1 = r, k.c1 = c, k.x1 = pixels(x.get("svg:x")), k.y1 = pixels(x.get("svg:y"));
        QString object;
        int deep = 1;
        while (deep > 0 && x.go()) {
            deep += x.isStartElement() ? 1 : -1;
            if (x.in("draw:object")) object = x.get("xlink:href");
        }
        if (object.startsWith(QLatin1String("./"))) object.remove(0, 2);
        if (!object.isEmpty() && zip.has(object + QLatin1String("/content.xml")) && s.meta.charts.size() < 200) {
            charts << Waiting{&s, k, wide, high, zip.file(object + QLatin1String("/content.xml"))};
            return;
        }
        lose(outer == QLatin1String("draw:frame") ? "Pictures" : "Drawn shapes and text boxes");
    }
    struct Waiting { SheetData *s; Chart c; double wide, high; QByteArray what; };
    QList<Waiting> charts;
    void chart(Waiting w)
    {
        Xml x(w.what);
        Chart &c = w.c;
        QHash<QString, QHash<QString, QString>> how;
        QString now, x1, title;
        int in = 0, axis = 0;                           // 1 in the title, 2 in an axis
        bool known = false;
        c.legend.clear();
        c.grid = false;
        while (x.go()) {
            if (x.isEndElement()) { if (x.out("chart:title")) { (in == 2 ? (axis ? c.yTitle : c.xTitle) : c.title) = title.trimmed(); title.clear(); } if (x.out("chart:axis")) in = 0; continue; }
            if (x.in("style:style")) now = x.get("style:name");
            else if (x.qualifiedName().endsWith(QLatin1String("-properties"))) for (const auto &a : x.attributes()) how[now].insert(a.qualifiedName().toString(), a.value().toString());
            else if (x.in("chart:chart")) {
                static const QHash<QString, Chart::Kind> all{{"chart:bar", Chart::Columns}, {"chart:line", Chart::Lines}, {"chart:area", Chart::Areas}, {"chart:circle", Chart::Pie}, {"chart:ring", Chart::Ring}, {"chart:scatter", Chart::Points}};
                known = all.contains(x.get("chart:class"));
                c.kind = all.value(x.get("chart:class"));
            } else if (x.in("chart:plot-area")) {
                const auto h = how.value(x.get("chart:style-name"));
                if (c.kind == Chart::Columns && h.value(QStringLiteral("chart:vertical")) == QLatin1String("true")) c.kind = Chart::Bars;
                c.percent = h.value(QStringLiteral("chart:percentage")) == QLatin1String("true");
                c.stacked = c.percent || h.value(QStringLiteral("chart:stacked")) == QLatin1String("true");
                c.smooth = h.value(QStringLiteral("chart:interpolation")).contains(QLatin1String("spline"));
            } else if (x.in("chart:legend")) {
                const QString p = x.get("chart:legend-position");
                c.legend = p == QLatin1String("start") ? "l" : p == QLatin1String("top") ? "t" : p == QLatin1String("bottom") ? "b" : "r";
            } else if (x.in("chart:axis")) in = 2, axis = x.get("chart:dimension") == QLatin1String("y");
            else if (x.in("chart:grid")) c.grid = c.grid || (in == 2 && axis);
            else if (x.in("text:p")) title += x.readElementText(QXmlStreamReader::IncludeChildElements);
            else if (x.in("chart:categories")) x1 = place(x.get("table:cell-range-address"));
            else if (x.in("chart:series") && c.lines.size() < 250) {
                ChartLine l;
                l.y = place(x.get("chart:values-cell-range-address"));
                if (const QString n = place(x.get("chart:label-cell-address")); !n.isEmpty()) l.name = u'=' + n;
                const auto h = how.value(x.get("chart:style-name"));
                l.color = color(h.value(QStringLiteral("draw:fill-color")).isEmpty() || c.kind == Chart::Lines || c.kind == Chart::Points ? h.value(QStringLiteral("svg:stroke-color")) : h.value(QStringLiteral("draw:fill-color")));
                if (const QString m = h.value(QStringLiteral("chart:symbol-type")); !m.isEmpty() && m != QLatin1String("none")) c.marks = true;
                if (h.value(QStringLiteral("draw:stroke")) != QLatin1String("none")) c.joined = true;
                if (h.value(QStringLiteral("chart:data-label-number")).contains(QLatin1String("value"))) c.labels = true;
                if (!l.y.isEmpty()) c.lines << l;
            } else if (x.in("chart:domain") && !c.lines.isEmpty()) c.lines.last().x = place(x.get("table:cell-range-address"));
        }
        if (!known || c.lines.isEmpty()) { lose("Charts of a kind that is not known here"); return; }
        for (ChartLine &l : c.lines) if (l.x.isEmpty()) l.x = x1.isEmpty() && c.kind == Chart::Points ? c.lines[0].x : x1;
        // From where it begins, by how large it is.
        const Meta &m = w.s->meta;
        const auto end = [](int at, double left, const QMap<int, double> &sizes, double usual, double *rest) {
            for (; left > 0 && at < 100000; ++at) { const double k = sizes.value(at, usual); if (left < k) break; left -= k; }
            *rest = qMax(0.0, left);
            return at;
        };
        QMap<int, double> high = m.grown;
        high.insert(m.heights);
        double x0, y0;
        c.c1 = end(c.c1, c.x1, m.widths, m.colWidth, &x0), c.r1 = end(c.r1, c.y1, high, m.rowHeight, &y0);
        c.x1 = x0, c.y1 = y0;
        c.c2 = end(c.c1, c.x1 + w.wide, m.widths, m.colWidth, &c.x2), c.r2 = end(c.r1, c.y1 + w.high, high, m.rowHeight, &c.y2);
        c.id = int(w.s->meta.charts.size()) + 1;
        w.s->meta.charts << c;
    }

    static double timeOf(const QString &v)
    {
        static const QRegularExpression re(QStringLiteral("\\A(-?)P(?:(\\d+)D)?T(?:(\\d+)H)?(?:(\\d+)M)?(?:([\\d.]+)S)?\\z"));
        const auto m = re.match(v);
        const double t = m.captured(2).toDouble() + m.captured(3).toDouble() / 24 + m.captured(4).toDouble() / 1440 + m.captured(5).toDouble() / 86400;
        return m.captured(1).isEmpty() ? t : -t;
    }

    void sheet(Xml &x, SheetData &s)
    {
        Meta &m = s.meta;
        int row = 0, col = 0, rows = 1, column = 0, inside = 0;
        QMap<int, QString> usual;               // the style of a column, from there on
        QList<Box> filled;
        const Raw table = whole(QStringLiteral("table"), x.get("table:style-name"));
        m.hidden = table.p.value(QStringLiteral("table:display")) == QLatin1String("false");
        m.tab = color(table.p.value(QStringLiteral("table:tab-color")));
        if (x.get("table:protected") == QLatin1String("true")) lose("The protection of sheets");
        while (x.go() && !(x.out("table:table") && !inside)) {
            if (x.out("table:table")) { --inside; continue; }
            if (x.out("table:table-row")) { row += rows; continue; }
            if (!x.isStartElement()) continue;
            if (x.in("table:table")) ++inside;
            else if (x.in("table:shapes")) {
                while (x.go() && !x.out("table:shapes")) if (x.isStartElement()) drawing(x, s, 0, 0);
            } else if (x.in("table:table-column")) {
                const int n = qBound(1, x.whole("table:number-columns-repeated", 1), MAX_COLS - qMin(column, MAX_COLS - 1));
                const double w = std::round(pixels(whole(QStringLiteral("table-column"), x.get("table:style-name")).p.value(QStringLiteral("style:column-width"))));
                const QString style = x.get("table:default-cell-style-name"), seen = x.get("table:visibility");
                const int id = idOf(style);
                usual.insert(column, style);
                // The long rest of a sheet, with nothing in it, is not worth a word for each.
                const bool rest = n > 1000 || column + n >= MAX_COLS;
                for (int c = column; c < column + n && c < MAX_COLS; ++c) {
                    if (w > 0 && w != m.colWidth && !rest) m.widths.insert(c, w);
                    if (!seen.isEmpty() && seen != QLatin1String("visible")) m.hiddenCols.insert(c, Meta::ByHand);
                    if (id >= 0) m.colStyles.insert(c, id);
                }
                column += n;
            } else if (x.in("table:table-column-group") || x.in("table:table-row-group")) lose("Groups of rows and columns");
            else if (x.in("table:table-row")) {
                col = 0;
                rows = qMax(1, x.whole("table:number-rows-repeated", 1));
                const Raw r = whole(QStringLiteral("table-row"), x.get("table:style-name"));
                const double h = std::round(pixels(r.p.value(QStringLiteral("style:row-height"))));
                const QString seen = x.get("table:visibility");
                for (int k = row; k < qMin(MAX_ROWS, row + qMin(rows, 20000)); ++k) {
                    if (h > 0 && h != m.rowHeight && rows < 20000) (r.p.value(QStringLiteral("style:use-optimal-row-height")) == QLatin1String("false") ? m.heights : m.grown).insert(k, qMin(h, 546.0));
                    if (!seen.isEmpty() && seen != QLatin1String("visible")) m.hiddenRows.insert(k, seen == QLatin1String("filter") ? Meta::ByFilter : Meta::ByHand);
                }
            } else if (x.in("table:table-cell") || x.in("table:covered-table-cell")) {
                const bool covered = x.in("table:covered-table-cell");
                const int n = qMax(1, x.whole("table:number-columns-repeated", 1));
                const QString style = x.get("table:style-name"), type = x.get("office:value-type"), error = x.get("calcext:value-type"), value = x.get("office:value");
                const QString f = x.get("table:formula"), date = x.get("office:date-value"), time = x.get("office:time-value"), flag = x.get("office:boolean-value"), said = x.get("office:string-value");
                const int wide = x.whole("table:number-columns-spanned", 1), tall = x.whole("table:number-rows-spanned", 1), aRows = x.whole("table:number-matrix-rows-spanned", 0), aCols = x.whole("table:number-matrix-columns-spanned", 0);
                if (!x.get("table:content-validation-name").isEmpty()) lose("What may be typed into cells");
                Put p;
                words(x, &p, s, qMin(row, MAX_ROWS - 1), qMin(col, MAX_COLS - 1));
                if (row >= MAX_ROWS || col >= MAX_COLS) { col = qMin(col + n, MAX_COLS); continue; }
                const int id = idOf(style);
                Value v;
                if (error == QLatin1String("error") || (type == QLatin1String("string") && !f.isEmpty() && p.text.startsWith(u'#') && (p.text.endsWith(u'!') || p.text.endsWith(u'?') || p.text == QLatin1String("#N/A")))) v = Value::error(p.text.toLatin1().constData());
                else if (type == QLatin1String("float") || type == QLatin1String("percentage") || type == QLatin1String("currency")) { bool ok; const double d = value.toDouble(&ok); if (ok && std::isfinite(d)) v = Value::num(d); }
                else if (type == QLatin1String("date")) v = understand(date.left(19).replace(u'T', u' '));
                else if (type == QLatin1String("time")) v = Value::num(timeOf(time));
                else if (type == QLatin1String("boolean")) v = Value::boolean(flag == QLatin1String("true"));
                else if (type == QLatin1String("string") || !p.text.isEmpty()) v = Value::text((p.text.isEmpty() ? said : p.text).left(32767));
                // So do some write one that is only true or false.
                const QString asked = f.isEmpty() ? QString() : formula(f), g = asked == QLatin1String("TRUE") || asked == QLatin1String("FALSE") ? QString() : asked;
                if (!f.isEmpty() && asked.isEmpty()) lose("Formulas that are not understood: their last values stay");
                if ((wide > 1 || tall > 1) && !covered && m.merges.size() < 100000) m.merges << Box{row, col, qMin(MAX_ROWS, row + tall) - 1, qMin(MAX_COLS, col + wide) - 1};
                const bool holds = v.kind != Value::Empty || !g.isEmpty();
                // An empty one only for how it looks, and not to the end of the sheet.
                if (holds || (id >= 0 && n <= 256 && rows <= 1000 && !covered))
                    for (int r = row; r < qMin(MAX_ROWS, row + rows); ++r)
                        for (int c = col; c < qMin(MAX_COLS, col + n); ++c) {
                            bool in = false;
                            for (const Box &k : filled) in = in || k.has(r, c);
                            if (in && g.isEmpty()) { if (id >= 0) book.putRaw(s, r, c, Content::of({}, id)); continue; }
                            if (!holds && usual.upperBound(c) != usual.begin() && std::prev(usual.upperBound(c)).value() == style) continue;
                            if (++cells > MOST_CELLS || s.count > MOST_CHUNKS) { trouble = QStringLiteral("There is more in it than can be opened here"); return; }
                            if (g.isEmpty()) { book.putRaw(s, r, c, Content::of(v, id)); continue; }
                            Content y = Content::formula(g, id);
                            y.implicit = aRows == 0;
                            if (aRows > 0 && aCols > 0 && qint64(aRows) * aCols < 200000) {
                                y.fixedRows = qMin(aRows, MAX_ROWS - r), y.fixedCols = qMin(aCols, MAX_COLS - c);
                                if (filled.size() < 1000 && (aRows > 1 || aCols > 1)) filled << Box{r, c, r + y.fixedRows - 1, c + y.fixedCols - 1};
                            }
                            y.last = std::make_shared<Value>(v);
                            book.putRaw(s, r, c, y);
                            if (const Cell *z = s.at(r, c); z && z->f && !z->f->t->ast) {
                                lose("Formulas that are not understood: their last values stay");
                                book.putRaw(s, r, c, Content::of(v, id));
                            }
                        }
                if (!p.link.isEmpty() && m.links.size() < 100000) {
                    if (p.link.startsWith(u'#')) { const QString to = place(p.link.mid(1)); p.link = to.isEmpty() ? QString() : u'#' + to; }
                    if (!p.link.isEmpty()) m.links.insert(quint64(row) << 14 | quint64(col), p.link.left(2000));
                }
                col = qMin(MAX_COLS, col + n);
            } else if (x.in("calcext:conditional-formats")) { lose("Some looks that depend on the value"); x.skipCurrentElement(); }
            else if (x.in("calcext:sparkline-groups")) { lose("Small charts inside cells"); x.skipCurrentElement(); }
        }
    }

    void settings(const QByteArray &b)
    {
        Xml x(b);
        QStringList in;
        QHash<QString, QString> of;
        QString sheet;
        while (x.go()) {
            if (x.in("config:config-item-map-named") || x.in("config:config-item-map-entry")) { in << x.get("config:name"); if (in.size() > 1 && in[in.size() - 2] == QLatin1String("Tables")) sheet = in.last(), of.clear(); }
            else if (x.in("config:config-item-map-indexed")) in << QString();
            else if (x.in("config:config-item")) {
                const QString n = x.get("config:name"), v = x.readElementText();
                if (n == QLatin1String("ActiveTable")) book.shownSheet = qMax(0, book.indexOf(v));
                of.insert(n, v);
            } else if (x.out("config:config-item-map-entry") || x.out("config:config-item-map-named") || x.out("config:config-item-map-indexed")) {
                if (in.size() > 1 && in[in.size() - 2] == QLatin1String("Tables"))
                    if (const int i = book.indexOf(sheet); i >= 0) {
                        Meta &m = book.sheets[size_t(i)]->meta;
                        if (of.value(QStringLiteral("HorizontalSplitMode")) == QLatin1String("2")) m.freezeCols = qBound(0, of.value(QStringLiteral("HorizontalSplitPosition")).toInt(), 1000);
                        if (of.value(QStringLiteral("VerticalSplitMode")) == QLatin1String("2")) m.freezeRows = qBound(0, of.value(QStringLiteral("VerticalSplitPosition")).toInt(), 1000);
                        if (const int z = of.value(QStringLiteral("ZoomValue")).toInt(); z > 0) m.zoom = qBound(0.25, z / 100.0, 4.0);
                        m.grid = of.value(QStringLiteral("ShowGrid")) != QLatin1String("false");
                    }
                if (!in.isEmpty()) in.removeLast();
            }
        }
    }

    QString all(const QString &path)
    {
        if (const QString why = zip.open(path); !why.isEmpty()) return why;
        if (zip.file(QStringLiteral("META-INF/manifest.xml")).contains("encryption-data")) return QStringLiteral("It is locked with a password, and cannot be read here");
        const QByteArray body = zip.file(QStringLiteral("content.xml"));
        styles(zip.file(QStringLiteral("styles.xml")));
        styles(body);
        base = styleOf(QStringLiteral("Default"));
        if (!base.font.isEmpty()) book.font = base.font;
        else base.font = book.font;
        if (base.size > 0) book.size = base.size;
        else base.size = 10, book.size = 10;
        const auto named = [&](const QString &name, const QString &f, int on) {
            if (f.isEmpty() || name.isEmpty()) return;
            const QString k = QString::number(on) + u' ' + name.toUpper();
            book.names.insert(k, {f, on, false});
            book.nameText.insert(k, name);
        };
        // The names first: a formula may be before the sheet, or the name, that it uses.
        bool found = false;
        QStringList called;
        for (int round = 0; round < 2; ++round) {
            Xml x(body);
            int at = -1;
            bool on = false;
            while (x.go()) {
                if (x.in("office:spreadsheet")) found = on = true;
                if (!on || !x.isStartElement()) continue;
                if (x.in("table:table")) {
                    ++at;
                    if (round == 0) {
                        const QString n = x.get("table:name");
                        if (at > 1000) return QStringLiteral("There is more in it than can be opened here");
                        book.addRaw(book.badSheetName(n).isEmpty() ? n : book.freeSheetName(QStringLiteral("Sheet")));
                        int deep = 1;
                        while (deep > 0 && x.go()) {
                            deep += x.in("table:table") ? 1 : x.out("table:table") ? -1 : 0;
                            if (x.in("table:named-range")) named(x.get("table:name"), place(x.get("table:cell-range-address")), book.sheets.back()->id);
                            else if (x.in("table:named-expression")) named(x.get("table:name"), formula(x.get("table:expression")), book.sheets.back()->id);
                        }
                    } else {
                        sheet(x, *book.sheets[size_t(at)]);
                        if (!trouble.isEmpty()) return trouble;
                    }
                } else if (round == 0 && x.in("table:named-range")) named(x.get("table:name"), place(x.get("table:cell-range-address")), 0);
                else if (round == 0 && x.in("table:named-expression")) named(x.get("table:name"), formula(x.get("table:expression")), 0);
                else if (round == 1 && x.in("table:database-range") && x.get("table:display-filter-buttons") == QLatin1String("true")) {
                    const QString a = place(x.get("table:target-range-address"));
                    const int cut = int(a.lastIndexOf(u'!'));
                    QString on = a.left(qMax(0, cut));
                    if (on.startsWith(u'\'')) on = on.mid(1, on.size() - 2).replace(QLatin1String("''"), QLatin1String("'"));
                    const int i = book.indexOf(on);
                    const QList<Box> b = boxesOf(a.mid(cut + 1).remove(u'$'));
                    if (i >= 0 && !b.isEmpty()) {
                        Meta &m = book.sheets[size_t(i)]->meta;
                        m.filter.on = true, m.filter.box = b[0];
                        if (std::any_of(m.hiddenRows.cbegin(), m.hiddenRows.cend(), [](quint8 k) { return k == Meta::ByFilter; })) lose("Some filters: what they hide stays hidden");
                        for (quint8 &k : m.hiddenRows) k = Meta::ByHand;
                    }
                } else if (round == 1 && x.in("table:data-pilot-tables")) lose("Pivot tables: their cells stay as they are");
                else if (round == 1 && x.in("table:tracked-changes")) { lose("Changes that were being followed"); x.skipCurrentElement(); }
            }
            if (x.hasError()) return QStringLiteral("The file is damaged");
            if (!found || book.sheets.empty()) return QStringLiteral("There is no workbook in this file");
        }
        for (const Waiting &w : std::as_const(charts)) chart(w);
        settings(zip.file(QStringLiteral("settings.xml")));
        if (std::all_of(book.sheets.begin(), book.sheets.end(), [](const SheetP &s) { return s->meta.hidden; })) book.sheets[0]->meta.hidden = false;
        return {};
    }
};

} // namespace

QString readOds(const QString &path, SheetCore &book, QStringList *losses)
{
    book.clear();
    Reader r{book, losses, {}, {}, {}, {}, {}, 0, {}, {}};
    const QString why = r.all(path);
    if (!why.isEmpty()) {
        book.clear();
        return why;
    }
    book.changedAll();
    book.recalc();
    return {};
}
