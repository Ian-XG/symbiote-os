#include "Ole.h"
#include "Paper.h"

#include <QRegularExpression>
#include <QTextTable>

#include <algorithm>

/* .doc, of Word 97 to 2003: [MS-DOC]. Only to be read; saving goes to a .docx.
 * The words, how they look, headings, lists, tables, links and pictures. */

namespace {

struct Letters
{
    bool bold = false, italic = false, under = false, strike = false, hidden = false, special = false, gone = false, data = false;
    int raise = 0, font = -1, caps = 0;
    double size = 10;
    QColor ink;
    quint32 picture = 0;
};
struct Look
{
    int style = 0, align = 0, list = 0, level = 0, before = 0, after = 0, left = 0, first = 0, deep = 0;
    bool table = false, rowEnd = false, innerEnd = false, breaks = false;
    QVector<int> edges;                         // of the cells in this row, in twentieths of a point
    QVector<int> flags;
};
struct Span { quint32 from = 0, to = 0; int style = -1; QByteArray how; };
struct Style { int kind = 0, base = 0xfff, known = 0xfff; QByteArray block, letters; };
struct Run { QString text, link; Letters l; int picture = 0; };
struct Para { QVector<Run> runs; Look look; bool cellEnd = false; };

struct Reader
{
    PaperModel *m;
    QStringList *losses;
    QByteArray main, table, data;
    QVector<Span> letters, blocks;
    QHash<int, Style> styles;
    QStringList fonts;
    QVector<int> lists;                         // ours, for each of theirs
    QHash<quint32, QString> pictures;
    QVector<Para> paras;

    void lose(const char *what) { const QString w = QLatin1String(what); if (!losses->contains(w)) *losses << w; }
    static quint32 number(const QByteArray &b, qsizetype at) { At a(b); a.i = at; return a.u32(); }

    /** Each thing that is said of letters or a paragraph, one after the other. */
    template<class F> static void each(const QByteArray &how, F f)
    {
        At a(how);
        while (a.has(2)) {
            const int op = a.u16(), kind = op >> 13;
            static const int sizes[] = {1, 1, 2, 4, 2, 2, 0, 3};
            int k = sizes[kind];
            if (kind == 6) { k = op == 0xd608 ? a.u16() - 1 : a.u8(); if (op == 0xc615 && k == 255) return; }
            if (!a.has(k) || k < 0) return;
            f(op, a.part(k));
        }
    }
    void apply(const QByteArray &how, Letters *l, const Letters &style) const
    {
        static const QRgb inks[] = {0, 0, 0x0000ff, 0x00ffff, 0x00ff00, 0xff00ff, 0xff0000, 0xffff00, 0xffffff, 0x000080, 0x008080, 0x008000, 0x800080, 0x800000, 0x808000, 0x808080, 0xc0c0c0};
        each(how, [&](int op, At a) {
            const auto on = [&](bool was) { const int v = a.u8(); return v == 0x80 ? was : v == 0x81 ? !was : v != 0; };
            switch (op) {
            case 0x0835: l->bold = on(style.bold); break;
            case 0x0836: l->italic = on(style.italic); break;
            case 0x0837: case 0x2a53: l->strike = on(style.strike); break;
            case 0x083a: l->caps = on(style.caps == 1) ? 1 : 0; break;
            case 0x083b: l->caps = on(style.caps == 2) ? 2 : 0; break;
            case 0x083c: l->hidden = on(style.hidden); break;
            case 0x0855: l->special = on(false); break;
            case 0x0800: l->gone = on(false); break;
            case 0x0806: l->data = on(false); break;
            case 0x2a3e: l->under = a.u8() != 0; break;
            case 0x4a43: l->size = qBound(1, int(a.u16()), 3276) / 2.; break;
            case 0x2a42: { const int c = a.u8(); l->ink = c > 1 && c < 17 ? QColor(QRgb(inks[c])) : QColor(); break; }
            case 0x6870: { const int r = a.u8(), g = a.u8(), b = a.u8(); l->ink = a.u8() ? QColor() : QColor(r, g, b); break; }
            case 0x2a48: { const int v = a.u8(); l->raise = v == 1 ? 1 : v == 2 ? -1 : 0; break; }
            case 0x4a4f: l->font = a.u16(); break;
            case 0x6a03: l->picture = a.u32(); l->special = true; break;
            }
        });
    }
    static void apply(const QByteArray &how, Look *p)
    {
        each(how, [&](int op, At a) {
            switch (op) {
            case 0x2403: case 0x2461: p->align = a.u8(); break;
            case 0x2407: p->breaks = a.u8(); break;
            case 0x2416: p->table = a.u8(); break;
            case 0x2417: p->rowEnd = a.u8(); break;
            case 0x244c: p->innerEnd = a.u8(); break;
            case 0x6649: p->deep = a.i32(); break;
            case 0x260a: p->level = qMin<int>(a.u8(), 8); break;
            case 0x460b: p->list = a.u16(); break;
            case 0xa413: p->before = a.u16(); break;
            case 0xa414: p->after = a.u16(); break;
            case 0x840f: case 0x845e: p->left = a.i16(); break;
            case 0x8411: case 0x8460: p->first = a.i16(); break;
            case 0xd608: {
                const int n = a.u8();
                p->edges.clear(), p->flags.clear();
                if (n > 63) break;
                for (int i = 0; i <= n; ++i) p->edges << a.i16();
                for (int i = 0; i < n; ++i) { At c = a.part(20); p->flags << (c.n ? c.u16() : 0); }
                if (!std::is_sorted(p->edges.cbegin(), p->edges.cend())) p->edges.clear();
                break;
            }
            }
        });
    }

    /** The places that say how the words from one place to another look: pages of half a thousand bytes. */
    QVector<Span> spans(quint32 at, quint32 size, bool block) const
    {
        QVector<Span> out;
        At p(table.mid(at, size));
        const int n = int((p.n - 4) / 8);
        for (int i = 0; i < n && out.size() < 4000000; ++i) {
            p.i = 4 * (n + 1) + 4 * i;
            const QByteArray page = main.mid(qsizetype(p.u32() & 0x3fffff) * 512, 512);
            if (page.size() < 512) continue;
            const int count = uchar(page[511]);
            if (4 * (count + 1) + count * (block ? 13 : 1) > 511) continue;
            for (int k = 0; k < count; ++k) {
                Span s;
                s.from = number(page, 4 * k), s.to = number(page, 4 * k + 4);
                int o = 2 * uchar(page[4 * (count + 1) + k * (block ? 13 : 1)]);
                if (o && o < 510) {
                    int len = uchar(page[o++]);
                    if (block) { len = len ? 2 * len - 1 : 2 * uchar(page[o++]); s.how = page.mid(o, qMin(len, 511 - o)); if (s.how.size() >= 2) { At a(s.how); s.style = a.u16(); s.how.remove(0, 2); } }
                    else s.how = page.mid(o, qMin(len, 511 - o));
                }
                if (s.to > s.from) out << s;
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const Span &a, const Span &b) { return a.from < b.from; });
        return out;
    }
    static const Span *in(const QVector<Span> &all, quint32 at)
    {
        auto i = std::upper_bound(all.cbegin(), all.cend(), at, [](quint32 v, const Span &s) { return v < s.from; });
        return i == all.cbegin() || (--i)->to <= at ? nullptr : &*i;
    }

    void readStyles(const QByteArray &b)
    {
        At a(b);
        At head = a.part(a.u16());
        const int count = head.u16(), base = head.u16();
        for (int i = 0; i < count && a.has(2) && i < 4096; ++i) {
            At s = a.part(a.u16());
            if (s.n < 10) continue;
            Style y;
            y.known = s.u16() & 0xfff;
            const int k = s.u16();
            y.kind = k & 15, y.base = k >> 4;
            const int parts = s.u16() & 15;
            s.i = base;
            s.skip(2 * s.u16() + 2);
            for (int p = 0; p < parts && s.ok(); ++p) {
                if (s.i & 1) s.skip(1);
                const QByteArray how = s.bytes(s.u16());
                if (y.kind == 1 && p == 0) y.block = how.mid(2);
                else if ((y.kind == 1 && p == 1) || (y.kind == 2 && p == 0)) y.letters = how;
            }
            styles.insert(i, y);
        }
    }
    void styled(int i, Letters *l, Look *p) const
    {
        QVector<int> up;
        for (int k = i; styles.contains(k) && up.size() < 12 && !up.contains(k); k = styles[k].base) up.prepend(k);
        for (const int k : up) {
            const Style &s = styles[k];
            if (p) apply(s.block, p);
            if (l) { const Letters was = *l; apply(s.letters, l, was); }
        }
    }
    QString named(int i) const
    {
        for (int turn = 0; styles.contains(i) && turn < 12; ++turn, i = styles[i].base) {
            const int k = styles[i].known;
            if (k >= 1 && k <= 9) return QStringLiteral("Heading%1").arg(qMin(k, 3));
            if (k == 62) return QStringLiteral("Title");
            if (k == 34) return QStringLiteral("Caption");
        }
        return QStringLiteral("Normal");
    }

    void readLists(const QByteArray &b, const QByteArray &uses)
    {
        At a(b);
        const int count = a.u16();
        struct One { qint32 id; bool simple; ListDef d; };
        QVector<One> all;
        for (int i = 0; i < count && a.has(28) && i < 4096; ++i) { One o; o.id = a.i32(); a.skip(22); o.simple = a.u8() & 1; a.u8(); all << o; }
        for (One &o : all)
            for (int k = 0; k < (o.simple ? 1 : 9) && a.has(28); ++k) {
                ListLevel &l = o.d.levels[k];
                const int start = a.i32(), kind = a.u8();
                a.skip(19);
                const int c = a.u8(), p = a.u8();
                a.skip(2);
                Look look;
                apply(a.bytes(p), &look);
                a.skip(c);
                const QString text = a.chars(a.u16(), true);
                static const QHash<int, QString> kinds{{1, "upperRoman"}, {2, "lowerRoman"}, {3, "upperLetter"}, {4, "lowerLetter"}, {23, "bullet"}, {255, "none"}};
                l.kind = kinds.value(kind, QStringLiteral("decimal")), l.start = qBound(0, start, 30000);
                l.text.clear();
                if (kind == 23) { const ushort u = text.isEmpty() ? 0 : text[0].unicode(); l.text = u < 0x20 || u >= 0xe000 || u == 'o' || u == 0xa7 || u == 0xb7 ? (k % 3 == 1 ? QStringLiteral("◦") : k % 3 == 2 ? QStringLiteral("▪") : QStringLiteral("•")) : text.left(2); }
                else for (const QChar q : text.left(60)) l.text += q.unicode() < 9 ? QStringLiteral("%") + QString::number(q.unicode() + 1) : q.unicode() < 0x20 ? QString() : QString(q);
                l.left = look.left > 0 ? qMin(look.left / 20., 400.) : 18 * (k + 1), l.hang = look.first < 0 ? qMin(-look.first / 20., 200.) : 18;
            }
        At u(uses);
        const int n = int(qMin(u.u32(), 4096u));
        for (int i = 0; i < n && u.has(16); ++i) {
            const qint32 id = u.i32();
            u.skip(12);
            int ours = 0;
            for (const One &o : std::as_const(all)) if (o.id == id) { ours = m->newList(o.d); break; }
            lists << ours;
        }
    }

    QString picture(quint32 at)
    {
        const auto had = pictures.constFind(at);
        if (had != pictures.constEnd()) return *had;
        QString name;
        At a(data);
        a.i = at;
        const qint32 size = a.i32();
        const int head = a.u16(), kind = a.i16();
        if (size > head && head >= 68 && qsizetype(at) + size <= data.size()) {
            qsizetype from = qsizetype(at) + head;
            if (kind == 0x66) from += 1 + uchar(data[from]);
            bool old = false;
            const auto all = officePictures(data.mid(from, qsizetype(at) + size - from), &old);
            for (const QByteArray &b : all) if (name.isEmpty()) { name = m->addMedia(b); if (const Media *k = m->media(name); !k || k->size.isEmpty()) name.clear(); }
            if (name.isEmpty()) lose(old ? "pictures of an old kind (.emf and .wmf)" : "some pictures");
        }
        pictures.insert(at, name);
        return name;
    }
    void words(const Run &r, PaperPen &p, const Letters &usual, bool heading)
    {
        const Letters &l = r.l;
        if (r.picture) {
            const QString name = picture(l.picture);
            const Media *k = name.isEmpty() ? nullptr : m->media(name);
            if (!k) return;
            At a(data);
            a.i = qsizetype(l.picture) + 28;
            const int w = a.i16(), h = a.i16(), sx = a.u16(), sy = a.u16();
            QTextImageFormat f;
            f.merge(p.letters);
            f.setObjectType(QTextFormat::ImageObject);
            f.setName(name);
            f.setWidth(qBound(4., w > 0 ? w / 20. * (sx ? sx : 1000) / 1000 : k->size.width() * .75, 1000.));
            f.setHeight(qBound(4., h > 0 ? h / 20. * (sy ? sy : 1000) / 1000 : k->size.height() * .75, 1000.));
            p.c.insertImage(f);
            return;
        }
        p.text(r.text, [&](QTextCharFormat &f) {
            if (l.bold != usual.bold || (l.bold && !heading)) f.setFontWeight(l.bold ? QFont::Bold : QFont::Normal);
            if (l.italic != usual.italic || (l.italic && !heading)) f.setFontItalic(l.italic);
            if (l.under || !r.link.isEmpty()) f.setFontUnderline(true);
            if (l.strike) f.setFontStrikeOut(true);
            if (l.raise) f.setVerticalAlignment(l.raise > 0 ? QTextCharFormat::AlignSuperScript : QTextCharFormat::AlignSubScript);
            if (l.caps) f.setFontCapitalization(l.caps == 2 ? QFont::AllUppercase : QFont::SmallCaps);
            if (l.ink.isValid() && l.ink != usual.ink && l.ink != QColor(Qt::black)) f.setForeground(l.ink);
            if (l.size != usual.size || !heading) f.setFontPointSize(l.size);
            if (const QString n = fonts.value(l.font); !n.isEmpty() && (l.font != usual.font || !heading)) f.setFontFamilies({n});
            if (!r.link.isEmpty()) f.setAnchor(true), f.setAnchorHref(r.link);
        });
    }
    void put(const Para &q, PaperPen &p, bool inCell)
    {
        const QString name = named(q.look.style);
        const bool heading = name != QLatin1String("Normal");
        const int list = q.look.list > 0 && q.look.list <= lists.size() ? lists[q.look.list - 1] : 0;
        const auto how = [&](QTextBlockFormat &b) {
            if (q.look.align) b.setAlignment(q.look.align == 1 ? Qt::AlignHCenter : q.look.align == 2 ? Qt::AlignRight : Qt::AlignJustify);
            if (q.look.breaks && !inCell) b.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
            if (list && !heading) return;
            if (!heading) {
                b.setTopMargin(qMin(q.look.before / 20., 200.)), b.setBottomMargin(qMin(q.look.after / 20., 200.));
                b.setLeftMargin(qBound(0., q.look.left / 20., 400.)), b.setTextIndent(qBound(-200., q.look.first / 20., 200.));
            }
        };
        if (list && !heading) { p.item(list, q.look.level); QTextBlockFormat b = p.c.blockFormat(); how(b); p.c.setBlockFormat(b); }
        else p.para(name, how);
        Letters usual;
        styled(q.look.style, &usual, nullptr);
        for (const Run &r : q.runs) words(r, p, usual, heading);
    }

    /** Rows need not have their cells under one another: they all stand on one set of lines. */
    void grid(qsizetype from, qsizetype to, PaperPen &p)
    {
        struct Cell { QVector<const Para *> in; int col = 0, span = 1; bool under = false, starts = false; };
        struct Row { QVector<Cell> cells; QVector<int> edges, flags; };
        QVector<Row> rows;
        Row now;
        Cell cell;
        for (qsizetype i = from; i < to; ++i) {
            const Para &q = paras[i];
            if (q.look.rowEnd) {
                if (!cell.in.isEmpty()) now.cells << cell;
                now.edges = q.look.edges, now.flags = q.look.flags;
                if (!now.cells.isEmpty()) rows << now;
                now = {}, cell = {};
                continue;
            }
            cell.in << &q;
            if (q.cellEnd) { now.cells << cell; cell = {}; }
        }
        if (!cell.in.isEmpty()) now.cells << cell;
        if (!now.cells.isEmpty()) rows << now;
        if (rows.isEmpty()) return;
        QVector<int> lines;
        for (const Row &r : std::as_const(rows)) if (r.edges.size() == r.cells.size() + 1) lines += r.edges;
        std::sort(lines.begin(), lines.end());
        QVector<int> own;
        for (const int v : std::as_const(lines)) if (own.isEmpty() || v - own.last() > 60) own << v;
        int cols = int(own.size()) - 1;
        bool exact = cols > 0 && cols <= 60;
        if (!exact) { cols = 1; for (const Row &r : std::as_const(rows)) cols = qMax(cols, int(r.cells.size())); cols = qMin(cols, 60); }
        for (Row &r : rows) {
            const bool known = exact && r.edges.size() == r.cells.size() + 1;
            int next = 0;
            for (int k = 0; k < r.cells.size(); ++k) {
                Cell &c = r.cells[k];
                const auto line = [&](int v) { int best = 0; for (int i = 0; i < own.size(); ++i) if (qAbs(own[i] - v) < qAbs(own[best] - v)) best = i; return best; };
                c.col = known ? qMax(next, line(r.edges[k])) : next;
                c.span = known ? qMax(1, line(r.edges[k + 1]) - c.col) : k == r.cells.size() - 1 ? qMax(1, cols - next) : 1;
                if (c.col >= cols) { c.span = 0; continue; }
                c.span = qMin(c.span, cols - c.col);
                const int f = r.flags.value(k);
                c.under = (f & 0x20) && !(f & 0x40), c.starts = f & 0x40;
                next = c.col + c.span;
            }
        }
        QVector<qreal> shares;
        if (exact) { for (int i = 0; i < cols; ++i) shares << qMax(1, own[i + 1] - own[i]); qreal sum = 0; for (const qreal v : std::as_const(shares)) sum += v; for (qreal &v : shares) v = v / sum * 100; }
        else shares.fill(100. / cols, cols);
        QTextTable *t = p.table(int(rows.size()), cols, shares);
        for (int r = 0; r < rows.size(); ++r)
            for (const Cell &c : std::as_const(rows[r].cells)) {
                if (c.under || c.span < 1) continue;
                int down = 1;
                if (c.starts) while (r + down < rows.size() && std::any_of(rows[r + down].cells.cbegin(), rows[r + down].cells.cend(), [&](const Cell &o) { return o.under && o.col == c.col && o.span == c.span; })) ++down;
                if (down > 1 || c.span > 1) t->mergeCells(r, c.col, down, c.span);
            }
        for (int r = 0; r < rows.size(); ++r)
            for (const Cell &c : std::as_const(rows[r].cells)) {
                if (c.under || c.span < 1) continue;
                p.cell(t, r, c.col);
                p.letters.setFontWeight(QFont::Normal);
                p.fresh = true;
                for (const Para *q : c.in) put(*q, p, true);
            }
        dressTable(t, QStringLiteral("grid"));
        p.after(t);
    }

    QString read(const QByteArray &file)
    {
        QString why;
        main = oleStream(file, {QStringLiteral("EncryptedPackage")}, &why);
        if (why.isEmpty()) return QStringLiteral("It is locked with a password, and cannot be read here");
        main = oleStream(file, {QStringLiteral("WordDocument")}, &why);
        if (!why.isEmpty()) return QStringLiteral("There is no document in it that can be read");
        At f(main);
        const int magic = f.u16(), version = f.u16();
        f.i = 10;
        const int flags = f.u16();
        if (magic != 0xa5ec || version < 0xc1) return QStringLiteral("It is from before Word 97, and that cannot be read here");
        if (flags & 0x8100) return QStringLiteral("It is locked with a password, and cannot be read here");
        table = oleStream(file, {flags & 0x200 ? QStringLiteral("1Table") : QStringLiteral("0Table")}, &why);
        if (!why.isEmpty()) return QStringLiteral("The file is damaged");
        QString none;
        data = oleStream(file, {QStringLiteral("Data")}, &none);
        const auto at = [&](int i) { return QPair<quint32, quint32>(number(main, 0x9a + 8 * i), number(main, 0x9e + 8 * i)); };
        const auto block = [&](int i) { const auto [o, n] = at(i); return n < (256u << 20) ? table.mid(o, n) : QByteArray(); };
        const quint32 length = number(main, 0x4c);
        if (number(main, 0x50)) lose("notes under the page");
        if (number(main, 0x54)) lose("what stands at the head and the foot of pages");
        if (number(main, 0x5c)) lose("comments");
        if (number(main, 0x60)) lose("notes at the end");
        if (number(main, 0x64)) lose("text boxes");

        letters = spans(at(12).first, at(12).second, false), blocks = spans(at(13).first, at(13).second, true);
        readStyles(block(1));
        {
            At a(block(15));
            const int n = a.u16();
            a.u16();
            for (int i = 0; i < n && a.has(1) && i < 4096; ++i) { At e = a.part(a.u8()); e.skip(39); fonts << (e.ok() ? e.chars(int((e.n - e.i) / 2), true).section(QChar(u'\0'), 0, 0).left(80) : QString()); }
        }
        // What the levels of lists are follows right after the lists themselves.
        readLists(table.mid(at(73).first, 32 << 20), block(74));

        // The words are in pieces, in the order they are read and not in that of the file.
        struct Piece { quint32 from, to, at; bool narrow; };
        QVector<Piece> pieces;
        {
            At a(block(33));
            while (a.has(1)) {
                const int kind = a.u8();
                if (kind == 1) { a.skip(a.u16()); continue; }
                if (kind != 2) break;
                const quint32 size = a.u32();
                At p = a.part(size);
                const int n = int((p.n - 4) / 12);
                QVector<quint32> cps;
                for (int i = 0; i <= n; ++i) cps << p.u32();
                for (int i = 0; i < n; ++i) { p.u16(); const quint32 fc = p.u32(); p.u16(); if (cps[i + 1] > cps[i]) pieces << Piece{cps[i], cps[i + 1], fc & 0x40000000 ? (fc & 0x3fffffff) / 2 : fc, bool(fc & 0x40000000)}; }
                break;
            }
        }
        if (pieces.isEmpty() && length) return QStringLiteral("The file is damaged");

        static const char16_t upper[] = u"\u20ac\u0081\u201a\u0192\u201e\u2026\u2020\u2021\u02c6\u2030\u0160\u2039\u0152\u008d\u017d\u008f\u0090\u2018\u2019\u201c\u201d\u2022\u2013\u2014\u02dc\u2122\u0161\u203a\u0153\u009d\u017e\u0178";
        Para now;
        struct Field { QString code; bool result = false; };
        QVector<Field> fields;
        const auto link = [&]() -> QString {
            static const QRegularExpression to(QStringLiteral("HYPERLINK\\s+(?:\\\\l\\s+)?\"([^\"]*)\"")), in(QStringLiteral("\\\\l\\s+\"([^\"]*)\""));
            for (const Field &q : std::as_const(fields)) if (q.result) if (const auto k = to.match(q.code); k.hasMatch()) return (in.match(q.code).hasMatch() && q.code.indexOf(QLatin1String("\\l")) < q.code.indexOf(u'"') ? u'#' + k.captured(1) : k.captured(1)).left(4000);
            return {};
        };
        quint32 read = 0;
        for (const Piece &q : std::as_const(pieces)) {
            if (q.from >= length) break;
            const quint32 wide = q.narrow ? 1 : 2, count = qMin(q.to, length) - q.from;
            if (quint64(q.at) + quint64(count) * wide > quint64(main.size())) return QStringLiteral("The file is damaged");
            At a(main);
            a.i = q.at;
            quint32 until = 0;
            Letters l;
            QString href;
            bool change = true;
            for (quint32 i = 0; i < count; ++i) {
                const quint32 fc = q.at + i * wide;
                if (++read > 60000000) return QStringLiteral("The file is too large to open here");
                if (fc >= until) {
                    const Span *s = in(letters, fc), *b = in(blocks, fc);
                    l = Letters();
                    styled(b ? qMax(0, b->style) : 0, &l, nullptr);
                    if (s) { const Letters style = l; apply(s->how, &l, style); }
                    until = qMin(s ? s->to : fc + wide, b ? b->to : fc + wide);
                    if (until <= fc) until = fc + wide;
                    change = true;
                }
                ushort c = q.narrow ? a.u8() : a.u16();
                if (q.narrow && c >= 0x80 && c < 0xa0) c = upper[c - 0x80];
                if (c == 0x13) { if (fields.size() < 50) fields << Field(); continue; }
                if (c == 0x14) { if (!fields.isEmpty()) fields.last().result = true; href = link(), change = true; continue; }
                if (c == 0x15) { if (!fields.isEmpty()) fields.removeLast(); href = link(), change = true; continue; }
                const bool end = c == 0x0d || c == 0x07 || c == 0x0c;
                if (!end && !fields.isEmpty() && !fields.last().result) { if (fields.last().code.size() < 10000) fields.last().code += QChar(c); continue; }
                if (end) {
                    const Span *b = in(blocks, fc);
                    const bool breaks = now.look.breaks;
                    now.look = Look();
                    if (b) { now.look.style = qMax(0, b->style); styled(now.look.style, nullptr, &now.look); apply(b->how, &now.look); }
                    now.look.breaks |= breaks;
                    now.cellEnd = c == 0x07;
                    paras << now;
                    now = Para();
                    change = true;
                    now.look.breaks = c == 0x0c;            // remembered until it ends
                    if (paras.size() > 2000000) return QStringLiteral("The file is too large to open here");
                    continue;
                }
                if (l.hidden || l.gone) { if (l.gone) lose("tracked changes: they are taken as done"); continue; }
                if (l.special && c == 0x01) { if (l.picture && !l.data) { Run r; r.l = l, r.picture = 1; now.runs << r; change = true; } continue; }
                if (l.special && c == 0x08) { lose("drawings"); continue; }
                if (c == 0x0b) c = 0x2028;
                else if (c == 0x1e) c = 0x2011;
                else if (c == 0x1f) c = 0xad;
                else if (c < 0x20 && c != 9) continue;
                if (change || now.runs.isEmpty()) { Run r; r.l = l, r.link = href; now.runs << r; change = false; }
                now.runs.last().text += QChar(c);
            }
        }
        if (!now.runs.isEmpty()) paras << now;
        // The last end of a paragraph is the end of the document, and no line of its own.
        PaperPen p(m);
        p.c.beginEditBlock();
        sheet(at(6));
        for (qsizetype i = 0; i < paras.size();) {
            if (!paras[i].look.table) { put(paras[i], p, false); ++i; continue; }
            qsizetype e = i;
            while (e < paras.size() && paras[e].look.table) ++e;
            grid(i, e, p);
            i = e;
        }
        p.c.endEditBlock();
        *losses << QStringLiteral("much of how the pages look");
        return {};
    }
    void sheet(QPair<quint32, quint32> at)
    {
        At a(table.mid(at.first, at.second));
        const int n = int((a.n - 4) / 16);
        if (n < 1) return;
        a.i = 4 * (n + 1) + 2;
        At s(main);
        s.i = a.u32();
        if (!s.has(2)) return;
        int w = 12240, h = 15840, l = 1800, r = 1800, t = 1440, b = 1440;
        each(s.bytes(s.u16()), [&](int op, At v) {
            switch (op) {
            case 0xb01f: w = v.u16(); break;
            case 0xb020: h = v.u16(); break;
            case 0xb021: l = v.u16(); break;
            case 0xb022: r = v.u16(); break;
            case 0x9023: t = qAbs(int(v.i16())); break;
            case 0x9024: b = qAbs(int(v.i16())); break;
            }
        });
        if (w < 1440 || h < 1440 || w > 31680 || h > 31680 || l + r > w - 720 || t + b > h - 720) return;
        Section &q = m->s.sections[0];
        q.paper = QSizeF(w / 20., h / 20.), q.margins = QMarginsF(l / 20., t / 20., r / 20., b / 20.);
    }
};

} // namespace

QString readDoc(PaperModel *m, const QByteArray &raw, QStringList *losses)
{
    Reader r{m, losses, {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
    return r.read(raw);
}
