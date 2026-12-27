#include "Paper.h"

#include "PaperLayout.h"

#include <QBuffer>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextLayout>

/* .pdf: the pages as the layout has them. The headings and the links are
 * added behind what the toolkit writes, the way the format provides for
 * changes: new versions of a few objects, and a table that says where. */

static QByteArray hexed(const QString &s)
{
    QByteArray b("\xfe\xff");
    for (QChar c : s) {
        b += char(c.unicode() >> 8);
        b += char(c.unicode() & 0xff);
    }
    return '<' + b.toHex() + '>';
}

struct Spot { int page; QRectF at; QString to; };
struct Head { int level; QString text; int page; qreal y; };

static QByteArray withLinks(const QByteArray &pdf, PaperLayout *l, const QVector<Spot> &spots, const QVector<Head> &heads, const QHash<QString, QPair<int, qreal>> &marks)
{
    // Everything found has to be what is expected, or the file stays as it is.
    const auto number = [](const QByteArray &b, const char *key) {
        const int i = b.indexOf(key);
        return i < 0 ? -1 : b.mid(i + qstrlen(key), 12).trimmed().split(' ').value(0).toInt();
    };
    const int start = pdf.lastIndexOf("startxref"), trailer = pdf.lastIndexOf("trailer");
    if (start < 0 || trailer < 0)
        return pdf;
    const qint64 table = pdf.mid(start + 9, 20).trimmed().split('\n').value(0).trimmed().toLongLong();
    const QByteArray end = pdf.mid(trailer, start - trailer);
    const int root = number(end, "/Root "), size = number(end, "/Size "), info = number(end, "/Info ");
    if (table <= 0 || table >= pdf.size() || root <= 0 || size <= 0 || size > 2000000 || !pdf.mid(table, 4).startsWith("xref"))
        return pdf;
    const int first = pdf.indexOf('\n', pdf.indexOf('\n', table) + 1) + 1;
    const auto object = [&](int n) {
        const qint64 at = n > 0 && n < size ? pdf.mid(first + n * 20, 10).toLongLong() : 0;
        if (at <= 0 || !pdf.mid(at, 20).startsWith(QByteArray::number(n) + " 0 obj"))
            return QByteArray();
        const int e = pdf.indexOf("endobj", at);
        const int b = pdf.indexOf("obj", at) + 3;
        return e < 0 || e - b > 40000000 ? QByteArray() : pdf.mid(b, e - b).trimmed();
    };
    const QByteArray catalog = object(root);
    const QByteArray pages = object(number(catalog, "/Pages "));
    const int kids = pages.indexOf("/Kids");
    if (kids < 0)
        return pdf;
    QVector<int> page;
    const QByteArray list = pages.mid(pages.indexOf('[', kids) + 1, pages.indexOf(']', kids) - pages.indexOf('[', kids) - 1).simplified();
    const auto words = list.split(' ');
    for (int i = 0; i + 2 < words.size(); i += 3)
        page << words[i].toInt();
    if (page.size() != l->pageCount())
        return pdf;

    QByteArray out = pdf;
    int next = size;
    QMap<int, qint64> where;
    const auto write = [&](int n, const QByteArray &what) {
        where[n] = out.size();
        out += QByteArray::number(n) + " 0 obj\n" + what + "\nendobj\n";
    };
    const auto n1 = [](qreal v) { return QByteArray::number(v, 'f', 2); };
    const auto dest = [&](int p, qreal y) {
        const PageBox &b = l->page(p);
        return '[' + QByteArray::number(page[p]) + " 0 R /XYZ 0 " + n1((b.bottom() - y) / TWIP + 6) + " null]";
    };
    QMap<int, QByteArrayList> links;
    for (const Spot &s : spots) {
        const PageBox &b = l->page(s.page);
        const QByteArray rect = "/Rect [" + n1(s.at.left() / TWIP) + ' ' + n1((b.bottom() - s.at.bottom()) / TWIP) + ' ' + n1(s.at.right() / TWIP) + ' ' + n1((b.bottom() - s.at.top()) / TWIP) + ']';
        QByteArray to;
        if (s.to.startsWith(u'#')) {
            if (!marks.contains(s.to.mid(1)))
                continue;
            const auto m = marks.value(s.to.mid(1));
            to = "/Dest " + dest(m.first, m.second);
        } else {
            QByteArray uri = QUrl(s.to).toEncoded();
            uri.replace('\\', "%5C").replace('(', "%28").replace(')', "%29");
            to = "/A << /S /URI /URI (" + uri + ") >>";
        }
        write(next, "<< /Type /Annot /Subtype /Link " + rect + " /Border [0 0 0] " + to + " >>");
        links[s.page] << QByteArray::number(next++) + " 0 R";
    }
    for (auto it = links.cbegin(); it != links.cend(); ++it) {
        const int holds = number(object(page[it.key()]), "/Annots ");
        if (holds <= 0)
            return pdf;
        write(holds, '[' + it.value().join(' ') + ']');
    }
    if (!heads.isEmpty()) {
        const int top = next++;
        const int base = next;
        next += int(heads.size());
        QVector<int> up(heads.size(), -1), before(heads.size(), -1), after(heads.size(), -1), one(heads.size(), -1), last(heads.size(), -1);
        QVector<int> open;
        int firstTop = -1, lastTop = -1;
        for (int i = 0; i < heads.size(); ++i) {
            while (!open.isEmpty() && heads[open.last()].level >= heads[i].level)
                open.removeLast();
            up[i] = open.isEmpty() ? -1 : open.last();
            int &f = up[i] < 0 ? firstTop : one[up[i]], &e = up[i] < 0 ? lastTop : last[up[i]];
            if (f < 0)
                f = i;
            if (e >= 0)
                before[i] = e, after[e] = i;
            e = i;
            open << i;
        }
        const auto ref = [&](const char *key, int i) { return i < 0 ? QByteArray() : QByteArray(key) + ' ' + QByteArray::number(base + i) + " 0 R "; };
        for (int i = 0; i < heads.size(); ++i)
            write(base + i, "<< /Title " + hexed(heads[i].text) + " /Parent " + QByteArray::number(up[i] < 0 ? top : base + up[i]) + " 0 R " + ref("/Prev", before[i]) + ref("/Next", after[i])
                                + ref("/First", one[i]) + ref("/Last", last[i]) + (one[i] >= 0 ? "/Count -1 " : "") + "/Dest " + dest(heads[i].page, heads[i].y) + " >>");
        write(top, "<< /Type /Outlines " + ref("/First", firstTop) + ref("/Last", lastTop) + ">>");
        const int close = catalog.lastIndexOf(">>");
        if (close < 0)
            return pdf;
        write(root, catalog.left(close) + "/Outlines " + QByteArray::number(top) + " 0 R\n>>");
    }
    const qint64 xref = out.size();
    out += "xref\n";
    for (auto it = where.cbegin(); it != where.cend(); ++it)
        out += QByteArray::number(it.key()) + " 1\n" + QByteArray::number(it.value()).rightJustified(10, '0') + " 00000 n \n";
    out += "trailer\n<< /Size " + QByteArray::number(next) + " /Root " + QByteArray::number(root) + " 0 R " + (info > 0 ? "/Info " + QByteArray::number(info) + " 0 R " : QByteArray())
         + "/Prev " + QByteArray::number(table) + " >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
    return out;
}

QByteArray writePdf(PaperModel *m)
{
    PaperLayout *l = m->layout();
    const bool was = l->sheets();
    l->setSheets(true);
    QBuffer b;
    b.open(QIODevice::WriteOnly);
    {
        QPdfWriter w(&b);
        w.setResolution(1440);
        w.setTitle(m->s.title);
        w.setCreator(QStringLiteral("Symbiote Writer"));
        QPainter p;
        PaperLook look;
        look.forPrint = true;
        look.pages = l->pageCount();
        for (int i = 0; i < l->pageCount(); ++i) {
            const QSizeF s = l->page(i).size / TWIP;
            // Always upright with its own size: turning it would turn it twice.
            const QPageLayout page(QPageSize(s, QPageSize::Point, QString(), QPageSize::ExactMatch), QPageLayout::Portrait, QMarginsF());
            w.setPageLayout(page);
            if (i == 0) {
                if (!p.begin(&w))
                    break;
            } else {
                w.newPage();
            }
            p.save();
            look.clip = QRectF(QPointF(0, l->page(i).top), l->page(i).size);
            l->drawPage(&p, i, look);
            p.restore();
        }
    }
    QVector<Spot> spots;
    QVector<Head> heads;
    QHash<QString, QPair<int, qreal>> marks;
    for (QTextBlock k = m->doc()->begin(); k.isValid(); k = k.next()) {
        const qreal y = l->caret(k.position()).top();
        const QString label = l->box(k)->label;
        QString text = k.text().simplified();
        text.remove(QChar::ObjectReplacementCharacter);
        if (const int lvl = m->outlineOf(k); lvl >= 0 && !text.isEmpty() && heads.size() < 20000)
            heads << Head{lvl, (label.isEmpty() ? QString() : label + u' ') + text.left(300), l->pageAt(y), y};
        for (const QString &n : k.blockFormat().property(Prop::Marks).toStringList())
            marks[n] = {l->pageAt(y), y};
        eachRun(k, [&](int at, int n, const QTextCharFormat &f) {
            if (!f.isAnchor() || f.anchorHref().isEmpty() || spots.size() > 100000)
                return;
            for (int from = at - k.position(), end = from + n; from < end;) {
                const QTextLine line = k.layout()->lineForTextPosition(from);
                if (!line.isValid())
                    break;
                const int to = qMin(end, line.textStart() + line.textLength());
                if (to <= from)
                    break;
                const QRectF c = l->caret(k.position() + from);
                spots << Spot{l->pageAt(c.center().y()), QRectF(c.left(), c.top(), line.cursorToX(to) - line.cursorToX(from), c.height()).normalized(), f.anchorHref()};
                from = to;
            }
        });
    }
    const QByteArray out = withLinks(b.data(), l, spots, heads, marks);
    l->setSheets(was);
    return out;
}
