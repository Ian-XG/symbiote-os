#include "SheetGrid.h"

#include <QClipboard>
#include <QDataStream>
#include <QDateTime>
#include <QGuiApplication>
#include <QMimeData>
#include <QRegularExpression>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <numeric>

/* What is done to the cells that are chosen. Each is one step to undo. */

static const char *const OWN = "application/x-symbiote-cells";
static constexpr qint64 MOST = 2000000;             // cells touched one by one in a single step

// ── looks ───────────────────────────────────────────────────────────────────
void SheetGrid::restyle(const QString &what, const std::function<void(Style &)> &f)
{
    if (!sheet()) return;
    m_book->run(what, [&] {
        SheetData &s = *sheet();
        QHash<int, int> done;
        const auto turned = [&](int id) {
            const auto i = done.constFind(id);
            if (i != done.constEnd()) return *i;
            Style st = core().style(id);
            f(st);
            return *done.insert(id, core().styleId(st));
        };
        const auto put = [&](int r, int c) {
            Content x = core().content(s, r, c);
            const int to = turned(core().styleAt(s, r, c));
            if (x.style == to) return;
            x.style = to;
            core().put(s, r, c, x);
        };
        for (const Box &b : std::as_const(m_sel)) {
            const bool cols = b.r1 == 0 && b.r2 == MAX_ROWS - 1, rows = b.c1 == 0 && b.c2 == MAX_COLS - 1;
            if (!cols && !rows) {
                if (qint64(b.rows()) * b.cols() > MOST) continue;
                for (int c = b.c1; c <= b.c2; ++c) for (int r = b.r1; r <= b.r2; ++r) put(r, c);
                continue;
            }
            // A whole column has a look of its own; only cells with another are touched.
            Meta m = s.meta;
            if (cols) for (int c = b.c1; c <= b.c2; ++c) m.colStyles[c] = turned(m.colStyles.value(c));
            else for (int r = b.r1; r <= b.r2; ++r) m.rowStyles[r] = turned(m.rowStyles.value(r));
            QList<QPair<int, int>> own;
            s.each(b, [&](int r, int c, Cell &x) { if (x.style >= 0) own << qMakePair(r, c); });
            if (cols) for (auto i = s.meta.rowStyles.begin(); i != s.meta.rowStyles.end(); ++i) for (int c = b.c1; c <= qMin(b.c2, 200); ++c) own << qMakePair(i.key(), c);
            else for (auto i = s.meta.colStyles.begin(); i != s.meta.colStyles.end(); ++i) for (int r = b.r1; r <= b.r2 && r < b.r1 + 1000; ++r) own << qMakePair(r, i.key());
            for (const auto &q : own) put(q.first, q.second);
            core().setMeta(s, m);
        }
        fitRows(bounded(whole()));
    });
}

void SheetGrid::setLook(const QString &what, const QVariant &v)
{
    const auto color = [&] { const QColor c = v.value<QColor>(); return c.isValid() && c.alpha() ? c.rgb() | 0xff000000u : 0u; };
    const QString s = v.toString();
    const bool on = v.toBool();
    if (what == QLatin1String("bold")) restyle(QStringLiteral("Bold"), [&](Style &x) { x.bold = on; });
    else if (what == QLatin1String("italic")) restyle(QStringLiteral("Italic"), [&](Style &x) { x.italic = on; });
    else if (what == QLatin1String("underline")) restyle(QStringLiteral("Underline"), [&](Style &x) { x.underline = on; });
    else if (what == QLatin1String("strike")) restyle(QStringLiteral("Strike through"), [&](Style &x) { x.strike = on; });
    else if (what == QLatin1String("wrap")) restyle(QStringLiteral("Wrap"), [&](Style &x) { x.wrap = on; });
    else if (what == QLatin1String("size")) restyle(QStringLiteral("Size"), [&](Style &x) { const double d = qBound(4.0, v.toDouble(), 200.0); x.size = d == core().size ? 0 : d; });
    else if (what == QLatin1String("font")) restyle(QStringLiteral("Font"), [&](Style &x) { x.font = s; });
    else if (what == QLatin1String("ink")) restyle(QStringLiteral("Colour"), [&](Style &x) { x.ink = color(); });
    else if (what == QLatin1String("fill")) restyle(QStringLiteral("Fill"), [&](Style &x) { x.fill = color(); });
    else if (what == QLatin1String("format")) restyle(QStringLiteral("Number format"), [&](Style &x) { x.format = s; });
    else if (what == QLatin1String("indent")) restyle(QStringLiteral("Indent"), [&](Style &x) { x.indent = quint8(qBound(0, x.indent + v.toInt(), 30)); if (x.h == Style::General || x.h == Style::Center) x.h = Style::Left; });
    else if (what == QLatin1String("turn")) restyle(QStringLiteral("Turn"), [&](Style &x) { x.turn = qint16(v.toInt() == 255 ? 255 : qBound(-90, v.toInt(), 90)); });
    else if (what == QLatin1String("h")) {
        const int k = int(QStringList{"", "left", "center", "right", "fill", "justify", "across"}.indexOf(s));
        restyle(QStringLiteral("Align"), [&](Style &x) { x.h = x.h == Style::H(qMax(0, k)) ? Style::General : Style::H(qMax(0, k)); });
    } else if (what == QLatin1String("v")) {
        const int k = int(QStringList{"bottom", "middle", "top"}.indexOf(s));
        restyle(QStringLiteral("Align"), [&](Style &x) { x.v = Style::V(qMax(0, k)); });
    }
}

/** More or fewer digits after the point, whatever the format is. */
void SheetGrid::setPlaces(int more)
{
    static const QRegularExpression digits(QStringLiteral("0(\\.0+)?(?=[^0#]|$)"));
    restyle(more > 0 ? QStringLiteral("More digits") : QStringLiteral("Fewer digits"), [&](Style &x) {
        if (x.format.isEmpty()) x.format = more > 0 ? QStringLiteral("0.0") : QStringLiteral("0");
        else if (!isDateFormat(x.format) && x.format != QLatin1String("@")) {
            QStringList parts = x.format.split(u';');
            for (QString &p : parts) {
                const auto m = digits.match(p);
                if (!m.hasMatch()) continue;
                const int now = qMax(0, int(m.captured(1).size()) - 1), to = qBound(0, now + more, 20);
                p.replace(m.capturedStart(), m.capturedLength(), u'0' + (to ? u'.' + QString(to, u'0') : QString()));
            }
            x.format = parts.join(u';');
        }
    });
}

void SheetGrid::setBorders(const QString &where, int kind, const QColor &c)
{
    if (!sheet()) return;
    const Edge e{Edge::Kind(kind), c.isValid() && c.alpha() ? c.rgb() | 0xff000000u : 0};
    m_book->run(QStringLiteral("Borders"), [&] {
        SheetData &s = *sheet();
        for (const Box &whole : std::as_const(m_sel)) {
            const Box b = bounded(whole, true);
            if (qint64(b.rows()) * b.cols() > MOST / 4) continue;
            for (int cc = b.c1; cc <= b.c2; ++cc)
                for (int r = b.r1; r <= b.r2; ++r) {
                    Content x = core().content(s, r, cc);
                    Style st = core().style(core().styleAt(s, r, cc));
                    if (where == QLatin1String("none")) st.left = st.right = st.top = st.bottom = {};
                    const bool all = where == QLatin1String("all"), out = where == QLatin1String("outer"), in = where == QLatin1String("inner");
                    if (all || (out && r == b.r1) || (in && r > b.r1) || (where == QLatin1String("top") && r == b.r1)) st.top = e;
                    if (all || (out && r == b.r2) || (in && r < b.r2) || (where == QLatin1String("bottom") && r == b.r2)) st.bottom = e;
                    if (all || (out && cc == b.c1) || (in && cc > b.c1) || (where == QLatin1String("left") && cc == b.c1)) st.left = e;
                    if (all || (out && cc == b.c2) || (in && cc < b.c2) || (where == QLatin1String("right") && cc == b.c2)) st.right = e;
                    x.style = core().styleId(st);
                    core().put(s, r, cc, x);
                }
        }
    });
}

template<class F> void SheetGrid::eachChosen(F f, bool)
{
    QList<QPair<int, int>> all;
    for (const Box &b : std::as_const(m_sel)) sheet()->each(b, [&](int r, int c, Cell &) { all << qMakePair(r, c); });
    for (const auto &q : all) f(q.first, q.second);
}

void SheetGrid::clearCells(bool looks, bool words)
{
    if (!sheet()) return;
    m_book->run(looks && !words ? QStringLiteral("Clear the look") : QStringLiteral("Clear"), [&] {
        SheetData &s = *sheet();
        eachChosen([&](int r, int c) {
            Content x = words ? Content() : core().content(s, r, c);
            x.style = looks ? -1 : s.at(r, c) ? s.at(r, c)->style : -1;
            if (words && s.at(r, c) && s.at(r, c)->spilt) return;
            core().put(s, r, c, x);
        });
        if (looks) {
            Meta m = s.meta;
            for (const Box &b : std::as_const(m_sel)) {
                if (b.r1 == 0 && b.r2 == MAX_ROWS - 1) for (int c = b.c1; c <= b.c2; ++c) m.colStyles.remove(c);
                if (b.c1 == 0 && b.c2 == MAX_COLS - 1) for (int r = b.r1; r <= b.r2; ++r) m.rowStyles.remove(r);
            }
            core().setMeta(s, m);
        }
    });
}

/** Rows make themselves as high as what is in them, unless somebody has set them. */
void SheetGrid::fitRows(const Box &b)
{
    SheetData &s = *sheet();
    if (b.rows() > 20000) return;
    measure();
    m_painter->zoom = 1;
    Meta m = s.meta;
    bool any = false;
    for (int r = b.r1; r <= b.r2; ++r) {
        if (m.heights.contains(r)) continue;
        const double h = m_painter->wantsHeight(s, r, m_cols), was = m.grown.value(r);
        if (h > m.rowHeight ? h != was : was != 0) {
            if (h > m.rowHeight) m.grown[r] = h; else m.grown.remove(r);
            any = true;
        }
    }
    if (any) core().setMeta(s, m);
}

void SheetGrid::fitCells(bool rows)
{
    m_book->run(QStringLiteral("Fit"), [&] {
        SheetData &s = *sheet();
        m_painter->zoom = 1;
        Meta m = s.meta;
        for (const Box &w : std::as_const(m_sel)) {
            const Box b = bounded(w);
            if (rows) for (int r = b.r1; r <= b.r2; ++r) { m.heights.remove(r); const double h = m_painter->wantsHeight(s, r, m_cols); if (h > m.rowHeight) m.grown[r] = h; else m.grown.remove(r); }
            else for (int c = b.c1; c <= b.c2; ++c) { const double x = m_painter->wantsWidth(s, c); if (x > 0) m.widths[c] = qMax(24.0, x + (m.filter.on && c >= m.filter.box.c1 && c <= m.filter.box.c2 ? 14 : 0)); else m.widths.remove(c); }
        }
        core().setMeta(s, m);
    });
}

void SheetGrid::fitAll()
{
    SheetData &s = *sheet();
    if (!s.meta.widths.isEmpty()) return;
    int r = 0, c = 0;
    s.used(&r, &c);
    m_painter->zoom = 1;
    for (int i = 0; i < qMin(c, 200); ++i)
        if (const double w = m_painter->wantsWidth(s, i, 2000); w > s.meta.colWidth) s.meta.widths[i] = qMin(360.0, w);
    changed();
}

void SheetGrid::resizeCells(bool rows, double size)
{
    m_book->run(rows ? QStringLiteral("Row height") : QStringLiteral("Column width"), [&] {
        SheetData &s = *sheet();
        Meta m = s.meta;
        for (const Box &b : std::as_const(m_sel)) {
            if (rows && b.rows() == MAX_ROWS) { m.rowHeight = qMax(4.0, size); m.heights.clear(); m.grown.clear(); continue; }
            if (!rows && b.cols() == MAX_COLS) { m.colWidth = qMax(4.0, size); m.widths.clear(); continue; }
            for (int i = rows ? b.r1 : b.c1; i <= (rows ? b.r2 : b.c2); ++i) {
                if (rows ? m_rows.size(i) <= 0 : m_cols.size(i) <= 0) continue;
                // To nothing means away; that can be brought back.
                if (size < 2) (rows ? m.hiddenRows : m.hiddenCols)[i] = Meta::ByHand;
                else (rows ? m.heights : m.widths)[i] = size;
            }
        }
        core().setMeta(s, m);
    });
}

// ── rows and columns ────────────────────────────────────────────────────────
void SheetGrid::insertCells(bool rows, bool after)
{
    const Box b = whole();
    const int n = rows ? b.rows() : b.cols(), at = after ? (rows ? b.r2 : b.c2) + 1 : rows ? b.r1 : b.c1;
    if (n > 100000 || n == (rows ? MAX_ROWS : MAX_COLS)) return;
    bool ok = true;
    m_book->run(rows ? QStringLiteral("Insert rows") : QStringLiteral("Insert columns"), [&] {
        SheetData &s = *sheet();
        ok = core().shift(s, rows, at, n);
        if (!ok || !at) return;
        // They look like what stands before them.
        Meta m = s.meta;
        for (int i = at; i < at + n; ++i) {
            if (!rows && m.widths.contains(at - 1)) m.widths[i] = m.widths[at - 1];
            auto &st = rows ? m.rowStyles : m.colStyles;
            if (st.contains(at - 1)) st[i] = st[at - 1];
        }
        core().setMeta(s, m);
        QList<QPair<int, int>> like;
        s.each(rows ? Box{at - 1, 0, at - 1, MAX_COLS - 1} : Box{0, at - 1, MAX_ROWS - 1, at - 1}, [&](int r, int c, Cell &x) { if (x.style > 0) like << qMakePair(r, c); });
        for (const auto &q : like)
            for (int i = at; i < at + n && qint64(like.size()) * n < MOST; ++i) {
                Content x;
                x.style = s.at(q.first, q.second)->style;
                core().put(s, rows ? i : q.first, rows ? q.second : i, x);
            }
    });
    if (!ok) emit said(rows ? QStringLiteral("There is no room: something stands in the last rows") : QStringLiteral("There is no room: something stands in the last columns"));
}

void SheetGrid::deleteCells(bool rows)
{
    QList<Box> all = m_sel;
    std::sort(all.begin(), all.end(), [rows](const Box &a, const Box &b) { return rows ? a.r1 > b.r1 : a.c1 > b.c1; });
    m_book->run(rows ? QStringLiteral("Delete rows") : QStringLiteral("Delete columns"), [&] {
        int last = rows ? MAX_ROWS : MAX_COLS;
        for (const Box &w : std::as_const(all)) {
            Box b = w;
            if (rows && b.rows() == MAX_ROWS) b = bounded(b, true);
            if (!rows && b.cols() == MAX_COLS) b = bounded(b, true);
            const int from = rows ? b.r1 : b.c1, to = qMin(last, (rows ? b.r2 : b.c2) + 1);
            if (to > from) core().shift(*sheet(), rows, from, from - to);
            last = from;
        }
    });
    const Box b = all.last();
    chooseBox(rows ? Box{b.r1, 0, b.r1, MAX_COLS - 1} : Box{0, b.c1, MAX_ROWS - 1, b.c1}, rows ? b.r1 : m_r, rows ? m_c : b.c1);
    if (all.size() == 1 && !(rows ? b.c2 == MAX_COLS - 1 && b.c1 == 0 : b.r2 == MAX_ROWS - 1 && b.r1 == 0)) choose(b.r1, b.c1);
}

void SheetGrid::hideCells(bool rows, bool hide)
{
    m_book->run(hide ? QStringLiteral("Hide") : QStringLiteral("Show"), [&] {
        SheetData &s = *sheet();
        Meta m = s.meta;
        auto &h = rows ? m.hiddenRows : m.hiddenCols;
        for (const Box &b : std::as_const(m_sel)) {
            const int from = rows ? b.r1 : b.c1, to = rows ? b.r2 : b.c2;
            if (hide) { if (to - from < 100000) for (int i = from; i <= to; ++i) h[i] |= Meta::ByHand; continue; }
            // One further on each side: what is hidden cannot be chosen.
            for (auto i = h.begin(); i != h.end();)
                if (i.key() >= from - 1 && i.key() <= to + 1) { for (int k = i.key(); h.contains(k) && k > from - 2; --k) {} i = h.erase(i); } else ++i;
            for (int k = from - 2; h.contains(k); --k) h.remove(k);
            for (int k = to + 2; h.contains(k); ++k) h.remove(k);
        }
        core().setMeta(s, m);
    });
}

void SheetGrid::freeze(int how)
{
    m_book->run(how ? QStringLiteral("Freeze") : QStringLiteral("Let go"), [&] {
        Meta m = sheet()->meta;
        m.freezeRows = how == 2 ? 1 : how == 1 ? qMin(m_r, 200) : 0;
        m.freezeCols = how == 3 ? 1 : how == 1 ? qMin(m_c, 50) : 0;
        core().setMeta(*sheet(), m);
    });
    setContentX(how == 3 ? m_x : 0);
    setContentY(how == 2 ? m_y : 0);
}

void SheetGrid::merge(bool on)
{
    int lost = 0;
    m_book->run(on ? QStringLiteral("Merge") : QStringLiteral("Split"), [&] {
        SheetData &s = *sheet();
        Meta m = s.meta;
        for (const Box &w : std::as_const(m_sel)) {
            const Box b = on ? bounded(w, true) : w;
            m.merges.erase(std::remove_if(m.merges.begin(), m.merges.end(), [&](const Box &x) { return x.meets(b); }), m.merges.end());
            if (!on || (b.rows() == 1 && b.cols() == 1)) continue;
            // The first thing in it stays, in the first cell.
            QList<QPair<int, int>> full;
            s.each(b, [&](int r, int c, Cell &x) { if (x.holds() && !x.spilt) full << qMakePair(r, c); });
            std::sort(full.begin(), full.end());
            for (int i = 0; i < full.size(); ++i) {
                Content x = core().content(s, full[i].first, full[i].second);
                Content none;
                none.style = x.style;
                if (!i && full[i] != qMakePair(b.r1, b.c1)) { core().put(s, b.r1, b.c1, x); core().put(s, full[i].first, full[i].second, none); }
                else if (i) { core().put(s, full[i].first, full[i].second, none); ++lost; }
            }
            m.merges << b;
        }
        core().setMeta(s, m);
    });
    if (lost) emit said(QStringLiteral("Only the first of the values stays in a merged cell. Undo brings the others back"));
    changed();
}

// ── copying ─────────────────────────────────────────────────────────────────
static QDataStream &operator<<(QDataStream &o, const Edge &e) { return o << quint8(e.kind) << e.color; }
static QDataStream &operator>>(QDataStream &i, Edge &e) { quint8 k = 0; i >> k >> e.color; e.kind = Edge::Kind(k > Edge::Hair ? 0 : k); return i; }
static QDataStream &operator<<(QDataStream &o, const Style &s)
{
    return o << s.format << s.font << s.size << s.bold << s.italic << s.strike << s.wrap << s.underline << s.ink << s.fill << s.left << s.right << s.top << s.bottom << quint8(s.h) << quint8(s.v) << s.indent << s.turn;
}
static QDataStream &operator>>(QDataStream &i, Style &s)
{
    quint8 h = 0, v = 0;
    i >> s.format >> s.font >> s.size >> s.bold >> s.italic >> s.strike >> s.wrap >> s.underline >> s.ink >> s.fill >> s.left >> s.right >> s.top >> s.bottom >> h >> v >> s.indent >> s.turn;
    s.h = Style::H(h > Style::Across ? 0 : h), s.v = Style::V(v > Style::Top ? 0 : v);
    s.size = std::isfinite(s.size) ? qBound(0.0, s.size, 409.0) : 0;
    return i;
}

QMimeData *SheetGrid::carry(const Box &b) const
{
    const SheetData &s = *sheet();
    QString text, html = QStringLiteral("<table>");
    QByteArray own;
    QDataStream o(&own, QIODevice::WriteOnly);
    o.setVersion(QDataStream::Qt_6_0);
    QList<int> rows;
    for (int r = b.r1; r <= b.r2; ++r) if (!(s.meta.hiddenRows.value(r) & Meta::ByFilter)) rows << r;
    o << quint32(0x53594d43) << QStringLiteral("%1").arg(m_taken.token) << qint32(rows.size()) << qint32(b.cols()) << qint32(b.r1) << qint32(b.c1);
    QHash<int, int> known;
    for (const int r : std::as_const(rows)) {
        QStringList line;
        html += QLatin1String("<tr>");
        for (int c = b.c1; c <= b.c2; ++c) {
            const Content x = core().content(s, r, c);
            const int id = core().styleAt(s, r, c);
            const Style &st = core().style(id);
            const QString seen = core().shown(s, r, c);
            line << seen;
            html += QStringLiteral("<td%1>").arg(st.bold || st.fill ? QStringLiteral(" style=\"%1%2\"").arg(st.bold ? QStringLiteral("font-weight:bold;") : QString(), st.fill ? QStringLiteral("background:#%1").arg(st.fill & 0xffffff, 6, 16, QLatin1Char('0')) : QString()) : QString())
                + seen.toHtmlEscaped().replace(u'\n', QLatin1String("<br>")) + QLatin1String("</td>");
            // The formula as it stands at its own place, and its value for where that is not wanted.
            const Cell *k = s.at(r, c);
            const Value v = k ? k->value() : Value();
            o << quint8(x.kind) << x.n << x.s << quint8(v.kind) << v.n << v.s;
            const bool first = !known.contains(id);
            o << first;
            if (first) { known.insert(id, int(known.size())); o << st; } else o << qint32(known[id]);
        }
        html += QLatin1String("</tr>");
        text += joinText(line, u'\t') + u'\n';
    }
    auto *m = new QMimeData;
    m->setText(rows.size() == 1 && b.cols() == 1 ? core().shown(s, b.r1, b.c1) : text);
    m->setHtml(html + QLatin1String("</table>"));
    m->setData(QLatin1String(OWN), own);
    return m;
}

void SheetGrid::copy(bool cut)
{
    if (!sheet()) return;
    if (m_sel.size() > 1) { emit said(QStringLiteral("Only one block at a time can be copied")); return; }
    const Box b = bounded(whole(), true);
    if (qint64(b.rows()) * b.cols() > MOST) { emit said(QStringLiteral("That is too much to copy at once")); return; }
    m_taken.token = QUuid::createUuid().toString(QUuid::Id128);
    m_taken.sheet = sheet()->id;
    m_taken.box = b;
    m_taken.cut = cut;
    m_taken.on = true;
    QGuiApplication::clipboard()->setMimeData(carry(b));
    update();
}

void SheetGrid::putBlock(int r, int c, const std::vector<std::vector<Content>> &block, bool words, bool looks)
{
    SheetData &s = *sheet();
    for (size_t i = 0; i < block.size(); ++i)
        for (size_t k = 0; k < block[i].size(); ++k) {
            const int rr = r + int(i), cc = c + int(k);
            if (rr >= MAX_ROWS || cc >= MAX_COLS) continue;
            Content x = words ? block[i][k] : core().content(s, rr, cc);
            x.style = looks ? block[i][k].style : s.at(rr, cc) ? s.at(rr, cc)->style : -1;
            core().put(s, rr, cc, x);
        }
}

/** Cells that are moved take with them all that refers to them. */
void SheetGrid::moveBlock(SheetData &from, const Box &b, SheetData &to, int r, int c)
{
    const int dr = r - b.r1, dc = c - b.c1;
    const QString was = from.meta.name, now = to.meta.name;
    const auto follow = [&](const QString &f, const QString &home, const QString &newHome) {
        return rewriteFormula(f, [&](Ref &q) {
            const QString on = q.sheet.isEmpty() ? home : q.sheet;
            if (!on.compare(was, Qt::CaseInsensitive) && !q.wholeCols && !q.wholeRows && q.r1 >= b.r1 && q.r2 <= b.r2 && q.c1 >= b.c1 && q.c2 <= b.c2) {
                q.r1 += dr, q.r2 += dr, q.c1 += dc, q.c2 += dc;
                q.sheet = now.compare(newHome, Qt::CaseInsensitive) ? now : QString();
            } else if (home != newHome) {
                q.sheet = on.compare(newHome, Qt::CaseInsensitive) ? on : QString();
            }
            return true;
        });
    };
    struct One { SheetData *s; int r, c; Content x; };
    std::vector<One> all;
    for (const SheetP &s : core().sheets)
        s->each({0, 0, MAX_ROWS - 1, MAX_COLS - 1}, [&](int rr, int cc, Cell &x) {
            const bool moves = s.get() == &from && b.has(rr, cc);
            if (moves) {
                Content y = core().content(from, rr, cc);
                if (y.kind == Content::Formula) y.s = follow(y.s, was, now);
                all.push_back({&to, rr + dr, cc + dc, y});
            } else if (x.f && !(s.get() == &to && rr >= r && rr < r + b.rows() && cc >= c && cc < c + b.cols())) {
                bool uses = false;
                for (Ref q : x.f->t->refs) uses = uses || (settled(&q, rr - x.f->t->r, cc - x.f->t->c) && b.meets({q.r1, q.c1, q.r2, q.c2}));
                if (!uses) return;
                Content y = core().content(*s, rr, cc);
                y.s = follow(y.s, s->meta.name, s->meta.name);
                all.push_back({s.get(), rr, cc, y});
            }
        });
    QList<QPair<int, int>> old;
    from.each(b, [&](int rr, int cc, Cell &) { old << qMakePair(rr, cc); });
    for (const auto &q : old) core().put(from, q.first, q.second, {});
    old.clear();
    to.each({r, c, r + b.rows() - 1, c + b.cols() - 1}, [&](int rr, int cc, Cell &) { old << qMakePair(rr, cc); });
    for (const auto &q : old) core().put(to, q.first, q.second, {});
    for (const One &o : all) core().put(*o.s, o.r, o.c, o.x);
    Meta m = from.meta;
    QList<Box> with;
    for (int i = int(m.merges.size()) - 1; i >= 0; --i)
        if (b.has(m.merges[i].r1, m.merges[i].c1) && b.has(m.merges[i].r2, m.merges[i].c2)) with << m.merges.takeAt(i);
    if (with.isEmpty()) return;
    core().setMeta(from, m);
    m = to.meta;
    for (const Box &w : with) m.merges << Box{w.r1 + dr, w.c1 + dc, w.r2 + dr, w.c2 + dc};
    core().setMeta(to, m);
}

void SheetGrid::paste(const QString &what)
{
    if (!sheet()) return;
    const QMimeData *m = QGuiApplication::clipboard()->mimeData();
    if (!m) return;
    const bool values = what == QLatin1String("values"), looks = what == QLatin1String("looks"), turned = what == QLatin1String("turned"), linked = what == QLatin1String("linked");
    const Box at = whole();
    std::vector<std::vector<Content>> block;
    int fromR = 0, fromC = 0;
    bool own = false;
    if (m->hasFormat(QLatin1String(OWN))) {
        QByteArray b = m->data(QLatin1String(OWN));
        QDataStream i(&b, QIODevice::ReadOnly);
        i.setVersion(QDataStream::Qt_6_0);
        quint32 magic = 0;
        QString token;
        qint32 rows = 0, cols = 0, r0 = 0, c0 = 0;
        i >> magic >> token >> rows >> cols >> r0 >> c0;
        if (magic == 0x53594d43 && rows > 0 && cols > 0 && rows <= MAX_ROWS && cols <= MAX_COLS && qint64(rows) * cols <= MOST && r0 >= 0 && c0 >= 0) {
            if (m_taken.on && m_taken.cut && token == m_taken.token && !values && !looks) {
                SheetP from = core().byId(m_taken.sheet);
                if (from && at.r1 + rows <= MAX_ROWS && at.c1 + cols <= MAX_COLS) {
                    m_book->run(QStringLiteral("Move cells"), [&] { moveBlock(*from, m_taken.box, *sheet(), at.r1, at.c1); });
                    m_taken = {};
                    chooseBox({at.r1, at.c1, at.r1 + rows - 1, at.c1 + cols - 1}, at.r1, at.c1);
                    return;
                }
            }
            QList<int> styles;
            block.resize(size_t(rows));
            for (int r = 0; r < rows && i.status() == QDataStream::Ok; ++r)
                for (int c = 0; c < cols && i.status() == QDataStream::Ok; ++c) {
                    quint8 kind = 0, vk = 0;
                    Content x;
                    Value v;
                    bool first = false;
                    i >> kind >> x.n >> x.s >> vk >> v.n >> v.s >> first;
                    x.kind = Content::Kind(kind > Content::Formula ? 0 : kind);
                    v.kind = Value::Kind(vk > Value::Error ? 0 : vk);
                    if (first) { Style st; i >> st; styles << core().styleId(st); x.style = styles.last(); }
                    else { qint32 k = 0; i >> k; x.style = styles.value(k); }
                    if (x.s.size() > 32767 || !std::isfinite(x.n)) x = {};
                    if (values) { const int k = x.style; x = Content::of(v, k); }
                    if (linked) { const int k = x.style; x = Content::formula(columnName(c0 + c) + QString::number(r0 + r + 1), k); }
                    block[size_t(r)].push_back(x);
                }
            own = i.status() == QDataStream::Ok;
            fromR = linked ? at.r1 : r0, fromC = linked ? at.c1 : c0;
        }
    }
    if (!own) {
        if (looks || linked) return;
        block.clear();
        const QString text = m->text();
        QList<QStringList> rows;
        if (m->hasHtml() && !text.contains(u'\t')) rows = tableOf(m->html());
        if (rows.isEmpty()) rows = splitText(text, u'\t', MOST);
        if (rows.isEmpty()) return;
        for (const QStringList &r : std::as_const(rows)) {
            block.emplace_back();
            for (const QString &f : r) {
                QString format;
                // From elsewhere come words and numbers, never formulas that run by themselves.
                const Value v = f.startsWith(u'=') ? Value::text(f) : understand(f, &format);
                Content x = Content::of(v);
                if (!format.isEmpty()) { Style st; st.format = format; x.style = core().styleId(st); }
                block.back().push_back(x);
            }
        }
    }
    if (block.empty() || block[0].empty()) return;
    size_t wide = 0;
    for (const auto &r : block) wide = qMax(wide, r.size());
    for (auto &r : block) r.resize(wide);
    if (turned) {
        std::vector<std::vector<Content>> t(wide, std::vector<Content>(block.size()));
        for (size_t r = 0; r < block.size(); ++r) for (size_t c = 0; c < wide; ++c) t[c][r] = block[r][c];
        block.swap(t);
        wide = block[0].size();
    }
    const int rows = int(block.size()), cols = int(wide);
    // Over a larger choice it is repeated.
    const Box to = bounded(at, true);
    const int downs = at.rows() % rows == 0 && at.rows() < MAX_ROWS ? at.rows() / rows : at.rows() == MAX_ROWS ? qMax(1, to.rows() / rows) : 1;
    const int rights = at.cols() % cols == 0 && at.cols() < MAX_COLS ? at.cols() / cols : at.cols() == MAX_COLS ? qMax(1, to.cols() / cols) : 1;
    if (qint64(downs) * rights * rows * cols > MOST) { emit said(QStringLiteral("That is too much to paste at once")); return; }
    const bool cut = at.r1 + rows > MAX_ROWS || at.c1 + cols > MAX_COLS;
    m_book->run(QStringLiteral("Paste"), [&] {
        for (int i = 0; i < downs; ++i)
            for (int k = 0; k < rights; ++k) {
                const int r = at.r1 + i * rows, c = at.c1 + k * cols;
                auto now = block;
                for (int a = 0; a < rows; ++a)
                    for (int b = 0; b < cols; ++b) {
                        Content &x = now[size_t(a)][size_t(b)];
                        if (x.kind == Content::Formula) x.s = SheetCore::carried(x.s, linked ? 0 : turned ? r + a - fromR - b : r - fromR, linked ? 0 : turned ? c + b - fromC - a : c - fromC);
                        if (!own && x.style < 0 && sheet()->at(r + a, c + b)) x.style = sheet()->at(r + a, c + b)->style;
                    }
                putBlock(r, c, now, !looks, !values);
            }
        core().recalc();
        fitRows({at.r1, at.c1, qMin(MAX_ROWS, at.r1 + downs * rows) - 1, at.c1 + cols - 1});
    });
    if (cut) emit said(QStringLiteral("Not all of it had room before the end of the sheet"));
    const Box b{at.r1, at.c1, qMin(MAX_ROWS, at.r1 + downs * rows) - 1, qMin(MAX_COLS, at.c1 + rights * cols) - 1};
    m_ar = b.r1, m_ac = b.c1, m_er = b.r2, m_ec = b.c2;
    chooseBox(b, b.r1, b.c1);
    if (!m_taken.cut) return;
    m_taken.on = false;
}

// ── filling ─────────────────────────────────────────────────────────────────
/** What comes after these: 1, 2, 3; Monday, Tuesday; Q1, Q2; host 7, host 8. */
void SheetGrid::series(const std::vector<Content> &from, std::vector<Content> &to, bool back, bool across, int, int)
{
    static const QList<QStringList> lists{{"Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"}, {"Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"},
        {"January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December"}, {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"}};
    static const QRegularExpression tail(QStringLiteral("^(.*?)(\\d{1,9})(\\D*)$"));
    const int n = int(from.size());
    std::vector<int> nums;
    for (int i = 0; i < n; ++i) if (from[size_t(i)].kind == Content::Number) nums.push_back(i);
    const bool dates = !nums.empty() && from[size_t(nums[0])].style >= 0 && isDateFormat(core().style(from[size_t(nums[0])].style).format);
    double slope = dates ? 1 : 0, start = nums.empty() ? 0 : from[size_t(nums[0])].n;
    bool months = false;
    int monthStep = 1;
    if (nums.size() > 1 && nums.size() == size_t(n)) {
        // The straight line that fits best; through two of them, both.
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (const int i : nums) { sx += i; sy += from[size_t(i)].n; sxx += double(i) * i; sxy += i * from[size_t(i)].n; }
        slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        start = (sy - slope * sx) / n;
        if (dates) {
            int y0, m0, d0, y1, m1, d1;
            fromDateNumber(from[0].n, &y0, &m0, &d0);
            fromDateNumber(from[1].n, &y1, &m1, &d1);
            months = d0 == d1 && (y1 * 12 + m1) != (y0 * 12 + m0);
            monthStep = y1 * 12 + m1 - y0 * 12 - m0;
        }
    }
    const bool line = nums.size() == size_t(n) && (n > 1 || dates);
    for (size_t k = 0; k < to.size(); ++k) {
        const int at = back ? -int(k) - 1 : n + int(k), i = ((at % n) + n) % n;
        Content x = from[size_t(i)];
        const int by = (at - i) / n;
        if (x.kind == Content::Formula) {
            x.s = SheetCore::carried(x.s, across ? 0 : at - i, across ? at - i : 0);
        } else if (x.kind == Content::Number && line) {
            if (months) { int y, m, d; fromDateNumber(from[0].n, &y, &m, &d); x.n = dateNumber(y, m + monthStep * at, d); }
            else x.n = joinedNumber(start + slope * at).toDouble();
        } else if (x.kind == Content::Text) {
            bool done = false;
            for (const QStringList &l : lists) {
                int p = -1;
                for (int q = 0; q < l.size(); ++q) if (!l[q].compare(x.s, Qt::CaseInsensitive)) p = q;
                if (p < 0) continue;
                const int w = ((p + by * n) % int(l.size()) + int(l.size())) % int(l.size());
                x.s = x.s == x.s.toUpper() ? l[w].toUpper() : x.s == x.s.toLower() ? l[w].toLower() : l[w];
                done = true;
                break;
            }
            const auto m = tail.match(x.s);
            if (!done && m.hasMatch()) {
                qint64 v = m.captured(2).toLongLong() + qint64(by) * n;
                const bool quarter = !m.captured(1).trimmed().compare(QLatin1String("Q"), Qt::CaseInsensitive) && m.captured(3).isEmpty() && m.captured(2).toInt() <= 4;
                if (quarter) v = ((v - 1) % 4 + 4) % 4 + 1;
                x.s = m.captured(1) + QString::number(qMax<qint64>(0, v)).rightJustified(m.captured(2).size(), u'0') + m.captured(3);
            }
        }
        to[k] = x;
    }
}

void SheetGrid::fill(const Box &from0, const Box &to)
{
    const Box from = bounded(from0, true);
    m_book->run(QStringLiteral("Fill"), [&] {
        SheetData &s = *sheet();
        // Dragged back into itself it empties what it leaves.
        const bool across = to.c1 != from0.c1 || to.c2 != from0.c2, back = to.r1 < from0.r1 || to.c1 < from0.c1;
        const int lines = across ? from.rows() : from.cols(), more = across ? to.cols() - from0.cols() : to.rows() - from0.rows();
        if (qint64(lines) * more > MOST) return;
        for (int l = 0; l < lines; ++l) {
            std::vector<Content> a, b(static_cast<size_t>(more));
            const int n = across ? from.cols() : from.rows();
            for (int i = 0; i < n; ++i) {
                const int r = across ? from.r1 + l : from.r1 + i, c = across ? from.c1 + i : from.c1 + l;
                a.push_back(core().content(s, r, c));
                a.back().style = core().styleAt(s, r, c);
            }
            series(a, b, back, across, 0, 0);
            for (int i = 0; i < more; ++i) {
                const int d = back ? -i - 1 : n + i;
                const int r = across ? from.r1 + l : from.r1 + d, c = across ? from.c1 + d : from.c1 + l;
                if (s.meta.hiddenRows.value(r) & Meta::ByFilter) continue;
                core().put(s, r, c, b[size_t(i)]);
            }
        }
    });
}

void SheetGrid::fillDown()
{
    const Box b = bounded(whole());
    const Box from{b.rows() > 1 ? b.r1 : qMax(0, b.r1 - 1), b.c1, b.rows() > 1 ? b.r1 : qMax(0, b.r1 - 1), b.c2};
    m_book->run(QStringLiteral("Fill down"), [&] {
        for (int c = b.c1; c <= b.c2; ++c) {
            const Content x = core().content(*sheet(), from.r1, c);
            for (int r = from.r1 + 1; r <= b.r2 && qint64(b.rows()) * b.cols() <= MOST; ++r) {
                Content y = x;
                if (y.kind == Content::Formula) y.s = SheetCore::carried(x.s, r - from.r1, 0);
                core().put(*sheet(), r, c, y);
            }
        }
    });
}

void SheetGrid::fillRight()
{
    const Box b = bounded(whole());
    const int from = b.cols() > 1 ? b.c1 : qMax(0, b.c1 - 1);
    m_book->run(QStringLiteral("Fill right"), [&] {
        for (int r = b.r1; r <= b.r2; ++r) {
            const Content x = core().content(*sheet(), r, from);
            for (int c = from + 1; c <= b.c2 && qint64(b.rows()) * b.cols() <= MOST; ++c) {
                Content y = x;
                if (y.kind == Content::Formula) y.s = SheetCore::carried(x.s, 0, c - from);
                core().put(*sheet(), r, c, y);
            }
        }
    });
}

void SheetGrid::now(bool time)
{
    m_book->run(QStringLiteral("Typing"), [&] {
        const QDateTime t = QDateTime::currentDateTime();
        Style st = core().style(core().styleAt(*sheet(), m_r, m_c));
        if (st.format.isEmpty()) st.format = time ? QStringLiteral("h:mm") : QStringLiteral("yyyy-mm-dd");
        const double day = dateNumber(t.date().year(), t.date().month(), t.date().day());
        core().put(*sheet(), m_r, m_c, Content::of(Value::num(time ? t.time().msecsSinceStartOfDay() / 60000 / 1440.0 : day), core().styleId(st)));
    });
}

void SheetGrid::sum(const QString &function)
{
    SheetData &s = *sheet();
    const auto number = [&](int r, int c) { const Cell *x = r >= 0 && c >= 0 ? s.at(r, c) : nullptr; return x && x->kind == Value::Number; };
    const Box b = bounded(whole());
    if (b.rows() * qint64(b.cols()) > 1) {
        // Under what is chosen, or into its last row if that is empty.
        bool empty = b.rows() > 1;
        for (int c = b.c1; c <= b.c2; ++c) empty = empty && !s.full(b.r2, c);
        const int to = empty ? b.r2 : b.rows() > 1 ? b.r2 + 1 : b.r1, last = empty ? b.r2 - 1 : b.r2;
        m_book->run(QStringLiteral("Sum"), [&] {
            if (b.rows() == 1) core().put(s, b.r1, b.c2 + 1, Content::formula(QStringLiteral("%1(%2)").arg(function, boxText(b)), core().styleAt(s, b.r1, b.c2)));
            else for (int c = b.c1; c <= b.c2; ++c) {
                bool any = false;
                for (int r = b.r1; r <= last; ++r) any = any || number(r, c);
                if (any && to < MAX_ROWS) core().put(s, to, c, Content::formula(QStringLiteral("%1(%2)").arg(function, boxText({b.r1, c, last, c})), core().styleAt(s, last, c)));
            }
        });
        return;
    }
    Box q{m_r, m_c, m_r, m_c};
    if (number(m_r - 1, m_c)) { q.r2 = m_r - 1; q.r1 = q.r2; while (number(q.r1 - 1, m_c)) --q.r1; }
    else if (number(m_r, m_c - 1)) { q.c2 = m_c - 1; q.c1 = q.c2; while (number(m_r, q.c1 - 1)) --q.c1; }
    else { beginTyping(QStringLiteral("=%1(").arg(function), true); return; }
    beginTyping(QStringLiteral("=%1(%2)").arg(function, boxText(q)), true);
}

// ── sorting and filtering ───────────────────────────────────────────────────
void SheetGrid::sortBox(const Box &b, int by, bool down)
{
    SheetData &s = *sheet();
    if (b.rows() < 2 || qint64(b.rows()) * b.cols() > MOST) return;
    for (const Box &m : std::as_const(s.meta.merges)) if (m.meets(b)) { emit said(QStringLiteral("Merged cells cannot be sorted. Split them first")); return; }
    std::vector<int> order(static_cast<size_t>(b.rows()));
    std::iota(order.begin(), order.end(), 0);
    std::vector<Value> keys;
    for (int r = b.r1; r <= b.r2; ++r) { const Cell *x = s.at(r, by); keys.push_back(x ? x->value() : Value()); }
    std::stable_sort(order.begin(), order.end(), [&](int x, int y) {
        const Value &a = keys[size_t(x)], &c = keys[size_t(y)];
        // What is empty comes last, whichever way.
        if (a.kind == Value::Empty || c.kind == Value::Empty) return a.kind != Value::Empty && c.kind == Value::Empty;
        const int k = compareValues(a, c);
        return down ? k > 0 : k < 0;
    });
    m_book->run(QStringLiteral("Sort"), [&] {
        std::vector<std::vector<Content>> all;
        for (const int i : order) {
            all.emplace_back();
            for (int c = b.c1; c <= b.c2; ++c) {
                Content x = core().content(s, b.r1 + i, c);
                if (x.kind == Content::Formula) x.s = SheetCore::carried(x.s, int(all.size()) - 1 - i, 0);
                all.back().push_back(x);
            }
        }
        putBlock(b.r1, b.c1, all, true, true);
        if (s.meta.filter.on) { core().recalc(); Meta m = s.meta; applyFilter(m); core().setMeta(s, m); }
    });
}

void SheetGrid::sort(bool down)
{
    Box b = whole();
    const int by = m_c;
    const SheetData &s = *sheet();
    if (b.rows() == 1 && b.cols() == 1) {
        // All that belongs together, but for its headings.
        const auto keep = m_sel;
        const int r = m_r, c = m_c;
        chooseAll();
        b = bounded(whole());
        m_sel = keep, m_r = r, m_c = c;
        int words = 0, numbers = 0;
        for (int k = b.c1; k <= b.c2; ++k) {
            const Cell *x = s.at(b.r1, k), *y = s.at(b.r1 + 1, k);
            if (x && x->kind == Value::Text) ++words;
            if (y && (y->kind == Value::Number || y->kind == Value::Bool)) ++numbers;
        }
        const bool bold = core().style(core().styleAt(s, b.r1, by)).bold && !core().style(core().styleAt(s, b.r1 + 1, by)).bold;
        if (words == b.cols() && (numbers || bold)) ++b.r1;
    } else {
        b = bounded(b);
    }
    sortBox(b, by, down);
}

void SheetGrid::toggleFilter()
{
    m_book->run(QStringLiteral("Filter"), [&] {
        Meta m = sheet()->meta;
        if (m.filter.on) {
            for (auto i = m.hiddenRows.begin(); i != m.hiddenRows.end();) if (!(i.value() &= quint8(~Meta::ByFilter))) i = m.hiddenRows.erase(i); else ++i;
            m.filter = {};
        } else {
            Box b = bounded(whole());
            if (b.rows() == 1) {
                const auto keep = m_sel;
                const int r = m_r, c = m_c;
                chooseAll();
                b = bounded(whole());
                m_sel = keep, m_r = r, m_c = c;
            }
            m.filter.on = true;
            m.filter.box = b;
        }
        core().setMeta(*sheet(), m);
    });
}

bool SheetGrid::passes(const Filter::Column &f, const SheetData &s, int r, int c, const Box &b) const
{
    const Cell *x = s.at(r, c);
    const Value v = x ? x->value() : Value();
    const QString seen = core().shown(s, r, c);
    if (f.some) return seen.isEmpty() ? f.blanks : f.values.contains(seen, Qt::CaseInsensitive);
    if (f.top) {
        QList<double> all;
        s.each({b.r1 + 1, c, b.r2, c}, [&](int, int, Cell &y) { if (y.kind == Value::Number) all << y.n; });
        std::sort(all.begin(), all.end());
        if (all.isEmpty() || v.kind != Value::Number) return false;
        const qsizetype n = qBound<qsizetype>(1, f.percent ? all.size() * f.top / 100 : f.top, all.size());
        return f.bottom ? v.n <= all[n - 1] : v.n >= all[all.size() - n];
    }
    const auto one = [&](const QString &op, const QString &want) {
        static const QHash<QString, QString> signs{{"equal", "="}, {"notEqual", "<>"}, {"greaterThan", ">"}, {"greaterThanOrEqual", ">="}, {"lessThan", "<"}, {"lessThanOrEqual", "<="}};
        return Criterion(Value::text(signs.value(op) + want)).fits(v.kind, v.n, v.s);
    };
    const bool a = f.op1.isEmpty() || one(f.op1, f.v1);
    if (f.op2.isEmpty()) return a;
    return f.both ? a && one(f.op2, f.v2) : a || one(f.op2, f.v2);
}

void SheetGrid::applyFilter(Meta &m) const
{
    const SheetData &s = *sheet();
    const Box b = m.filter.box;
    for (auto i = m.hiddenRows.begin(); i != m.hiddenRows.end();) if (!(i.value() &= quint8(~Meta::ByFilter))) i = m.hiddenRows.erase(i); else ++i;
    int rows = 0, cols = 0;
    s.used(&rows, &cols);
    for (int r = b.r1 + 1; r <= qMin(b.r2, rows - 1); ++r)
        for (auto i = m.filter.columns.begin(); i != m.filter.columns.end(); ++i)
            if (!passes(i.value(), s, r, b.c1 + i.key(), b)) { m.hiddenRows[r] |= Meta::ByFilter; break; }
}

QVariantMap SheetGrid::filterOf(int column) const
{
    const SheetData &s = *sheet();
    const Filter &f = s.meta.filter;
    const Filter::Column now = f.columns.value(column);
    const int c = f.box.c1 + column;
    QMap<QString, int> count;
    QList<QPair<Value, QString>> all;
    int blanks = 0;
    for (int r = f.box.r1 + 1; r <= bounded(f.box).r2; ++r) {
        // Of the rows the other columns let through.
        bool in = true;
        for (auto i = f.columns.begin(); i != f.columns.end() && in; ++i) if (i.key() != column) in = passes(i.value(), s, r, f.box.c1 + i.key(), f.box);
        if (!in) continue;
        const QString t = core().shown(s, r, c);
        if (t.isEmpty()) { ++blanks; continue; }
        if (!count[t]++ && count.size() <= 5000) all << qMakePair(s.at(r, c)->value(), t);
    }
    std::sort(all.begin(), all.end(), [](const auto &a, const auto &b) { return compareValues(a.first, b.first) < 0; });
    QVariantList values;
    for (const auto &v : std::as_const(all)) values << QVariantMap{{"text", v.second}, {"count", count[v.second]}, {"on", !now.some || now.values.contains(v.second, Qt::CaseInsensitive)}};
    return {{"values", values}, {"blanks", blanks}, {"blanksOn", !now.some || now.blanks}, {"op", now.op1}, {"value", now.v1}, {"on", f.columns.contains(column)}, {"name", core().shown(s, f.box.r1, c)}};
}

void SheetGrid::setFilter(int column, const QVariantMap &q)
{
    m_book->run(QStringLiteral("Filter"), [&] {
        Meta m = sheet()->meta;
        Filter::Column f;
        f.some = q.contains("values");
        f.values = q["values"].toStringList();
        f.blanks = q["blanks"].toBool();
        f.op1 = q["op"].toString(), f.v1 = q["value"].toString();
        f.top = q["top"].toInt();
        if (f == Filter::Column()) m.filter.columns.remove(column); else m.filter.columns[column] = f;
        applyFilter(m);
        core().setMeta(*sheet(), m);
    });
}

void SheetGrid::sortFilter(int column, bool down)
{
    Box b = bounded(sheet()->meta.filter.box);
    ++b.r1;
    sortBox(b, b.c1 + column, down);
}

// ── finding ─────────────────────────────────────────────────────────────────
QVariantMap SheetGrid::find(const QString &what, bool back, bool exact, bool here, bool formulas)
{
    if (what.isEmpty() || !sheet()) return {{"count", 0}};
    const Qt::CaseSensitivity cs = exact ? Qt::CaseSensitive : Qt::CaseInsensitive;
    struct At { int sheet, r, c; bool operator<(const At &o) const { return std::tie(sheet, r, c) < std::tie(o.sheet, o.r, o.c); } };
    std::vector<At> all;
    for (int i = 0; i < int(core().sheets.size()); ++i) {
        const SheetData &s = *core().sheets[size_t(i)];
        if ((here && i != m_book->sheet()) || s.meta.hidden) continue;
        s.each({0, 0, MAX_ROWS - 1, MAX_COLS - 1}, [&](int r, int c, Cell &x) {
            if (x.kind == Value::Empty || all.size() > 1000000) return;
            if ((x.kind == Value::Text ? x.s : core().shown(s, r, c)).contains(what, cs) || (formulas && x.f && core().typed(s, r, c).contains(what, cs))) all.push_back({i, r, c});
        });
    }
    std::sort(all.begin(), all.end());
    if (all.empty()) return {{"count", 0}};
    const At now{m_book->sheet(), m_r, m_c};
    auto i = back ? std::lower_bound(all.begin(), all.end(), now) : std::upper_bound(all.begin(), all.end(), now);
    if (back) i = i == all.begin() ? all.end() - 1 : i - 1;
    else if (i == all.end()) i = all.begin();
    if (i->sheet != m_book->sheet()) m_book->setSheet(i->sheet);
    choose(i->r, i->c);
    show(i->r, i->c);
    return {{"count", qint64(all.size())}, {"at", qint64(i - all.begin()) + 1}};
}

int SheetGrid::replace(const QString &what, const QString &with, bool exact, bool all, bool here)
{
    if (what.isEmpty() || !sheet()) return 0;
    const Qt::CaseSensitivity cs = exact ? Qt::CaseSensitive : Qt::CaseInsensitive;
    int n = 0;
    m_book->run(QStringLiteral("Replace"), [&] {
        const auto one = [&](SheetData &s, int r, int c) {
            Content x = core().content(s, r, c);
            QString t = x.kind == Content::Formula ? x.s : core().typed(s, r, c);
            if (x.kind == Content::Empty || !t.contains(what, cs)) return;
            t.replace(what, with, cs);
            Content y;
            if (x.kind == Content::Formula) { if (!core().parse(t, nullptr, s.id)) return; y = Content::formula(t, x.style); }
            else y = Content::of(understand(t), x.style);
            core().put(s, r, c, y);
            ++n;
        };
        if (!all) return one(*sheet(), m_r, m_c);
        for (int i = 0; i < int(core().sheets.size()); ++i) {
            SheetData &s = *core().sheets[size_t(i)];
            if (here && i != m_book->sheet()) continue;
            QList<QPair<int, int>> where;
            s.each({0, 0, MAX_ROWS - 1, MAX_COLS - 1}, [&](int r, int c, Cell &x) { if (x.holds() && !x.spilt) where << qMakePair(r, c); });
            for (const auto &q : where) one(s, q.first, q.second);
        }
    });
    return n;
}

// ── rules, choices, links ───────────────────────────────────────────────────
void SheetGrid::addRule(const QVariantMap &q)
{
    m_book->run(QStringLiteral("A look that depends on the value"), [&] {
        Meta m = sheet()->meta;
        Rule r;
        for (const Box &b : std::as_const(m_sel)) r.where << b;
        const QString k = q["kind"].toString();
        const auto formula = [](const QString &t) { if (t.startsWith(u'=')) return t.mid(1); const Value v = understand(t); return v.kind == Value::Number ? plainNumber(v.n) : v.kind == Value::Bool ? t.toUpper() : u'"' + QString(t).replace(u'"', QLatin1String("\"\"")) + u'"'; };
        if (k == QLatin1String("contains")) { r.kind = Rule::Contains; r.a = QStringList{q["a"].toString()}; }
        else if (k == QLatin1String("top")) { r.kind = Rule::Top; r.rank = qBound(1, q["a"].toInt(), 100000); r.bottom = q["bottom"].toBool(); }
        else if (k == QLatin1String("average")) { r.kind = Rule::Average; r.bottom = q["bottom"].toBool(); }
        else if (k == QLatin1String("twice")) r.kind = Rule::Twice;
        else if (k == QLatin1String("blank")) r.kind = Rule::Blank;
        else if (k == QLatin1String("formula")) { r.kind = Rule::Formula; r.a = QStringList{q["a"].toString().startsWith(u'=') ? q["a"].toString().mid(1) : q["a"].toString()}; }
        else if (k == QLatin1String("scale")) {
            r.kind = Rule::Scale;
            const QColor hi = q["fill"].value<QColor>();
            r.stops = {{"min", {}, 0xffffffff}, {"max", {}, (hi.isValid() ? hi : QColor(0x9a, 0x9a, 0x9a)).rgb() | 0xff000000u}};
        } else if (k == QLatin1String("bar")) {
            r.kind = Rule::Bar;
            const QColor c = q["fill"].value<QColor>();
            r.stops = {{"min", {}, 0}, {"max", {}, 0}, {"color", {}, (c.isValid() ? c : QColor(0xb8, 0xb8, 0xb8)).rgb() | 0xff000000u}};
        } else {
            r.kind = Rule::Compare;
            r.op = k;
            r.a = QStringList{formula(q["a"].toString())};
            if (k == QLatin1String("between") || k == QLatin1String("notBetween")) r.a << formula(q["b"].toString());
        }
        const QColor fill = q["fill"].value<QColor>(), ink = q["ink"].value<QColor>();
        if (r.kind != Rule::Scale && r.kind != Rule::Bar) {
            r.look.bold = q["bold"].toBool();
            r.look.strike = q["strike"].toBool();
            r.look.fill = fill.isValid() && fill.alpha() ? fill.rgb() | 0xff000000u : 0;
            r.look.ink = ink.isValid() && ink.alpha() ? ink.rgb() | 0xff000000u : 0;
        }
        m.rules.prepend(r);
        core().setMeta(*sheet(), m);
    });
}

QVariantList SheetGrid::rules() const
{
    QVariantList out;
    if (!sheet()) return out;
    static const QHash<QString, QString> ops{{"greaterThan", ">"}, {"greaterThanOrEqual", "≥"}, {"lessThan", "<"}, {"lessThanOrEqual", "≤"}, {"equal", "="}, {"notEqual", "≠"}, {"between", "between"}, {"notBetween", "not between"}};
    for (const Rule &r : std::as_const(sheet()->meta.rules)) {
        QString t;
        switch (r.kind) {
        case Rule::Compare: t = ops.value(r.op) + u' ' + r.a.join(QLatin1String(" and ")); break;
        case Rule::Contains: t = QStringLiteral("contains “%1”").arg(r.a.value(0)); break;
        case Rule::NotContains: t = QStringLiteral("does not contain “%1”").arg(r.a.value(0)); break;
        case Rule::Begins: t = QStringLiteral("begins with “%1”").arg(r.a.value(0)); break;
        case Rule::Ends: t = QStringLiteral("ends with “%1”").arg(r.a.value(0)); break;
        case Rule::Blank: t = QStringLiteral("is empty"); break;
        case Rule::NotBlank: t = QStringLiteral("is not empty"); break;
        case Rule::Errors: t = QStringLiteral("is an error"); break;
        case Rule::NoErrors: t = QStringLiteral("is no error"); break;
        case Rule::Top: t = (r.bottom ? QStringLiteral("lowest %1") : QStringLiteral("highest %1")).arg(r.rank) + (r.percent ? QStringLiteral(" %") : QString()); break;
        case Rule::Average: t = r.bottom ? QStringLiteral("below average") : QStringLiteral("above average"); break;
        case Rule::Twice: t = QStringLiteral("there more than once"); break;
        case Rule::Once: t = QStringLiteral("there only once"); break;
        case Rule::Formula: t = u'=' + r.a.value(0); break;
        case Rule::Scale: t = QStringLiteral("shades"); break;
        case Rule::Bar: t = QStringLiteral("bars"); break;
        }
        const quint32 c = r.kind == Rule::Scale || r.kind == Rule::Bar ? (r.stops.isEmpty() ? 0 : r.stops.last().color) : r.look.fill;
        out << QVariantMap{{"words", t}, {"where", boxName(r.where.value(0))}, {"fill", c ? QVariant(QColor::fromRgba(c)) : QVariant()}};
    }
    return out;
}

void SheetGrid::removeRule(int i)
{
    m_book->run(QStringLiteral("Forget a look"), [&] { Meta m = sheet()->meta; if (i >= 0 && i < m.rules.size()) { m.rules.removeAt(i); core().setMeta(*sheet(), m); } });
}

void SheetGrid::setChoices(const QString &list)
{
    m_book->run(QStringLiteral("Choices"), [&] {
        Meta m = sheet()->meta;
        const Box b = whole();
        for (Check &c : m.checks) c.where.removeAll(b);
        m.checks.erase(std::remove_if(m.checks.begin(), m.checks.end(), [](const Check &c) { return c.where.isEmpty(); }), m.checks.end());
        QStringList one;
        for (const QString &x : list.split(u',')) if (!x.trimmed().isEmpty()) one << x.trimmed();
        if (!one.isEmpty()) {
            Check c;
            c.where = {b};
            c.type = QStringLiteral("list");
            c.a = list.startsWith(u'=') ? list.mid(1) : u'"' + one.join(u',').replace(u'"', QLatin1String("\"\"")) + u'"';
            m.checks << c;
        }
        core().setMeta(*sheet(), m);
    });
}

QVariantList SheetGrid::choices() const
{
    QVariantList out;
    const SheetData &s = *sheet();
    for (const Check &c : s.meta.checks)
        for (const Box &b : c.where)
            if (b.has(m_r, m_c) && c.type == QLatin1String("list")) {
                const Value v = core().ask(SheetCore::carried(c.a, m_r - c.where[0].r1, m_c - c.where[0].c1), s, m_r, m_c);
                if (v.kind == Value::Text) for (const QString &x : v.s.split(u',')) out << x.trimmed();
                else if (v.kind == Value::Array) for (int i = 0; i < qMin<qsizetype>(v.cells->size(), 500); ++i) { if (v.cells->at(i).kind != Value::Empty) out << ::show(v.cells->at(i), {}); }
                return out;
            }
    // Otherwise what is in this column already.
    QSet<QString> seen;
    s.each({qMax(0, m_r - 5000), m_c, m_r + 5000, m_c}, [&](int r, int, Cell &x) { if (x.kind == Value::Text && r != m_r && r >= s.meta.freezeRows && !(s.meta.filter.on && r == s.meta.filter.box.r1) && x.s.size() < 80 && seen.size() < 200) seen.insert(x.s); });
    QStringList l(seen.begin(), seen.end());
    l.sort(Qt::CaseInsensitive);
    for (const QString &x : std::as_const(l)) out << x;
    return out;
}

QString SheetGrid::link() const { return sheet() ? sheet()->meta.links.value(quint64(m_r) << 14 | quint64(m_c)) : QString(); }
void SheetGrid::setLink(const QString &to)
{
    m_book->run(to.isEmpty() ? QStringLiteral("Forget a link") : QStringLiteral("Link"), [&] {
        SheetData &s = *sheet();
        Meta m = s.meta;
        const quint64 k = quint64(m_r) << 14 | quint64(m_c);
        if (to.trimmed().isEmpty()) m.links.remove(k); else m.links[k] = to.trimmed().left(2000);
        core().setMeta(s, m);
        Content x = core().content(s, m_r, m_c);
        if (x.kind == Content::Empty && !to.isEmpty()) x = Content::of(Value::text(to.trimmed()), x.style);
        Style st = core().style(core().styleAt(s, m_r, m_c));
        st.underline = to.isEmpty() ? 0 : 1;
        x.style = core().styleId(st);
        core().put(s, m_r, m_c, x);
    });
}

void SheetGrid::toggleLines()
{
    m_book->run(QStringLiteral("Lines"), [&] { Meta m = sheet()->meta; m.grid = !m.grid; core().setMeta(*sheet(), m); });
}

// ── charts ──────────────────────────────────────────────────────────────────
void SheetGrid::addChart(int kind)
{
    const SheetData &s = *sheet();
    Box b = bounded(whole());
    if (b.rows() == 1 && b.cols() == 1) {
        const auto keep = m_sel;
        const int r = m_r, c = m_c;
        chooseAll();
        b = bounded(whole());
        m_sel = keep, m_r = r, m_c = c;
    }
    const auto empty = [&](const Box &q) { bool all = true; s.each(q, [&](int, int, Cell &x) { all = all && x.kind == Value::Empty; }); return all; };
    while (b.r2 > b.r1 && empty({b.r2, b.c1, b.r2, b.c2})) --b.r2;
    while (b.c2 > b.c1 && empty({b.r1, b.c2, b.r2, b.c2})) --b.c2;
    Chart h;
    h.kind = Chart::Kind(qBound(0, kind, 6));
    const auto numbers = [&](const Box &q) { int n = 0, all = 0; s.each(q, [&](int r, int c, Cell &x) { if (x.kind == Value::Empty) return; ++all; n += x.kind == Value::Number && !isDateFormat(core().style(core().styleAt(s, r, c)).format); }); return all && n * 2 >= all; };
    if (b.rows() == 1 && b.cols() == 1) { emit said(QStringLiteral("Choose the numbers it should show first")); return; }
    // Names stand in the first row and the first column, if those are no numbers.
    const bool heads = b.rows() > 1 && !numbers({b.r1, b.cols() > 1 ? b.c1 + 1 : b.c1, b.r1, b.c2});
    // 1, 2, 3 or 2019, 2020, 2021 under a heading is counting, not a measurement.
    bool counts = heads && b.cols() > 1 && b.rows() - heads > 2;
    const auto first = [&](int r) { const Cell *x = s.at(r, b.c1); return x && x->kind == Value::Number ? x->n : NAN; };
    for (int r = b.r1 + 2; r <= b.r2 && counts; ++r) counts = first(r) - first(r - 1) == first(b.r1 + 2) - first(b.r1 + 1) && first(r) != first(r - 1);
    const bool names = b.cols() > 1 && (counts || !numbers({b.r1 + heads, b.c1, b.r2, b.c1}) || h.kind == Chart::Points);
    const Box in{b.r1 + heads, b.c1 + names, b.r2, b.c2};
    const auto text = [&](const Box &q) {
        Ref f;
        f.sheet = s.meta.name;
        f.r1 = q.r1, f.r2 = q.r2, f.c1 = q.c1, f.c2 = q.c2;
        f.ar1 = f.ar2 = f.ac1 = f.ac2 = true;
        f.block = q.rows() > 1 || q.cols() > 1;
        return refText(f);
    };
    const bool byRow = in.cols() > in.rows() && in.cols() > 3 && h.kind != Chart::Points;
    const bool round = h.kind == Chart::Pie || h.kind == Chart::Ring;
    for (int i = byRow ? in.r1 : in.c1; i <= (byRow ? in.r2 : in.c2) && h.lines.size() < 24; ++i) {
        const Box y = byRow ? Box{i, in.c1, i, in.c2} : Box{in.r1, i, in.r2, i};
        if (!numbers(y)) continue;
        ChartLine l;
        l.y = text(y);
        if (byRow) { if (names) l.name = u'=' + text({i, b.c1, i, b.c1}); if (heads) l.x = text({b.r1, in.c1, b.r1, in.c2}); }
        else { if (heads) l.name = u'=' + text({b.r1, i, b.r1, i}); if (names) l.x = text({in.r1, b.c1, in.r2, b.c1}); }
        h.lines << l;
        if (round) break;
    }
    if (h.lines.isEmpty()) { emit said(QStringLiteral("There are no numbers in what is chosen")); return; }
    if (h.lines.size() == 1 && !round) h.legend.clear();
    if (h.lines.size() == 1 && h.lines[0].name.startsWith(u'=')) h.title = core().ask(h.lines[0].name.mid(1), s, 0, 0).s;
    h.marks = h.kind == Chart::Points;
    // Beside the numbers, where there is room.
    h.r1 = qMax(b.r1, rowAt(corner().y() + 4)), h.c1 = qMin(b.c2 + 1, MAX_COLS - 9);
    h.x1 = 16, h.y1 = 4;
    // Not on top of another one.
    for (int i = 0; i < s.meta.charts.size(); ++i)
        for (const Chart &c : s.meta.charts)
            if (h.r1 <= c.r2 && h.r1 >= c.r1 - 10 && h.c1 <= c.c2 && h.c1 >= c.c1 - 6) h.r1 = qMin(c.r2 + 1, MAX_ROWS - 20);
    const double x2 = m_cols.at(h.c1) + h.x1 + 440, y2 = m_rows.at(h.r1) + h.y1 + 270;
    h.c2 = m_cols.of(x2), h.r2 = m_rows.of(y2);
    h.x2 = x2 - m_cols.at(h.c2), h.y2 = y2 - m_rows.at(h.r2);
    for (const Chart &c : s.meta.charts) h.id = qMax(h.id, c.id);
    ++h.id;
    m_book->run(QStringLiteral("Chart"), [&] { Meta m = sheet()->meta; m.charts << h; core().setMeta(*sheet(), m); });
    m_chart = h.id;
    show(qMin(h.r2 + 1, MAX_ROWS - 1), h.c2);
    emit chosen();
    update();
}

QVariantMap SheetGrid::chartLook() const
{
    if (!sheet()) return {};
    for (const Chart &c : sheet()->meta.charts)
        if (c.id == m_chart) {
            QVariantList lines;
            for (const ChartLine &l : c.lines) lines << QVariantMap{{"name", l.name.startsWith(u'=') ? ::show(core().ask(l.name.mid(1), *sheet(), 0, 0), {}) : l.name}, {"y", l.y}, {"x", l.x}, {"color", l.color ? QVariant(QColor::fromRgba(l.color)) : QVariant()}};
            return {{"kind", int(c.kind)}, {"title", c.title}, {"xTitle", c.xTitle}, {"yTitle", c.yTitle}, {"legend", c.legend}, {"grid", c.grid}, {"stacked", c.stacked}, {"percent", c.percent}, {"smooth", c.smooth}, {"marks", c.marks}, {"joined", c.joined}, {"labels", c.labels}, {"lines", lines}};
        }
    return {};
}

void SheetGrid::setChart(const QString &what, const QVariant &v)
{
    m_book->run(QStringLiteral("Change a chart"), [&] {
        Meta m = sheet()->meta;
        for (Chart &c : m.charts) {
            if (c.id != m_chart) continue;
            if (what == QLatin1String("kind")) { c.kind = Chart::Kind(qBound(0, v.toInt(), 6)); if ((c.kind == Chart::Pie || c.kind == Chart::Ring) && c.legend.isEmpty()) c.legend = QStringLiteral("b"); }
            else if (what == QLatin1String("title")) c.title = v.toString();
            else if (what == QLatin1String("xTitle")) c.xTitle = v.toString();
            else if (what == QLatin1String("yTitle")) c.yTitle = v.toString();
            else if (what == QLatin1String("legend")) c.legend = v.toString();
            else if (what == QLatin1String("grid")) c.grid = v.toBool();
            else if (what == QLatin1String("stacked")) { c.stacked = v.toBool(); if (!c.stacked) c.percent = false; }
            else if (what == QLatin1String("percent")) { c.percent = v.toBool(); if (c.percent) c.stacked = true; }
            else if (what == QLatin1String("smooth")) c.smooth = v.toBool();
            else if (what == QLatin1String("marks")) c.marks = v.toBool();
            else if (what == QLatin1String("joined")) c.joined = v.toBool();
            else if (what == QLatin1String("labels")) c.labels = v.toBool();
            else if (what.startsWith(QLatin1String("color"))) { const int i = what.mid(5).toInt(); const QColor k = v.value<QColor>(); if (i >= 0 && i < c.lines.size()) c.lines[i].color = k.isValid() && k.alpha() ? k.rgb() | 0xff000000u : 0; }
        }
        core().setMeta(*sheet(), m);
    });
}

void SheetGrid::removeChart()
{
    m_book->run(QStringLiteral("Delete a chart"), [&] {
        Meta m = sheet()->meta;
        m.charts.erase(std::remove_if(m.charts.begin(), m.charts.end(), [this](const Chart &c) { return c.id == m_chart; }), m.charts.end());
        core().setMeta(*sheet(), m);
    });
    unselectChart();
}

QVariantList SheetGrid::chartKinds() const
{
    QVariantList out;
    for (int i = 0; i < 7; ++i) out << QVariantMap{{"v", i}, {"t", chartKindName(Chart::Kind(i))}};
    return out;
}
