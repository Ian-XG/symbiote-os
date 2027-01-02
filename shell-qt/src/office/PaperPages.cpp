#include "Iwa.h"
#include "Paper.h"

#include <QTextTable>

#include <algorithm>

/* .pages, only to be read: saving goes to a .docx. The words, how they look,
 * lists, links, tables and pictures come. Where things stand freely on a page
 * is not kept: they come after the text. */

namespace {

struct Reader
{
    PaperModel *m;
    QStringList *losses;
    Iwa file;
    QHash<quint64, int> lists;
    quint64 last = 0;                           // the list the paragraph before is in
    int going = 0;
    QSet<quint64> used;
    int deep = 0;

    void lose(const char *what) { const QString w = QLatin1String(what); if (!losses->contains(w)) *losses << w; }

    /** Its style, by what it is called. In other languages only the key is the same. */
    static QString named(const IwaPara &p)
    {
        for (QString n : {p.key, p.name}) {
            n = n.toLower().remove(u' ').remove(u'-').remove(u'_');
            if (n.contains(QLatin1String("heading")) || n.startsWith(QLatin1String("encabezado"))) {
                if (n.contains(QLatin1String("header"))) continue;
                const int level = n.isEmpty() ? 0 : n.back().digitValue();
                return QStringLiteral("Heading%1").arg(level < 1 ? 1 : qMin(level, 3));
            }
            if (n.endsWith(QLatin1String("title")) && !n.endsWith(QLatin1String("subtitle"))) return QStringLiteral("Title");
            if (n == QLatin1String("título")) return QStringLiteral("Title");
            if (n.endsWith(QLatin1String("caption"))) return QStringLiteral("Caption");
        }
        return QStringLiteral("Normal");
    }
    static QString numbered(int kind, QString *how)
    {
        static const char *const kinds[] = {"decimal", "upperRoman", "lowerRoman", "upperLetter", "lowerLetter"};
        *how = QLatin1String(kinds[kind < 15 ? kind / 3 : 0]);
        return kind >= 15 || kind % 3 == 0 ? QStringLiteral("%1.") : kind % 3 == 1 ? QStringLiteral("(%1)") : QStringLiteral("%1)");
    }
    int listFor(const IwaBlock &b)
    {
        const bool number = b.marks[b.level].kind == 3;
        if (going && last == b.list) return going;
        // Signs need no count of their own: one list does for all.
        if (!number && lists.contains(b.list)) return lists[b.list];
        ListDef d = number ? PaperModel::numberList() : PaperModel::bulletList();
        for (int i = 0; i < 9 && i < b.marks.size(); ++i) {
            const IwaMark &k = b.marks[i];
            ListLevel &l = d.levels[i];
            if (k.kind == 3) { const QString t = numbered(k.number, &l.kind); l.text = QString(t).replace(QLatin1String("%1"), u'%' + QString::number(i + 1)); }
            else if (k.kind) l.kind = QStringLiteral("bullet"), l.text = k.kind == 2 && !k.sign.isEmpty() ? k.sign.left(2) : QStringLiteral("•");
            l.hang = qBound(9., k.hang, 72.), l.left = qBound(l.hang, k.left, 400.);
            // Each deeper, whatever is said.
            if (i && l.left <= d.levels[i - 1].left) l.left = d.levels[i - 1].left + 18;
        }
        const int id = m->newList(d);
        lists.insert(b.list, id);
        return id;
    }

    void picture(quint64 data, const Msg &geometry, PaperPen &p)
    {
        const QByteArray b = file.data(data);
        const QString name = b.isEmpty() ? QString() : m->addMedia(b);
        const Media *k = name.isEmpty() ? nullptr : m->media(name);
        if (!k || k->size.isEmpty()) return lose("some pictures");
        QTextImageFormat f;
        f.merge(p.letters);
        f.setObjectType(QTextFormat::ImageObject);
        f.setName(name);
        double w = geometry.at(2).real(1), h = geometry.at(2).real(2);
        if (w < 1 || h < 1) w = k->size.width() * .75, h = k->size.height() * .75;
        // What is wider than the text would be cut off.
        const double most = m->s.sections[0].body().width();
        if (w > most) h *= most / w, w = most;
        f.setWidth(qMax(4., w)), f.setHeight(qBound(4., h, 4000.));
        p.c.insertImage(f);
    }

    void words(const IwaBlock &b, PaperPen &p, bool heading, QVector<quint64> *after)
    {
        for (const IwaRun &r : b.runs) {
            if (r.thing) {
                switch (file.type(r.thing)) {
                case 2003: thing(file.get(r.thing).ref(1), p, after); break;
                case 2008: lose("notes under the page"); break;
                default: break;
                }
                continue;
            }
            const IwaLook &l = r.look, &usual = b.p.look;
            p.text(r.text, [&](QTextCharFormat &f) {
                if (l.bold != usual.bold || !heading) f.setFontWeight(l.bold ? QFont::Bold : QFont::Normal);
                if (l.italic != usual.italic || (l.italic && !heading)) f.setFontItalic(l.italic);
                if (l.under || !r.link.isEmpty()) f.setFontUnderline(true);
                if (l.strike) f.setFontStrikeOut(true);
                if (l.raise) f.setVerticalAlignment(l.raise > 0 ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignSubScript);
                if (l.caps) f.setFontCapitalization(l.caps == 1 ? QFont::AllUppercase : QFont::SmallCaps);
                if (l.ink.isValid() && l.ink.rgb() != 0xff000000u && (!heading || l.ink != usual.ink)) f.setForeground(l.ink);
                if (l.back.isValid() && l.back.alpha() > 0) f.setBackground(l.back);
                if (l.size != usual.size || !heading) f.setFontPointSize(l.size);
                if (!l.font.isEmpty() && (l.font != usual.font || !heading)) f.setFontFamilies({l.font});
                if (!r.link.isEmpty()) f.setAnchor(true), f.setAnchorHref(r.link);
            });
        }
    }

    void put(const QVector<IwaBlock> &text, PaperPen &p, bool inside)
    {
        for (const IwaBlock &b : text) {
            const QString name = named(b.p);
            const bool heading = name != QLatin1String("Normal"), list = b.marked() && !heading;
            QVector<quint64> after;
            // A line that only holds a table is that table.
            if (!inside && !b.runs.isEmpty() && std::all_of(b.runs.cbegin(), b.runs.cend(), [&](const IwaRun &r) { const int k = file.type(r.thing) == 2003 ? file.type(file.get(r.thing).ref(1)) : 0; return k == Iwa::Table || k == 6007 || (!r.thing && r.text.trimmed().isEmpty()); })) {
                for (const IwaRun &r : b.runs) if (r.thing) block(file.get(r.thing).ref(1), p, inside);
                continue;
            }
            const auto how = [&](QTextBlockFormat &f) {
                if (b.p.align == 1 || b.p.align == 2 || b.p.align == 3) f.setAlignment(b.p.align == 1 ? Qt::AlignRight : b.p.align == 2 ? Qt::AlignHCenter : Qt::AlignJustify);
                if (b.p.breaks && !inside) f.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
                if (heading) return;
                f.setTopMargin(qBound(0., b.p.before, 200.)), f.setBottomMargin(qBound(0., b.p.after, 200.));
                if (b.p.spaced == 0 && b.p.spacing > 0.3 && b.p.spacing < 5) f.setLineHeight(b.p.spacing * 100, QTextBlockFormat::ProportionalHeight);
                else if ((b.p.spaced == 1 || b.p.spaced == 2) && b.p.spacing >= 1) f.setLineHeight(b.p.spacing, b.p.spaced == 1 ? QTextBlockFormat::MinimumHeight : QTextBlockFormat::FixedHeight);
                if (!list) f.setLeftMargin(qBound(0., b.p.left, 400.)), f.setTextIndent(qBound(-200., b.p.first - b.p.left, 200.));
            };
            if (list) {
                going = listFor(b), last = b.list;
                p.item(going, b.level);
                QTextBlockFormat f = p.c.blockFormat();
                how(f);
                p.c.setBlockFormat(f);
            } else {
                // Something between two of a list does not end it, unless it says words.
                if (!b.runs.isEmpty()) going = 0;
                p.para(name, how);
            }
            words(b, p, heading, &after);
            for (const quint64 id : std::as_const(after)) block(id, p, inside);
        }
    }

    /** What can stand in a line does; the rest is kept for after it. */
    void thing(quint64 id, PaperPen &p, QVector<quint64> *after)
    {
        if (used.contains(id) || !id) return;
        const Msg t = file.get(id);
        switch (file.type(id)) {
        case Iwa::Image: used.insert(id); picture(t.ref(11) ? t.ref(11) : t.ref(13), t.at(1).at(1), p); break;
        case Iwa::Movie: used.insert(id); lose("films and sounds"); if (t.ref(15)) picture(t.ref(15), t.at(1).at(1), p); break;
        case Iwa::Group: used.insert(id); if (++deep < 10) for (const quint64 k : t.refs(2)) thing(k, p, after); --deep; break;
        case Iwa::Chart: used.insert(id); lose("charts"); break;
        default: *after << id;
        }
    }
    void block(quint64 id, PaperPen &p, bool inside)
    {
        if (used.contains(id) || !id) return;
        used.insert(id);
        const Msg t = file.get(id);
        const int type = file.type(id);
        if (type == Iwa::Table || type == 6007) {
            QString why;
            const IwaTable k = file.table(id, &why);
            if (!why.isEmpty() || k.old || inside || k.rows > 5000 || k.cols > 60) return lose("some tables");
            return table(k, p);
        }
        if (type == Iwa::Shape) {
            const quint64 words_ = t.ref(4) ? t.ref(4) : t.ref(2);
            const QVector<IwaBlock> text = words_ ? file.text(words_) : QVector<IwaBlock>();
            if (std::any_of(text.cbegin(), text.cend(), [](const IwaBlock &b) { return !b.runs.isEmpty(); })) {
                lose("where text boxes stand: their words are in the text");
                if (++deep < 10) { going = 0; put(text, p, inside); going = 0; }
                --deep;
            } else lose("drawn shapes");
        } else if (type == Iwa::Line) lose("drawn shapes");
    }
    void table(const IwaTable &k, PaperPen &p)
    {
        QVector<qreal> shares;
        double sum = 0;
        for (const double w : k.widths) sum += qMax(1., w);
        for (const double w : k.widths) shares << qMax(1., w) / sum * 100;
        QTextTable *t = p.table(k.rows, k.cols, shares);
        for (const IwaTable::Join &j : k.joins) t->mergeCells(j.r, j.c, j.down, j.across);
        { QTextTableFormat f = t->format(); f.setHeaderRowCount(qMin(k.headRows, qMin(k.rows - 1, 5))); t->setFormat(f); }
        dressTable(t, QStringLiteral("grid"));
        for (int r = 0; r < k.rows; ++r) for (int c = 0; c < k.cols; ++c) {
            const IwaCell *x = k.at(r, c);
            if (!x || t->cellAt(r, c).row() != r || t->cellAt(r, c).column() != c) continue;
            { QTextTableCell cell = t->cellAt(r, c); QTextCharFormat f = cell.format(); if (x->fill.isValid() && x->fill.alpha() > 0) f.setBackground(x->fill); else f.clearBackground(); cell.setFormat(f); }
            if (x->kind == IwaCell::Empty) continue;
            p.cell(t, r, c);
            p.letters.setFontWeight(QFont::Normal);
            p.fresh = true;
            QVector<IwaBlock> text = x->words();
            for (IwaBlock &b : text) { b.p.before = b.p.after = 0; if (!b.marked()) b.p.name.clear(), b.p.key.clear(); }
            going = 0;
            put(text, p, true);
        }
        going = 0;
        p.after(t);
    }

    /** Everything that is named in here and stands on a page, in its order. */
    void standing(const Msg &in, int deep_, QVector<quint64> *out) const
    {
        Msg::Field f;
        for (qsizetype i = 0; deep_ < 6 && in.next(&i, &f);) {
            if (f.wire != 2) continue;
            const Msg k{in.whose, f.d, f.n};
            const quint64 id = k.num(1);
            const int type = id ? file.type(id) : 0;
            if (type == Iwa::Shape || type == Iwa::Line || type == Iwa::Image || type == Iwa::Movie || type == Iwa::Group || type == Iwa::Table || type == 6007 || type == Iwa::Chart) { if (!out->contains(id)) *out << id; }
            else standing(k, deep_ + 1, out);
        }
    }

    QString all(const QString &path)
    {
        if (const QString why = file.open(path); !why.isEmpty()) return why;
        // 10000 is the document. Of all the texts there are its own is the one it names.
        const QVector<quint64> docs = file.of(10000);
        if (docs.isEmpty()) return QStringLiteral("There is no document in it that can be read");
        const Msg doc = file.get(docs.first());
        quint64 body = 0;
        QHash<int, double> reals;
        Msg::Field f;
        for (qsizetype i = 0; doc.next(&i, &f);) {
            if (f.wire == 5) reals.insert(f.id, doc.real(f.id));
            if (f.wire != 2) continue;
            const quint64 id = Msg{doc.whose, f.d, f.n}.num(1);
            if (const int t = file.type(id); !body && (t == 2001 || t == 2005) && file.get(id).num(1) == 0) body = id;
        }
        // The size of the sheet and its margins are numbers one after another.
        for (auto i = reals.cbegin(); i != reals.cend(); ++i) {
            const double w = *i, h = reals.value(i.key() + 1);
            if (w < 200 || h < 200 || w > 3000 || h > 3000 || !reals.contains(i.key() + 1)) continue;
            Section &q = m->s.sections[0];
            q.paper = QSizeF(w, h);
            double e[4];
            bool ok = true;
            for (int k = 0; k < 4; ++k) e[k] = reals.value(i.key() + 2 + k, -1), ok = ok && e[k] >= 0 && e[k] < qMin(w, h) / 2.2;
            if (ok) q.margins = QMarginsF(e[0], e[2], e[1], e[3]);
            break;
        }
        PaperPen p(m);
        p.c.beginEditBlock();
        QVector<IwaBlock> text = body ? file.text(body) : QVector<IwaBlock>();
        const bool empty = std::all_of(text.cbegin(), text.cend(), [](const IwaBlock &b) { return b.runs.isEmpty(); });
        // A page that is laid out by hand has a text too, and nothing in it.
        if (!empty) put(text, p, false);
        QVector<quint64> free;
        for (const quint64 id : file.of(10010)) standing(file.get(id), 0, &free);
        bool some = false;
        for (const quint64 id : std::as_const(free)) {
            if (used.contains(id)) continue;
            QVector<quint64> after;
            const int type = file.type(id);
            if (type == Iwa::Image || type == Iwa::Group || type == Iwa::Movie) p.para(QStringLiteral("Normal"));
            thing(id, p, &after);
            for (const quint64 k : std::as_const(after)) block(k, p, false);
            some = true;
        }
        if (some) lose("where things stand that are placed freely on a page: they come after the text");
        p.c.endEditBlock();
        for (const int kind : {2001, 2005}) for (const quint64 id : file.of(kind)) {
            const Msg t = file.get(id);
            if (t.num(1) == 1 && t.flag(10) && !t.strs(3).join(QString()).remove(QChar(0xfffc)).trimmed().isEmpty()) lose("what stands at the head and the foot of pages");
        }
        *losses << QStringLiteral("much of how the pages look");
        return {};
    }
};

} // namespace

QString readPages(PaperModel *m, const QString &path, QStringList *losses)
{
    Reader r{m, losses, {}, {}, 0, 0, {}, 0};
    return r.all(path);
}
