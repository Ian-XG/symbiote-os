#include "Paper.h"

#include "Zip.h"

#include <QBuffer>
#include <QTextTable>
#include <QXmlStreamReader>

/* .odt and .rtf, only to be read: the words, headings, lists, tables, links
 * and pictures, and the plainest of how letters look. Saving goes to another
 * file, so nothing is lost by what is left out here. */

namespace {

struct Look { bool bold = false, italic = false, under = false, strike = false; int raise = 0; QColor ink; qreal size = 0; QString align, link; bool breaks = false; };

void write(PaperPen &p, const QString &t, const Look &l)
{
    if (t.isEmpty())
        return;
    p.text(t, [&](QTextCharFormat &f) {
        if (l.bold)
            f.setFontWeight(QFont::Bold);
        if (l.italic)
            f.setFontItalic(true);
        if (l.under || !l.link.isEmpty())
            f.setFontUnderline(true);
        if (l.strike)
            f.setFontStrikeOut(true);
        if (l.raise)
            f.setVerticalAlignment(l.raise > 0 ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignSubScript);
        if (l.ink.isValid() && l.ink != QColor(Qt::black))
            f.setForeground(l.ink);
        if (l.size > 0)
            f.setFontPointSize(qBound(2.0, l.size, 400.0));
        if (!l.link.isEmpty())
            f.setAnchor(true), f.setAnchorHref(l.link);
    });
}

qreal lengthOf(const QString &v)
{
    static const QHash<QString, qreal> units{{"cm", 72 / 2.54}, {"mm", 72 / 25.4}, {"in", 72}, {"pt", 1}, {"pc", 12}, {"px", 0.75}};
    return v.size() < 3 ? 0 : v.left(v.size() - 2).toDouble() * units.value(v.right(2), 0);
}

class Odt
{
public:
    Odt(PaperModel *model, QStringList *l) : m(model), p(model), losses(l) {}
    QString open(const QString &path)
    {
        if (const QString no = zip.open(path); !no.isEmpty())
            return no;
        const QByteArray body = zip.file(QStringLiteral("content.xml"));
        if (body.isEmpty())
            return QStringLiteral("There is no document in it that can be read");
        styles(zip.file(QStringLiteral("styles.xml")));
        styles(body);
        QXmlStreamReader x(body);
        p.c.beginEditBlock();
        bool in = false;
        while (!x.atEnd() && !in) {
            const auto t = x.readNext();
            if (t == QXmlStreamReader::DTD)
                break;
            in = t == QXmlStreamReader::StartElement && x.namespaceUri().endsWith(QLatin1String("office:1.0")) && x.name() == QLatin1String("text");
        }
        if (in)
            blocks(x, 0);
        p.c.endEditBlock();
        *losses << QStringLiteral("sheets, margins, and much of how it looks");
        return in ? QString() : QStringLiteral("There is no document in it that can be read");
    }

private:
    void styles(const QByteArray &xml)
    {
        QXmlStreamReader x(xml);
        QString now;
        while (!x.atEnd()) {
            const auto t = x.readNext();
            if (t == QXmlStreamReader::DTD)
                return;
            if (t != QXmlStreamReader::StartElement)
                continue;
            const auto a = x.attributes();
            const auto at = [&](const char *n) {
                for (const auto &q : a)
                    if (q.name() == QLatin1String(n))
                        return q.value().toString();
                return QString();
            };
            if (x.name() == QLatin1String("style")) {
                now = at("name");
                looks[now] = looks.value(at("parent-style-name"));
                // Only what is written over the usual look counts, not that look itself.
                if (at("parent-style-name").isEmpty() || !at("display-name").isEmpty())
                    looks[now] = Look();
                parents[now] = at("parent-style-name");
            } else if (x.name() == QLatin1String("text-properties") && !now.isEmpty()) {
                Look &l = looks[now];
                if (const QString v = at("font-weight"); !v.isEmpty())
                    l.bold = v == QLatin1String("bold") || v.toInt() >= 600;
                if (const QString v = at("font-style"); !v.isEmpty())
                    l.italic = v != QLatin1String("normal");
                if (const QString v = at("text-underline-style"); !v.isEmpty())
                    l.under = v != QLatin1String("none");
                if (const QString v = at("text-line-through-style"); !v.isEmpty())
                    l.strike = v != QLatin1String("none");
                if (const QString v = at("text-position"); !v.isEmpty())
                    l.raise = v.startsWith(QLatin1String("sub")) || v.startsWith(u'-') ? -1 : v.startsWith(u'0') ? 0 : 1;
                if (const QString v = at("color"); v.size() == 7)
                    l.ink = QColor(v);
                if (const QString v = at("font-size"); v.endsWith(QLatin1String("pt")))
                    l.size = lengthOf(v);
            } else if (x.name() == QLatin1String("paragraph-properties") && !now.isEmpty()) {
                looks[now].align = at("text-align");
                looks[now].breaks = at("break-before") == QLatin1String("page");
            } else if (x.name() == QLatin1String("list-level-style-number") || x.name() == QLatin1String("list-level-style-bullet")) {
                if (at("level") == QLatin1String("1"))
                    ordered[list] = x.name() == QLatin1String("list-level-style-number");
            } else if (x.name() == QLatin1String("list-style")) {
                list = at("name");
            }
        }
    }
    QString named(const QString &style, int depth = 0) const
    {
        static const QHash<QString, QString> known{{"Title", "Title"}, {"Quotations", "Quote"}, {"Preformatted_20_Text", "Code"}, {"Caption", "Caption"}};
        return known.contains(style) ? known.value(style) : depth < 10 && parents.contains(style) ? named(parents.value(style), depth + 1) : QStringLiteral("Normal");
    }
    void blocks(QXmlStreamReader &x, int depth)
    {
        while (!x.atEnd()) {
            const auto t = x.readNext();
            if (t == QXmlStreamReader::EndElement)
                return;
            if (t != QXmlStreamReader::StartElement)
                continue;
            const auto a = x.attributes();
            const QString n = x.name().toString();
            QString style, level;
            for (const auto &q : a)
                if (q.name() == QLatin1String("style-name"))
                    style = q.value().toString();
                else if (q.name() == QLatin1String("outline-level"))
                    level = q.value().toString();
            if (depth > 60) {
                x.skipCurrentElement();
            } else if (n == QLatin1String("p") || n == QLatin1String("h")) {
                const Look l = looks.value(style);
                if (n == QLatin1String("h"))
                    p.para(QStringLiteral("Heading%1").arg(qBound(1, level.toInt(), 3)));
                else if (depthOfList > 0 && !listIds.isEmpty())
                    p.item(listIds.last(), depthOfList - 1);
                else if (!inCell || !p.fresh)
                    p.para(named(style));
                p.fresh = false;
                QTextBlockFormat b = p.c.blockFormat();
                if (l.align == QLatin1String("center") || l.align == QLatin1String("end") || l.align == QLatin1String("right") || l.align == QLatin1String("justify"))
                    b.setAlignment(l.align == QLatin1String("center") ? Qt::AlignHCenter : l.align == QLatin1String("justify") ? Qt::AlignJustify : Qt::AlignRight);
                if (l.breaks && !inCell)
                    b.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
                p.c.setBlockFormat(b);
                inside(x, n == QLatin1String("h") ? Look() : l, 0);
            } else if (n == QLatin1String("list")) {
                if (depthOfList == 0 || (!style.isEmpty() && ordered.contains(style)))
                    listIds << m->newList(ordered.value(style) ? PaperModel::numberList() : PaperModel::bulletList());
                else
                    listIds << (listIds.isEmpty() ? m->newList(PaperModel::bulletList()) : listIds.last());
                ++depthOfList;
                blocks(x, depth + 1);
                --depthOfList;
                listIds.removeLast();
            } else if (n == QLatin1String("table") && depth < 12) {
                table(x, depth);
            } else if (n == QLatin1String("list-item") || n == QLatin1String("list-header") || n == QLatin1String("section") || n == QLatin1String("index-body")
                       || n == QLatin1String("table-of-content") || n == QLatin1String("text-box")) {
                blocks(x, depth + 1);
            } else {
                x.skipCurrentElement();
            }
        }
    }
    void inside(QXmlStreamReader &x, Look l, int depth)
    {
        while (!x.atEnd()) {
            const auto t = x.readNext();
            if (t == QXmlStreamReader::EndElement)
                return;
            if (t == QXmlStreamReader::Characters) {
                QString s = x.text().toString();
                s.replace(u'\n', u' ').replace(u'\t', u' ').replace(u'\r', u' ');
                write(p, s, l);
            } else if (t == QXmlStreamReader::StartElement) {
                const auto a = x.attributes();
                const auto at = [&](const char *n) {
                    for (const auto &q : a)
                        if (q.name() == QLatin1String(n))
                            return q.value().toString();
                    return QString();
                };
                const QString n = x.name().toString();
                if (depth > 40) {
                    x.skipCurrentElement();
                } else if (n == QLatin1String("span")) {
                    Look o = l;
                    const Look s = looks.value(at("style-name"));
                    o.bold = s.bold || l.bold, o.italic = s.italic || l.italic, o.under = s.under || l.under, o.strike = s.strike || l.strike;
                    if (s.raise)
                        o.raise = s.raise;
                    if (s.ink.isValid())
                        o.ink = s.ink;
                    if (s.size > 0)
                        o.size = s.size;
                    inside(x, o, depth + 1);
                } else if (n == QLatin1String("a")) {
                    Look o = l;
                    o.link = at("href").left(4000);
                    inside(x, o, depth + 1);
                } else if (n == QLatin1String("s")) {
                    write(p, QString(qBound(1, at("c").toInt(), 200), u' '), l);
                    x.skipCurrentElement();
                } else if (n == QLatin1String("tab")) {
                    write(p, QStringLiteral("\t"), l);
                    x.skipCurrentElement();
                } else if (n == QLatin1String("line-break")) {
                    write(p, QString(QChar::LineSeparator), l);
                    x.skipCurrentElement();
                } else if (n == QLatin1String("frame")) {
                    wide = lengthOf(at("width")), high = lengthOf(at("height"));
                    inside(x, l, depth + 1);
                } else if (n == QLatin1String("image")) {
                    const QByteArray b = at("href").startsWith(QLatin1String("Pictures/")) ? zip.file(at("href")) : QByteArray();
                    const QString name = b.isEmpty() ? QString() : m->addMedia(b);
                    if (const Media *k = b.isEmpty() ? nullptr : m->media(name); k && !k->size.isEmpty()) {
                        QTextImageFormat f;
                        f.merge(p.letters);
                        f.setObjectType(QTextFormat::ImageObject);
                        f.setName(name);
                        f.setWidth(qBound(4.0, wide > 0 ? wide : k->size.width() * 0.75, 1000.0));
                        f.setHeight(qBound(4.0, high > 0 ? high : k->size.height() * 0.75, 1000.0));
                        p.c.insertImage(f);
                    }
                    x.skipCurrentElement();
                } else if (n == QLatin1String("note")) {
                    if (!losses->contains(QStringLiteral("notes under the page")))
                        *losses << QStringLiteral("notes under the page");
                    x.skipCurrentElement();
                } else if (n == QLatin1String("annotation") || n == QLatin1String("text-box") || n == QLatin1String("object")) {
                    if (!losses->contains(QStringLiteral("comments, drawings and text boxes")))
                        *losses << QStringLiteral("comments, drawings and text boxes");
                    x.skipCurrentElement();
                } else {
                    inside(x, l, depth + 1);
                }
            }
        }
    }
    /** Its size is only known at its end, so it grows as rows come. */
    void table(QXmlStreamReader &x, int depth)
    {
        QTextTable *t = nullptr;
        int row = -1, col = 0, deep = 0, heads = 0;
        const bool was = inCell;
        const int lists = depthOfList;
        depthOfList = 0;
        while (!x.atEnd()) {
            const auto k = x.readNext();
            if (k == QXmlStreamReader::EndElement) {
                if (deep-- == 0)
                    break;
                continue;
            }
            if (k != QXmlStreamReader::StartElement)
                continue;
            const QString n = x.name().toString();
            const auto a = x.attributes();
            const auto count = [&](const char *key) {
                for (const auto &q : a)
                    if (q.name() == QLatin1String(key))
                        return qMax(1, q.value().toInt());
                return 1;
            };
            if (n == QLatin1String("table-row")) {
                ++row, col = 0, ++deep;
                if (row > 20000)
                    break;
                if (!t) {
                    t = p.table(1, 1, {});
                } else {
                    t->insertRows(row, 1);
                }
            } else if (n == QLatin1String("table-cell") || n == QLatin1String("covered-table-cell")) {
                if (!t || col >= 60) {
                    x.skipCurrentElement();
                    continue;
                }
                if (col >= t->columns())
                    t->insertColumns(col, 1);
                p.cell(t, row, col);
                p.letters.setFontWeight(QFont::Normal);
                p.c.setBlockFormat([&] { QTextBlockFormat b = m->blockOf(QStringLiteral("Normal")); b.setBottomMargin(0); return b; }());
                inCell = true;
                blocks(x, depth + 1);
                inCell = was;
                if (const int span = qMin(count("number-columns-spanned"), 60 - col); span > 1) {
                    if (col + span > t->columns())
                        t->insertColumns(t->columns(), col + span - t->columns());
                    if (row == 0)
                        t->mergeCells(row, col, 1, span);
                }
                ++col;
            } else {
                heads += n == QLatin1String("table-header-rows");
                ++deep;
            }
        }
        depthOfList = lists;
        if (!t)
            return;
        QTextTableFormat f = t->format();
        f.setHeaderRowCount(heads && t->rows() > 1 ? 1 : 0);
        f.setColumnWidthConstraints(QVector<QTextLength>(t->columns(), QTextLength(QTextLength::PercentageLength, 100.0 / t->columns())));
        t->setFormat(f);
        const QTextTableCellFormat like = t->cellAt(0, 0).format().toTableCellFormat();
        for (int r = 0; r < t->rows(); ++r)
            for (int c = 0; c < t->columns(); ++c) {
                QTextTableCell cell = t->cellAt(r, c);
                QTextTableCellFormat n = cell.format().toTableCellFormat();
                for (int key : {int(QTextFormat::TableCellTopPadding), int(QTextFormat::TableCellBottomPadding), int(QTextFormat::TableCellLeftPadding), int(QTextFormat::TableCellRightPadding)})
                    n.setProperty(key, like.property(key));
                cell.setFormat(n);
            }
        dressTable(t, QStringLiteral("grid"));
        p.after(t);
    }

    PaperModel *m;
    PaperPen p;
    QStringList *losses;
    Zip zip;
    QHash<QString, Look> looks;
    QHash<QString, QString> parents;
    QHash<QString, bool> ordered;
    QString list;
    QVector<int> listIds;
    int depthOfList = 0;
    bool inCell = false;
    qreal wide = 0, high = 0;
};

} // namespace

QString readOdt(PaperModel *m, const QString &path, QStringList *losses) { return Odt(m, losses).open(path); }

QString readRtf(PaperModel *m, const QByteArray &raw, QStringList *losses)
{
    if (!raw.startsWith("{\\rtf"))
        return QStringLiteral("The file is damaged, or not what its name says");
    PaperPen p(m);
    p.c.beginEditBlock();
    p.para(QStringLiteral("Normal"));
    struct State { Look l; bool quiet = false; int skip = 1; bool mark = false; };
    QVector<State> open{State()};
    QVector<QColor> inks;

    QString text, mark;                         // mark: the number or bullet written out before a paragraph
    int dots = 0, numbers = 0, list = 0;
    bool colours = false, star = false;
    int red = 0, green = 0, blue = 0, skip = 0;
    // The first 32 of the upper half of the usual Western set, the rest being its own number.
    static const char16_t upper[] = u"\u20ac\u0081\u201a\u0192\u201e\u2026\u2020\u2021\u02c6\u2030\u0160\u2039\u0152\u008d\u017d\u008f\u0090\u2018\u2019\u201c\u201d\u2022\u2013\u2014\u02dc\u2122\u0161\u203a\u0153\u009d\u017e\u0178";
    const auto put = [&](QChar c) {
        if (skip > 0)
            --skip;
        else if (open.last().mark)
            mark += c;
        else if (!open.last().quiet)
            text += c;
    };
    const auto flush = [&] { write(p, text, open.last().l); text.clear(); };
    const auto para = [&] {
        flush();
        if (open.last().quiet)
            return;
        p.para(QStringLiteral("Normal"));
        list = 0;
    };
    static const QSet<QByteArray> quiet{"fonttbl", "stylesheet", "info", "pict", "object", "header", "footer", "headerl", "headerr", "footerl", "footerr", "themedata", "listtable", "listoverridetable",
        "generator", "fldinst", "datastore", "latentstyles", "colorschememapping", "rsidtbl", "xmlnstbl", "footnote", "annotation"};
    for (qsizetype i = 0; i < raw.size(); ++i) {
        const char c = raw[i];
        if (c == '{') {
            flush();
            if (open.size() > 500)
                break;
            open << open.last();
            star = false;
        } else if (c == '}') {
            flush();
            colours = false;
            const bool marked = open.last().mark;
            if (open.size() > 1)
                open.removeLast();
            if (marked && !open.last().mark && !open.last().quiet) {
                mark = mark.trimmed();
                const bool counts = !mark.isEmpty() && std::any_of(mark.cbegin(), mark.cend(), [](QChar c) { return c.isLetterOrNumber(); }) && mark != QLatin1String("o");
                if (counts && (!numbers || mark.startsWith(QLatin1String("1."))))
                    numbers = m->newList(PaperModel::numberList());
                else if (!counts && !dots)
                    dots = m->newList(PaperModel::bulletList());
                p.fresh = p.c.block().length() == 1;
                p.item(list = counts ? numbers : dots);
                mark.clear();
            }
            skip = 0;
        } else if (c == '\\' && i + 1 < raw.size()) {
            const char n = raw[++i];
            if (n == '\'' && i + 2 < raw.size()) {
                const int v = raw.mid(i + 1, 2).toInt(nullptr, 16);
                i += 2;
                put(v >= 0x80 && v < 0xa0 ? QChar(upper[v - 0x80]) : QChar(v));
            } else if (n == '*') {
                star = true;
            } else if (n == '~') {
                put(QChar(0xa0));
            } else if (n == '_') {
                put(QChar(0x2011));
            } else if (n == '\\' || n == '{' || n == '}') {
                put(QLatin1Char(n));
            } else if (n == '\n' || n == '\r') {
                para();
            } else if (QChar::isLetter(uchar(n)) && uchar(n) < 128) {
                qsizetype e = i;
                while (e < raw.size() && e - i < 40 && ((raw[e] >= 'a' && raw[e] <= 'z') || (raw[e] >= 'A' && raw[e] <= 'Z')))
                    ++e;
                const QByteArray word = raw.mid(i, e - i);
                qsizetype d = e;
                if (d < raw.size() && raw[d] == '-')
                    ++d;
                while (d < raw.size() && d - e < 12 && raw[d] >= '0' && raw[d] <= '9')
                    ++d;
                const bool has = d > e && raw.mid(e, d - e) != "-";
                const int v = raw.mid(e, d - e).toInt();
                i = d - 1;
                if (d < raw.size() && raw[d] == ' ')
                    ++i;
                const bool on = !has || v != 0;
                State &s = open.last();
                if (quiet.contains(word) || (star && word != "shppict")) {
                    flush();
                    s.quiet = true;
                    if (word == "pict" || word == "object")
                        if (!losses->contains(QStringLiteral("pictures")))
                            *losses << QStringLiteral("pictures");
                    if (word == "footnote" && !losses->contains(QStringLiteral("notes under the page")))
                        *losses << QStringLiteral("notes under the page");
                } else if (word == "listtext" || word == "pntext") {
                    flush();
                    s.quiet = s.mark = true;
                } else if (word == "ilvl" && list && !s.quiet && p.c.block().length() == 1) {
                    p.fresh = true;
                    p.item(list, qBound(0, v, 8));
                } else if (word == "colortbl") {
                    s.quiet = colours = true;
                } else if (word == "red") {
                    red = v;
                } else if (word == "green") {
                    green = v;
                } else if (word == "blue") {
                    blue = v;
                } else if (word == "par" || word == "sect" || word == "row") {
                    para();
                } else if (word == "page") {
                    para();
                    QTextBlockFormat b = p.c.blockFormat();
                    b.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
                    p.c.setBlockFormat(b);
                } else if (word == "line") {
                    put(QChar::LineSeparator);
                } else if (word == "tab" || word == "cell") {
                    put(u'\t');
                } else if (word == "u" && has) {
                    if (s.mark || !s.quiet)
                        (s.mark ? mark : text) += QChar(ushort(v));
                    skip = s.skip;
                } else if (word == "uc") {
                    s.skip = qBound(0, v, 8);
                } else if (word == "bin") {
                    i += qBound(0, v, int(raw.size() - i - 1));
                } else if (word == "emdash" || word == "endash" || word == "bullet" || word == "lquote" || word == "rquote" || word == "ldblquote" || word == "rdblquote") {
                    static const QHash<QByteArray, QChar> as{{"emdash", QChar(0x2014)}, {"endash", QChar(0x2013)}, {"bullet", QChar(0x2022)}, {"lquote", QChar(0x2018)}, {"rquote", QChar(0x2019)},
                                                             {"ldblquote", QChar(0x201c)}, {"rdblquote", QChar(0x201d)}};
                    put(as.value(word));
                } else {
                    flush();
                    Look &l = s.l;
                    if (word == "b")
                        l.bold = on;
                    else if (word == "i")
                        l.italic = on;
                    else if (word == "ul")
                        l.under = on;
                    else if (word == "ulnone")
                        l.under = false;
                    else if (word == "strike")
                        l.strike = on;
                    else if (word == "super")
                        l.raise = 1;
                    else if (word == "sub")
                        l.raise = -1;
                    else if (word == "nosupersub")
                        l.raise = 0;
                    else if (word == "plain")
                        l = Look();
                    else if (word == "fs")
                        l.size = v / 2.0;
                    else if (word == "cf")
                        l.ink = inks.value(v);
                    else if (word == "qc" || word == "qr" || word == "qj" || word == "ql") {
                        QTextBlockFormat b = p.c.blockFormat();
                        b.setAlignment(word == "qc" ? Qt::AlignHCenter : word == "qr" ? Qt::AlignRight : word == "qj" ? Qt::AlignJustify : Qt::AlignLeft);
                        p.c.setBlockFormat(b);
                    }
                }
                star = false;
            }
        } else if (c == ';' && colours) {
            inks << (inks.isEmpty() ? QColor() : QColor(qBound(0, red, 255), qBound(0, green, 255), qBound(0, blue, 255)));
            red = green = blue = 0;
        } else if (c != '\n' && c != '\r') {
            put(uchar(c) < 0x80 || uchar(c) >= 0xa0 ? QChar(uchar(c)) : QChar(upper[uchar(c) - 0x80]));
        }
    }
    flush();
    p.c.endEditBlock();
    *losses << QStringLiteral("sheets, margins, tables, and much of how it looks");
    return {};
}
