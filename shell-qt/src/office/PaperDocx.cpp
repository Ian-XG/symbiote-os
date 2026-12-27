#include "Paper.h"

#include "PaperLayout.h"
#include "Zip.h"

#include <QBuffer>
#include <QDateTime>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextTable>
#include <QXmlStreamReader>

#include <numeric>

/* .docx, after ECMA-376 part 1.
 *
 * Read: the styles and the lists first, then the body, one paragraph or table
 * at a time, each as a small tree. What the text needs from other parts is
 * fetched when it is met. Written: everything anew from the document; what
 * was in the file and has no place in it was said in `losses` when it was
 * opened. */

namespace {

constexpr int DEEPEST = 120;                    // elements in elements
constexpr int DEEPEST_TABLE = 6;
constexpr qsizetype MOST_LETTERS = 60'000'000;
constexpr int MOST_CELLS = 400'000;

struct Node {
    QString name, text;                         // "w:p"
    QVector<QPair<QString, QString>> attrs;
    std::vector<Node> kids;
    const Node *kid(QLatin1String n) const
    {
        for (const Node &k : kids)
            if (k.name == n)
                return &k;
        return nullptr;
    }
    const Node *kid(const char *n) const { return kid(QLatin1String(n)); }
    QString at(QLatin1String n) const
    {
        for (const auto &a : attrs)
            if (a.first == n)
                return a.second;
        return {};
    }
    QString at(const char *n) const { return at(QLatin1String(n)); }
    bool has(const char *n) const
    {
        for (const auto &a : attrs)
            if (a.first == QLatin1String(n))
                return true;
        return false;
    }
    QString val(const char *k) const { const Node *n = kid(k); return n ? n->at("w:val") : QString(); }
    const Node *deep(const char *n, int left = 24) const
    {
        for (const Node &k : kids) {
            if (k.name == QLatin1String(n))
                return &k;
            if (left > 0)
                if (const Node *f = k.deep(n, left - 1))
                    return f;
        }
        return nullptr;
    }
};

/** The short name of a namespace, whatever the file calls it. */
QLatin1String shortOf(QStringView uri)
{
    static const QHash<QString, const char *> all{
        {"http://schemas.openxmlformats.org/wordprocessingml/2006/main", "w:"}, {"http://purl.oclc.org/ooxml/wordprocessingml/main", "w:"},
        {"http://schemas.openxmlformats.org/officeDocument/2006/relationships", "r:"}, {"http://purl.oclc.org/ooxml/officeDocument/relationships", "r:"},
        {"http://schemas.openxmlformats.org/drawingml/2006/main", "a:"}, {"http://purl.oclc.org/ooxml/drawingml/main", "a:"},
        {"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing", "wp:"}, {"http://purl.oclc.org/ooxml/drawingml/wordprocessingDrawing", "wp:"},
        {"http://schemas.openxmlformats.org/drawingml/2006/picture", "pic:"}, {"http://purl.oclc.org/ooxml/drawingml/picture", "pic:"},
        {"http://schemas.openxmlformats.org/officeDocument/2006/math", "m:"}, {"http://purl.oclc.org/ooxml/officeDocument/math", "m:"},
        {"http://schemas.openxmlformats.org/markup-compatibility/2006", "mc:"}, {"urn:schemas-microsoft-com:vml", "v:"},
        {"http://schemas.microsoft.com/office/word/2010/wordprocessingShape", "wps:"}, {"http://www.w3.org/XML/1998/namespace", "xml:"}};
    const auto it = all.constFind(uri.toString());
    return QLatin1String(it == all.constEnd() ? "?:" : *it);
}

/** The element the reader stands at, with all in it. */
void grow(QXmlStreamReader &x, Node *n, int depth, QHash<QString, QString> *names)
{
    const auto named = [names](QStringView uri, QStringView local) {
        const QString key = uri.toString() + u' ' + local.toString();
        auto it = names->constFind(key);
        if (it == names->constEnd())
            it = names->insert(key, uri.isEmpty() ? local.toString() : shortOf(uri) + local.toString());
        return *it;
    };
    n->name = named(x.namespaceUri(), x.name());
    for (const auto &a : x.attributes())
        n->attrs << qMakePair(named(a.namespaceUri(), a.name()), a.value().toString());
    while (!x.atEnd()) {
        const auto t = x.readNext();
        if (t == QXmlStreamReader::EndElement)
            return;
        if (t == QXmlStreamReader::Characters) {
            n->text += x.text();
        } else if (t == QXmlStreamReader::StartElement) {
            if (depth <= 0) {
                x.skipCurrentElement();
                continue;
            }
            n->kids.emplace_back();
            grow(x, &n->kids.back(), depth - 1, names);
        } else if (t == QXmlStreamReader::DTD || t == QXmlStreamReader::EntityReference) {
            x.raiseError(QStringLiteral("no"));
        }
    }
}

Node treeOf(const QByteArray &xml)
{
    Node n;
    QXmlStreamReader x(xml);
    QHash<QString, QString> names;
    while (!x.atEnd()) {
        const auto t = x.readNext();
        if (t == QXmlStreamReader::DTD)
            break;
        if (t == QXmlStreamReader::StartElement) {
            grow(x, &n, DEEPEST, &names);
            break;
        }
    }
    return n;
}

bool onOf(const Node *n)
{
    if (!n)
        return false;
    const QString v = n->at("w:val");
    return v.isEmpty() || (v != QLatin1String("0") && v != QLatin1String("false") && v != QLatin1String("off") && v != QLatin1String("none"));
}

/** Twips, or with a unit in newer files, as points. */
qreal pointsOf(const QString &v, qreal most = 3000)
{
    static const QHash<QString, qreal> units{{"pt", 1}, {"mm", 72 / 25.4}, {"cm", 72 / 2.54}, {"in", 72}, {"pc", 12}, {"pi", 12}};
    bool good;
    qreal n = v.toDouble(&good) / 20;
    if (!good && v.size() > 2)
        n = v.left(v.size() - 2).toDouble() * units.value(v.right(2), 0);
    return qBound(-most, n == n ? n : 0, most);
}

QColor colourOf(const QString &v)
{
    if (v.size() != 6)
        return {};
    const QColor c(u'#' + v);
    return c;
}

const QList<QPair<QString, QString>> HIGHLIGHTS{{"yellow", "#ffff00"}, {"green", "#00ff00"}, {"cyan", "#00ffff"}, {"magenta", "#ff00ff"}, {"blue", "#0000ff"},
    {"red", "#ff0000"}, {"darkBlue", "#000080"}, {"darkCyan", "#008080"}, {"darkGreen", "#008000"}, {"darkMagenta", "#800080"}, {"darkRed", "#800000"},
    {"darkYellow", "#808000"}, {"darkGray", "#808080"}, {"lightGray", "#c0c0c0"}, {"black", "#000000"}, {"white", "#ffffff"}};

/** Letters of the old symbol fonts, as what they look like. */
QChar symbolOf(QChar c)
{
    switch (c.unicode() & 0xff) {
    case 0xb7: return u'•';
    case 0xa7: return u'▪';
    case 0x6f: return u'◦';
    case 0xd8: return u'➢';
    case 0xfc: return u'✓';
    case 0xa8: return u'◻';
    case 0xfe: return u'☑';
    case 0x76: return u'❖';
    case 0xe0: case 0xae: return u'→';
    case 0x2d: return u'–';
    default: return c.unicode() >= 0xf000 && c.unicode() < 0xf100 ? QChar(u'•') : c;
    }
}

qreal pictureSize(const QString &emu) { return qBound(1.0, emu.toDouble() / 12700, 4000.0); }

// ── reading ────────────────────────────────────────────────────

struct TableLook {                              // of a named style, or of one of its parts
    QTextBlockFormat para;
    QTextCharFormat letters;
    QHash<QString, QString> lines;              // "top" to boxText
    QColor fill;
    QMap<QString, qreal> pad;
};
struct TableStyle { QString based; QHash<QString, TableLook> parts; int band = 1; };

class In
{
public:
    In(PaperModel *model, QStringList *l) : m(model), losses(l) {}
    QString open(const QString &path);

private:
    struct Text {                               // where one is, in one of the texts
        QTextCursor c;
        QString part;
        QHash<QString, Rel> rels;
        bool fresh = true;                      // the paragraph the cursor is in is not used yet
        bool body = false;
        bool breakNext = false;
        int sectionNext = 0;
        QStringList marks;
        struct Field { QString instr; int state = 0; int id = 0; bool toc = false; };
        QVector<Field> fields;
        QString link;
        int tables = 0;
        TableLook cell;                         // what the table says about the text in it
        QHash<QString, bool> set;
    };
    void lose(const char *what) { if (!said.contains(QLatin1String(what))) { said << QLatin1String(what); *losses << QString::fromUtf8(what); } }
    void theme(const QString &part);
    void styles(const Node &n);
    void numbering(const Node &n);
    void rPr(const Node &n, QTextCharFormat *f);
    void pPr(const Node &n, QTextBlockFormat *f, bool style);
    void lines(const Node *n, QHash<QString, QString> *out) const;
    TableLook partOf(const QString &style, const QString &part, int depth = 0) const;
    void blocks(const Node &n, Text &t, int depth);
    void block(const Node &k, Text &t, int depth);
    void begin(Text &t, const QTextBlockFormat &b, const QTextCharFormat &l);
    void paragraph(const Node &p, Text &t);
    void runs(const Node &n, Text &t, const QTextBlockFormat &b, const QTextCharFormat &base, int depth);
    void run(const Node &r, Text &t, const QTextBlockFormat &b, const QTextCharFormat &base);
    void put(Text &t, const QString &s, QTextCharFormat f);
    void picture(const Node &d, Text &t, const QTextCharFormat &f);
    void table(const Node &n, Text &t);
    void note(const QString &id, bool end, Text &t, const QTextCharFormat &f);
    void section(const Node &n, Text &t, int index);
    int side(const QString &part);
    void remarks();
    QString partOfType(const char *type) const;

    PaperModel *m;
    QStringList *losses;
    QSet<QString> said;
    Zip zip;
    QString main;
    QHash<QString, Rel> mainRels;
    QHash<QString, QString> fonts;              // of the theme
    QHash<QString, QString> ids;                // of styles, ours by theirs
    QHash<QString, QTextFormat> chainBlock, chainLetters;       // what a style says, without the defaults
    QTextBlockFormat docBlock;
    QTextCharFormat docLetters;
    QHash<QString, QPair<QString, QTextCharFormat>> letterStyles;
    QHash<QString, TableStyle> tableStyles;
    QString usualTable;
    QHash<QString, QPair<int, int>> styleLists;                 // numId and level said by a style
    QHash<int, int> lists;                      // ours by numId
    Node notesTree, endsTree;
    QHash<QString, const Node *> notes, ends;
    QHash<QString, int> sides;
    QHash<QString, QString> pictures;           // names by part
    int adding = 0, removing = 0, nextChange = 1, nextField = 1;
    QVector<int> open_;                         // remarks
    QHash<int, bool> remarked;
    bool oldTables = true;
    qsizetype letters = 0;
    std::vector<Node> boxes;                    // texts of drawings, put after the paragraph
    int boxDepth = 0;
};

QString In::partOfType(const char *type) const
{
    for (const Rel &r : mainRels)
        if (r.type == QLatin1String(type) && !r.outside)
            return r.target;
    return {};
}

void In::theme(const QString &part)
{
    const Node t = treeOf(zip.file(part));
    for (const char *k : {"a:minorFont", "a:majorFont"})
        if (const Node *f = t.deep(k))
            if (const Node *l = f->kid("a:latin"))
                fonts[QLatin1String(k) == QLatin1String("a:minorFont") ? QStringLiteral("minor") : QStringLiteral("major")] = l->at("typeface");
}

void In::rPr(const Node &n, QTextCharFormat *f)
{
    for (const Node &k : n.kids) {
        const QString &t = k.name;
        const QString v = k.at("w:val");
        if (t == QLatin1String("w:b")) {
            f->setFontWeight(onOf(&k) ? QFont::Bold : QFont::Normal);
        } else if (t == QLatin1String("w:i")) {
            f->setFontItalic(onOf(&k));
        } else if (t == QLatin1String("w:u")) {
            f->setUnderlineStyle(v == QLatin1String("none") ? QTextCharFormat::NoUnderline : v.startsWith(QLatin1String("dott")) ? QTextCharFormat::DotLine
                               : v.startsWith(QLatin1String("dash")) ? QTextCharFormat::DashUnderline : v.startsWith(QLatin1String("wav")) ? QTextCharFormat::WaveUnderline
                               : QTextCharFormat::SingleUnderline);
        } else if (t == QLatin1String("w:strike") || t == QLatin1String("w:dstrike")) {
            f->setFontStrikeOut(onOf(&k));
        } else if (t == QLatin1String("w:sz")) {
            f->setFontPointSize(qBound(1.0, v.toDouble() / 2, 800.0));
        } else if (t == QLatin1String("w:color")) {
            if (const QColor c = colourOf(v); c.isValid())
                f->setForeground(c);
            else
                f->clearForeground();
        } else if (t == QLatin1String("w:highlight")) {
            f->clearBackground();
            for (const auto &h : HIGHLIGHTS)
                if (h.first == v)
                    f->setBackground(QColor(h.second));
        } else if (t == QLatin1String("w:shd")) {
            if (const QColor c = colourOf(k.at("w:fill")); c.isValid() && !n.kid("w:highlight"))
                f->setBackground(c);
        } else if (t == QLatin1String("w:rFonts")) {
            QString name = k.at("w:ascii");
            const QString th = k.at("w:asciiTheme");
            if (!th.isEmpty() && !fonts.value(th.left(5)).isEmpty())
                name = fonts.value(th.left(5));
            if (!name.isEmpty())
                f->setFontFamilies({name.left(80)});
        } else if (t == QLatin1String("w:vertAlign")) {
            f->setVerticalAlignment(v == QLatin1String("superscript") ? QTextCharFormat::AlignSuperScript
                                  : v == QLatin1String("subscript") ? QTextCharFormat::AlignSubScript : QTextCharFormat::AlignNormal);
        } else if (t == QLatin1String("w:caps")) {
            f->setFontCapitalization(onOf(&k) ? QFont::AllUppercase : QFont::MixedCase);
        } else if (t == QLatin1String("w:smallCaps")) {
            f->setFontCapitalization(onOf(&k) ? QFont::SmallCaps : QFont::MixedCase);
        } else if (t == QLatin1String("w:spacing")) {
            f->setFontLetterSpacingType(QFont::AbsoluteSpacing);
            f->setFontLetterSpacing(pointsOf(v, 100));
        } else if (t == QLatin1String("w:rPrChange")) {
            lose("tracked changes of how the text looks");
        } else if ((t == QLatin1String("w:outline") || t == QLatin1String("w:shadow") || t == QLatin1String("w:emboss") || t == QLatin1String("w:imprint")
                    || t == QLatin1String("w:effect") || t == QLatin1String("w:position") || t == QLatin1String("w:w") || t == QLatin1String("w:em") || t == QLatin1String("w:bdr")) && onOf(&k)
                   && v != QLatin1String("100")) {
            lose("effects of letters, like outlines and shadows");
        }
    }
}

void In::lines(const Node *n, QHash<QString, QString> *out) const
{
    if (!n)
        return;
    for (const Node &k : n->kids) {
        QString side = k.name.mid(2), v = k.at("w:val");
        side = side == QLatin1String("start") ? QStringLiteral("left") : side == QLatin1String("end") ? QStringLiteral("right") : side;
        BoxLine b;
        if (v != QLatin1String("nil") && v != QLatin1String("none")) {
            b.width = qBound(0.25, k.at("w:sz").toDouble() / 8, 12.0);
            b.space = qBound(0.0, k.at("w:space").toDouble(), 31.0);
            b.color = colourOf(k.at("w:color"));
            b.kind = v.startsWith(QLatin1String("dott")) ? QStringLiteral("dotted") : v.startsWith(QLatin1String("dash")) || v.startsWith(QLatin1String("dotDash")) ? QStringLiteral("dashed")
                   : v == QLatin1String("double") ? QStringLiteral("double") : QStringLiteral("single");
        }
        out->insert(side, boxText(b));
    }
}

void In::pPr(const Node &n, QTextBlockFormat *f, bool style)
{
    for (const Node &k : n.kids) {
        const QString &t = k.name;
        const QString v = k.at("w:val");
        if (t == QLatin1String("w:jc")) {
            f->setAlignment(v == QLatin1String("center") ? Qt::AlignHCenter : v == QLatin1String("right") || v == QLatin1String("end") ? Qt::AlignRight
                          : v == QLatin1String("both") || v == QLatin1String("distribute") ? Qt::AlignJustify : Qt::AlignLeft);
        } else if (t == QLatin1String("w:spacing")) {
            if (k.has("w:before"))
                f->setTopMargin(qMax(0.0, pointsOf(k.at("w:before"))));
            if (k.has("w:after"))
                f->setBottomMargin(qMax(0.0, pointsOf(k.at("w:after"))));
            if (k.at("w:beforeAutospacing") == QLatin1String("1"))
                f->setTopMargin(14);
            if (k.at("w:afterAutospacing") == QLatin1String("1"))
                f->setBottomMargin(14);
            if (k.has("w:line")) {
                const QString rule = k.at("w:lineRule");
                const qreal line = qMax(0.0, k.at("w:line").toDouble());
                if (rule == QLatin1String("exact") || rule == QLatin1String("atLeast"))
                    f->setLineHeight(qBound(1.0, pointsOf(k.at("w:line")), 1600.0), rule == QLatin1String("exact") ? QTextBlockFormat::FixedHeight : QTextBlockFormat::MinimumHeight);
                else if (line > 0)
                    f->setLineHeight(qBound(10.0, line / 2.4, 2000.0), QTextBlockFormat::ProportionalHeight);
            }
        } else if (t == QLatin1String("w:ind")) {
            for (const char *a : {"w:start", "w:left"})
                if (k.has(a))
                    f->setLeftMargin(pointsOf(k.at(a), 1500));
            for (const char *a : {"w:end", "w:right"})
                if (k.has(a))
                    f->setRightMargin(pointsOf(k.at(a), 1500));
            if (k.has("w:hanging"))
                f->setTextIndent(-pointsOf(k.at("w:hanging"), 1500));
            else if (k.has("w:firstLine"))
                f->setTextIndent(pointsOf(k.at("w:firstLine"), 1500));
        } else if (t == QLatin1String("w:keepNext")) {
            f->setProperty(Prop::KeepNext, onOf(&k));
        } else if (t == QLatin1String("w:keepLines")) {
            f->setProperty(Prop::KeepLines, onOf(&k));
        } else if (t == QLatin1String("w:pageBreakBefore")) {
            f->setPageBreakPolicy(onOf(&k) ? QTextFormat::PageBreak_AlwaysBefore : QTextFormat::PageBreak_Auto);
        } else if (t == QLatin1String("w:widowControl")) {
            f->setProperty(Prop::Loose, !onOf(&k));
        } else if (t == QLatin1String("w:contextualSpacing")) {
            f->setProperty(Prop::Snug, onOf(&k));
        } else if (t == QLatin1String("w:bidi")) {
            f->setLayoutDirection(onOf(&k) ? Qt::RightToLeft : Qt::LeftToRight);
        } else if (t == QLatin1String("w:pBdr")) {
            QHash<QString, QString> l;
            lines(&k, &l);
            const QPair<QString, int> sides_[] = {{"top", Prop::BoxTop}, {"right", Prop::BoxRight}, {"bottom", Prop::BoxBottom}, {"left", Prop::BoxLeft}};
            for (const auto &s : sides_)
                if (l.contains(s.first))
                    f->setProperty(s.second, l.value(s.first));
        } else if (t == QLatin1String("w:shd")) {
            if (const QColor c = colourOf(k.at("w:fill")); c.isValid())
                f->setBackground(c);
            else
                f->clearBackground();
        } else if (t == QLatin1String("w:tabs")) {
            QList<QTextOption::Tab> tabs = f->tabPositions();
            for (const Node &b : k.kids) {
                const qreal at = pointsOf(b.at("w:pos"));
                const QString kind = b.at("w:val");
                tabs.erase(std::remove_if(tabs.begin(), tabs.end(), [&](const QTextOption::Tab &o) { return qAbs(o.position - at) < 0.3; }), tabs.end());
                if (kind == QLatin1String("clear") || kind == QLatin1String("bar") || tabs.size() > 60)
                    continue;
                const QString lead = b.at("w:leader");
                tabs << QTextOption::Tab(at, kind == QLatin1String("right") || kind == QLatin1String("end") ? QTextOption::RightTab : kind == QLatin1String("center") ? QTextOption::CenterTab
                                         : kind == QLatin1String("decimal") ? QTextOption::DelimiterTab : QTextOption::LeftTab,
                                         lead == QLatin1String("dot") || lead == QLatin1String("middleDot") ? QChar(u'.') : lead == QLatin1String("hyphen") ? QChar(u'-')
                                         : lead == QLatin1String("underscore") ? QChar(u'_') : QChar());
            }
            std::sort(tabs.begin(), tabs.end(), [](const auto &a, const auto &b) { return a.position < b.position; });
            f->setTabPositions(tabs);
        } else if (t == QLatin1String("w:framePr") && !style) {
            lose("frames beside the text (their words stay, in line)");
        } else if (t == QLatin1String("w:pPrChange")) {
            lose("tracked changes of how the text looks");
        }
    }
}

void In::styles(const Node &n)
{
    docBlock = PaperModel::baseBlock();
    docLetters = PaperModel::baseLetters();
    docLetters.setFontFamilies({QStringLiteral("Times New Roman")});
    docLetters.setFontPointSize(10);
    if (const Node *d = n.kid("w:docDefaults")) {
        if (const Node *r = d->kid("w:rPrDefault"))
            if (const Node *p = r->kid("w:rPr"))
                rPr(*p, &docLetters);
        if (const Node *r = d->kid("w:pPrDefault"))
            if (const Node *p = r->kid("w:pPr"))
                pPr(*p, &docBlock, true);
    }
    static const QHash<QString, QString> known{{"normal", "Normal"}, {"title", "Title"}, {"quote", "Quote"}, {"caption", "Caption"}, {"code", "Code"}, {"header", "Header"},
        {"footnote text", "FootnoteText"}, {"heading 1", "Heading1"}, {"heading 2", "Heading2"}, {"heading 3", "Heading3"}, {"toc 1", "TOC1"}, {"toc 2", "TOC2"}, {"toc 3", "TOC3"}};
    PaperModel plain;
    m->s.styles.clear();
    QSet<QString> used;
    // Names first: one style may speak of another further down.
    for (const Node &k : n.kids) {
        if (k.name != QLatin1String("w:style") || k.at("w:type") != QLatin1String("paragraph") || used.size() > 3000)
            continue;
        const QString id = k.at("w:styleId"), name = k.val("w:name").toLower();
        const bool usual = k.at("w:default") == QLatin1String("1") || k.at("w:default") == QLatin1String("true");
        QString to = usual ? QStringLiteral("Normal") : known.value(name, id);
        if (to == QLatin1String("Normal") && !usual && used.contains(to))
            to = id;
        while (to.isEmpty() || used.contains(to) || (to == QLatin1String("Normal") && !usual && name != QLatin1String("normal")))
            to += u'_';
        used << to;
        ids[id] = to;
    }
    for (const Node &k : n.kids) {
        if (k.name != QLatin1String("w:style"))
            continue;
        const QString id = k.at("w:styleId"), type = k.at("w:type");
        const Node *p = k.kid("w:pPr"), *r = k.kid("w:rPr");
        if (type == QLatin1String("paragraph")) {
            if (!ids.contains(id) || m->style(ids[id]))
                continue;
            ParaStyle s;
            s.id = ids[id];
            const ParaStyle *own = plain.style(s.id);
            s.name = own ? own->name : k.val("w:name").left(80);
            if (s.name.startsWith(QLatin1String("heading ")))
                s.name[0] = u'H';
            s.based = s.id == QLatin1String("Normal") ? QString() : ids.value(k.val("w:basedOn"));
            s.next = ids.value(k.val("w:next"), s.id);
            if (p) {
                pPr(*p, &s.block, true);
                if (const Node *o = p->kid("w:outlineLvl"))
                    s.outline = o->at("w:val").toInt() < 9 ? o->at("w:val").toInt() : -1;
                if (const Node *l = p->kid("w:numPr"))
                    styleLists[s.id] = {l->kid("w:numId") ? l->val("w:numId").toInt() : -1, qBound(0, l->val("w:ilvl").toInt(), 8)};
            }
            if (r)
                rPr(*r, &s.letters);
            m->s.styles << s;
        } else if (type == QLatin1String("character")) {
            QTextCharFormat f;
            if (r)
                rPr(*r, &f);
            letterStyles.insert(id, {k.val("w:basedOn"), f});
        } else if (type == QLatin1String("table")) {
            TableStyle t;
            t.based = k.val("w:basedOn");
            const auto part = [&](const Node &of) {
                TableLook l;
                if (const Node *q = of.kid("w:pPr"))
                    pPr(*q, &l.para, true);
                if (const Node *q = of.kid("w:rPr"))
                    rPr(*q, &l.letters);
                for (const char *w : {"w:tblPr", "w:tcPr"})
                    if (const Node *q = of.kid(w)) {
                        lines(q->kid("w:tblBorders"), &l.lines);
                        lines(q->kid("w:tcBorders"), &l.lines);
                        if (const Node *s = q->kid("w:shd"))
                            l.fill = colourOf(s->at("w:fill"));
                        if (const Node *c = q->kid("w:tblCellMar"))
                            for (const Node &e : c->kids)
                                l.pad[e.name.mid(2)] = pointsOf(e.at("w:w"), 200);
                        if (const int b = q->val("w:tblStyleRowBandSize").toInt(); b > 0)
                            t.band = qMin(b, 100);
                    }
                return l;
            };
            t.parts[QString()] = part(k);
            for (const Node &c : k.kids)
                if (c.name == QLatin1String("w:tblStylePr"))
                    t.parts[c.at("w:type")] = part(c);
            if (k.at("w:default") == QLatin1String("1"))
                usualTable = id;
            tableStyles.insert(id, t);
        }
    }
    if (!m->style(QStringLiteral("Normal"))) {
        ParaStyle s;
        s.id = QStringLiteral("Normal"), s.name = QStringLiteral("Body"), s.next = s.id;
        m->s.styles.prepend(s);
    }
    // Bases that lead nowhere or round in a ring are let go.
    for (ParaStyle &s : m->s.styles) {
        QSet<QString> seen{s.id};
        for (const ParaStyle *b = m->style(s.based); b; b = m->style(b->based))
            if (seen.contains(b->id) || seen.size() > 30) {
                s.based.clear();
                break;
            } else {
                seen << b->id;
            }
        if (!m->style(s.based))
            s.based.clear();
    }
    for (const ParaStyle &s : std::as_const(m->s.styles)) {
        QTextBlockFormat b;
        QTextCharFormat l;
        QVector<const ParaStyle *> chain;
        for (const ParaStyle *p = &s; p && chain.size() < 40; p = m->style(p->based))
            chain.prepend(p);
        for (const ParaStyle *p : std::as_const(chain))
            b.merge(p->block), l.merge(p->letters);
        chainBlock[s.id] = b, chainLetters[s.id] = l;
    }
    for (ParaStyle &s : m->s.styles) {
        if (s.based.isEmpty()) {
            QTextBlockFormat b = docBlock;
            QTextCharFormat l = docLetters;
            b.merge(s.block), l.merge(s.letters);
            s.block = b, s.letters = l;
        }
        s.block.setProperty(Prop::Style, s.id);
    }
    // Ours that it does not have, dressed after its body.
    for (ParaStyle s : std::as_const(plain.s.styles))
        if (!m->style(s.id)) {
            s.letters.clearProperty(QTextFormat::FontFamilies);
            if (s.id == QLatin1String("Code"))
                s.letters.setFontFamilies(plain.lettersOf(s.id).fontFamilies().toStringList());
            m->s.styles << s;
        }
}

void In::numbering(const Node &n)
{
    QHash<QString, ListDef> kinds;
    QHash<QString, QString> linked;             // by the name of a list style
    int family = 0;
    const auto level = [&](const Node &l, ListLevel *out) {
        const QString fmt = l.val("w:numFmt");
        if (!fmt.isEmpty())
            out->kind = fmt;
        if (const Node *t = l.kid("w:lvlText")) {
            out->text = t->at("w:val").left(60);
            if (out->kind == QLatin1String("bullet"))
                out->text = out->text.isEmpty() ? QStringLiteral("•") : QString(out->text[0] == u'o' ? QChar(u'◦') : out->text[0].unicode() >= 0xe000 ? symbolOf(out->text[0]) : out->text[0]);
        }
        static const QStringList known{"decimal", "lowerLetter", "upperLetter", "lowerRoman", "upperRoman", "bullet", "none", "decimalZero", "ordinal"};
        if (!known.contains(out->kind))
            out->kind = QStringLiteral("decimal"), lose("unusual kinds of numbering");
        if (l.kid("w:start"))
            out->start = qBound(0, l.val("w:start").toInt(), 1000000);
        if (l.kid("w:lvlPicBulletId"))
            lose("pictures used as bullets");
        if (const Node *p = l.kid("w:pPr"))
            if (p->kid("w:ind")) {
                QTextBlockFormat f;
                pPr(*p, &f, true);
                out->left = f.leftMargin();
                out->hang = -f.textIndent();
            }
    };
    for (const Node &k : n.kids) {
        if (k.name != QLatin1String("w:abstractNum") || kinds.size() > 5000)
            continue;
        ListDef d;
        d.family = ++family;
        d.restart = false;
        for (ListLevel &l : d.levels)
            l.left = l.hang = 0;
        for (const Node &l : k.kids)
            if (l.name == QLatin1String("w:lvl"))
                level(l, &d.levels[qBound(0, l.at("w:ilvl").toInt(), 8)]);
        kinds.insert(k.at("w:abstractNumId"), d);
        if (k.kid("w:styleLink"))
            linked[k.val("w:styleLink")] = k.at("w:abstractNumId");
        if (k.kid("w:numStyleLink"))
            linked[u' ' + k.at("w:abstractNumId")] = k.val("w:numStyleLink");
    }
    int made = 0;
    for (const Node &k : n.kids) {
        if (k.name != QLatin1String("w:num") || ++made > 20000)
            continue;
        QString of = k.val("w:abstractNumId");
        if (linked.contains(u' ' + of))
            of = linked.value(linked.value(u' ' + of), of);
        if (!kinds.contains(of))
            continue;
        ListDef d = kinds.value(of);
        for (const Node &o : k.kids)
            if (o.name == QLatin1String("w:lvlOverride")) {
                ListLevel &l = d.levels[qBound(0, o.at("w:ilvl").toInt(), 8)];
                if (o.kid("w:startOverride"))
                    l.start = qBound(0, o.val("w:startOverride").toInt(), 1000000), d.restart = true;
                if (const Node *w = o.kid("w:lvl"))
                    level(*w, &l);
            }
        lists[k.at("w:numId").toInt()] = m->newList(d);
    }
}

TableLook In::partOf(const QString &style, const QString &part, int depth) const
{
    TableLook l;
    const auto it = tableStyles.constFind(style);
    if (it == tableStyles.constEnd() || depth > 12)
        return l;
    l = partOf(it->based, part, depth + 1);
    const TableLook own = it->parts.value(part);
    l.para.merge(own.para);
    l.letters.merge(own.letters);
    for (auto k = own.lines.cbegin(); k != own.lines.cend(); ++k)
        l.lines[k.key()] = k.value();
    for (auto k = own.pad.cbegin(); k != own.pad.cend(); ++k)
        l.pad[k.key()] = k.value();
    if (own.fill.isValid())
        l.fill = own.fill;
    return l;
}

void In::begin(Text &t, const QTextBlockFormat &b, const QTextCharFormat &l)
{
    if (t.fresh) {
        t.c.setBlockFormat(b);
        PaperModel::setMark(t.c, l);
    } else {
        t.c.insertBlock(b, l);
    }
    t.c.setCharFormat(l);
    t.fresh = false;
}

void In::blocks(const Node &n, Text &t, int depth)
{
    for (const Node &k : n.kids)
        block(k, t, depth);
}

void In::block(const Node &k, Text &t, int depth)
{
    const QString &n = k.name;
    if (letters > MOST_LETTERS || depth > 40)
        return;
    if (n == QLatin1String("w:p")) {
        paragraph(k, t);
        if (!boxes.empty() && boxDepth < 3) {
            std::vector<Node> now;
            now.swap(boxes);
            ++boxDepth;
            for (const Node &b : now)
                blocks(b, t, depth + 1);
            --boxDepth;
        }
    } else if (n == QLatin1String("w:tbl")) {
        table(k, t);
    } else if (n == QLatin1String("w:sdt")) {
        const Node *p = k.kid("w:sdtPr");
        if (!p || !p->deep("w:docPartGallery"))
            lose("fields to fill in (their words stay)");
        if (const Node *c = k.kid("w:sdtContent"))
            blocks(*c, t, depth + 1);
    } else if (n == QLatin1String("w:ins") || n == QLatin1String("w:del") || n == QLatin1String("w:customXml") || n == QLatin1String("w:smartTag")
               || n == QLatin1String("w:moveTo") || n == QLatin1String("w:moveFrom") || n == QLatin1String("mc:AlternateContent")) {
        const Node *in = n == QLatin1String("mc:AlternateContent") ? k.kid("mc:Fallback") : &k;
        if (in)
            blocks(*in, t, depth + 1);
    } else if (n == QLatin1String("w:bookmarkStart")) {
        t.marks << k.at("w:name").left(80);
    } else if (n == QLatin1String("w:commentRangeStart")) {
        open_ << k.at("w:id").toInt();
    } else if (n == QLatin1String("w:commentRangeEnd")) {
        open_.removeAll(k.at("w:id").toInt());
    } else if (n == QLatin1String("w:altChunk")) {
        lose("other documents put into this one");
    } else if (n == QLatin1String("m:oMathPara") || n == QLatin1String("m:oMath")) {
        Node p;
        p.kids.push_back(k);
        paragraph(p, t);
    }
}

void In::paragraph(const Node &p, Text &t)
{
    const Node *pr = p.kid("w:pPr");
    const QString id = pr ? ids.value(pr->val("w:pStyle"), QStringLiteral("Normal")) : QStringLiteral("Normal");
    QTextBlockFormat b = m->blockOf(id);
    QTextCharFormat l = m->lettersOf(id);
    if (t.tables) {
        // What the table says is stronger than the defaults, and weaker than a style.
        const auto over = [](QTextFormat *f, const QTextFormat &look, const QTextFormat &said) {
            const auto all = look.properties();
            for (auto it = all.cbegin(); it != all.cend(); ++it)
                if (!said.hasProperty(it.key()))
                    f->setProperty(it.key(), it.value());
        };
        over(&b, t.cell.para, chainBlock.value(id));
        over(&l, t.cell.letters, chainLetters.value(id));
    }
    // The list, from the paragraph or from its style.
    QPair<int, int> list = styleLists.value(id, {0, 0});
    bool own = false;
    if (pr)
        if (const Node *n = pr->kid("w:numPr")) {
            own = n->kid("w:numId");
            if (own)
                list.first = n->val("w:numId").toInt();
            if (n->kid("w:ilvl"))
                list.second = qBound(0, n->val("w:ilvl").toInt(), 8);
        }
    if (list.first > 0 && lists.contains(list.first)) {
        const int at = lists.value(list.first);
        b.setProperty(Prop::List, at);
        b.setProperty(Prop::Level, list.second);
        const ListLevel &v = m->s.lists[at].levels[list.second];
        const QTextFormat said = chainBlock.value(id);
        if ((own || !said.hasProperty(QTextFormat::BlockLeftMargin)) && (v.left != 0 || v.hang != 0)) {
            b.setLeftMargin(v.left);
            b.setTextIndent(-v.hang);
        }
    } else if (own && list.first == 0) {
        b.clearProperty(Prop::List);
        b.clearProperty(Prop::Level);
        if (styleLists.contains(id))
            b.setLeftMargin(0), b.setTextIndent(0);
    }
    if (pr) {
        pPr(*pr, &b, false);
        if (const Node *r = pr->kid("w:rPr")) {
            if (r->kid("w:ins") || r->kid("w:del"))
                lose("tracked joining and splitting of paragraphs");
        }
        if (const Node *o = pr->kid("w:outlineLvl"); o && o->at("w:val") != QString::number(m->style(id) ? m->style(id)->outline : -1) && o->at("w:val") != QLatin1String("9"))
            lose("outline levels of single paragraphs");
    }
    const Node *sect = pr ? pr->kid("w:sectPr") : nullptr;
    // One that has nothing but the end of the page in it is no paragraph here.
    if (!sect) {
        int things = 0, breaks = 0;
        for (const Node &r : p.kids) {
            if (r.name == QLatin1String("w:r")) {
                for (const Node &k : r.kids) {
                    if (k.name == QLatin1String("w:br") && k.at("w:type") == QLatin1String("page"))
                        ++breaks;
                    else if (k.name != QLatin1String("w:rPr") && k.name != QLatin1String("w:lastRenderedPageBreak"))
                        ++things;
                }
            } else if (r.name != QLatin1String("w:pPr") && r.name != QLatin1String("w:proofErr") && !r.name.startsWith(QLatin1String("w:bookmark"))) {
                ++things;
            }
        }
        if (breaks == 1 && !things && t.fields.isEmpty()) {
            if (!t.breakNext) {
                t.breakNext = true;
                return;
            }
        }
    }
    QTextBlockFormat first = b;
    if (t.breakNext)
        first.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    if (t.sectionNext)
        first.setProperty(Prop::SectionStart, t.sectionNext);
    t.breakNext = false;
    t.sectionNext = 0;
    bool toc = false;
    for (const auto &f : std::as_const(t.fields))
        toc = toc || f.toc;
    if (!toc)
        for (const Node &r : p.kids)
            if (const Node *i = r.name == QLatin1String("w:r") ? r.kid("w:instrText") : nullptr; i && i->text.trimmed().startsWith(QLatin1String("TOC")))
                toc = true;
    if (toc)
        first.setProperty(Prop::Toc, true);
    begin(t, first, l);
    const int at = t.c.position();
    runs(p, t, b, l, 0);
    if (!t.marks.isEmpty()) {
        QTextCursor k(t.c.document());
        k.setPosition(at);
        QTextBlockFormat f = k.blockFormat();
        t.marks.removeAll(QStringLiteral("_GoBack"));
        if (t.marks.size() > 50)
            t.marks = t.marks.mid(0, 50);
        if (!t.marks.isEmpty())
            f.setProperty(Prop::Marks, f.property(Prop::Marks).toStringList() + t.marks);
        k.setBlockFormat(f);
        t.marks.clear();
    }
    // The mark at the end has a size of its own, which an empty line is as high as.
    if (pr && t.c.block().length() == 1)
        if (const Node *r = pr->kid("w:rPr")) {
            rPr(*r, &l);
            PaperModel::setMark(t.c, l);
        }
    if (sect && t.body && !t.tables) {
        section(*sect, t, int(m->s.sections.size()) - 1);
        if (m->s.sections.size() < 5000) {
            Section n = m->s.sections.last();
            n.startAt = -1;
            n.flows = false;
            m->s.sections << n;
            t.sectionNext = int(m->s.sections.size()) - 1;
        }
    }
}

void In::put(Text &t, const QString &s, QTextCharFormat f)
{
    if (s.isEmpty() || letters > MOST_LETTERS)
        return;
    letters += s.size();
    if (t.breakNext) {
        // The rest of this paragraph is on the next page.
        QTextBlockFormat b = t.c.blockFormat();
        b.clearProperty(Prop::SectionStart);
        b.clearProperty(Prop::Marks);
        b.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        if (t.c.block().length() == 1)
            t.c.setBlockFormat(b);
        else
            t.c.insertBlock(b);
        t.breakNext = false;
    }
    if (!t.link.isEmpty()) {
        f.setAnchor(true);
        f.setAnchorHref(t.link);
    }
    if (adding)
        f.setProperty(Prop::Added, adding);
    if (removing)
        f.setProperty(Prop::Removed, removing);
    if (!open_.isEmpty()) {
        f.setProperty(Prop::Comment, open_.last());
        remarked[open_.last()] = true;
    }
    if (!t.fields.isEmpty()) {
        const auto &d = t.fields.last();
        if (d.state == 2 && d.id && !d.toc) {
            f.setProperty(Prop::Field, d.instr);
            f.setProperty(Prop::FieldId, d.id);
        }
    }
    t.c.insertText(s, f);
}

void In::runs(const Node &n, Text &t, const QTextBlockFormat &b, const QTextCharFormat &base, int depth)
{
    if (depth > 30)
        return;
    for (const Node &k : n.kids) {
        const QString &w = k.name;
        if (w == QLatin1String("w:r")) {
            run(k, t, b, base);
        } else if (w == QLatin1String("w:hyperlink")) {
            const QString was = t.link;
            if (const Rel r = t.rels.value(k.at("r:id")); r.outside && !k.at("r:id").isEmpty())
                t.link = r.target.left(4000);
            else if (!k.at("w:anchor").isEmpty())
                t.link = u'#' + k.at("w:anchor").left(80);
            runs(k, t, b, base, depth + 1);
            t.link = was;
        } else if (w == QLatin1String("w:ins") || w == QLatin1String("w:del") || w == QLatin1String("w:moveTo") || w == QLatin1String("w:moveFrom")) {
            int &which = w == QLatin1String("w:ins") || w == QLatin1String("w:moveTo") ? adding : removing;
            const int was = which;
            which = nextChange++;
            m->s.changes.insert(which, {k.at("w:author").left(100), QDateTime::fromString(k.at("w:date"), Qt::ISODate)});
            runs(k, t, b, base, depth + 1);
            which = was;
        } else if (w == QLatin1String("w:fldSimple")) {
            Text::Field f;
            f.instr = k.at("w:instr").trimmed().left(500);
            const QString what = f.instr.section(u' ', 0, 0).toUpper();
            if (what == QLatin1String("PAGE") || what == QLatin1String("NUMPAGES") || what == QLatin1String("SECTIONPAGES")) {
                const Node *r = k.kid("w:r");
                QTextCharFormat o = base;
                if (r && r->kid("w:rPr"))
                    rPr(*r->kid("w:rPr"), &o);
                o.setObjectType(Prop::FieldObject);
                o.setProperty(Prop::Field, what == QLatin1String("PAGE") ? what : QStringLiteral("NUMPAGES"));
                put(t, QString(QChar::ObjectReplacementCharacter), o);
                continue;
            }
            f.state = 2;
            f.id = nextField++;
            t.fields << f;
            runs(k, t, b, base, depth + 1);
            t.fields.removeLast();
        } else if (w == QLatin1String("w:sdt")) {
            lose("fields to fill in (their words stay)");
            if (const Node *c = k.kid("w:sdtContent"))
                runs(*c, t, b, base, depth + 1);
        } else if (w == QLatin1String("w:smartTag") || w == QLatin1String("w:customXml") || w == QLatin1String("w:bdo") || w == QLatin1String("w:dir")) {
            runs(k, t, b, base, depth + 1);
        } else if (w == QLatin1String("w:bookmarkStart")) {
            t.marks << k.at("w:name").left(80);
        } else if (w == QLatin1String("w:commentRangeStart")) {
            open_ << k.at("w:id").toInt();
        } else if (w == QLatin1String("w:commentRangeEnd")) {
            open_.removeAll(k.at("w:id").toInt());
        } else if (w == QLatin1String("mc:AlternateContent")) {
            if (const Node *f = k.kid("mc:Fallback"))
                runs(*f, t, b, base, depth + 1);
        } else if (w == QLatin1String("m:oMath") || w == QLatin1String("m:oMathPara")) {
            lose("formulas (their letters stay)");
            QString all;
            const std::function<void(const Node &, int)> gather = [&](const Node &x, int left) {
                if (x.name == QLatin1String("m:t"))
                    all += x.text;
                for (const Node &y : x.kids)
                    if (left > 0)
                        gather(y, left - 1);
            };
            gather(k, 60);
            put(t, all, base);
        }
    }
}

void In::run(const Node &r, Text &t, const QTextBlockFormat &b, const QTextCharFormat &base)
{
    QTextCharFormat f = base;
    if (const Node *p = r.kid("w:rPr")) {
        if (const QString s = p->val("w:rStyle"); !s.isEmpty() && letterStyles.contains(s)) {
            QVector<QString> chain;
            for (QString id = s; letterStyles.contains(id) && chain.size() < 12; id = letterStyles[id].first)
                chain.prepend(id);
            for (const QString &id : std::as_const(chain))
                f.merge(letterStyles[id].second);
            static const QStringList plain{"Hyperlink", "FootnoteReference", "EndnoteReference", "CommentReference", "FollowedHyperlink", "InternetLink", "FootnoteAnchor", "FootnoteCharacters"};
            if (!plain.contains(s) && !letterStyles[s].second.properties().isEmpty())
                lose("names of letter styles (how they look stays)");
        }
        rPr(*p, &f);
        if (onOf(p->kid("w:vanish"))) {
            lose("hidden text");
            return;
        }
    }
    const auto quiet = [&] { return !t.fields.isEmpty() && (t.fields.last().state != 2 || t.fields.last().id < 0); };
    for (const Node &k : r.kids) {
        const QString &n = k.name;
        if (n == QLatin1String("w:fldChar")) {
            const QString kind = k.at("w:fldCharType");
            if (kind == QLatin1String("begin")) {
                if (t.fields.size() < 20)
                    t.fields << Text::Field{QString(), 1, 0, !t.fields.isEmpty() && t.fields.last().toc};
                if (k.kid("w:ffData"))
                    lose("fields to fill in (their words stay)");
            } else if (kind == QLatin1String("separate") && !t.fields.isEmpty()) {
                auto &d = t.fields.last();
                d.state = 2;
                d.instr = d.instr.simplified().left(1000);
                const QString what = d.instr.section(u' ', 0, 0).toUpper();
                const bool toc = d.toc;
                if (what == QLatin1String("PAGE") || what == QLatin1String("NUMPAGES") || what == QLatin1String("SECTIONPAGES")) {
                    QTextCharFormat o = f;
                    o.setObjectType(Prop::FieldObject);
                    o.setProperty(Prop::Field, what == QLatin1String("PAGE") ? what : QStringLiteral("NUMPAGES"));
                    put(t, QString(QChar::ObjectReplacementCharacter), o);
                    d.id = -1;
                } else if (what == QLatin1String("HYPERLINK")) {
                    const QStringList q = d.instr.split(u'"');
                    if (q.size() > 1)
                        t.link = (q[0].contains(QLatin1String("\\l")) ? QStringLiteral("#") : QString()) + q[1].left(4000);
                } else if (what == QLatin1String("TOC")) {
                    d.toc = true;
                } else if (!toc) {
                    d.id = nextField++;
                }
            } else if (kind == QLatin1String("end") && !t.fields.isEmpty()) {
                const auto d = t.fields.takeLast();
                const QString what = d.instr.simplified().section(u' ', 0, 0).toUpper();
                if (what == QLatin1String("HYPERLINK"))
                    t.link.clear();
                if (d.state == 1 && (what == QLatin1String("PAGE") || what == QLatin1String("NUMPAGES"))) {
                    QTextCharFormat o = f;
                    o.setObjectType(Prop::FieldObject);
                    o.setProperty(Prop::Field, what);
                    put(t, QString(QChar::ObjectReplacementCharacter), o);
                }
            }
        } else if (n == QLatin1String("w:instrText")) {
            if (!t.fields.isEmpty() && t.fields.last().instr.size() < 2000)
                t.fields.last().instr += k.text;
        } else if (quiet()) {
            continue;
        } else if (n == QLatin1String("w:t") || n == QLatin1String("w:delText")) {
            QString s = k.text;
            if (k.at("xml:space") != QLatin1String("preserve"))
                s = s.trimmed();
            for (QChar &c : s)
                if (c.unicode() < 32 || c == QChar::ParagraphSeparator || c == QChar::LineSeparator || c == QChar::ObjectReplacementCharacter || (c.unicode() >= 0xfdd0 && c.unicode() <= 0xfdef))
                    c = u' ';
            put(t, s, f);
        } else if (n == QLatin1String("w:tab") || n == QLatin1String("w:ptab")) {
            put(t, QStringLiteral("\t"), f);
        } else if (n == QLatin1String("w:br") || n == QLatin1String("w:cr")) {
            const QString kind = k.at("w:type");
            if (kind == QLatin1String("page") || kind == QLatin1String("column"))
                t.breakNext = t.body && !t.tables;
            else
                put(t, QString(QChar::LineSeparator), f);
        } else if (n == QLatin1String("w:noBreakHyphen")) {
            put(t, QString(QChar(0x2011)), f);
        } else if (n == QLatin1String("w:softHyphen")) {
            put(t, QString(QChar(0xad)), f);
        } else if (n == QLatin1String("w:sym")) {
            put(t, QString(symbolOf(QChar(k.at("w:char").toInt(nullptr, 16)))), f);
        } else if (n == QLatin1String("w:drawing") || n == QLatin1String("w:pict") || n == QLatin1String("w:object")) {
            if (n == QLatin1String("w:object"))
                lose("things of other programs put into the text");
            picture(k, t, f);
        } else if (n == QLatin1String("mc:AlternateContent")) {
            const Node *c = k.kid("mc:Fallback") ? k.kid("mc:Fallback") : k.kid("mc:Choice");
            for (const Node &d : c ? c->kids : std::vector<Node>())
                if (d.name == QLatin1String("w:drawing") || d.name == QLatin1String("w:pict"))
                    picture(d, t, f);
        } else if (n == QLatin1String("w:footnoteReference") || n == QLatin1String("w:endnoteReference")) {
            note(k.at("w:id"), n == QLatin1String("w:endnoteReference"), t, f);
        } else if (n == QLatin1String("w:commentReference")) {
            // One that is about a place, not about words.
            const int id = k.at("w:id").toInt();
            if (!remarked.contains(id) && t.c.position() > 0 && !t.c.atBlockStart()) {
                QTextCursor c = t.c;
                c.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
                QTextCharFormat o;
                o.setProperty(Prop::Comment, id);
                c.mergeCharFormat(o);
                remarked[id] = true;
            }
        }
    }
    Q_UNUSED(b)
}

void In::picture(const Node &d, Text &t, const QTextCharFormat &f)
{
    if (const Node *x = d.deep("w:txbxContent")) {
        lose("text boxes (their words stay, in line)");
        if (boxes.size() < 200)
            boxes.push_back(*x);
        return;
    }
    QString id;
    qreal w = 0, h = 0;
    QString alt;
    const Node *crop = nullptr;
    if (const Node *b = d.deep("a:blip")) {
        id = b->at("r:embed");
        if (id.isEmpty() && !b->at("r:link").isEmpty())
            return lose("pictures that are kept somewhere else");
        const Node *hold = d.kid("wp:inline");
        if (!hold && (hold = d.kid("wp:anchor")))
            lose("text flowing round pictures (they stand in the line)");
        if (hold) {
            if (const Node *e = hold->kid("wp:extent"))
                w = pictureSize(e->at("cx")), h = pictureSize(e->at("cy"));
            if (const Node *e = hold->kid("wp:docPr"))
                alt = e->at("descr").left(1000);
        }
        crop = d.deep("a:srcRect");
    } else if (const Node *b = d.deep("v:imagedata")) {
        id = b->at("r:id");
        if (const Node *s = d.deep("v:shape")) {
            static const QHash<QString, qreal> units{{"pt", 1}, {"in", 72}, {"cm", 28.35}, {"mm", 2.835}, {"px", 0.75}};
            for (const QString &one : s->at("style").split(u';')) {
                const QString key = one.section(u':', 0, 0).trimmed(), v = one.section(u':', 1).trimmed();
                const qreal n = v.left(v.size() - 2).toDouble() * units.value(v.right(2), 0);
                if (key == QLatin1String("width"))
                    w = n;
                else if (key == QLatin1String("height"))
                    h = n;
            }
        }
    } else {
        return lose("drawings and charts");
    }
    const Rel r = t.rels.value(id);
    if (r.outside || r.target.isEmpty())
        return lose("pictures that are kept somewhere else");
    if (!pictures.contains(r.target)) {
        // Known by a name of ours: theirs could be anything.
        QString end = QFileInfo(r.target).suffix().toLower().left(5);
        end.remove(QRegularExpression(QStringLiteral("[^a-z0-9]")));
        pictures[r.target] = m->addMedia(zip.file(r.target), QStringLiteral("picture%1.%2").arg(pictures.size() + 1).arg(end.isEmpty() ? QStringLiteral("bin") : end));
    }
    QString name = pictures.value(r.target);
    if (crop) {
        const qreal l = crop->at("l").toDouble() / 1e5, u = crop->at("t").toDouble() / 1e5, x = crop->at("r").toDouble() / 1e5, y = crop->at("b").toDouble() / 1e5;
        const QImage whole = m->picture(name);
        if ((l > 0 || u > 0 || x > 0 || y > 0) && l + x < 0.99 && u + y < 0.99 && l >= 0 && u >= 0 && x >= 0 && y >= 0 && !whole.isNull()) {
            lose("the parts of pictures that were cut off");
            QByteArray png;
            QBuffer out(&png);
            out.open(QIODevice::WriteOnly);
            whole.copy(QRectF(whole.width() * l, whole.height() * u, whole.width() * (1 - l - x), whole.height() * (1 - u - y)).toRect()).save(&out, "PNG");
            name = m->addMedia(png);
        }
    }
    const Media *media = m->media(name);
    if (w <= 0 || h <= 0) {
        w = media && !media->size.isEmpty() ? media->size.width() * 0.75 : 100;
        h = media && !media->size.isEmpty() ? media->size.height() * 0.75 : 60;
    }
    QTextImageFormat i;
    i.merge(f);
    i.setObjectType(QTextFormat::ImageObject);
    i.setName(name);
    i.setWidth(qBound(1.0, w, 4000.0));
    i.setHeight(qBound(1.0, h, 4000.0));
    if (!alt.isEmpty())
        i.setProperty(QTextFormat::ImageAltText, alt);
    put(t, QString(QChar::ObjectReplacementCharacter), i);
}

void In::note(const QString &id, bool end, Text &t, const QTextCharFormat &f)
{
    if (!t.body)
        return;
    if (end)
        lose("notes at the end (they become notes under the page)");
    const Node *n = (end ? ends : notes).value(id);
    if (!n)
        return;
    const int to = m->addSub();
    QTextDocument *d = m->sub(to);
    d->setUndoRedoEnabled(false);
    Text in;
    in.c = QTextCursor(d);
    in.part = partOfType(end ? "endnotes" : "footnotes");
    in.rels = relsOf(zip, in.part);
    in.c.beginEditBlock();
    blocks(*n, in, 1);
    // The space between its number and it is put there by the page.
    QTextCursor c(d);
    while (d->characterAt(0) == u' ' || d->characterAt(0) == u'\t')
        c.deleteChar();
    in.c.endEditBlock();
    QTextCharFormat o = f;
    o.setVerticalAlignment(QTextCharFormat::AlignNormal);
    o.setObjectType(Prop::NoteObject);
    o.setProperty(Prop::Note, to);
    put(t, QString(QChar::ObjectReplacementCharacter), o);
}

int In::side(const QString &part)
{
    if (sides.contains(part))
        return sides.value(part);
    const Node n = treeOf(zip.file(part));
    const int id = m->addSub();
    sides[part] = id;
    QTextDocument *d = m->sub(id);
    d->setUndoRedoEnabled(false);
    Text in;
    in.c = QTextCursor(d);
    in.part = part;
    in.rels = relsOf(zip, part);
    in.c.beginEditBlock();
    blocks(n, in, 1);
    in.c.endEditBlock();
    return id;
}

void In::section(const Node &n, Text &t, int index)
{
    Section s = m->s.sections[index];
    if (const Node *p = n.kid("w:pgSz")) {
        const qreal w = pointsOf(p->at("w:w")), h = pointsOf(p->at("w:h"));
        if (w >= 60 && h >= 60)
            s.paper = QSizeF(w, h);
    }
    if (const Node *p = n.kid("w:pgMar")) {
        const auto one = [&](const char *k, qreal most) { return qBound(0.0, qAbs(pointsOf(p->at(k))), most); };
        const qreal gutter = one("w:gutter", 200);
        s.margins = QMarginsF(qMin(one("w:left", s.paper.width() * 0.8) + gutter, s.paper.width() * 0.8), one("w:top", s.paper.height() * 0.8), 0, 0);
        s.margins.setRight(one("w:right", s.paper.width() * 0.9 - s.margins.left()));
        s.margins.setBottom(one("w:bottom", s.paper.height() * 0.9 - s.margins.top()));
        s.headerAt = one("w:header", s.paper.height() / 2);
        s.footerAt = one("w:footer", s.paper.height() / 2);
    }
    for (const Node &k : n.kids) {
        const bool foot = k.name == QLatin1String("w:footerReference");
        if (!foot && k.name != QLatin1String("w:headerReference"))
            continue;
        const Rel r = t.rels.value(k.at("r:id"));
        if (r.outside || r.target.isEmpty() || !zip.has(r.target))
            continue;
        const QString kind = k.at("w:type");
        (foot ? s.footer : s.header)[kind == QLatin1String("first") ? 1 : kind == QLatin1String("even") ? 2 : 0] = side(r.target);
    }
    s.firstDiffers = onOf(n.kid("w:titlePg"));
    if (const Node *p = n.kid("w:pgNumType")) {
        if (p->has("w:start"))
            s.startAt = qBound(0, p->at("w:start").toInt(), 100000);
        if (p->has("w:fmt"))
            s.numbers = p->at("w:fmt").left(20);
    }
    s.flows = index > 0 && n.val("w:type") == QLatin1String("continuous");
    if (const Node *c = n.kid("w:cols"); c && (c->at("w:num").toInt() > 1 || c->kids.size() > 1))
        lose("columns (the text runs over the whole width)");
    if (n.kid("w:pgBorders"))
        lose("lines round the page");
    if (n.kid("w:lnNumType"))
        lose("numbers beside the lines");
    m->s.sections[index] = s;
}

void In::table(const Node &n, Text &t)
{
    if (t.tables >= DEEPEST_TABLE) {
        lose("tables deep inside other tables");
        return;
    }
    struct Cell { const Node *n; int col, span, merge; };       // merge: 0 none, 1 begins, 2 goes on
    struct Row { const Node *pr = nullptr; QVector<Cell> cells; };
    QVector<Row> rows;
    QVector<qreal> widths;
    if (const Node *g = n.kid("w:tblGrid"))
        for (const Node &k : g->kids)
            if (k.name == QLatin1String("w:gridCol") && widths.size() < 200)
                widths << qMax(0.0, pointsOf(k.at("w:w")));
    int cols = 0, cells = 0;
    const std::function<void(const Node &, int)> gather = [&](const Node &in, int depth) {
        for (const Node &k : in.kids) {
            if (k.name == QLatin1String("w:tr")) {
                Row r;
                r.pr = k.kid("w:trPr");
                int col = r.pr ? qBound(0, r.pr->val("w:gridBefore").toInt(), 60) : 0;
                const std::function<void(const Node &, int)> across = [&](const Node &tr, int d) {
                    for (const Node &c : tr.kids) {
                        if (c.name == QLatin1String("w:tc") && col < 200) {
                            const Node *p = c.kid("w:tcPr");
                            const int span = p ? qBound(1, p->val("w:gridSpan").toInt(), 200 - col) : 1;
                            const Node *v = p ? p->kid("w:vMerge") : nullptr;
                            r.cells << Cell{&c, col, span, !v ? 0 : v->at("w:val") == QLatin1String("restart") ? 1 : 2};
                            col += span;
                            ++cells;
                        } else if ((c.name == QLatin1String("w:sdt") || c.name == QLatin1String("w:sdtContent") || c.name == QLatin1String("w:customXml")) && d < 5) {
                            across(c, d + 1);
                        }
                    }
                };
                across(k, 0);
                cols = qMax(cols, col);
                if (!r.cells.isEmpty() && rows.size() < 50000)
                    rows << r;
            } else if ((k.name == QLatin1String("w:sdt") || k.name == QLatin1String("w:sdtContent") || k.name == QLatin1String("w:customXml")
                        || k.name == QLatin1String("w:ins")) && depth < 5) {
                gather(k, depth + 1);
            }
        }
    };
    gather(n, 0);
    if (rows.isEmpty() || cols < 1)
        return;
    if (qint64(rows.size()) * cols > MOST_CELLS) {
        lose("a table too large to show");
        return;
    }
    const Node *pr = n.kid("w:tblPr");
    QString style = pr ? pr->val("w:tblStyle") : QString();
    if (!tableStyles.contains(style))
        style = usualTable;
    const TableLook whole = partOf(style, QString());
    if (pr && !pr->val("w:tblStyle").isEmpty() && tableStyles.contains(style) && tableStyles[style].parts.size() > 1)
        lose("names of table styles (how they look stays)");
    if (pr && pr->kid("w:tblpPr"))
        lose("text flowing round tables");
    // Which of the special rows and columns it has.
    bool firstRow = true, lastRow = false, firstCol = true, lastCol = false, bands = true;
    if (const Node *k = pr ? pr->kid("w:tblLook") : nullptr) {
        const int v = k->at("w:val").toInt(nullptr, 16);
        const auto on = [&](const char *a, int bit) { return k->has(a) ? k->at(a) == QLatin1String("1") || k->at(a) == QLatin1String("true") : bool(v & bit); };
        firstRow = on("w:firstRow", 0x20), lastRow = on("w:lastRow", 0x40), firstCol = on("w:firstColumn", 0x80), lastCol = on("w:lastColumn", 0x100);
        bands = !on("w:noHBand", 0x200);
    }
    QHash<QString, QString> all = whole.lines;
    lines(pr ? pr->kid("w:tblBorders") : nullptr, &all);
    QMap<QString, qreal> pad{{"left", 5.4}, {"right", 5.4}, {"top", 0}, {"bottom", 0}};
    const auto pads = [&](QMap<QString, qreal> *to, const QMap<QString, qreal> &from) {
        for (auto it = from.cbegin(); it != from.cend(); ++it)
            (*to)[it.key() == QLatin1String("start") ? QStringLiteral("left") : it.key() == QLatin1String("end") ? QStringLiteral("right") : it.key()] = it.value();
    };
    const auto padsIn = [&](const Node *k) {
        QMap<QString, qreal> out;
        if (k)
            for (const Node &e : k->kids)
                out[e.name.mid(2)] = qMax(0.0, pointsOf(e.at("w:w"), 200));
        return out;
    };
    pads(&pad, whole.pad);
    pads(&pad, padsIn(pr ? pr->kid("w:tblCellMar") : nullptr));

    QTextBlockFormat hidden = m->blockOf(QStringLiteral("Normal"));
    if (!t.c.block().isValid())
        return;
    if (t.breakNext || t.sectionNext || t.fresh) {
        hidden.setProperty(Prop::Hidden, true);
        if (t.breakNext)
            hidden.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        if (t.sectionNext)
            hidden.setProperty(Prop::SectionStart, t.sectionNext);
        t.breakNext = false;
        t.sectionNext = 0;
        begin(t, hidden, m->lettersOf(QStringLiteral("Normal")));
    }
    QTextTableFormat f;
    f.setBorder(0);
    f.setCellSpacing(0);
    f.setCellPadding(0);
    const QString jc = pr ? pr->val("w:jc") : QString();
    f.setAlignment(jc == QLatin1String("center") ? Qt::AlignHCenter : jc == QLatin1String("right") || jc == QLatin1String("end") ? Qt::AlignRight : Qt::AlignLeft);
    qreal indent = pr && pr->kid("w:tblInd") ? pointsOf(pr->kid("w:tblInd")->at("w:w"), 1000) : 0;
    if (oldTables && !t.tables)
        indent -= pad.value(QStringLiteral("left"));
    if (f.alignment() == Qt::AlignLeft && indent != 0)
        f.setProperty(Prop::Indent, indent);
    // Widths: the grid's, unless the cells know better.
    widths.resize(cols);
    if (!std::any_of(widths.cbegin(), widths.cend(), [](qreal v) { return v > 0; }))
        for (const Row &r : std::as_const(rows))
            for (const Cell &c : r.cells)
                if (const Node *p = c.n->kid("w:tcPr"); p && p->kid("w:tcW") && c.span == 1 && p->kid("w:tcW")->at("w:type") == QLatin1String("dxa"))
                    widths[c.col] = qMax(widths[c.col], pointsOf(p->kid("w:tcW")->at("w:w")));
    qreal sum = 0;
    for (qreal w : std::as_const(widths))
        sum += w;
    const Node *tw = pr ? pr->kid("w:tblW") : nullptr;
    const bool share = (tw && tw->at("w:type") == QLatin1String("pct")) || sum <= 0;
    QVector<QTextLength> want;
    for (qreal w : std::as_const(widths))
        want << (share ? QTextLength(QTextLength::PercentageLength, sum > 0 ? qMax(0.5, w / sum * 100) : 100.0 / cols) : QTextLength(QTextLength::FixedLength, qMax(4.0, w)));
    qreal part = 100;
    if (share && tw && tw->at("w:type") == QLatin1String("pct")) {
        const QString v = tw->at("w:w");
        part = v.endsWith(u'%') ? v.chopped(1).toDouble() : v.toDouble() / 50;
        if (part < 5 || part > 200)
            part = 100;
    }
    f.setWidth(share ? QTextLength(QTextLength::PercentageLength, part) : QTextLength(QTextLength::FixedLength, sum));
    f.setColumnWidthConstraints(want);
    int heads = 0;
    while (heads < rows.size() - 1 && rows[heads].pr && onOf(rows[heads].pr->kid("w:tblHeader")))
        ++heads;
    f.setHeaderRowCount(heads);
    QTextTable *q = t.c.insertTable(int(rows.size()), cols, f);
    // Cells that hang together downwards.
    for (int r = 0; r < rows.size(); ++r)
        for (const Cell &c : std::as_const(rows[r].cells)) {
            if (c.merge == 2 && r > 0)
                continue;
            int down = 1;
            if (c.merge)
                for (int k = r + 1; k < rows.size(); ++k) {
                    const auto &nc = rows[k].cells;
                    if (!std::any_of(nc.cbegin(), nc.cend(), [&](const Cell &o) { return o.col == c.col && o.span == c.span && o.merge == 2; }))
                        break;
                    ++down;
                }
            if (down > 1 || c.span > 1)
                q->mergeCells(r, c.col, down, c.span);
        }
    const TableStyle ts = tableStyles.value(style);
    const TableLook lookFirst = partOf(style, QStringLiteral("firstRow")), lookLast = partOf(style, QStringLiteral("lastRow")),
        lookLeft = partOf(style, QStringLiteral("firstCol")), lookRight = partOf(style, QStringLiteral("lastCol")),
        lookOdd = partOf(style, QStringLiteral("band1Horz")), lookEven = partOf(style, QStringLiteral("band2Horz"));
    const TableLook around = t.cell;
    for (int r = 0; r < rows.size(); ++r) {
        qreal height = 0;
        bool still = false;
        if (const Node *p = rows[r].pr) {
            if (const Node *h = p->kid("w:trHeight"))
                height = qBound(0.0, pointsOf(h->at("w:val")), 1500.0) * (h->at("w:hRule") == QLatin1String("exact") ? -1 : 1);
            still = onOf(p->kid("w:cantSplit"));
            if (p->kid("w:ins") || p->kid("w:del"))
                lose("tracked changes of tables");
        }
        for (const Cell &c : std::as_const(rows[r].cells)) {
            QTextTableCell cell = q->cellAt(r, c.col);
            const bool covered = cell.row() != r || cell.column() != c.col;
            if (covered && c.merge == 2)
                continue;
            TableLook look = whole;
            QHash<QString, QString> edge = all;
            const int lastR = r + cell.rowSpan() - 1, lastC = c.col + c.span - 1;
            const auto lay = [&](const TableLook &o, bool rowwise) {
                look.para.merge(o.para);
                look.letters.merge(o.letters);
                if (o.fill.isValid())
                    look.fill = o.fill;
                for (auto it = o.lines.cbegin(); it != o.lines.cend(); ++it) {
                    // "Inside" is inside that row or column.
                    if (it.key() == QLatin1String("insideV") && rowwise) {
                        if (c.col > 0)
                            edge[QStringLiteral("own left")] = it.value();
                        if (lastC < cols - 1)
                            edge[QStringLiteral("own right")] = it.value();
                    } else if (it.key() == QLatin1String("insideH") && !rowwise) {
                        if (r > 0)
                            edge[QStringLiteral("own top")] = it.value();
                        if (lastR < rows.size() - 1)
                            edge[QStringLiteral("own bottom")] = it.value();
                    } else if (!it.key().startsWith(QLatin1String("inside"))) {
                        edge[QStringLiteral("own ") + it.key()] = it.value();
                    }
                }
            };
            const int band = (r - (firstRow ? 1 : 0)) / qMax(1, ts.band);
            if (bands && !(firstRow && r == 0))
                lay(band % 2 ? lookEven : lookOdd, true);
            if (firstCol && c.col == 0)
                lay(lookLeft, false);
            if (lastCol && lastC == cols - 1)
                lay(lookRight, false);
            if (firstRow && r == 0)
                lay(lookFirst, true);
            if (lastRow && r == rows.size() - 1)
                lay(lookLast, true);
            const Node *p = c.n->kid("w:tcPr");
            QHash<QString, QString> mine;
            lines(p ? p->kid("w:tcBorders") : nullptr, &mine);
            if (c.merge == 1 && lastR > r && lastR < rows.size())
                for (const Cell &o : std::as_const(rows[lastR].cells))
                    if (o.col == c.col && o.n->kid("w:tcPr")) {
                        QHash<QString, QString> low;
                        lines(o.n->kid("w:tcPr")->kid("w:tcBorders"), &low);
                        if (low.contains(QStringLiteral("bottom")))
                            mine[QStringLiteral("bottom")] = low.value(QStringLiteral("bottom"));
                    }
            const auto pick = [&](const char *side, bool outer, const char *inside) {
                const QString s = QLatin1String(side);
                QTextFormat h(QTextFormat::CharFormat);
                h.setProperty(Prop::BoxTop, mine.contains(s) ? mine.value(s) : edge.contains(QStringLiteral("own ") + s) ? edge.value(QStringLiteral("own ") + s)
                                          : edge.value(outer ? s : QLatin1String(inside)));
                return boxLine(h, Prop::BoxTop);
            };
            QTextTableCellFormat cf = cell.format().toTableCellFormat();
            const auto kindOf = [](const BoxLine &b) {
                return b.kind == QLatin1String("dotted") ? QTextFrameFormat::BorderStyle_Dotted : b.kind == QLatin1String("dashed") ? QTextFrameFormat::BorderStyle_Dashed
                     : b.kind == QLatin1String("double") ? QTextFrameFormat::BorderStyle_Double : QTextFrameFormat::BorderStyle_Solid;
            };
            const auto brush = [](const BoxLine &b) { return QBrush(b.color.isValid() ? b.color : QColor(Qt::black)); };
            if (const BoxLine b = pick("top", r == 0, "insideH"); b.on())
                cf.setTopBorder(b.width), cf.setTopBorderStyle(kindOf(b)), cf.setTopBorderBrush(brush(b));
            if (const BoxLine b = pick("bottom", lastR >= rows.size() - 1, "insideH"); b.on())
                cf.setBottomBorder(b.width), cf.setBottomBorderStyle(kindOf(b)), cf.setBottomBorderBrush(brush(b));
            if (const BoxLine b = pick("left", c.col == 0, "insideV"); b.on())
                cf.setLeftBorder(b.width), cf.setLeftBorderStyle(kindOf(b)), cf.setLeftBorderBrush(brush(b));
            if (const BoxLine b = pick("right", lastC >= cols - 1, "insideV"); b.on())
                cf.setRightBorder(b.width), cf.setRightBorderStyle(kindOf(b)), cf.setRightBorderBrush(brush(b));
            if (const Node *s = p ? p->kid("w:shd") : nullptr)
                look.fill = colourOf(s->at("w:fill"));
            if (look.fill.isValid())
                cf.setBackground(look.fill);
            QMap<QString, qreal> in = pad;
            pads(&in, padsIn(p ? p->kid("w:tcMar") : nullptr));
            cf.setLeftPadding(in["left"]), cf.setRightPadding(in["right"]), cf.setTopPadding(in["top"]), cf.setBottomPadding(in["bottom"]);
            const QString va = p ? p->val("w:vAlign") : QString();
            if (va == QLatin1String("center") || va == QLatin1String("bottom"))
                cf.setVerticalAlignment(va == QLatin1String("center") ? QTextCharFormat::AlignMiddle : QTextCharFormat::AlignBottom);
            if (height != 0)
                cf.setProperty(Prop::RowHeight, height);
            if (still)
                cf.setProperty(Prop::RowWhole, true);
            if (p && p->kid("w:textDirection"))
                lose("text that stands upright in tables");
            cell.setFormat(cf);
            t.c = cell.firstCursorPosition();
            t.fresh = true;
            t.cell = look;
            ++t.tables;
            blocks(*c.n, t, 1);
            --t.tables;
            t.breakNext = false;
        }
    }
    t.cell = around;
    t.c = q->lastCursorPosition();
    t.c.movePosition(QTextCursor::NextBlock);
    t.fresh = true;
    // Were nothing to come after it, this is a plain empty paragraph.
    t.c.setBlockFormat(m->blockOf(QStringLiteral("Normal")));
    PaperModel::setMark(t.c, m->lettersOf(QStringLiteral("Normal")));
}

void In::remarks()
{
    const Node n = treeOf(zip.file(partOfType("comments")));
    for (const Node &k : n.kids) {
        if (k.name != QLatin1String("w:comment") || m->s.remarks.size() > 20000)
            continue;
        QStringList text;
        const std::function<void(const Node &, int)> gather = [&](const Node &x, int left) {
            if (x.name == QLatin1String("w:p"))
                text << QString();
            else if (x.name == QLatin1String("w:t") && !text.isEmpty())
                text.last() += x.text;
            for (const Node &y : x.kids)
                if (left > 0)
                    gather(y, left - 1);
        };
        gather(k, 40);
        m->s.remarks.insert(k.at("w:id").toInt(), {k.at("w:author").left(100), text.join(u'\n').left(20000), QDateTime::fromString(k.at("w:date"), Qt::ISODate)});
    }
    for (const Rel &r : std::as_const(mainRels))
        if (r.type == QLatin1String("commentsExtended") && zip.file(r.target).contains("paraIdParent"))
            lose("which comment answers which");
}

QString In::open(const QString &path)
{
    if (const QString no = zip.open(path); !no.isEmpty())
        return no;
    main = QStringLiteral("word/document.xml");
    for (const Rel &r : relsOf(zip, QString()))
        if (r.type == QLatin1String("officeDocument") && !r.outside)
            main = r.target;
    const QByteArray body = zip.file(main);
    if (body.isEmpty())
        return QStringLiteral("There is no document in it that can be read");
    mainRels = relsOf(zip, main);
    if (zip.has(joinPart(main, QStringLiteral("vbaProject.bin"))))
        lose("macros (none is ever run)");
    if (const QString p = partOfType("theme"); !p.isEmpty())
        theme(p);
    {
        const Node st = treeOf(zip.file(partOfType("styles")));
        styles(st);
        const Node nu = treeOf(zip.file(partOfType("numbering")));
        numbering(nu);
    }
    for (auto it = styleLists.cbegin(); it != styleLists.cend(); ++it)
        if (ParaStyle *s = m->style(it.key()); s && lists.contains(it->first)) {
            const int l = lists.value(it->first);
            s->block.setProperty(Prop::List, l);
            s->block.setProperty(Prop::Level, it->second);
            const ListLevel &v = m->s.lists[l].levels[it->second];
            if (!chainBlock.value(s->id).hasProperty(QTextFormat::BlockLeftMargin) && (v.left != 0 || v.hang != 0)) {
                s->block.setLeftMargin(v.left);
                s->block.setTextIndent(-v.hang);
            }
        }
    const Node set = treeOf(zip.file(partOfType("settings")));
    m->s.evenDiffers = onOf(set.kid("w:evenAndOddHeaders"));
    m->s.adds = onOf(set.deep("w:doNotUseHTMLParagraphAutoSpacing", 2));
    if (const Node *c = set.kid("w:compat"))
        for (const Node &k : c->kids)
            if (k.at("w:name") == QLatin1String("compatibilityMode"))
                oldTables = k.at("w:val").toInt() < 15;
    if (set.kid("w:documentProtection"))
        lose("the lock against changes");
    notesTree = treeOf(zip.file(partOfType("footnotes")));
    for (const Node &k : notesTree.kids)
        notes.insert(k.at("w:id"), &k);
    endsTree = treeOf(zip.file(partOfType("endnotes")));
    for (const Node &k : endsTree.kids)
        ends.insert(k.at("w:id"), &k);
    remarks();
    const Node core = treeOf(zip.file(QStringLiteral("docProps/core.xml")));
    for (const Node &k : core.kids) {
        const QString n = k.name.section(u':', -1);
        if (n == QLatin1String("title"))
            m->s.title = k.text.left(500);
        else if (n == QLatin1String("creator"))
            m->s.author = k.text.left(200);
        else if (n == QLatin1String("subject"))
            m->s.subject = k.text.left(500);
    }

    Text t;
    t.c = QTextCursor(m->doc());
    t.part = main;
    t.rels = mainRels;
    t.body = true;
    t.c.beginEditBlock();
    t.c.setBlockFormat(m->blockOf(QStringLiteral("Normal")));
    PaperModel::setMark(t.c, m->lettersOf(QStringLiteral("Normal")));
    QXmlStreamReader x(body);
    QHash<QString, QString> names;
    bool in = false;
    while (!x.atEnd()) {
        const auto k = x.readNext();
        if (k == QXmlStreamReader::DTD) {
            t.c.endEditBlock();
            return QStringLiteral("The file is not made as it should be");
        }
        if (k != QXmlStreamReader::StartElement)
            continue;
        if (!in) {
            in = x.name() == QLatin1String("body");
            continue;
        }
        Node n;
        grow(x, &n, DEEPEST, &names);
        if (n.name == QLatin1String("w:sectPr")) {
            section(n, t, int(m->s.sections.size()) - 1);
        } else {
            block(n, t, 0);
        }
    }
    t.c.endEditBlock();
    if (x.hasError() || !in) {
        if (letters == 0)
            return QStringLiteral("The file is damaged");
        lose("everything after a damaged place");
    }
    // A section that nobody begins, because the text ended with the one before.
    if (t.sectionNext) {
        QTextCursor c(m->doc());
        c.movePosition(QTextCursor::End);
        QTextBlockFormat b = m->blockOf(QStringLiteral("Normal"));
        b.setProperty(Prop::SectionStart, t.sectionNext);
        c.insertBlock(b, m->lettersOf(QStringLiteral("Normal")));
    }
    for (auto it = m->s.remarks.begin(); it != m->s.remarks.end();)
        if (!remarked.contains(it.key())) {
            lose("comments that belong to no words");
            it = m->s.remarks.erase(it);
        } else {
            ++it;
        }
    return {};
}

// ── writing ────────────────────────────────────────────────────

QString esc(QStringView s)
{
    QString out;
    out.reserve(s.size() + 8);
    for (QChar c : s) {
        if (c == u'&')
            out += QLatin1String("&amp;");
        else if (c == u'<')
            out += QLatin1String("&lt;");
        else if (c == u'>')
            out += QLatin1String("&gt;");
        else if (c == u'"')
            out += QLatin1String("&quot;");
        else if (c.unicode() >= 32 && c.unicode() < 0xfffe && !(c.unicode() >= 0xfdd0 && c.unicode() <= 0xfdef))
            out += c;
    }
    return out;
}
QString tw(qreal points) { return QString::number(qRound(points * 20)); }

const char HEAD[] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
const char SPACES[] = " xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\""
                      " xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\""
                      " xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\""
                      " xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\""
                      " xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"";

class Out
{
public:
    explicit Out(PaperModel *model) : m(model) {}
    QByteArray make();

private:
    struct Part {                               // one that has relations of its own
        QString xml;
        QStringList rels;
        QHash<QString, QString> have;
        QString rel(const QString &type, const QString &target, bool outside)
        {
            const QString key = type + u' ' + target;
            if (!have.contains(key)) {
                have[key] = QStringLiteral("rId%1").arg(rels.size() + 1);
                rels << QStringLiteral("<Relationship Id=\"%1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/%2\" Target=\"%3\"%4/>")
                            .arg(have[key], type, esc(target), outside ? QStringLiteral(" TargetMode=\"External\"") : QString());
            }
            return have[key];
        }
        QByteArray relations() const
        {
            return (QLatin1String(HEAD) + QStringLiteral("<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">") + rels.join(QString()) + QStringLiteral("</Relationships>")).toUtf8();
        }
    };
    QString rPr(const QTextCharFormat &f, const QTextCharFormat &base, bool style = false) const;
    QString pPr(const QTextBlockFormat &f, const QTextBlockFormat &base, bool style = false) const;
    void frame(QTextFrame::iterator it, Part &p, bool body, bool cell);
    void para(const QTextBlock &b, Part &p, bool body, bool note);
    void table(QTextTable *t, Part &p, bool body);
    QString sectPr(int index, Part &p);
    QString picture(const QTextCharFormat &f, Part &p);
    QByteArray styles() const;
    QByteArray numbering() const;
    int side(int sub, bool foot, Part &p, QString *rel);

    PaperModel *m;
    QList<Zip::Part> files;
    QHash<QString, QString> types;              // parts that are not told by their ending
    QHash<QString, QString> media;
    QMap<int, int> notes;                       // number by sub
    QHash<int, QString> sides;
    QHash<int, QPair<int, int>> spans;          // of remarks
    int section_ = 0, drawings = 0, marks = 0, revisions = 0, fieldOpen = 0;
    bool tocOpen = false, ownNote = false;
};

QString Out::rPr(const QTextCharFormat &f, const QTextCharFormat &base, bool style) const
{
    // In the order the standard wants them.
    QString o;
    const auto differs = [&](int p) { return f.property(p) != base.property(p); };
    if (differs(QTextFormat::FontFamilies)) {
        const QString n = esc(f.fontFamilies().toStringList().value(0));
        if (!n.isEmpty())
            o += QStringLiteral("<w:rFonts w:ascii=\"%1\" w:hAnsi=\"%1\" w:eastAsia=\"%1\" w:cs=\"%1\"/>").arg(n);
    }
    const bool heavy = f.fontWeight() >= QFont::DemiBold;
    if (heavy != (base.fontWeight() >= QFont::DemiBold))
        o += heavy ? QStringLiteral("<w:b/><w:bCs/>") : QStringLiteral("<w:b w:val=\"0\"/><w:bCs w:val=\"0\"/>");
    if (f.fontItalic() != base.fontItalic())
        o += f.fontItalic() ? QStringLiteral("<w:i/><w:iCs/>") : QStringLiteral("<w:i w:val=\"0\"/><w:iCs w:val=\"0\"/>");
    if (f.fontCapitalization() != base.fontCapitalization())
        o += f.fontCapitalization() == QFont::AllUppercase ? QStringLiteral("<w:caps/>") : f.fontCapitalization() == QFont::SmallCaps ? QStringLiteral("<w:smallCaps/>")
           : QStringLiteral("<w:caps w:val=\"0\"/><w:smallCaps w:val=\"0\"/>");
    if (f.fontStrikeOut() != base.fontStrikeOut())
        o += f.fontStrikeOut() ? QStringLiteral("<w:strike/>") : QStringLiteral("<w:strike w:val=\"0\"/>");
    const auto ink = [](const QTextCharFormat &c) { return c.hasProperty(QTextFormat::ForegroundBrush) ? c.foreground().color().name().mid(1).toUpper() : QStringLiteral("auto"); };
    if (ink(f) != ink(base))
        o += QStringLiteral("<w:color w:val=\"%1\"/>").arg(ink(f));
    if (f.fontLetterSpacing() != base.fontLetterSpacing() && f.fontLetterSpacingType() == QFont::AbsoluteSpacing)
        o += QStringLiteral("<w:spacing w:val=\"%1\"/>").arg(tw(f.fontLetterSpacing()));
    if (differs(QTextFormat::FontPointSize) && f.fontPointSize() > 0)
        o += QStringLiteral("<w:sz w:val=\"%1\"/><w:szCs w:val=\"%1\"/>").arg(qRound(f.fontPointSize() * 2));
    const auto back = [](const QTextCharFormat &c) { return c.hasProperty(QTextFormat::BackgroundBrush) ? c.background().color().name() : QString(); };
    const QString now = back(f);
    QString named, fill;
    if (now != back(base)) {
        for (const auto &h : HIGHLIGHTS)
            if (h.second == now)
                named = h.first;
        if (named.isEmpty())
            fill = now.isEmpty() ? QStringLiteral("auto") : now.mid(1).toUpper();
    }
    if (!named.isEmpty())
        o += QStringLiteral("<w:highlight w:val=\"%1\"/>").arg(named);
    const auto line = [](const QTextCharFormat &c) { return c.underlineStyle() != QTextCharFormat::NoUnderline ? int(c.underlineStyle()) : c.fontUnderline() ? 1 : 0; };
    if (line(f) != line(base))
        o += QStringLiteral("<w:u w:val=\"%1\"/>").arg(QLatin1String(line(f) == 0 ? "none" : line(f) == QTextCharFormat::DotLine ? "dotted" : line(f) == QTextCharFormat::DashUnderline ? "dash"
                                                                  : line(f) == QTextCharFormat::WaveUnderline ? "wave" : "single"));
    if (!fill.isEmpty())
        o += QStringLiteral("<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%1\"/>").arg(fill);
    if (f.verticalAlignment() != base.verticalAlignment())
        o += QStringLiteral("<w:vertAlign w:val=\"%1\"/>").arg(QLatin1String(f.verticalAlignment() == QTextCharFormat::AlignSuperScript ? "superscript"
                                                                           : f.verticalAlignment() == QTextCharFormat::AlignSubScript ? "subscript" : "baseline"));
    Q_UNUSED(style)
    return o.isEmpty() ? QString() : QStringLiteral("<w:rPr>") + o + QStringLiteral("</w:rPr>");
}

QString lineOf(const char *name, const QTextFormat &f, int prop, const QTextFormat &base)
{
    const QString now = f.stringProperty(prop);
    if (now == base.stringProperty(prop))
        return {};
    const BoxLine b = boxLine(f, prop);
    if (!b.on())
        return QStringLiteral("<w:%1 w:val=\"nil\"/>").arg(QLatin1String(name));
    return QStringLiteral("<w:%1 w:val=\"%2\" w:sz=\"%3\" w:space=\"%4\" w:color=\"%5\"/>").arg(QLatin1String(name), b.kind.isEmpty() ? QStringLiteral("single") : esc(b.kind))
        .arg(qBound(2, qRound(b.width * 8), 96)).arg(qBound(0, qRound(b.space), 31)).arg(b.color.isValid() ? b.color.name().mid(1).toUpper() : QStringLiteral("auto"));
}

/** The inside of w:pPr, but for its w:rPr and w:sectPr. */
QString Out::pPr(const QTextBlockFormat &f, const QTextBlockFormat &base, bool style) const
{
    QString o;
    const auto on = [&](const char *name, bool now, bool was) {
        if (now != was)
            o += QStringLiteral("<w:%1%2/>").arg(QLatin1String(name), now ? QString() : QStringLiteral(" w:val=\"0\""));
    };
    on("keepNext", f.boolProperty(Prop::KeepNext), base.boolProperty(Prop::KeepNext));
    on("keepLines", f.boolProperty(Prop::KeepLines), base.boolProperty(Prop::KeepLines));
    on("pageBreakBefore", f.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore, base.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore);
    on("widowControl", !f.boolProperty(Prop::Loose), !base.boolProperty(Prop::Loose));
    if (f.intProperty(Prop::List) != base.intProperty(Prop::List) || f.intProperty(Prop::Level) != base.intProperty(Prop::Level))
        o += QStringLiteral("<w:numPr><w:ilvl w:val=\"%1\"/><w:numId w:val=\"%2\"/></w:numPr>").arg(qBound(0, f.intProperty(Prop::Level), 8)).arg(f.intProperty(Prop::List));
    // Between this one and what is around it, a line and a fill.
    const QString box = lineOf("top", f, Prop::BoxTop, base) + lineOf("left", f, Prop::BoxLeft, base) + lineOf("bottom", f, Prop::BoxBottom, base) + lineOf("right", f, Prop::BoxRight, base);
    if (!box.isEmpty())
        o += QStringLiteral("<w:pBdr>") + box + QStringLiteral("</w:pBdr>");
    const auto fill = [](const QTextBlockFormat &b) { return b.background().style() == Qt::NoBrush ? QStringLiteral("auto") : b.background().color().name().mid(1).toUpper(); };
    if (fill(f) != fill(base))
        o += QStringLiteral("<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%1\"/>").arg(fill(f));
    if (f.property(QTextFormat::TabPositions) != base.property(QTextFormat::TabPositions)) {
        QString t;
        const auto now = f.tabPositions(), was = base.tabPositions();
        for (const auto &x : was)
            if (std::none_of(now.cbegin(), now.cend(), [&](const auto &y) { return qAbs(x.position - y.position) < 0.3; }))
                t += QStringLiteral("<w:tab w:val=\"clear\" w:pos=\"%1\"/>").arg(tw(x.position));
        for (const auto &x : now)
            t += QStringLiteral("<w:tab w:val=\"%1\"%2 w:pos=\"%3\"/>").arg(QLatin1String(x.type == QTextOption::RightTab ? "right" : x.type == QTextOption::CenterTab ? "center" : x.type == QTextOption::DelimiterTab ? "decimal" : "left"),
                     x.delimiter == u'.' ? QStringLiteral(" w:leader=\"dot\"") : x.delimiter == u'-' ? QStringLiteral(" w:leader=\"hyphen\"") : x.delimiter == u'_' ? QStringLiteral(" w:leader=\"underscore\"") : QString(), tw(x.position));
        if (!t.isEmpty())
            o += QStringLiteral("<w:tabs>") + t + QStringLiteral("</w:tabs>");
    }
    on("bidi", f.layoutDirection() == Qt::RightToLeft, base.layoutDirection() == Qt::RightToLeft);
    QString s;
    if (f.topMargin() != base.topMargin())
        s += QStringLiteral(" w:before=\"%1\"").arg(tw(f.topMargin()));
    if (f.bottomMargin() != base.bottomMargin())
        s += QStringLiteral(" w:after=\"%1\"").arg(tw(f.bottomMargin()));
    if (f.lineHeight() != base.lineHeight() || f.lineHeightType() != base.lineHeightType()) {
        if (f.lineHeightType() == QTextBlockFormat::FixedHeight || f.lineHeightType() == QTextBlockFormat::MinimumHeight)
            s += QStringLiteral(" w:line=\"%1\" w:lineRule=\"%2\"").arg(tw(f.lineHeight()), QLatin1String(f.lineHeightType() == QTextBlockFormat::FixedHeight ? "exact" : "atLeast"));
        else
            s += QStringLiteral(" w:line=\"%1\" w:lineRule=\"auto\"").arg(qRound((f.lineHeight() > 0 ? f.lineHeight() : 100) * 2.4));
    }
    if (!s.isEmpty())
        o += QStringLiteral("<w:spacing") + s + QStringLiteral("/>");
    // Being in a list moves it too, so then it is always said.
    const bool list = f.intProperty(Prop::List) > 0 && f.intProperty(Prop::List) != base.intProperty(Prop::List);
    if (list || f.leftMargin() != base.leftMargin() || f.rightMargin() != base.rightMargin() || f.textIndent() != base.textIndent() || (style && f.intProperty(Prop::List) > 0))
        o += QStringLiteral("<w:ind w:left=\"%1\" w:right=\"%2\" w:%3=\"%4\"/>").arg(tw(f.leftMargin()), tw(f.rightMargin()), QLatin1String(f.textIndent() < 0 ? "hanging" : "firstLine"), tw(qAbs(f.textIndent())));
    on("contextualSpacing", f.boolProperty(Prop::Snug), base.boolProperty(Prop::Snug));
    const auto side = [](const QTextBlockFormat &b) { return b.alignment() & Qt::AlignHCenter ? "center" : b.alignment() & Qt::AlignRight ? "right" : b.alignment() & Qt::AlignJustify ? "both" : "left"; };
    if (qstrcmp(side(f), side(base)))
        o += QStringLiteral("<w:jc w:val=\"%1\"/>").arg(QLatin1String(side(f)));
    return o;
}

QString Out::picture(const QTextCharFormat &f, Part &p)
{
    const QString name = f.toImageFormat().name();
    const Media *pic = m->media(name);
    if (!pic)
        return {};
    if (!media.contains(name)) {
        QByteArray bytes = pic->bytes;
        QString to = name;
        if (name.endsWith(QLatin1String(".webp"), Qt::CaseInsensitive)) {      // not everybody reads those
            QByteArray png;
            QBuffer b(&png);
            b.open(QIODevice::WriteOnly);
            m->picture(name).save(&b, "PNG");
            bytes = png;
            to = name.chopped(5) + QStringLiteral("_w.png");
        }
        media[name] = QStringLiteral("media/") + to;
        files << Zip::Part{QStringLiteral("word/media/") + to, bytes};
    }
    const QString rel = p.rel(QStringLiteral("image"), media[name], false);
    const qint64 cx = qRound64(f.toImageFormat().width() * 12700), cy = qRound64(f.toImageFormat().height() * 12700);
    ++drawings;
    return QStringLiteral("<w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\"><wp:extent cx=\"%1\" cy=\"%2\"/><wp:docPr id=\"%3\" name=\"Picture %3\" descr=\"%4\"/>"
                          "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:pic><pic:nvPicPr><pic:cNvPr id=\"%3\" name=\"Picture %3\"/><pic:cNvPicPr/></pic:nvPicPr>"
                          "<pic:blipFill><a:blip r:embed=\"%5\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill><pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"%1\" cy=\"%2\"/></a:xfrm>"
                          "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing>")
        .arg(cx).arg(cy).arg(drawings).arg(esc(f.stringProperty(QTextFormat::ImageAltText)), rel);
}

/** What a run holds: letters, and what stands for something else. */
QString textOf(QStringView s, bool gone)
{
    QString o, now;
    const QString tag = gone ? QStringLiteral("w:delText") : QStringLiteral("w:t");
    const auto flush = [&] {
        if (!now.isEmpty())
            o += u'<' + tag + QStringLiteral(" xml:space=\"preserve\">") + esc(now) + QStringLiteral("</") + tag + u'>';
        now.clear();
    };
    for (QChar c : s) {
        const char *as = c == u'\t' ? "<w:tab/>" : c == QChar::LineSeparator || c == u'\n' ? "<w:br/>" : c == QChar(0x2011) ? "<w:noBreakHyphen/>" : c == QChar(0xad) ? "<w:softHyphen/>" : nullptr;
        if (as)
            flush(), o += QLatin1String(as);
        else if (c != QChar::ObjectReplacementCharacter)
            now += c;
    }
    flush();
    return o;
}

void Out::para(const QTextBlock &b, Part &p, bool body, bool note)
{
    const QTextBlockFormat f = b.blockFormat();
    const QString id = PaperModel::styleOf(b);
    const QTextCharFormat base = m->lettersOf(id);
    QString o = QStringLiteral("<w:p>"), pr;
    if (id != QLatin1String("Normal") && m->style(id))
        pr += QStringLiteral("<w:pStyle w:val=\"%1\"/>").arg(esc(id));
    pr += pPr(f, m->blockOf(id));
    if (const QString r = rPr(PaperModel::markOf(b), base); b.length() == 1 && !r.isEmpty())
        pr += r;
    // The section that ends here is said here.
    if (body) {
        QTextBlock n = b.next();
        const int next = n.isValid() ? n.blockFormat().intProperty(Prop::SectionStart) : 0;
        if (next > 0 && next < m->s.sections.size()) {
            pr += sectPr(section_, p);
            section_ = next;
        }
    }
    if (!pr.isEmpty())
        o += QStringLiteral("<w:pPr>") + pr + QStringLiteral("</w:pPr>");
    const bool toc = f.boolProperty(Prop::Toc);
    if (toc && !tocOpen) {
        o += QStringLiteral("<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> TOC \\o \"1-3\" \\h \\z \\u </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r>");
        tocOpen = true;
    }
    QVector<int> named;
    for (const QString &k : f.property(Prop::Marks).toStringList()) {
        o += QStringLiteral("<w:bookmarkStart w:id=\"%1\" w:name=\"%2\"/>").arg(++marks).arg(esc(k));
        named << marks;
    }
    if (note)
        o += QStringLiteral("<w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr><w:footnoteRef/></w:r><w:r><w:t xml:space=\"preserve\"> </w:t></w:r>");
    QString link;
    int field = 0;
    const auto endField = [&] {
        if (field)
            o += QStringLiteral("<w:r><w:fldChar w:fldCharType=\"end\"/></w:r>");
        field = 0;
    };
    const auto endLink = [&] {
        if (!link.isEmpty())
            o += QStringLiteral("</w:hyperlink>");
        link.clear();
    };
    const QString all = b.text();
    eachRun(b, [&](int at, int n, const QTextCharFormat &c) {
        const QString href = c.isAnchor() ? c.anchorHref() : QString();
        const int in = c.objectType() == QTextFormat::NoObject ? c.intProperty(Prop::FieldId) : 0;
        if (in != field)
            endField();
        if (href != link) {
            endLink();
            if (href.startsWith(u'#'))
                o += QStringLiteral("<w:hyperlink w:anchor=\"%1\" w:history=\"1\">").arg(esc(href.mid(1)));
            else if (!href.isEmpty())
                o += QStringLiteral("<w:hyperlink r:id=\"%1\" w:history=\"1\">").arg(p.rel(QStringLiteral("hyperlink"), href, true));
            link = href;
        }
        const int about = body && c.hasProperty(Prop::Comment) ? c.intProperty(Prop::Comment) : -1;
        if (about >= 0 && m->s.remarks.contains(about) && spans.value(about).first == at)
            o += QStringLiteral("<w:commentRangeStart w:id=\"%1\"/>").arg(about);
        if (in && in != field)
            o += QStringLiteral("<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r><w:r><w:instrText xml:space=\"preserve\"> %1 </w:instrText></w:r><w:r><w:fldChar w:fldCharType=\"separate\"/></w:r>").arg(esc(c.stringProperty(Prop::Field)));
        field = in;
        const bool added = c.hasProperty(Prop::Added), gone = c.hasProperty(Prop::Removed);
        for (const auto &w : {qMakePair(added, int(Prop::Added)), qMakePair(gone, int(Prop::Removed))})
            if (w.first) {
                const Change k = m->s.changes.value(c.intProperty(w.second));
                o += QStringLiteral("<w:%1 w:id=\"%2\" w:author=\"%3\"%4>").arg(QLatin1String(w.second == Prop::Added ? "ins" : "del")).arg(100000 + ++revisions).arg(esc(k.author),
                     k.when.isValid() ? QStringLiteral(" w:date=\"%1\"").arg(k.when.toUTC().toString(Qt::ISODate)) : QString());
            }
        const QString r = rPr(c, base);
        for (int i = 0; i < n;) {
            const QChar x = all[at - b.position() + i];
            if (x == QChar::ObjectReplacementCharacter) {
                if (c.objectType() == Prop::NoteObject && body) {
                    if (const int sub = c.intProperty(Prop::Note); m->sub(sub)) {
                        const int num = notes.contains(sub) ? notes[sub] : int(notes.size()) + 1;
                        notes[sub] = num;
                        o += QStringLiteral("<w:r><w:rPr><w:vertAlign w:val=\"superscript\"/></w:rPr><w:footnoteReference w:id=\"%1\"/></w:r>").arg(num + 1);
                    }
                } else if (c.objectType() == Prop::FieldObject) {
                    o += QStringLiteral("<w:r>%1<w:fldChar w:fldCharType=\"begin\"/></w:r><w:r>%1<w:instrText xml:space=\"preserve\"> %2 </w:instrText></w:r><w:r>%1<w:fldChar w:fldCharType=\"separate\"/></w:r>"
                                        "<w:r>%1<w:t>1</w:t></w:r><w:r>%1<w:fldChar w:fldCharType=\"end\"/></w:r>").arg(r, esc(c.stringProperty(Prop::Field)));
                } else if (c.isImageFormat()) {
                    if (const QString d = picture(c, p); !d.isEmpty())
                        o += QStringLiteral("<w:r>") + d + QStringLiteral("</w:r>");
                }
                ++i;
                continue;
            }
            int e = i;
            while (e < n && all[at - b.position() + e] != QChar::ObjectReplacementCharacter)
                ++e;
            o += QStringLiteral("<w:r>") + r + textOf(QStringView(all).mid(at - b.position() + i, e - i), gone) + QStringLiteral("</w:r>");
            i = e;
        }
        if (gone)
            o += QStringLiteral("</w:del>");
        if (added)
            o += QStringLiteral("</w:ins>");
        if (about >= 0 && m->s.remarks.contains(about) && spans.value(about).second == at + n)
            o += QStringLiteral("<w:commentRangeEnd w:id=\"%1\"/><w:r><w:commentReference w:id=\"%1\"/></w:r>").arg(about);
    });
    endField();
    endLink();
    for (int i : std::as_const(named))
        o += QStringLiteral("<w:bookmarkEnd w:id=\"%1\"/>").arg(i);
    if (tocOpen && !b.next().blockFormat().boolProperty(Prop::Toc)) {
        o += QStringLiteral("<w:r><w:fldChar w:fldCharType=\"end\"/></w:r>");
        tocOpen = false;
    }
    p.xml += o + QStringLiteral("</w:p>");
}

void Out::table(QTextTable *t, Part &p, bool body)
{
    const TableBox *tb = PaperModel::layoutOf(t->document())->tableBox(t);
    const QTextTableFormat f = t->format();
    const int rows = t->rows(), cols = t->columns();
    QVector<int> w;
    for (int i = 0; i < cols; ++i)
        w << (tb && tb->cols.size() > cols ? qMax(20, qRound(tb->cols[i + 1] - tb->cols[i])) : 1000);
    const auto padOf = [&](const QTextTableCellFormat &c, int prop) { return c.hasProperty(prop) ? c.doubleProperty(prop) : f.cellPadding(); };
    const auto pads = [&](const QTextTableCellFormat &c, const char *tag) {
        return QStringLiteral("<w:%1><w:top w:w=\"%2\" w:type=\"dxa\"/><w:left w:w=\"%3\" w:type=\"dxa\"/><w:bottom w:w=\"%4\" w:type=\"dxa\"/><w:right w:w=\"%5\" w:type=\"dxa\"/></w:%1>")
            .arg(QLatin1String(tag), tw(padOf(c, QTextFormat::TableCellTopPadding)), tw(padOf(c, QTextFormat::TableCellLeftPadding)), tw(padOf(c, QTextFormat::TableCellBottomPadding)), tw(padOf(c, QTextFormat::TableCellRightPadding)));
    };
    const QString usual = pads(t->cellAt(0, 0).format().toTableCellFormat(), "tblCellMar");
    QString o = QStringLiteral("<w:tbl><w:tblPr>");
    if (f.width().type() == QTextLength::PercentageLength)
        o += QStringLiteral("<w:tblW w:w=\"%1\" w:type=\"pct\"/>").arg(qRound(f.width().rawValue() * 50));
    else
        o += QStringLiteral("<w:tblW w:w=\"%1\" w:type=\"dxa\"/>").arg(std::accumulate(w.cbegin(), w.cend(), 0));
    if (f.alignment() & (Qt::AlignHCenter | Qt::AlignRight))
        o += QStringLiteral("<w:jc w:val=\"%1\"/>").arg(QLatin1String(f.alignment() & Qt::AlignHCenter ? "center" : "right"));
    if (f.doubleProperty(Prop::Indent) != 0)
        o += QStringLiteral("<w:tblInd w:w=\"%1\" w:type=\"dxa\"/>").arg(tw(f.doubleProperty(Prop::Indent)));
    o += QStringLiteral("<w:tblLayout w:type=\"fixed\"/>") + usual + QStringLiteral("<w:tblLook w:val=\"0000\"/></w:tblPr><w:tblGrid>");
    for (int x : std::as_const(w))
        o += QStringLiteral("<w:gridCol w:w=\"%1\"/>").arg(x);
    p.xml += o + QStringLiteral("</w:tblGrid>");
    for (int r = 0; r < rows; ++r) {
        const QTextTableCellFormat first = t->cellAt(r, 0).format().toTableCellFormat();
        o = QStringLiteral("<w:tr>");
        QString pr;
        if (first.boolProperty(Prop::RowWhole))
            pr += QStringLiteral("<w:cantSplit/>");
        if (const qreal h = first.doubleProperty(Prop::RowHeight); h != 0)
            pr += QStringLiteral("<w:trHeight w:val=\"%1\" w:hRule=\"%2\"/>").arg(tw(qAbs(h)), QLatin1String(h < 0 ? "exact" : "atLeast"));
        if (r < f.headerRowCount())
            pr += QStringLiteral("<w:tblHeader/>");
        if (!pr.isEmpty())
            o += QStringLiteral("<w:trPr>") + pr + QStringLiteral("</w:trPr>");
        p.xml += o;
        for (int c = 0; c < cols;) {
            const QTextTableCell cell = t->cellAt(r, c);
            const int span = qMax(1, cell.columnSpan());
            const QTextTableCellFormat cf = cell.format().toTableCellFormat();
            o = QStringLiteral("<w:tc><w:tcPr><w:tcW w:w=\"%1\" w:type=\"dxa\"/>").arg(std::accumulate(w.cbegin() + c, w.cbegin() + qMin(cols, c + span), 0));
            if (span > 1)
                o += QStringLiteral("<w:gridSpan w:val=\"%1\"/>").arg(span);
            if (cell.rowSpan() > 1)
                o += cell.row() == r ? QStringLiteral("<w:vMerge w:val=\"restart\"/>") : QStringLiteral("<w:vMerge/>");
            const auto edge = [&](const char *name, qreal width, const QBrush &brush, QTextFrameFormat::BorderStyle kind) {
                if (width <= 0)
                    return QStringLiteral("<w:%1 w:val=\"nil\"/>").arg(QLatin1String(name));
                return QStringLiteral("<w:%1 w:val=\"%2\" w:sz=\"%3\" w:space=\"0\" w:color=\"%4\"/>").arg(QLatin1String(name),
                        QLatin1String(kind == QTextFrameFormat::BorderStyle_Dotted ? "dotted" : kind == QTextFrameFormat::BorderStyle_Dashed ? "dashed" : kind == QTextFrameFormat::BorderStyle_Double ? "double" : "single"))
                    .arg(qBound(2, qRound(width * 8), 96)).arg(brush.color().name().mid(1).toUpper());
            };
            o += QStringLiteral("<w:tcBorders>") + edge("top", cf.topBorder(), cf.topBorderBrush(), cf.topBorderStyle()) + edge("left", cf.leftBorder(), cf.leftBorderBrush(), cf.leftBorderStyle())
               + edge("bottom", cf.bottomBorder(), cf.bottomBorderBrush(), cf.bottomBorderStyle()) + edge("right", cf.rightBorder(), cf.rightBorderBrush(), cf.rightBorderStyle()) + QStringLiteral("</w:tcBorders>");
            if (cf.background().style() != Qt::NoBrush)
                o += QStringLiteral("<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"%1\"/>").arg(cf.background().color().name().mid(1).toUpper());
            if (const QString own = pads(cf, "tcMar"); own != QString(usual).replace(QLatin1String("tblCellMar"), QLatin1String("tcMar")))
                o += own;
            if (cf.verticalAlignment() == QTextCharFormat::AlignMiddle || cf.verticalAlignment() == QTextCharFormat::AlignBottom)
                o += QStringLiteral("<w:vAlign w:val=\"%1\"/>").arg(QLatin1String(cf.verticalAlignment() == QTextCharFormat::AlignMiddle ? "center" : "bottom"));
            p.xml += o + QStringLiteral("</w:tcPr>");
            if (cell.row() == r)
                frame(cell.begin(), p, body, true);
            else
                p.xml += QStringLiteral("<w:p/>");
            p.xml += QStringLiteral("</w:tc>");
            c = cell.column() + span;
        }
        p.xml += QStringLiteral("</w:tr>");
    }
    p.xml += QStringLiteral("</w:tbl>");
}

void Out::frame(QTextFrame::iterator it, Part &p, bool body, bool cell)
{
    bool table_ = true;                         // the last thing written, so that a paragraph has to follow
    for (; !it.atEnd(); ++it) {
        if (QTextFrame *f = it.currentFrame()) {
            if (auto *t = qobject_cast<QTextTable *>(f)) {
                if (body && !cell && t->firstPosition() > 0) {
                    // A section that begins with a table.
                    const QTextBlock h = t->document()->findBlock(t->firstPosition() - 1);
                    if (h.blockFormat().boolProperty(Prop::Hidden) && h.blockFormat().pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore)
                        p.xml += QStringLiteral("<w:p><w:pPr><w:spacing w:before=\"0\" w:after=\"0\" w:line=\"20\" w:lineRule=\"exact\"/></w:pPr><w:r><w:br w:type=\"page\"/></w:r></w:p>");
                }
                table(t, p, body && !cell);
                table_ = true;
            }
            continue;
        }
        const QTextBlock b = it.currentBlock();
        if (!b.isValid())
            continue;
        if (b.blockFormat().boolProperty(Prop::Hidden) && b.length() == 1) {
            // Only in front of a table; elsewhere it is a line like any other.
            QTextFrame::iterator n = it;
            ++n;
            if (!n.atEnd() && n.currentFrame())
                continue;
        }
        para(b, p, body && !cell, ownNote);
        ownNote = false;
        table_ = false;
    }
    if (table_ && cell)
        p.xml += QStringLiteral("<w:p/>");
}

int Out::side(int sub, bool foot, Part &p, QString *rel)
{
    if (!m->sub(sub))
        return 0;
    if (!sides.contains(sub)) {
        const QString name = QStringLiteral("%1%2.xml").arg(foot ? QStringLiteral("footer") : QStringLiteral("header")).arg(sides.size() + 1);
        sides[sub] = name;
        Part in;
        const QString tag = foot ? QStringLiteral("w:ftr") : QStringLiteral("w:hdr");
        in.xml = QLatin1String(HEAD) + u'<' + tag + QLatin1String(SPACES) + u'>';
        const bool was = tocOpen;
        tocOpen = false;
        frame(m->sub(sub)->rootFrame()->begin(), in, false, true);
        tocOpen = was;
        in.xml += QStringLiteral("</") + tag + u'>';
        files << Zip::Part{QStringLiteral("word/") + name, in.xml.toUtf8()};
        if (!in.rels.isEmpty())
            files << Zip::Part{QStringLiteral("word/_rels/") + name + QStringLiteral(".rels"), in.relations()};
        types[QStringLiteral("/word/") + name] = foot ? QStringLiteral("footer") : QStringLiteral("header");
    }
    *rel = p.rel(foot ? QStringLiteral("footer") : QStringLiteral("header"), sides[sub], false);
    return 1;
}

QString Out::sectPr(int index, Part &p)
{
    const Section &s = m->s.sections[qBound(0, index, int(m->s.sections.size()) - 1)];
    QString o = QStringLiteral("<w:sectPr>");
    const char *kinds[] = {"default", "first", "even"};
    for (bool foot : {false, true})
        for (int i = 0; i < 3; ++i) {
            QString rel;
            if (const int sub = foot ? s.footer[i] : s.header[i]; sub && side(sub, foot, p, &rel))
                o += QStringLiteral("<w:%1Reference w:type=\"%2\" r:id=\"%3\"/>").arg(foot ? QStringLiteral("footer") : QStringLiteral("header"), QLatin1String(kinds[i]), rel);
        }
    o += QStringLiteral("<w:type w:val=\"%1\"/>").arg(QLatin1String(s.flows ? "continuous" : "nextPage"));
    o += QStringLiteral("<w:pgSz w:w=\"%1\" w:h=\"%2\"%3/>").arg(tw(s.paper.width()), tw(s.paper.height()), s.paper.width() > s.paper.height() ? QStringLiteral(" w:orient=\"landscape\"") : QString());
    o += QStringLiteral("<w:pgMar w:top=\"%1\" w:right=\"%2\" w:bottom=\"%3\" w:left=\"%4\" w:header=\"%5\" w:footer=\"%6\" w:gutter=\"0\"/>")
             .arg(tw(s.margins.top()), tw(s.margins.right()), tw(s.margins.bottom()), tw(s.margins.left()), tw(s.headerAt), tw(s.footerAt));
    if (s.startAt >= 0 || s.numbers != QLatin1String("decimal"))
        o += QStringLiteral("<w:pgNumType w:fmt=\"%1\"%2/>").arg(esc(s.numbers), s.startAt >= 0 ? QStringLiteral(" w:start=\"%1\"").arg(s.startAt) : QString());
    if (s.firstDiffers)
        o += QStringLiteral("<w:titlePg/>");
    return o + QStringLiteral("</w:sectPr>");
}

QByteArray Out::styles() const
{
    QString o = QLatin1String(HEAD) + QStringLiteral("<w:styles") + QLatin1String(SPACES) + u'>';
    const QTextCharFormat none;
    const QTextBlockFormat plain = PaperModel::baseBlock();
    o += QStringLiteral("<w:docDefaults><w:rPrDefault>") + rPr(PaperModel::baseLetters(), none) + QStringLiteral("</w:rPrDefault><w:pPrDefault/></w:docDefaults>");
    static const QHash<QString, QString> names{{"Normal", "Normal"}, {"Heading1", "heading 1"}, {"Heading2", "heading 2"}, {"Heading3", "heading 3"}, {"Caption", "caption"},
        {"TOC1", "toc 1"}, {"TOC2", "toc 2"}, {"TOC3", "toc 3"}, {"Header", "header"}, {"FootnoteText", "footnote text"}};
    for (const ParaStyle &s : std::as_const(m->s.styles)) {
        QString name = names.value(s.id, s.name);
        if (name.startsWith(QLatin1String("Heading ")))
            name[0] = u'h';
        o += QStringLiteral("<w:style w:type=\"paragraph\"%1 w:styleId=\"%2\"><w:name w:val=\"%3\"/>").arg(s.id == QLatin1String("Normal") ? QStringLiteral(" w:default=\"1\"") : QString(), esc(s.id), esc(name));
        if (!s.based.isEmpty())
            o += QStringLiteral("<w:basedOn w:val=\"%1\"/>").arg(esc(s.based));
        if (!s.next.isEmpty() && s.next != s.id)
            o += QStringLiteral("<w:next w:val=\"%1\"/>").arg(esc(s.next));
        o += QStringLiteral("<w:qFormat/>");
        QString p = pPr(m->blockOf(s.id), s.based.isEmpty() ? plain : m->blockOf(s.based), true);
        if (s.outline >= 0)
            p += QStringLiteral("<w:outlineLvl w:val=\"%1\"/>").arg(s.outline);
        if (!p.isEmpty())
            o += QStringLiteral("<w:pPr>") + p + QStringLiteral("</w:pPr>");
        o += rPr(m->lettersOf(s.id), s.based.isEmpty() ? PaperModel::baseLetters() : m->lettersOf(s.based), true) + QStringLiteral("</w:style>");
    }
    return (o + QStringLiteral("<w:style w:type=\"table\" w:default=\"1\" w:styleId=\"TableNormal\"><w:name w:val=\"Normal Table\"/><w:uiPriority w:val=\"99\"/><w:tblPr><w:tblInd w:w=\"0\" w:type=\"dxa\"/></w:tblPr></w:style></w:styles>")).toUtf8();
}

QByteArray Out::numbering() const
{
    QString kinds, nums;
    QHash<int, int> first;                      // family to the list it is described by
    const auto level = [](int i, const ListLevel &l) {
        return QStringLiteral("<w:lvl w:ilvl=\"%1\"><w:start w:val=\"%2\"/><w:numFmt w:val=\"%3\"/><w:lvlText w:val=\"%4\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"%5\" w:hanging=\"%6\"/></w:pPr></w:lvl>")
            .arg(i).arg(l.start).arg(esc(l.kind), esc(l.text), tw(l.left), tw(qMax(0.0, l.hang)));
    };
    for (auto it = m->s.lists.cbegin(); it != m->s.lists.cend(); ++it) {
        const ListDef &d = *it;
        const bool leads = !first.contains(d.family);
        if (leads) {
            first[d.family] = it.key();
            kinds += QStringLiteral("<w:abstractNum w:abstractNumId=\"%1\"><w:multiLevelType w:val=\"hybridMultilevel\"/>").arg(d.family);
            for (int i = 0; i < 9; ++i)
                kinds += level(i, d.levels[i]);
            kinds += QStringLiteral("</w:abstractNum>");
        }
        nums += QStringLiteral("<w:num w:numId=\"%1\"><w:abstractNumId w:val=\"%2\"/>").arg(it.key()).arg(d.family);
        const ListDef lead = m->s.lists.value(first[d.family]);
        for (int i = 0; i < 9; ++i) {
            const ListLevel &a = d.levels[i], &b = lead.levels[i];
            const bool other = a.kind != b.kind || a.text != b.text || a.left != b.left || a.hang != b.hang;
            if (!leads && (d.restart || other))
                nums += QStringLiteral("<w:lvlOverride w:ilvl=\"%1\">").arg(i) + (d.restart ? QStringLiteral("<w:startOverride w:val=\"%1\"/>").arg(a.start) : QString())
                      + (other ? level(i, a) : QString()) + QStringLiteral("</w:lvlOverride>");
        }
        nums += QStringLiteral("</w:num>");
    }
    return (QLatin1String(HEAD) + QStringLiteral("<w:numbering") + QLatin1String(SPACES) + u'>' + kinds + nums + QStringLiteral("</w:numbering>")).toUtf8();
}

QByteArray Out::make()
{
    for (QTextBlock b = m->doc()->begin(); b.isValid() && !m->s.remarks.isEmpty(); b = b.next())
        eachRun(b, [&](int at, int n, const QTextCharFormat &f) {
            if (!f.hasProperty(Prop::Comment))
                return;
            const int id = f.intProperty(Prop::Comment);
            if (!spans.contains(id))
                spans[id] = {at, at + n};
            spans[id].second = at + n;
        });
    Part doc;
    doc.xml = QLatin1String(HEAD) + QStringLiteral("<w:document") + QLatin1String(SPACES) + QStringLiteral("><w:body>");
    for (const char *k : {"styles", "numbering", "settings"})
        doc.rel(QLatin1String(k), QLatin1String(k) + QStringLiteral(".xml"), false);
    frame(m->doc()->rootFrame()->begin(), doc, true, false);
    doc.xml += sectPr(section_, doc) + QStringLiteral("</w:body></w:document>");
    if (!notes.isEmpty()) {
        Part n;
        n.xml = QLatin1String(HEAD) + QStringLiteral("<w:footnotes") + QLatin1String(SPACES)
              + QStringLiteral("><w:footnote w:type=\"separator\" w:id=\"0\"><w:p><w:r><w:separator/></w:r></w:p></w:footnote><w:footnote w:type=\"continuationSeparator\" w:id=\"1\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:footnote>");
        for (auto it = notes.cbegin(); it != notes.cend(); ++it) {
            n.xml += QStringLiteral("<w:footnote w:id=\"%1\">").arg(it.value() + 1);
            ownNote = true;
            frame(m->sub(it.key())->rootFrame()->begin(), n, false, true);
            ownNote = false;
            n.xml += QStringLiteral("</w:footnote>");
        }
        n.xml += QStringLiteral("</w:footnotes>");
        files << Zip::Part{QStringLiteral("word/footnotes.xml"), n.xml.toUtf8()};
        if (!n.rels.isEmpty())
            files << Zip::Part{QStringLiteral("word/_rels/footnotes.xml.rels"), n.relations()};
        doc.rel(QStringLiteral("footnotes"), QStringLiteral("footnotes.xml"), false);
        types[QStringLiteral("/word/footnotes.xml")] = QStringLiteral("footnotes");
    }
    if (!spans.isEmpty()) {
        QString c = QLatin1String(HEAD) + QStringLiteral("<w:comments") + QLatin1String(SPACES) + u'>';
        for (auto it = m->s.remarks.cbegin(); it != m->s.remarks.cend(); ++it) {
            if (!spans.contains(it.key()))
                continue;
            c += QStringLiteral("<w:comment w:id=\"%1\" w:author=\"%2\"%3>").arg(it.key()).arg(esc(it->author), it->when.isValid() ? QStringLiteral(" w:date=\"%1\"").arg(it->when.toUTC().toString(Qt::ISODate)) : QString());
            for (const QString &l : it->text.split(u'\n'))
                c += QStringLiteral("<w:p><w:r>") + textOf(l, false) + QStringLiteral("</w:r></w:p>");
            c += QStringLiteral("</w:comment>");
        }
        files << Zip::Part{QStringLiteral("word/comments.xml"), (c + QStringLiteral("</w:comments>")).toUtf8()};
        doc.rel(QStringLiteral("comments"), QStringLiteral("comments.xml"), false);
        types[QStringLiteral("/word/comments.xml")] = QStringLiteral("comments");
    }
    files << Zip::Part{QStringLiteral("word/styles.xml"), styles()} << Zip::Part{QStringLiteral("word/numbering.xml"), numbering()};
    files << Zip::Part{QStringLiteral("word/settings.xml"), (QLatin1String(HEAD) + QStringLiteral("<w:settings") + QLatin1String(SPACES) + u'>' + (m->s.evenDiffers ? QStringLiteral("<w:evenAndOddHeaders/>") : QString())
        + QStringLiteral("<w:defaultTabStop w:val=\"720\"/><w:compat>%1<w:compatSetting w:name=\"compatibilityMode\" w:uri=\"http://schemas.microsoft.com/office/word\" w:val=\"15\"/></w:compat></w:settings>")
        .arg(m->s.adds ? QStringLiteral("<w:doNotUseHTMLParagraphAutoSpacing/>") : QString())).toUtf8()};
    for (const char *k : {"styles", "numbering", "settings"})
        types[QStringLiteral("/word/%1.xml").arg(QLatin1String(k))] = QLatin1String(k);
    files << Zip::Part{QStringLiteral("word/_rels/document.xml.rels"), doc.relations()};
    files << Zip::Part{QStringLiteral("docProps/core.xml"), (QLatin1String(HEAD) + QStringLiteral("<cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\">"
        "<dc:title>%1</dc:title><dc:subject>%2</dc:subject><dc:creator>%3</dc:creator></cp:coreProperties>").arg(esc(m->s.title), esc(m->s.subject), esc(m->s.author))).toUtf8()};
    QString t = QLatin1String(HEAD) + QStringLiteral("<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>");
    QSet<QString> ends;
    static const QHash<QString, QString> kinds{{"png", "image/png"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"gif", "image/gif"}, {"bmp", "image/bmp"}, {"tif", "image/tiff"}, {"tiff", "image/tiff"},
        {"emf", "image/x-emf"}, {"wmf", "image/x-wmf"}, {"svg", "image/svg+xml"}};
    for (const Zip::Part &f : std::as_const(files)) {
        const QString e = QFileInfo(f.name).suffix().toLower();
        if (e != QLatin1String("xml") && e != QLatin1String("rels") && !ends.contains(e)) {
            ends << e;
            t += QStringLiteral("<Default Extension=\"%1\" ContentType=\"%2\"/>").arg(esc(e), kinds.value(e, QStringLiteral("application/octet-stream")));
        }
    }
    t += QStringLiteral("<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
                        "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>");
    for (auto it = types.cbegin(); it != types.cend(); ++it)
        t += QStringLiteral("<Override PartName=\"%1\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.%2+xml\"/>").arg(it.key(), it.value());
    files.prepend({QStringLiteral("word/document.xml"), doc.xml.toUtf8()});
    files.prepend({QStringLiteral("_rels/.rels"), (QLatin1String(HEAD) + QStringLiteral("<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties\" Target=\"docProps/core.xml\"/></Relationships>")).toUtf8()});
    files.prepend({QStringLiteral("[Content_Types].xml"), (t + QStringLiteral("</Types>")).toUtf8()});
    return Zip::pack(files);
}

} // namespace

QString readDocx(PaperModel *m, const QString &path, QStringList *losses) { return In(m, losses).open(path); }

QByteArray writeDocx(PaperModel *m, QString *why)
{
    const QByteArray out = Out(m).make();
    if (out.isEmpty())
        *why = QStringLiteral("There is no room to prepare the file");
    return out;
}
