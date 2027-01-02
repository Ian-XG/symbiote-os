#include "DeckModel.h"
#include "Zip.h"

#include <QHash>
#include <QRegularExpression>
#include <QXmlStreamReader>

#include <cmath>

/* .odp as in ISO 26300, only to be read: saving goes to a .pptx. Everything on
 * a slide says itself how it looks; a theme of ours stands behind it only for
 * what is put on it later. */
namespace deck {
namespace {

struct Node
{
    QString name, text;                         // letters between two others are a node without a name
    QHash<QString, QString> attrs;
    QVector<Node> kids;
    QString at(const char *n) const { return attrs.value(QLatin1String(n)); }
    bool is(const char *n) const { return name == QLatin1String(n); }
    const Node &kid(const char *n) const { static const Node none; for (const Node &k : kids) if (k.is(n)) return k; return none; }
    bool there() const { return !name.isEmpty(); }
    QString plain() const { QString t = text; for (const Node &k : kids) t += k.plain(); return t; }
    const Node *deep(const char *n) const { for (const Node &k : kids) { if (k.is(n)) return &k; if (const Node *d = k.deep(n)) return d; } return nullptr; }
};

/** Every program writes these names with the same beginnings. */
Node tree(const QByteArray &bytes)
{
    if (bytes.isEmpty() || bytes.size() > (120 << 20)) return {};
    QXmlStreamReader x(bytes);
    QVector<Node> open;
    int count = 0;
    while (!x.atEnd()) {
        switch (x.readNext()) {
        case QXmlStreamReader::DTD: return {};
        case QXmlStreamReader::StartElement: {
            if (++count > 2000000 || open.size() > 150) return {};
            Node n;
            n.name = x.qualifiedName().toString();
            for (const auto &a : x.attributes()) n.attrs.insert(a.qualifiedName().toString(), a.value().toString());
            open << n;
            break;
        }
        case QXmlStreamReader::Characters:
            if (!open.isEmpty() && open.last().name.startsWith(QLatin1String("text:"))) { Node t; t.text = x.text().toString(); open.last().kids << t; }
            else if (!open.isEmpty() && !x.isWhitespace()) open.last().text += x.text();
            break;
        case QXmlStreamReader::EndElement: {
            const Node n = open.takeLast();
            if (open.isEmpty()) return n;
            open.last().kids << n;
            break;
        }
        default: break;
        }
    }
    return {};
}

double points(const QString &v, double otherwise = 0)
{
    static const QHash<QString, double> units{{"cm", 72 / 2.54}, {"mm", 72 / 25.4}, {"in", 72}, {"pt", 1}, {"pc", 12}, {"px", .75}};
    bool ok = false;
    const double d = v.size() < 3 ? 0 : v.left(v.size() - 2).toDouble(&ok);
    return ok && std::isfinite(d) && units.contains(v.right(2)) ? qBound(-100000., d * units.value(v.right(2)), 100000.) : otherwise;
}
double part(const QString &v, double otherwise)
{
    bool ok = false;
    const double d = v.endsWith(u'%') ? v.chopped(1).toDouble(&ok) / 100 : v.toDouble(&ok);
    return ok && std::isfinite(d) ? qBound(0., d, 100.) : otherwise;
}
Ink ink(const QString &v, double opacity = 1)
{
    const QColor c(v);
    if (v.size() != 7 || !c.isValid()) return {};
    const Ink i = Ink::of(c);
    return opacity < 1 ? i.withAlpha(float(opacity)) : i;
}
double degrees(const QString &v) { return v.endsWith(QLatin1String("deg")) ? v.chopped(3).toDouble() : v.endsWith(QLatin1String("rad")) ? v.chopped(3).toDouble() * 180 / M_PI : v.toDouble() / 10; }

using Props = QHash<QString, QString>;          // "graphic draw:fill"

/** What a shape is called in the one kind of file, and in the other. */
QString shapeName(const QString &type)
{
    static const QHash<QString, QString> all{
        {"rectangle", "rect"}, {"round-rectangle", "roundRect"}, {"ellipse", "ellipse"}, {"isosceles-triangle", "triangle"}, {"right-triangle", "rtTriangle"}, {"parallelogram", "parallelogram"},
        {"diamond", "diamond"}, {"pentagon", "pentagon"}, {"hexagon", "hexagon"}, {"octagon", "octagon"}, {"cross", "plus"}, {"can", "can"}, {"cube", "cube"}, {"ring", "donut"}, {"block-arc", "blockArc"},
        {"right-arrow", "rightArrow"}, {"left-arrow", "leftArrow"}, {"up-arrow", "upArrow"}, {"down-arrow", "downArrow"}, {"left-right-arrow", "leftRightArrow"}, {"up-down-arrow", "upDownArrow"},
        {"quad-arrow", "quadArrow"}, {"notched-right-arrow", "notchedRightArrow"}, {"striped-right-arrow", "stripedRightArrow"}, {"chevron", "chevron"}, {"pentagon-right", "homePlate"}, {"circular-arrow", "circularArrow"},
        {"star4", "star4"}, {"star5", "star5"}, {"star6", "star6"}, {"star8", "star8"}, {"star12", "star12"}, {"star24", "star24"}, {"bang", "irregularSeal1"}, {"heart", "heart"}, {"sun", "sun"}, {"moon", "moon"},
        {"cloud", "cloud"}, {"lightning", "lightningBolt"}, {"smiley", "smileyFace"}, {"forbidden", "noSmoking"}, {"paper", "foldedCorner"}, {"quad-bevel", "bevel"}, {"flower", "flower"}, {"puzzle", "puzzle"},
        {"left-bracket", "leftBracket"}, {"right-bracket", "rightBracket"}, {"bracket-pair", "bracketPair"}, {"left-brace", "leftBrace"}, {"right-brace", "rightBrace"}, {"brace-pair", "bracePair"},
        {"rectangular-callout", "wedgeRectCallout"}, {"round-rectangular-callout", "wedgeRoundRectCallout"}, {"round-callout", "wedgeEllipseCallout"}, {"cloud-callout", "cloudCallout"},
        {"vertical-scroll", "verticalScroll"}, {"horizontal-scroll", "horizontalScroll"}, {"flowchart-process", "flowChartProcess"}, {"flowchart-alternate-process", "flowChartAlternateProcess"},
        {"flowchart-decision", "flowChartDecision"}, {"flowchart-data", "flowChartInputOutput"}, {"flowchart-predefined-process", "flowChartPredefinedProcess"}, {"flowchart-internal-storage", "flowChartInternalStorage"},
        {"flowchart-document", "flowChartDocument"}, {"flowchart-multidocument", "flowChartMultidocument"}, {"flowchart-terminator", "flowChartTerminator"}, {"flowchart-preparation", "flowChartPreparation"},
        {"flowchart-manual-input", "flowChartManualInput"}, {"flowchart-manual-operation", "flowChartManualOperation"}, {"flowchart-connector", "flowChartConnector"}, {"flowchart-off-page-connector", "flowChartOffpageConnector"},
        {"flowchart-card", "flowChartPunchedCard"}, {"flowchart-punched-tape", "flowChartPunchedTape"}, {"flowchart-summing-junction", "flowChartSummingJunction"}, {"flowchart-or", "flowChartOr"},
        {"flowchart-collate", "flowChartCollate"}, {"flowchart-sort", "flowChartSort"}, {"flowchart-extract", "flowChartExtract"}, {"flowchart-merge", "flowChartMerge"}, {"flowchart-stored-data", "flowChartOnlineStorage"},
        {"flowchart-delay", "flowChartDelay"}, {"flowchart-sequential-access", "flowChartMagneticTape"}, {"flowchart-magnetic-disk", "flowChartMagneticDisk"}, {"flowchart-direct-access-storage", "flowChartMagneticDrum"}, {"flowchart-display", "flowChartDisplay"}};
    return type.startsWith(QLatin1String("ooxml-")) ? type.mid(6) : all.value(type);
}

/** The path of a drawing, as SVG writes them. */
void drawn(const QString &d, double ox, double oy, Stroke *s)
{
    static const QRegularExpression token(QStringLiteral("[A-Za-z]|[-+]?(?:[0-9]+\\.?[0-9]*|\\.[0-9]+)(?:[eE][-+]?[0-9]+)?"));
    QStringList t;
    for (auto i = token.globalMatch(d); i.hasNext() && t.size() < 400000;) t << i.next().captured();
    double x = 0, y = 0, sx = 0, sy = 0, cx = 0, cy = 0;
    QChar op, last;
    int i = 0;
    const auto n = [&] { return i < t.size() ? t[i++].toDouble() : 0.; };
    const auto add = [&](Stroke::What w, double ax = 0, double ay = 0, double x1 = 0, double y1 = 0, double x2 = 0, double y2 = 0) {
        Stroke::Step p;
        p.what = w, p.x = float(ax - ox), p.y = float(ay - oy), p.x1 = float(x1 - ox), p.y1 = float(y1 - oy), p.x2 = float(x2 - ox), p.y2 = float(y2 - oy);
        s->steps << p;
    };
    while (i < t.size()) {
        if (t[i][0].isLetter()) op = t[i++][0];
        else if (op.isNull()) return;
        else if (op == u'M') op = u'L';
        else if (op == u'm') op = u'l';
        const bool near = op.isLower();
        const double bx = near ? x : 0, by = near ? y : 0;
        switch (op.toUpper().unicode()) {
        case 'M': x = bx + n(), y = by + n(), sx = x, sy = y; add(Stroke::Move, x, y); break;
        case 'L': x = bx + n(), y = by + n(); add(Stroke::To, x, y); break;
        case 'H': x = bx + n(); add(Stroke::To, x, y); break;
        case 'V': y = by + n(); add(Stroke::To, x, y); break;
        case 'C': case 'S': {
            double x1 = x, y1 = y;
            if (op.toUpper() == u'C') x1 = bx + n(), y1 = by + n();
            else if (last == u'C' || last == u'S') x1 = 2 * x - cx, y1 = 2 * y - cy;
            cx = bx + n(), cy = by + n(), x = bx + n(), y = by + n();
            add(Stroke::Cubic, x, y, x1, y1, cx, cy);
            break;
        }
        case 'Q': case 'T': {
            if (op.toUpper() == u'Q') cx = bx + n(), cy = by + n();
            else if (last == u'Q' || last == u'T') cx = 2 * x - cx, cy = 2 * y - cy;
            else cx = x, cy = y;
            const double x0 = x, y0 = y;
            x = bx + n(), y = by + n();
            add(Stroke::Cubic, x, y, x0 + (cx - x0) * 2 / 3, y0 + (cy - y0) * 2 / 3, x + (cx - x) * 2 / 3, y + (cy - y) * 2 / 3);
            break;
        }
        case 'A': i += 5; x = bx + n(), y = by + n(); add(Stroke::To, x, y); break;
        case 'Z': x = sx, y = sy; add(Stroke::Close); break;
        default: return;
        }
        last = op.toUpper();
        if (op.toUpper() == u'Z') op = QChar();
    }
}

struct Reader
{
    State &out;
    QStringList *losses;
    Zip zip;
    struct Raw { QString parent, family, master, layout; Props p; Node list; };
    QHash<QString, Raw> looks;                  // "paragraph P1"
    QHash<QString, Node> lists, fills, pictures, dashes, tables;
    QHash<QString, QString> faces;
    struct Page { Node node; int master = 0; };
    QHash<QString, Page> pages;
    QHash<QString, QString> said;               // headers, footers and dates, by their name
    QHash<QString, MediaP> media_;
    QHash<QString, quint64> byName;             // slides
    QVector<QPair<QString, QString>> waiting;
    int deepest = 0;

    void lose(const char *what) { const QString w = QLatin1String(what); if (losses && !losses->contains(w)) *losses << w; }

    // ── looks ──────────────────────────────────────────────────
    void gather(const Node &n)
    {
        for (const Node &k : n.kids) {
            if (k.is("style:style") || k.is("style:default-style") || k.is("style:presentation-page-layout")) {
                Raw r;
                r.family = k.at("style:family"), r.parent = k.at("style:parent-style-name");
                for (const Node &q : k.kids) {
                    if (!q.name.endsWith(QLatin1String("-properties"))) continue;
                    const QString kind = q.name.section(u':', 1).chopped(11) + u' ';
                    for (auto a = q.attrs.begin(); a != q.attrs.end(); ++a) r.p.insert(kind + a.key(), a.value());
                    if (const Node &c = q.kid("style:columns"); c.there()) r.p.insert(QStringLiteral("columns"), c.at("fo:column-count")), r.p.insert(QStringLiteral("gutter"), c.at("fo:column-gap"));
                    if (const Node &l = q.kid("text:list-style"); l.there()) r.list = l;
                }
                looks.insert(r.family + u' ' + k.at("style:name"), r);
            } else if (k.is("text:list-style")) lists.insert(k.at("style:name"), k);
            else if (k.is("draw:gradient") || k.is("draw:hatch")) fills.insert(k.at("draw:name"), k);
            else if (k.is("table:table-template")) tables.insert(k.at("table:name"), k);
            else if (k.is("draw:fill-image")) pictures.insert(k.at("draw:name"), k);
            else if (k.is("draw:stroke-dash")) dashes.insert(k.at("draw:name"), k);
            else if (k.is("style:font-face")) faces.insert(k.at("style:name"), k.at("svg:font-family").section(u',', 0, 0).remove(u'\'').remove(u'"'));
            else if (k.is("style:page-layout")) { Raw r; for (const auto &a : {"fo:page-width", "fo:page-height"}) r.p.insert(QLatin1String(a), k.kid("style:page-layout-properties").at(a)); looks.insert(QStringLiteral("page ") + k.at("style:name"), r); }
            else if (k.is("office:styles") || k.is("office:automatic-styles") || k.is("office:font-face-decls")) gather(k);
        }
    }
    /** With all it has from the ones it is made from. `list`: the nearest that says how its lists look. */
    Props whole(const QString &family, const QString &name, const Node **list = nullptr, bool own = false) const
    {
        QVector<const Raw *> up;
        for (QString n = name; !n.isEmpty() && up.size() < 20;) {
            const auto r = looks.constFind(family + u' ' + n);
            if (r == looks.constEnd()) break;
            up.prepend(&*r);
            n = r->parent;
            if (own && n.contains(QLatin1String("-outline"))) break;
        }
        Props p = own ? Props() : looks.value(family + u' ').p;
        for (const Raw *r : up) { p.insert(r->p); if (list && r->list.there()) *list = &r->list; }
        return p;
    }

    void letters(const Props &p, Look *l, float was = 18) const
    {
        const auto at = [&](const char *k) { return p.value(QLatin1String("text ") + QLatin1String(k)); };
        QString font = at("style:font-name");
        font = font.isEmpty() ? at("fo:font-family").section(u',', 0, 0).remove(u'\'').remove(u'"') : faces.value(font, font);
        if (!font.isEmpty()) l->font = font.left(80), l->set |= Look::Font;
        if (const QString v = at("fo:font-size"); !v.isEmpty()) {
            l->size = float(qBound(1., v.endsWith(u'%') ? was * part(v, 1) : points(v, 18), 4000.));
            l->set |= Look::Size;
        }
        if (const QString v = at("fo:font-weight"); !v.isEmpty()) l->bold = v == QLatin1String("bold") || v.toInt() >= 600, l->set |= Look::Bold;
        if (const QString v = at("fo:font-style"); !v.isEmpty()) l->italic = v != QLatin1String("normal"), l->set |= Look::Italic;
        if (const QString v = at("style:text-underline-style"); !v.isEmpty()) l->under = v != QLatin1String("none"), l->set |= Look::Under;
        if (const QString v = at("style:text-line-through-style"); !v.isEmpty()) l->strike = v != QLatin1String("none"), l->set |= Look::Strike;
        if (const Ink i = ink(at("fo:color"), part(at("loext:opacity"), 1)); i.kind != Ink::None) l->ink = i, l->set |= Look::Colour;
        if (const QString v = at("fo:background-color"); !v.isEmpty()) l->mark = ink(v), l->set |= Look::Mark;
        if (const QString v = at("fo:letter-spacing"); !v.isEmpty()) l->spacing = float(points(v)), l->set |= Look::Spacing;
        if (const QString v = at("style:text-position"); !v.isEmpty()) {
            const QString up = v.section(u' ', 0, 0);
            l->base = up == QLatin1String("super") ? .3f : up == QLatin1String("sub") ? -.25f : float(qBound(-100., up.chopped(up.endsWith(u'%') ? 1 : 0).toDouble(), 100.) / 100);
            l->set |= Look::Base;
        }
        if (const QString v = at("fo:text-transform") + at("fo:font-variant"); !v.isEmpty()) l->caps = v.contains(QLatin1String("uppercase")) ? 2 : v.contains(QLatin1String("small-caps")) ? 1 : 0, l->set |= Look::Caps;
    }
    static void stance(const Props &p, Stance *s)
    {
        const auto at = [&](const char *k) { return p.value(QLatin1String("paragraph ") + QLatin1String(k)); };
        if (const QString v = at("style:writing-mode"); v.startsWith(QLatin1String("rl")) || v.startsWith(QLatin1String("lr"))) s->rtl = v.startsWith(QLatin1String("rl")), s->set |= Stance::Rtl;
        if (const QString v = at("fo:text-align"); !v.isEmpty()) {
            s->align = v == QLatin1String("center") ? Stance::Centre : v == QLatin1String("justify") ? Stance::Justify : v == QLatin1String("right") || v == (s->rtl ? QLatin1String("start") : QLatin1String("end")) ? Stance::ToRight : Stance::ToLeft;
            s->set |= Stance::Align;
        }
        if (const QString v = at("fo:margin-left"); !v.isEmpty()) s->left = float(points(v)), s->set |= Stance::Left;
        if (const QString v = at("fo:text-indent"); !v.isEmpty()) s->indent = float(points(v)), s->set |= Stance::Indent;
        if (const QString v = at("fo:margin-top"); !v.isEmpty()) s->before = float(-points(v)), s->set |= Stance::Before;
        if (const QString v = at("fo:margin-bottom"); !v.isEmpty()) s->after = float(-points(v)), s->set |= Stance::After;
        if (const QString v = at("fo:line-height"); !v.isEmpty()) s->spacing = v.endsWith(u'%') ? float(part(v, 1)) : v == QLatin1String("normal") ? 1 : float(-points(v, 18)), s->set |= Stance::Spacing;
    }
    void bullet(const Node &list, int level, Stance *s) const
    {
        for (const Node &k : list.kids) {
            if (k.at("text:level").toInt() != level + 1) continue;
            const Node &p = k.kid("style:list-level-properties"), &a = p.kid("style:list-level-label-alignment"), &t = k.kid("style:text-properties");
            s->set |= Stance::Bullet | Stance::Left | Stance::Indent;
            if (a.there()) s->left = float(points(a.at("fo:margin-left"))), s->indent = float(points(a.at("fo:text-indent")));
            else s->indent = float(-points(p.at("text:min-label-width"))), s->left = float(points(p.at("text:space-before"))) - s->indent;
            if (k.is("text:list-level-style-number")) {
                const QString f = k.at("style:num-format");
                s->marks = f.isEmpty() ? Stance::NoMark : Stance::Number;
                const QString kind = f == QLatin1String("a") ? QStringLiteral("alphaLc") : f == QLatin1String("A") ? QStringLiteral("alphaUc") : f == QLatin1String("i") ? QStringLiteral("romanLc") : f == QLatin1String("I") ? QStringLiteral("romanUc") : QStringLiteral("arabic");
                s->numbering = kind + (k.at("style:num-suffix") == QLatin1String(")") ? (k.at("style:num-prefix") == QLatin1String("(") ? QStringLiteral("ParenBoth") : QStringLiteral("ParenR")) : QStringLiteral("Period"));
                s->from = qBound(1, k.at("text:start-value").toInt(), 32767);
            } else {
                s->sign = k.is("text:list-level-style-bullet") ? k.at("text:bullet-char").left(2) : QStringLiteral("•");
                // These letters mean nothing outside the one font they are from.
                if (!s->sign.isEmpty() && s->sign[0].unicode() >= 0xe000 && s->sign[0].unicode() < 0xf900) s->sign = QStringLiteral("•");
                s->marks = s->sign.isEmpty() ? Stance::NoMark : Stance::Sign;
            }
            if (const Ink i = ink(t.at("fo:color")); i.kind != Ink::None && t.at("style:use-window-font-color") != QLatin1String("true")) s->signInk = i, s->set |= Stance::BulletInk;
            if (const QString z = t.at("fo:font-size"); z.endsWith(u'%')) s->signSize = float(qBound(.25, part(z, 1), 4.)), s->set |= Stance::BulletSize;
            return;
        }
    }

    // ── words ──────────────────────────────────────────────────
    struct Frame { Props p; QString outline; const Node *list = nullptr; bool title = false; };

    void runs(const Node &n, const Look &base, Para *p, int deep)
    {
        for (const Node &k : n.kids) {
            if (p->runs.size() > 20000 || deep > 20) return;
            Run r;
            r.look = base;
            if (k.name.isEmpty()) {
                // White space counts once, however much of it there is.
                static const QRegularExpression white(QStringLiteral("[ \\t\\r\\n]+"));
                r.text = QString(k.text).replace(white, QStringLiteral(" "));
                if (r.text.startsWith(u' ') && (p->runs.isEmpty() || p->runs.last().text.endsWith(QChar(0x2028)))) r.text.remove(0, 1);
            } else if (k.is("text:span")) { Look l = base; letters(whole(QStringLiteral("text"), k.at("text:style-name")), &l, base.size); runs(k, l, p, deep + 1); continue; }
            else if (k.is("text:a")) { Look l = base; const QString to = k.at("xlink:href"); if (safeLink(to)) l.link = to; runs(k, l, p, deep + 1); continue; }
            else if (k.is("text:line-break")) r.text = QChar(0x2028);
            else if (k.is("text:s")) r.text = QString(qBound(1, k.at("text:c").toInt(), 1000), u' ');
            else if (k.is("text:tab")) r.text = QStringLiteral("\t");
            else if (k.is("text:page-number")) r.field = QStringLiteral("slidenum"), r.text = k.plain().isEmpty() ? QStringLiteral("‹#›") : k.plain();
            else if (k.is("presentation:footer") || k.is("presentation:date-time") || k.is("presentation:header")) r.text = said.value(k.name);
            else if (k.is("text:note") || k.is("office:annotation")) continue;
            else r.text = k.plain();
            if (!r.text.isEmpty()) p->runs << r;
        }
    }
    void paragraph(const Node &n, const Frame &f, int level, const Node *list, bool marked, Words *w)
    {
        if (w->paras.size() > 20000) return;
        Para p;
        p.level = qBound(0, level, LEVELS - 1);
        Look l;
        l.ink = Ink::of(Qt::black), l.font = QStringLiteral("Inter");
        l.set = Look::Font | Look::Size | Look::Bold | Look::Italic | Look::Under | Look::Strike | Look::Colour | Look::Spacing | Look::Base | Look::Mark | Look::Caps;
        p.stance.set = Stance::Align | Stance::Left | Stance::Indent | Stance::Bullet | Stance::Spacing | Stance::Before | Stance::After | Stance::Rtl;
        const auto take = [&](const Props &q) { letters(q, &l, l.size); stance(q, &p.stance); };
        const Node *look = f.list;
        if (!f.outline.isEmpty()) {
            take(whole(QStringLiteral("presentation"), f.outline + QString::number(p.level + 1), &look));
            if (f.list) look = f.list;
        }
        take(f.p);
        const QString name = n.at("text:style-name");
        take(whole(QStringLiteral("paragraph"), name, nullptr, true));
        if (list) look = list;
        if (marked && look) bullet(*look, p.level, &p.stance);
        else if (!marked) p.stance.marks = Stance::NoMark;
        runs(n, l, &p, 0);
        if (!p.runs.isEmpty() && !p.runs.last().text.isEmpty() && p.runs.last().field.isEmpty() && n.kids.last().name.isEmpty()) while (p.runs.last().text.endsWith(u' ')) p.runs.last().text.chop(1);
        p.end = l;
        w->paras << p;
    }
    void words(const Node &n, const Frame &f, int level, const Node *list, Words *w)
    {
        if (level > 40) return;
        for (const Node &k : n.kids) {
            if (k.is("text:p") || k.is("text:h")) paragraph(k, f, qMax(0, level), list, level >= 0 && !n.is("text:list-header"), w);
            else if (k.is("text:list")) {
                const Node *own = list;
                if (const auto i = lists.constFind(k.at("text:style-name")); i != lists.constEnd()) own = &*i;
                for (const Node &item : k.kids) if (item.is("text:list-item") || item.is("text:list-header")) words(item, f, level + 1, own, w);
            } else if (k.is("text:section")) words(k, f, level, list, w);
        }
    }
    static void area(const Props &p, Words *w, bool frame)
    {
        const auto at = [&](const char *k) { return p.value(QLatin1String("graphic ") + QLatin1String(k)); };
        const QString all = at("fo:padding");
        const auto pad = [&](const char *k, double usual) { const QString v = at(k).isEmpty() ? all : at(k); return float(qBound(0., points(v, usual), 1000.)); };
        w->l = pad("fo:padding-left", 7.1), w->r = pad("fo:padding-right", 7.1), w->t = pad("fo:padding-top", 3.55), w->b = pad("fo:padding-bottom", 3.55);
        const QString v = at("draw:textarea-vertical-align");
        w->anchor = v == QLatin1String("middle") ? 1 : v == QLatin1String("bottom") ? 2 : 0;
        w->wrap = frame ? at("draw:auto-grow-width") != QLatin1String("true") : at("fo:wrap-option") != QLatin1String("no-wrap");
        const QString fit = at("draw:fit-to-size");
        w->fit = fit == QLatin1String("shrink-to-fit") ? Words::Shrink : frame && at("draw:auto-grow-height") != QLatin1String("false") ? Words::Grow : Words::Fixed;
        if (p.value(QStringLiteral("paragraph style:writing-mode")).startsWith(QLatin1String("tb"))) w->turn = QStringLiteral("vert");
        w->columns = qBound(1, p.value(QStringLiteral("columns")).toInt(), 16), w->gutter = float(points(p.value(QStringLiteral("gutter"))));
        w->set = Words::Inset | Words::Anchor | Words::Wrap | Words::FitS | Words::Turn | Words::Columns;
    }

    // ── what things are filled and drawn with ──────────────────
    MediaP media(const QString &href, bool loud = true)
    {
        QString name = href;
        if (name.startsWith(QLatin1String("./"))) name.remove(0, 2);
        if (name.isEmpty() || name.contains(QLatin1String("://"))) { if (!name.isEmpty()) lose("Pictures that are not in the file"); return {}; }
        const auto had = media_.constFind(name);
        if (had != media_.constEnd()) return *had;
        const MediaP m = Media::of(zip.file(name));
        media_.insert(name, m);
        if (!m && loud) lose("Pictures of a kind that is not known here");
        return m;
    }
    Fill fill(const Props &p, const QString &kind)
    {
        const auto at = [&](const char *k) { return p.value(kind + u' ' + QLatin1String(k)); };
        const QString how = at("draw:fill");
        const double seen = part(at("draw:opacity"), 1);
        Fill f;
        if (how == QLatin1String("solid")) return Fill::of(ink(at("draw:fill-color").isEmpty() ? QStringLiteral("#729fcf") : at("draw:fill-color"), seen));
        if (how == QLatin1String("gradient")) {
            const Node g = fills.value(at("draw:fill-gradient-name"));
            const QString style = g.at("draw:style");
            QVector<Fill::Stop> s;
            for (const Node &k : g.kids) if (k.name.endsWith(QLatin1String(":gradient-stop")) && s.size() < 64) s << Fill::Stop{float(part(k.at("svg:offset"), 0)), ink(k.at("loext:color-value"), seen)};
            if (s.size() < 2) s = {{0, ink(g.at("draw:start-color"), seen)}, {1, ink(g.at("draw:end-color"), seen)}};
            for (const Fill::Stop &k : s) if (k.ink.kind == Ink::None) return Fill::of(ink(at("draw:fill-color"), seen));
            f.kind = Fill::Gradient;
            f.radial = !style.isEmpty() && style != QLatin1String("linear") && style != QLatin1String("axial");
            if (style == QLatin1String("axial")) {
                // From the middle to both sides.
                QVector<Fill::Stop> both;
                for (int i = int(s.size()) - 1; i >= 0; --i) both << Fill::Stop{.5f - s[i].at / 2, s[i].ink};
                for (const Fill::Stop &k : s) both << Fill::Stop{.5f + k.at / 2, k.ink};
                s = both;
            } else if (f.radial) { for (Fill::Stop &k : s) k.at = 1 - k.at; std::reverse(s.begin(), s.end()); }
            f.stops = s;
            f.angle = float(std::fmod(90 - degrees(g.at("draw:angle")) + 720, 360));
            return f;
        }
        if (how == QLatin1String("bitmap")) {
            f.media = media(pictures.value(at("draw:fill-image-name")).at("xlink:href"));
            f.kind = f.media ? Fill::Picture : Fill::None;
            f.tile = at("style:repeat") == QLatin1String("repeat") || at("style:repeat").isEmpty(), f.alpha = float(seen);
            return f;
        }
        if (how == QLatin1String("hatch")) {
            lose("Hatched fills");
            return at("draw:fill-hatch-solid") == QLatin1String("true") ? Fill::of(ink(at("draw:fill-color"), seen)) : f;
        }
        return f;
    }
    Line line(const Props &p) const
    {
        const auto at = [&](const char *k) { return p.value(QLatin1String("graphic ") + QLatin1String(k)); };
        Line l;
        const QString how = at("draw:stroke");
        if (how != QLatin1String("solid") && how != QLatin1String("dash")) return l;
        l.fill = Fill::of(ink(at("svg:stroke-color").isEmpty() ? QStringLiteral("#3465a4") : at("svg:stroke-color"), part(at("svg:stroke-opacity"), 1)));
        l.width = float(qMax(.5, points(at("svg:stroke-width"))));
        l.roundCap = at("svg:stroke-linecap") == QLatin1String("round");
        if (how == QLatin1String("dash")) {
            const Node d = dashes.value(at("draw:stroke-dash"));
            const QString n = d.at("draw:dots1-length");
            l.dash = n.isEmpty() || (n.endsWith(u'%') ? part(n, 1) : points(n) / l.width) <= 1.5 ? QStringLiteral("sysDot") : d.at("draw:dots2").toInt() > 0 ? QStringLiteral("dashDot") : QStringLiteral("dash");
        }
        const auto end = [&](const char *k) {
            const QString n = at(k).toLower();
            return n.isEmpty() || n == QLatin1String("none") ? Line::Plain : n.contains(QLatin1String("circle")) || n.contains(QLatin1String("oval")) ? Line::Oval : n.contains(QLatin1String("square")) || n.contains(QLatin1String("diamond")) ? Line::Diamond
                 : n.contains(QLatin1String("line")) || n.contains(QLatin1String("open")) ? Line::Arrow : n.contains(QLatin1String("concave")) || n.contains(QLatin1String("stealth")) ? Line::Stealth : Line::Triangle;
        };
        l.head = end("draw:marker-start"), l.tail = end("draw:marker-end");
        return l;
    }
    static Shadow shadow(const Props &p)
    {
        const auto at = [&](const char *k) { return p.value(QLatin1String("graphic ") + QLatin1String(k)); };
        Shadow s;
        if (at("draw:shadow") != QLatin1String("visible")) return s;
        const double x = points(at("draw:shadow-offset-x")), y = points(at("draw:shadow-offset-y"));
        s.on = true, s.ink = ink(at("draw:shadow-color").isEmpty() ? QStringLiteral("#808080") : at("draw:shadow-color"), part(at("draw:shadow-opacity"), 1));
        s.blur = float(points(at("draw:shadow-blur").isEmpty() ? at("loext:shadow-blur") : at("draw:shadow-blur")));
        s.dist = float(std::hypot(x, y)), s.angle = float(std::atan2(y, x) * 180 / M_PI);
        return s;
    }

    // ── things ─────────────────────────────────────────────────
    static void place(const Node &n, Element *e)
    {
        double w = points(n.at("svg:width")), h = points(n.at("svg:height"), points(n.kid("draw:text-box").at("fo:min-height"), 20));
        QTransform t;
        double turned = 0;
        t.translate(points(n.at("svg:x")), points(n.at("svg:y")));
        static const QRegularExpression one(QStringLiteral("([a-zA-Z]+)\\s*\\(([^)]*)\\)"));
        for (auto i = one.globalMatch(n.at("draw:transform")); i.hasNext();) {
            const auto m = i.next();
            static const QRegularExpression gap(QStringLiteral("[ ,]+"));
            const QStringList a = m.captured(2).split(gap, Qt::SkipEmptyParts);
            const QString what = m.captured(1);
            QTransform u;
            if (what == QLatin1String("rotate") && !a.isEmpty()) { const double r = a[0].toDouble(); turned -= r * 180 / M_PI; u.rotateRadians(-r); }
            else if (what == QLatin1String("translate") && !a.isEmpty()) u.translate(points(a[0]), a.size() > 1 ? points(a[1]) : 0);
            else if (what == QLatin1String("scale") && !a.isEmpty()) { const double x = a[0].toDouble(), y = a.size() > 1 ? a[1].toDouble() : x; w *= std::abs(x), h *= std::abs(y); }
            t = t * u;
        }
        const QPointF mid = t.map(QPointF(w / 2, h / 2));
        e->box = QRectF(mid.x() - w / 2, mid.y() - h / 2, w, h);
        e->angle = float(std::fmod(turned + 3600, 360));
    }
    void dress(const Node &n, Element *e, const Props &p)
    {
        e->fill = fill(p, QStringLiteral("graphic")), e->line = line(p), e->shadow = shadow(p);
        const QString mirror = p.value(QStringLiteral("graphic style:mirror"));
        if (mirror.contains(QLatin1String("horizontal"))) e->flipH = true;
        if (mirror.contains(QLatin1String("vertical"))) e->flipV = true;
        e->name = n.at("draw:name").left(200);
        const QString about = n.kid("svg:desc").plain();
        e->alt = (about.isEmpty() ? n.kid("svg:title").plain() : about).left(2000);
        for (const Node &k : n.kid("office:event-listeners").kids) {
            if (k.at("script:event-name") != QLatin1String("dom:click") && !k.is("presentation:event-listener")) continue;
            const QString act = k.at("presentation:action"), to = k.at("xlink:href");
            static const QHash<QString, QString> go{{"next-page", "slide:next"}, {"previous-page", "slide:previous"}, {"first-page", "slide:first"}, {"last-page", "slide:last"}};
            e->link = go.contains(act) ? go.value(act) : safeLink(to) ? to : to.startsWith(u'#') ? to : QString();
        }
    }
    Props propsOf(const Node &n, Frame *f = nullptr) const
    {
        const bool shown = !n.at("presentation:style-name").isEmpty();
        const QString family = shown ? QStringLiteral("presentation") : QStringLiteral("graphic"), name = shown ? n.at("presentation:style-name") : n.at("draw:style-name");
        const Node *list = nullptr;
        const Props p = whole(family, name, &list);
        if (f) {
            f->list = list;
            // What a level looks like is said by a style of its own.
            QString up = name;
            for (int i = 0; i < 20 && !up.isEmpty() && !up.contains(QLatin1String("-outline")); ++i) up = looks.value(family + u' ' + up).parent;
            if (const int cut = int(up.lastIndexOf(QLatin1String("-outline"))); cut > 0) { f->outline = up.left(cut + 8); const Node *own = nullptr; f->p = whole(family, name, &own, true); f->list = own; }
            else f->p = p;
            if (const QString q = n.at("draw:text-style-name"); !q.isEmpty() && f->outline.isEmpty()) f->p.insert(whole(QStringLiteral("paragraph"), q, nullptr, true));
        }
        return p;
    }
    void texts(const Node &from, const Node &shape, Element *e, bool frame)
    {
        Frame f;
        const Props p = propsOf(shape, &f);
        area(p, &e->words, frame);
        words(from, f, -1, nullptr, &e->words);
        if (e->words.paras.isEmpty()) e->words.paras << Para();
        e->words.tidy();
    }

    void table(const Node &n, Element *e)
    {
        Table t;
        QVector<const Node *> rows;
        const std::function<void(const Node &)> walk = [&](const Node &k) {
            for (const Node &c : k.kids) {
                if (c.is("table:table-column")) {
                    const float w = float(qBound(1., points(whole(QStringLiteral("table-column"), c.at("table:style-name")).value(QStringLiteral("table-column style:column-width")), 72), 10000.));
                    for (int i = qBound(1, c.at("table:number-columns-repeated").toInt(), 200); i > 0 && t.cols.size() < 200; --i) t.cols << w;
                } else if (c.is("table:table-row") && rows.size() < 2000) rows << &c;
                else if (c.name.startsWith(QLatin1String("table:table-")) && c.name.endsWith(u's')) walk(c);
            }
        };
        walk(n);
        if (t.cols.isEmpty() || rows.isEmpty() || t.cols.size() * rows.size() > 40000) return;
        t.cells.resize(t.cols.size() * rows.size());
        const Node kind = tables.value(n.at("table:template-name"));
        t.head = n.at("table:use-first-row-styles") == QLatin1String("true"), t.bands = n.at("table:use-banding-rows-styles") == QLatin1String("true");
        for (int r = 0; r < rows.size(); ++r) {
            t.rows << float(qBound(1., points(whole(QStringLiteral("table-row"), rows[r]->at("table:style-name")).value(QStringLiteral("table-row style:row-height")), 24), 10000.));
            int c = 0;
            for (const Node &k : rows[r]->kids) {
                if (!k.is("table:table-cell") && !k.is("table:covered-table-cell")) continue;
                QString name = k.at("table:style-name");
                if (name.isEmpty()) name = rows[r]->at("table:default-cell-style-name");
                if (name.isEmpty()) name = n.at("table:default-cell-style-name");
                if (name.isEmpty() && t.head && r == 0) name = kind.kid("table:first-row").at("table:style-name");
                if (name.isEmpty() && t.bands && (r - int(t.head)) % 2 == 0) name = kind.kid("table:odd-rows").at("table:style-name");
                if (name.isEmpty()) name = kind.kid("table:body").at("table:style-name");
                Frame f;
                f.p = whole(QStringLiteral("table-cell"), name);
                for (int i = qBound(1, k.at("table:number-columns-repeated").toInt(), 200); i > 0 && c < t.cols.size(); --i, ++c) {
                    Cell &x = t.at(r, c);
                    x.covered = k.is("table:covered-table-cell");
                    x.across = qBound(1, k.at("table:number-columns-spanned").toInt(), int(t.cols.size()) - c), x.down = qBound(1, k.at("table:number-rows-spanned").toInt(), int(rows.size()) - r);
                    x.fill = fill(f.p, QStringLiteral("graphic"));
                    if (x.fill.kind == Fill::None) x.fill = fill(f.p, QStringLiteral("table-cell"));
                    static const char *const sides[] = {"left", "top", "right", "bottom"};
                    for (int s = 0; s < 4; ++s) {
                        QString v;
                        for (const char *kind : {"table-cell ", "paragraph ", "graphic "}) for (const QString &q : {QStringLiteral("fo:border"), QStringLiteral("fo:border-") + QLatin1String(sides[s])}) if (const QString g = f.p.value(QLatin1String(kind) + q); !g.isEmpty()) v = g;
                        const QStringList b = v.split(u' ', Qt::SkipEmptyParts);
                        if (b.size() >= 3 && b[1] != QLatin1String("none")) x.side[s].fill = Fill::of(ink(b[2])), x.side[s].width = float(qBound(.25, points(b[0], .75), 50.));
                    }
                    area(f.p, &x.words, false);
                    x.words.fit = Words::Fixed;
                    x.words.paras.clear();
                    words(k, f, -1, nullptr, &x.words);
                    if (x.words.paras.isEmpty()) x.words.paras << Para();
                    x.words.tidy();
                }
            }
        }
        // Whoever reaches out covers the ones under it, said or not.
        for (int r = 0; r < t.rows.size(); ++r)
            for (int c = 0; c < t.cols.size(); ++c)
                if (const Cell &x = t.at(r, c); !x.covered && (x.across > 1 || x.down > 1))
                    for (int i = 0; i < x.down; ++i) for (int j = 0; j < x.across; ++j) if (i || j) t.at(r + i, c + j).covered = true;
        e->kind = Element::Grid;
        e->table = new Table(t);
        float w = 0, h = 0;
        for (const float v : t.cols) w += v;
        for (const float v : t.rows) h += v;
        e->box.setSize(QSizeF(w, h));
    }

    bool chart(const QString &href, Element *e)
    {
        QString dir = href;
        if (dir.startsWith(QLatin1String("./"))) dir.remove(0, 2);
        while (dir.endsWith(u'/')) dir.chop(1);
        if (dir.isEmpty()) return false;
        const Node doc = tree(zip.file(dir + QLatin1String("/content.xml")));
        const Node &c = doc.kid("office:body").kid("office:chart").kid("chart:chart");
        if (!c.there()) return false;
        QHash<QString, Props> look;
        for (const Node &s : doc.kid("office:automatic-styles").kids) for (const Node &q : s.kids) for (auto a = q.attrs.begin(); a != q.attrs.end(); ++a) look[s.at("style:name")].insert(a.key(), a.value());
        Chart o;
        const Node &plot = c.kid("chart:plot-area");
        const Props p = look.value(plot.at("chart:style-name"));
        const QString kind = c.at("chart:class");
        const auto on = [&](const char *k) { return p.value(QLatin1String(k)) == QLatin1String("true"); };
        o.kind = kind == QLatin1String("chart:line") ? Chart::Lines : kind == QLatin1String("chart:area") ? Chart::Area : kind == QLatin1String("chart:circle") ? Chart::Pie : kind == QLatin1String("chart:ring") ? Chart::Ring : kind == QLatin1String("chart:scatter") ? Chart::Scatter : on("chart:vertical") ? Chart::Bars : Chart::Columns;
        if (kind != QLatin1String("chart:bar") && o.kind == Chart::Columns) lose("Some kinds of charts: they are drawn as columns");
        o.stack = on("chart:percentage") ? Chart::Percent : on("chart:stacked") ? Chart::Stacked : Chart::Beside;
        o.smooth = p.value(QStringLiteral("chart:interpolation")).contains(QLatin1String("spline"));
        o.dots = p.value(QStringLiteral("chart:symbol-type")) != QLatin1String("none");
        o.upward = o.kind == Chart::Bars, o.legend = c.kid("chart:legend").there();
        o.title = c.kid("chart:title").plain().simplified().left(300);
        o.labels = p.contains(QStringLiteral("chart:data-label-number")) && p.value(QStringLiteral("chart:data-label-number")) != QLatin1String("none");
        o.grid = plot.deep("chart:grid");
        QVector<QVector<Node>> rows;
        const std::function<void(const Node &)> walk = [&](const Node &k) {
            for (const Node &q : k.kids) {
                if (q.is("table:table-row") && rows.size() < 5000) { QVector<Node> r; for (const Node &d : q.kids) if (d.is("table:table-cell")) for (int i = qBound(1, d.at("table:number-columns-repeated").toInt(), 100); i > 0 && r.size() < 200; --i) r << d; rows << r; }
                else if (q.is("table:table-rows") || q.is("table:table-header-rows")) walk(q);
            }
        };
        walk(c.kid("table:table"));
        if (rows.size() < 2) return false;
        const auto value = [&](const Node &d) { bool ok; const double v = d.at("office:value").toDouble(&ok); return ok ? v : std::numeric_limits<double>::quiet_NaN(); };
        const bool xy = o.kind == Chart::Scatter;
        QVector<Ink> inks;
        for (const Node &s : plot.kids) if (s.is("chart:series")) { const Props q = look.value(s.at("chart:style-name")); const Ink a = ink(q.value(QStringLiteral("draw:fill-color"))), b = ink(q.value(QStringLiteral("svg:stroke-color"))); inks << (o.kind == Chart::Lines || xy ? (b.kind ? b : a) : (a.kind ? a : b)); }
        for (int k = 1; k < rows.size(); ++k) o.cats << (rows[k].isEmpty() ? QString() : rows[k][0].plain().simplified().left(300));
        for (int k = xy ? 2 : 1; k < rows[0].size() && o.series.size() < 100; ++k) {
            Chart::Series s;
            s.name = rows[0][k].plain().simplified().left(300);
            for (int r = 1; r < rows.size(); ++r) { s.values << (k < rows[r].size() ? value(rows[r][k]) : std::numeric_limits<double>::quiet_NaN()); if (xy) s.xs << (rows[r].size() > 1 ? value(rows[r][1]) : r); }
            s.ink = inks.value(int(o.series.size()));
            o.series << s;
        }
        if (o.series.isEmpty()) return false;
        e->kind = Element::Graph;
        e->chart = new Chart(o);
        return true;
    }

    void custom(const Node &g, Element *e)
    {
        const QString type = g.at("draw:type"), d = g.at("draw:enhanced-path");
        QString name = shapeName(type);
        if (g.at("draw:mirror-horizontal") == QLatin1String("true")) e->flipH = true;
        if (g.at("draw:mirror-vertical") == QLatin1String("true")) e->flipV = true;
        const QStringList mods = g.at("draw:modifiers").split(u' ', Qt::SkipEmptyParts);
        if (!name.isEmpty() && knownShape(name)) {
            e->geom = name;
            const bool same = type.startsWith(QLatin1String("ooxml-"));
            static const QHash<QString, double> one{{"roundRect", 21600}, {"triangle", 21600}, {"parallelogram", 21600}, {"hexagon", 21600}, {"octagon", 21600}, {"plus", 21600}, {"can", 43200}, {"cube", 21600}, {"foldedCorner", 0}, {"bevel", 21600}};
            if (same) for (int i = 0; i < mods.size() && i < 8; ++i) e->setKnob(mods.size() == 1 ? "adj" : qPrintable(QStringLiteral("adj%1").arg(i + 1)), mods[i].toDouble());
            else if (one.value(name) > 0 && !mods.isEmpty()) e->setKnob("adj", qBound(0., mods[0].toDouble() / one.value(name), 1.) * 100000);
            else if (name.startsWith(QLatin1String("wedge")) && mods.size() > 1) e->setKnob("adj1", mods[0].toDouble() / 21600 * 100000 - 50000), e->setKnob("adj2", mods[1].toDouble() / 21600 * 100000 - 50000);
            return;
        }
        // One that was drawn by hand is only numbers; the others work theirs out.
        QStringList view = g.at("svg:viewBox").split(u' ', Qt::SkipEmptyParts);
        if (const QStringList own = g.at("drawooo:sub-view-size").split(u' ', Qt::SkipEmptyParts); view.size() == 4 && view[2].toDouble() <= 0 && own.size() > 1) view = {view[0], view[1], own[0], own[1]};
        if (!d.isEmpty() && view.size() == 4 && view[2].toDouble() > 0 && view[3].toDouble() > 0 && !d.contains(u'?') && !d.contains(u'$')) {
            static const QRegularExpression odd(QStringLiteral("[ABTUVWXYQ]"));
            if (!d.contains(odd)) {
                Stroke s;
                s.size = QSizeF(qMax(1., view[2].toDouble()), qMax(1., view[3].toDouble()));
                // Here S is "no line", F "no fill" and N "another one".
                s.stroked = !d.contains(u'S'), s.filled = !d.contains(u'F');
                drawn(QString(d).remove(u'S').remove(u'F').remove(u'N'), view[0].toDouble(), view[1].toDouble(), &s);
                if (!s.steps.isEmpty()) { e->geom.clear(); e->strokes << s; return; }
            }
        }
        lose("Some shapes: they are drawn as boxes");
    }

    void things(const Node &from, QVector<Element> *to, int deep, bool master, const QString &link = {})
    {
        if (deep > MAX_DEEP) return;
        for (const Node &n : from.kids) {
            if (to->size() >= MAX_ELEMENTS) return;
            if (n.is("draw:a")) { things(n, to, deep, master, safeLink(n.at("xlink:href")) ? n.at("xlink:href") : QString()); continue; }
            if (!n.name.startsWith(QLatin1String("draw:")) && !n.name.startsWith(QLatin1String("dr3d:"))) { if (n.is("anim:par") || n.is("presentation:animations")) { if (n.is("presentation:animations") || n.deep("anim:set") || n.deep("anim:animate") || n.deep("anim:animateMotion")) lose("Things that move one by one: all of a slide comes at once"); } continue; }
            const QString cls = n.at("presentation:class");
            if (master && !cls.isEmpty()) continue;     // places for what is on the slides
            if (n.at("presentation:placeholder") == QLatin1String("true") && !n.kid("draw:text-box").there()) continue;
            Element e;
            e.id = ++deepest;
            const Props p = propsOf(n);
            if (n.is("draw:g")) {
                e.kind = Element::Group;
                things(n, &e.parts, deep + 1, master);
                if (e.parts.isEmpty()) continue;
                e.box = around(e.parts);
                e.name = n.at("draw:name").left(200);
                e.link = link;
                *to << e;
                continue;
            }
            place(n, &e);
            dress(n, &e, p);
            if (!link.isEmpty()) e.link = link;
            if (n.is("draw:frame")) {
                const Node &box = n.kid("draw:text-box"), &object = n.kid("draw:object"), &grid = n.kid("table:table");
                if (grid.there()) { table(grid, &e); if (e.kind != Element::Grid) continue; }
                else if (object.there() && chart(object.at("xlink:href"), &e)) { }
                else if (box.there()) {
                    e.isText = true;
                    texts(box, n, &e, true);
                    if (cls == QLatin1String("title")) e.role = QStringLiteral("title");
                    else if (cls == QLatin1String("subtitle")) e.role = QStringLiteral("subTitle"), e.index = 1;
                    else if (cls == QLatin1String("outline") || cls == QLatin1String("object")) e.role = QStringLiteral("body"), e.index = 1;
                    if (!e.role.isEmpty()) for (const Element &o : std::as_const(*to)) if (o.role == e.role) { e.role.clear(); e.index = 0; break; }
                    if (n.at("presentation:placeholder") == QLatin1String("true")) { if (e.role.isEmpty()) continue; e.words.paras = {Para()}; }
                } else {
                    for (const Node &k : n.kids) if (k.is("draw:image") && !e.media) e.media = media(k.at("xlink:href"), false);
                    if (object.there() || n.kid("draw:object-ole").there()) lose("Things from other programs: a picture of them stays");
                    if (n.kid("draw:plugin").there()) { lose("Films and sounds"); if (!e.media) continue; }
                    if (!e.media) { lose("Pictures of a kind that is not known here"); continue; }
                    e.kind = Element::Picture;
                    e.opacity = float(part(p.value(QStringLiteral("graphic draw:image-opacity")), 1));
                    // How much is cut off is said in the picture's own size, 96 dots to the inch.
                    static const QRegularExpression cut(QStringLiteral("rect\\(([^,)]+)[, ]+([^,)]+)[, ]+([^,)]+)[, ]+([^,)]+)\\)"));
                    if (const auto m = cut.match(p.value(QStringLiteral("graphic fo:clip"))); m.hasMatch() && !e.media->size.isEmpty()) {
                        const double w = e.media->size.width() * .75, h = e.media->size.height() * .75;
                        const double t = points(m.captured(1).trimmed()) / h, r = points(m.captured(2).trimmed()) / w, b = points(m.captured(3).trimmed()) / h, l = points(m.captured(4).trimmed()) / w;
                        if (l + r < .98 && t + b < .98 && l >= 0 && r >= 0 && t >= 0 && b >= 0) e.crop = QRectF(l, t, 1 - l - r, 1 - t - b);
                    }
                }
            } else if (n.is("draw:line") || (n.is("draw:connector") && (n.at("draw:type") == QLatin1String("line") || n.at("svg:d").isEmpty()))) {
                const double x1 = points(n.at("svg:x1")), y1 = points(n.at("svg:y1")), x2 = points(n.at("svg:x2")), y2 = points(n.at("svg:y2"));
                e.geom = QStringLiteral("line"), e.fill = {};
                e.box = QRectF(QPointF(x1, y1), QPointF(x2, y2)).normalized();
                e.flipH = x2 < x1, e.flipV = y2 < y1, e.angle = 0;
            } else if (n.is("draw:path") || n.is("draw:connector")) {
                const QStringList view = n.at("svg:viewBox").split(u' ', Qt::SkipEmptyParts);
                Stroke s;
                const double ox = view.value(0).toDouble(), oy = view.value(1).toDouble();
                s.size = QSizeF(qMax(1., view.value(2).toDouble()), qMax(1., view.value(3).toDouble()));
                drawn(n.at("svg:d"), ox, oy, &s);
                if (s.steps.isEmpty()) continue;
                if (n.is("draw:connector")) {
                    // It says where it begins and ends, and is drawn from there.
                    s.filled = false, e.fill = {};
                    QRectF r;
                    for (const auto &k : std::as_const(s.steps)) if (k.what != Stroke::Close) r = r.isNull() ? QRectF(k.x, k.y, .001, .001) : r.united(QRectF(k.x, k.y, .001, .001));
                    const double x1 = points(n.at("svg:x1")), y1 = points(n.at("svg:y1")), per = 72 / 2540.;       // hundredths of a millimetre
                    const auto f = s.steps[0];
                    e.box = QRectF(x1 + (r.x() - f.x) * per, y1 + (r.y() - f.y) * per, r.width() * per, r.height() * per);
                    for (auto &k : s.steps) k.x -= float(r.x()), k.x1 -= float(r.x()), k.x2 -= float(r.x()), k.y -= float(r.y()), k.y1 -= float(r.y()), k.y2 -= float(r.y());
                    s.size = QSizeF(qMax(1., r.width()), qMax(1., r.height()));
                }
                e.geom.clear(), e.strokes << s;
            } else if (n.is("draw:polygon") || n.is("draw:polyline")) {
                const QStringList view = n.at("svg:viewBox").split(u' ', Qt::SkipEmptyParts);
                Stroke s;
                s.size = QSizeF(qMax(1., view.value(2).toDouble()), qMax(1., view.value(3).toDouble())), s.filled = n.is("draw:polygon");
                for (const QString &q : n.at("draw:points").split(u' ', Qt::SkipEmptyParts)) { Stroke::Step k; k.what = s.steps.isEmpty() ? Stroke::Move : Stroke::To; k.x = float(q.section(u',', 0, 0).toDouble() - view.value(0).toDouble()), k.y = float(q.section(u',', 1).toDouble() - view.value(1).toDouble()); if (s.steps.size() < 200000) s.steps << k; }
                if (s.steps.isEmpty()) continue;
                if (s.filled) { Stroke::Step k; k.what = Stroke::Close; s.steps << k; }
                e.geom.clear(), e.strokes << s;
            } else if (n.is("draw:custom-shape")) { custom(n.kid("draw:enhanced-geometry"), &e); texts(n, n, &e, false); }
            else if (n.is("draw:rect") || n.is("draw:ellipse") || n.is("draw:circle") || n.is("draw:caption")) {
                const double r = points(n.at("draw:corner-radius")), s = qMin(e.box.width(), e.box.height());
                if (n.is("draw:ellipse") || n.is("draw:circle")) { e.geom = QStringLiteral("ellipse"); if (!n.at("draw:kind").isEmpty() && n.at("draw:kind") != QLatin1String("full")) lose("Parts of circles: they are drawn whole"); }
                else if (r > 0 && s > 0) e.geom = QStringLiteral("roundRect"), e.setKnob("adj", qMin(.5, r / s) * 100000);
                texts(n, n, &e, false);
            } else {
                if (!n.is("draw:page-thumbnail")) lose("Some things that are not known here");
                continue;
            }
            *to << e;
        }
    }

    // ── slides ─────────────────────────────────────────────────
    int masterFor(const QString &name)
    {
        auto i = pages.find(name);
        if (i == pages.end()) {
            if (out.masters.isEmpty()) out.masters << makeTheme(QStringLiteral("paper"), out.size);
            return 0;
        }
        if (i->master) return i->master - 1;
        MasterP m(new Master(*makeTheme(QStringLiteral("paper"), out.size)));
        m->stamp = newStamp(), m->key.clear(), m->name = i->node.at("style:display-name").isEmpty() ? name : i->node.at("style:display-name");
        m->elements.clear();
        // Charts and what is added later take these.
        static const QRgb usual[] = {0xff004586, 0xffff420e, 0xffffd320, 0xff579d1c, 0xff7e0021, 0xff83caff};
        for (int k = 0; k < 6; ++k) m->colours[size_t(Accent1 + k)] = usual[k];
        m->colours[Bg1] = 0xffffffff, m->colours[Tx1] = 0xff000000;
        static const QHash<QString, Slot> slots_{{"dark1", Tx1}, {"light1", Bg1}, {"dark2", Tx2}, {"light2", Bg2}, {"accent1", Accent1}, {"accent2", Accent2}, {"accent3", Accent3}, {"accent4", Accent4}, {"accent5", Accent5}, {"accent6", Accent6}, {"hyperlink", Hlink}, {"followed-hyperlink", Visited}};
        for (const Node &c : i->node.kid("loext:theme").kid("loext:theme-colors").kids)
            if (const auto s = slots_.constFind(c.at("loext:name")); s != slots_.constEnd() && QColor(c.at("loext:color")).isValid()) m->colours[size_t(*s)] = QColor(c.at("loext:color")).rgb();
        m->ground = fill(whole(QStringLiteral("drawing-page"), i->node.at("draw:style-name")), QStringLiteral("drawing-page"));
        if (m->ground.kind == Fill::None) m->ground = Fill::of(Ink::of(Qt::white));
        things(i->node, &m->elements, 0, true);
        for (Layout &l : m->layouts) {
            l.grounded = false, l.master = true;
            l.elements.erase(std::remove_if(l.elements.begin(), l.elements.end(), [](const Element &e) { return !e.isHolder(); }), l.elements.end());
        }
        out.masters << m;
        i->master = int(out.masters.size());
        return i->master - 1;
    }

    QString read(const QString &path)
    {
        const QString why = zip.open(path);
        if (!why.isEmpty()) return why;
        if (zip.file(QStringLiteral("META-INF/manifest.xml")).contains("encryption-data")) return QStringLiteral("It is locked with a password, and cannot be read here");
        const Node styles = tree(zip.file(QStringLiteral("styles.xml"))), doc = tree(zip.file(QStringLiteral("content.xml")));
        const Node &show = doc.kid("office:body").kid("office:presentation");
        if (!show.there()) return QStringLiteral("There is no presentation in this file");
        gather(styles);
        // Two files may give different things the same name; the slides' own win.
        QString size;
        for (const Node &m : styles.kid("office:master-styles").kids) if (m.is("style:master-page")) { pages.insert(m.at("style:name"), {m, 0}); if (size.isEmpty()) size = m.at("style:page-layout-name"); }
        for (const Node &k : show.kids) if (k.is("draw:page")) { if (const auto i = pages.constFind(k.at("draw:master-page-name")); i != pages.constEnd()) size = i->node.at("style:page-layout-name"); break; }
        const Props page = looks.value(QStringLiteral("page ") + size).p;
        out.size = QSizeF(qBound(72., points(page.value(QStringLiteral("fo:page-width")), 793.7), 4032.), qBound(72., points(page.value(QStringLiteral("fo:page-height")), 595.3), 4032.));
        // The ones behind are made while only what is said of them is known.
        for (const Node &k : show.kids) if (k.is("draw:page")) masterFor(k.at("draw:master-page-name"));
        gather(doc);
        QHash<QString, QString> spoken;
        for (const Node &k : show.kids) if (k.name.endsWith(QLatin1String("-decl"))) spoken.insert(k.name.chopped(5) + u' ' + k.at("presentation:name"), k.plain());
        for (const Node &k : show.kids) {
            if (!k.is("draw:page") || out.slides.size() >= MAX_SLIDES) continue;
            SlideP s(new Slide);
            s->master = masterFor(k.at("draw:master-page-name"));
            const Props p = whole(QStringLiteral("drawing-page"), k.at("draw:style-name"));
            const auto at = [&](const char *n) { return p.value(QLatin1String("drawing-page ") + QLatin1String(n)); };
            deepest = 1;
            s->ground = fill(p, QStringLiteral("drawing-page")), s->grounded = s->ground.kind != Fill::None;
            s->hidden = at("presentation:visibility") == QLatin1String("hidden"), s->masterShown = at("presentation:background-objects-visible") != QLatin1String("false");
            // What stands at the foot is the master's, but each slide says whether and what.
            for (const char *n : {"footer", "date-time", "header"}) said.insert(QLatin1String("presentation:") + QLatin1String(n), spoken.value(QLatin1String("presentation:") + QLatin1String(n) + u' ' + k.at(qPrintable(QLatin1String("presentation:use-") + QLatin1String(n) + QLatin1String("-name")))));
            QVector<Element> foot;
            if (const auto m = pages.constFind(k.at("draw:master-page-name")); m != pages.constEnd() && s->masterShown)
                for (const Node &n : m->node.kids) {
                    const QString c = n.at("presentation:class");
                    const char *shown = c == QLatin1String("footer") ? "presentation:display-footer" : c == QLatin1String("date-time") ? "presentation:display-date-time" : c == QLatin1String("page-number") ? "presentation:display-page-number" : nullptr;
                    if (!shown || at(shown) != QLatin1String("true") || !n.kid("draw:text-box").there()) continue;
                    Element e;
                    e.id = ++deepest, e.isText = true;
                    place(n, &e), dress(n, &e, propsOf(n)), texts(n.kid("draw:text-box"), n, &e, true);
                    if (!e.words.empty()) foot << e;
                }
            things(k, &s->elements, 0, false);
            s->elements += foot;
            s->nextId = deepest + 1;
            bool title = false, sub = false, body = false;
            for (const Element &e : std::as_const(s->elements)) title |= e.role == QLatin1String("title"), sub |= e.role == QLatin1String("subTitle"), body |= e.role == QLatin1String("body");
            const Master &m = *out.masters[s->master];
            s->layout = qBound(0, layoutLike(m, sub && title ? QStringLiteral("title") : body ? QStringLiteral("obj") : title ? QStringLiteral("titleOnly") : QStringLiteral("blank")), qMax(0, int(m.layouts.size()) - 1));
            const QString type = at("smil:type"), old = at("presentation:transition-style");
            if (!type.isEmpty() || (!old.isEmpty() && old != QLatin1String("none"))) {
                s->transition.kind = type == QLatin1String("pushWipe") || type == QLatin1String("slideWipe") ? Transition::Push : Transition::Fade;
                if (type != QLatin1String("fade") && s->transition.kind == Transition::Fade) lose("Some ways to go on to the next slide: it fades in instead");
                const QString way = at("smil:subtype");
                s->transition.from = way == QLatin1String("fromLeft") ? 2 : way == QLatin1String("fromTop") ? 3 : way == QLatin1String("fromBottom") ? 1 : 0;
                const QString speed = at("presentation:transition-speed");
                s->transition.ms = speed == QLatin1String("slow") ? 1000 : speed == QLatin1String("medium") ? 600 : 400;
            }
            if (at("presentation:transition-type") == QLatin1String("automatic")) {
                static const QRegularExpression time(QStringLiteral("PT(?:([0-9]+)H)?(?:([0-9]+)M)?(?:([0-9.]+)S)?"));
                const auto m = time.match(at("presentation:duration"));
                s->transition.after = int(qBound(0., (m.captured(1).toDouble() * 3600 + m.captured(2).toDouble() * 60 + m.captured(3).toDouble()) * 1000, 86400000.));
            }
            for (const Node &n : k.kid("presentation:notes").kids)
                if (n.is("draw:frame") && n.at("presentation:class") == QLatin1String("notes") && n.at("presentation:placeholder") != QLatin1String("true")) {
                    Words w;
                    words(n.kid("draw:text-box"), Frame(), -1, nullptr, &w);
                    s->notes = w.plain();
                }
            byName.insert(k.at("draw:name"), s->uid);
            out.slides << s;
        }
        if (out.slides.isEmpty()) return QStringLiteral("There are no slides in this file");
        const auto inside = [&](QString &l) { if (l.startsWith(u'#')) { const quint64 to = byName.value(l.mid(1).section(u'|', 0, 0)); l = to ? QStringLiteral("slide:%1").arg(to) : QString(); } };
        for (SlideP &s : out.slides) eachElement(s->elements, [&](Element &e) { inside(e.link); });
        const Node meta = tree(zip.file(QStringLiteral("meta.xml")));
        out.title = meta.kid("office:meta").kid("dc:title").plain().left(500), out.subject = meta.kid("office:meta").kid("dc:subject").plain().left(500), out.author = meta.kid("office:meta").kid("meta:initial-creator").plain().left(200);
        return {};
    }
};

} // namespace

QString readOdp(const QString &path, State *out, QStringList *losses)
{
    State s;
    Reader r{s, losses, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}, 0};
    const QString why = r.read(path);
    if (why.isEmpty()) *out = s;
    return why;
}

} // namespace deck
