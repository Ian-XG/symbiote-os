#include "SheetGrid.h"

#include <QCursor>
#include <QGuiApplication>
#include <QPainterPath>
#include <QTextDocument>

#include <algorithm>
#include <cmath>

SheetGrid::SheetGrid(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton);
    setAcceptHoverEvents(true);
    setFlag(ItemAcceptsInputMethod);
    setOpaquePainting(false);
    m_counting.setSingleShot(true);
    m_counting.setInterval(40);
    connect(&m_counting, &QTimer::timeout, this, &SheetGrid::count);
    // Fonts have come or gone with these.
    connect(this, &SheetGrid::draftChanged, this, [this] { update(); });
}
SheetGrid::~SheetGrid() = default;

void SheetGrid::setBook(Book *b)
{
    if (b == m_book) return;
    if (m_book) m_book->disconnect(this);
    m_book = b;
    if (b) {
        m_rules = std::make_unique<SheetRules>(b->core);
        m_painter = std::make_unique<SheetPainter>(b->core, *m_rules);
        connect(b, &Book::edited, this, &SheetGrid::changed);
        connect(b, &Book::sheetChanged, this, &SheetGrid::turned);
        connect(b, &Book::replaced, this, [this] {
            m_places.clear();
            m_shown = 0;
            m_taken = {};
            m_typing = false;
            emit typingChanged();
        });
        connect(b, &Book::went, this, [this](int r1, int c1, int r2, int c2) {
            m_ar = r1, m_ac = c1, m_er = r2, m_ec = c2;
            chooseBox({r1, c1, r2, c2}, r1, c1);
            show(r1, c1);
        });
        turned();
    }
    emit bookChanged();
}

Inks SheetGrid::inks() const
{
    Inks i;
    i.ink = m_ink, i.paper = m_paper, i.muted = m_muted;
    i.dark = m_paper.lightnessF() < 0.5;
    return i;
}

void SheetGrid::measure()
{
    const SheetData *s = sheet();
    if (!s) return;
    m_rows.set(s->meta.rowHeight, s->meta.heights, s->meta.grown, s->meta.hiddenRows, MAX_ROWS);
    m_cols.set(s->meta.colWidth, s->meta.widths, {}, s->meta.hiddenCols, MAX_COLS);
}

void SheetGrid::changed()
{
    if (!sheet()) return;
    if (m_rules) m_rules->forget();
    measure();
    if (m_chart >= 0 && std::none_of(sheet()->meta.charts.begin(), sheet()->meta.charts.end(), [this](const Chart &c) { return c.id == m_chart; })) m_chart = -1;
    m_counting.start();
    emit moved();
    emit chosen();
    emit editMoved();
    update();
}

void SheetGrid::turned()
{
    const SheetData *s = sheet();
    if (!s) return;
    if (m_shown) m_places[m_shown] = {m_x, m_y, m_sel, m_r, m_c};
    m_shown = s->id;
    const Place p = m_places.value(s->id);
    m_sel = p.sel, m_r = p.r, m_c = p.c;
    if (m_sel.isEmpty()) m_sel = {widened({m_r, m_c, m_r, m_c})};
    m_ar = m_sel.last().r1, m_ac = m_sel.last().c1, m_er = m_sel.last().r2, m_ec = m_sel.last().c2;
    m_tab = m_c;
    m_chart = -1;
    m_pointFrom = -1;
    measure();
    m_x = p.x, m_y = p.y;
    changed();
}

// ── where things are ────────────────────────────────────────────────────────
double SheetGrid::zoom() const { return sheet() ? sheet()->meta.zoom : 1; }

void SheetGrid::setZoom(double z)
{
    if (!sheet()) return;
    z = qBound(0.4, std::round(z * 20) / 20, 3.0);
    // Not a change of the book: nobody wants to undo it, or to be asked about it.
    const double k = z / sheet()->meta.zoom;
    sheet()->meta.zoom = z;
    m_x = std::round(m_x * k), m_y = std::round(m_y * k);
    changed();
}

QPointF SheetGrid::corner() const
{
    const SheetData *s = sheet();
    return {m_headLeft + std::round(m_cols.at(s->meta.freezeCols) * zoom()), HEAD + std::round(m_rows.at(s->meta.freezeRows) * zoom())};
}

int SheetGrid::rowAt(double y) const
{
    const QPointF k = corner();
    const int f = sheet()->meta.freezeRows;
    return y < k.y() ? qBound(0, m_rows.of((y - HEAD) / zoom()), qMax(0, f - 1)) : m_rows.of((y - k.y() + m_y) / zoom() + m_rows.at(f));
}
int SheetGrid::colAt(double x) const
{
    const QPointF k = corner();
    const int f = sheet()->meta.freezeCols;
    return x < k.x() ? qBound(0, m_cols.of((x - m_headLeft) / zoom()), qMax(0, f - 1)) : m_cols.of((x - k.x() + m_x) / zoom() + m_cols.at(f));
}

QRectF SheetGrid::rectOf(const Box &b) const
{
    const Meta &m = sheet()->meta;
    const auto X = [&](int c, bool moves) { return m_headLeft + std::round(m_cols.at(c) * zoom()) - (moves ? m_x : 0); };
    const auto Y = [&](int r, bool moves) { return HEAD + std::round(m_rows.at(r) * zoom()) - (moves ? m_y : 0); };
    return QRectF(QPointF(X(b.c1, b.c1 >= m.freezeCols), Y(b.r1, b.r1 >= m.freezeRows)), QPointF(X(b.c2 + 1, b.c2 >= m.freezeCols), Y(b.r2 + 1, b.r2 >= m.freezeRows)));
}

double SheetGrid::contentWidth() const
{
    if (!sheet()) return width();
    int r = 0, c = 0;
    sheet()->used(&r, &c, true);
    for (const Chart &h : sheet()->meta.charts) c = qMax(c, h.c2 + 1);
    const double all = m_cols.length() * zoom() + m_headLeft;
    return qMin(all, qMax(m_cols.at(qMin(c + 2, MAX_COLS)) * zoom() + m_headLeft + 60, m_x + width()) + 0.0);
}
double SheetGrid::contentHeight() const
{
    if (!sheet()) return height();
    int r = 0, c = 0;
    sheet()->used(&r, &c, true);
    for (const Chart &h : sheet()->meta.charts) r = qMax(r, h.r2 + 1);
    const double all = m_rows.length() * zoom() + HEAD + m_foot;
    return qMin(all, qMax(m_rows.at(qMin(r + 6, MAX_ROWS)) * zoom() + HEAD + m_foot, m_y + height()));
}

void SheetGrid::setContentX(double x)
{
    if (!sheet()) return;
    x = std::round(qBound(0.0, x, qMax(0.0, m_cols.length() * zoom() + m_headLeft - width())));
    if (x == m_x) return;
    m_x = x;
    emit moved(); emit editMoved();
    update();
}
void SheetGrid::setContentY(double y)
{
    if (!sheet()) return;
    y = std::round(qBound(0.0, y, qMax(0.0, m_rows.length() * zoom() + HEAD + m_foot - height())));
    if (y == m_y) return;
    m_y = y;
    // Longer numbers want more room.
    const int digits = int(QString::number(rowAt(height()) + 1).size());
    m_headLeft = qMax(46, 20 + digits * 8);
    emit moved(); emit editMoved();
    update();
}

void SheetGrid::show(int r, int c)
{
    const Meta &m = sheet()->meta;
    const QPointF k = corner();
    const QRectF q = rectOf(widened({r, c, r, c}));
    if (r >= m.freezeRows) {
        if (q.top() < k.y()) setContentY(m_y - (k.y() - q.top()));
        else if (q.bottom() > height() - m_foot) setContentY(m_y + qMin(q.bottom() - (height() - m_foot), q.top() - k.y()));
    }
    if (c >= m.freezeCols) {
        if (q.left() < k.x()) setContentX(m_x - (k.x() - q.left()));
        else if (q.right() > width() - 14) setContentX(m_x + qMin(q.right() - (width() - 14), q.left() - k.x()));
    }
}

void SheetGrid::geometryChange(const QRectF &now, const QRectF &was)
{
    QQuickPaintedItem::geometryChange(now, was);
    if (now.size() != was.size()) { emit moved(); update(); }
}

// ── drawing ─────────────────────────────────────────────────────────────────
static const QColor REFS[] = {{0x2f, 0x6f, 0xde}, {0xc8, 0x4b, 0x31}, {0x2a, 0x8f, 0x5a}, {0x8a, 0x4f, 0xc4}, {0xb0, 0x7d, 0x10}, {0x14, 0x8f, 0xa3}};

void SheetGrid::outline(QPainter &p, const QRectF &q, int nth, bool fill) const
{
    static const Qt::PenStyle styles[] = {Qt::SolidLine, Qt::DashLine, Qt::DotLine, Qt::DashDotLine};
    QColor c = m_ink;
    if (m_colours) { c = REFS[nth % 6]; if (inks().dark) c = c.lighter(135); }
    else c.setAlphaF(nth % 8 < 4 ? 0.85f : 0.5f);
    QPen pen(c, 1.6, m_colours ? Qt::SolidLine : styles[nth % 4]);
    if (!m_colours && nth % 4 == 1) pen.setDashPattern({4, 2.4});
    p.setPen(pen);
    QColor f = c;
    f.setAlphaF(0.06f);
    p.setBrush(fill ? QBrush(f) : QBrush(Qt::NoBrush));
    p.drawRect(q.adjusted(0.5, 0.5, -1.5, -1.5));
    p.setBrush(Qt::NoBrush);
}

/** Seen from a frozen column (`stillX`) or row it does not move with the others. */
QRectF SheetGrid::chartRect(const Chart &c, bool stillX, bool stillY) const
{
    const double z = zoom();
    const QPointF from(m_headLeft - (stillX ? 0 : m_x), HEAD - (stillY ? 0 : m_y));
    const QPointF a((m_cols.at(c.c1) + c.x1) * z, (m_rows.at(c.r1) + c.y1) * z), b((m_cols.at(c.c2) + c.x2) * z, (m_rows.at(c.r2) + c.y2) * z);
    return QRectF(from + a, QSizeF(qMax(60.0, b.x() - a.x()), qMax(40.0, b.y() - a.y()))).toRect();
}

void SheetGrid::paint(QPainter *p)
{
    const SheetData *s = sheet();
    if (!s || width() < 60 || height() < HEAD + 10) return;
    const Inks i = inks();
    const Meta &m = s->meta;
    const double z = zoom();
    m_painter->inks = i;
    m_painter->zoom = z;
    p->setRenderHint(QPainter::TextAntialiasing);
    const QPointF k = corner();
    const QRectF all(m_headLeft, HEAD, width() - m_headLeft, height() - HEAD);
    const bool fr = m.freezeRows > 0, fc = m.freezeCols > 0;
    const int r1 = rowAt(k.y() + 0.5), c1 = colAt(k.x() + 0.5), r2 = rowAt(height()), c2 = colAt(width());
    const bool elsewhere = m_typing && m_typeSheet != s->id;
    const int skipR = m_typing && !elsewhere ? m_r : -1, skipC = m_typing && !elsewhere ? m_c : -1;
    struct Pane { Box b; QRectF clip; };
    QList<Pane> panes{{{r1, c1, r2, c2}, QRectF(k, all.bottomRight())}};
    if (fr) panes << Pane{{0, c1, m.freezeRows - 1, c2}, QRectF(k.x(), HEAD, all.right() - k.x(), k.y() - HEAD)};
    if (fc) panes << Pane{{r1, 0, r2, m.freezeCols - 1}, QRectF(m_headLeft, k.y(), k.x() - m_headLeft, all.bottom() - k.y())};
    if (fr && fc) panes << Pane{{0, 0, m.freezeRows - 1, m.freezeCols - 1}, QRectF(m_headLeft, HEAD, k.x() - m_headLeft, k.y() - HEAD)};
    const Box active = widened({m_r, m_c, m_r, m_c});
    for (const Pane &n : panes) {
        if (n.clip.isEmpty()) continue;
        const QRectF first = rectOf({n.b.r1, n.b.c1, n.b.r1, n.b.c1});
        m_painter->cells(*p, *s, m_rows, m_cols, n.b, first.topLeft(), n.clip, skipR, skipC);
        p->save();
        p->setClipRect(n.clip);
        // What is chosen, but for the cell that is typed into.
        if (m_chart < 0 && !elsewhere) {
            QPainterPath path;
            for (const Box &b : m_sel) { QPainterPath one; one.addRect(rectOf(b).adjusted(-1, -1, 0, 0).intersected(n.clip.adjusted(-4, -4, 4, 4))); path = path.united(one); }
            QPainterPath hole;
            hole.addRect(rectOf(active).adjusted(0, 0, -1, -1));
            p->fillPath(path.subtracted(hole), i.shade(i.dark ? 0.13 : 0.07));
        }
        for (const Outline &o : m_outlines)
            if ((o.sheet ? o.sheet : m_typeSheet) == s->id) outline(*p, rectOf(o.box).intersected(n.clip.adjusted(-6, -6, 6, 6)), o.nth, true);
        if (m_taken.on && m_taken.sheet == s->id) {
            QPen pen(i.shade(0.8), 1);
            pen.setDashPattern({4, 3});
            p->setPen(pen);
            p->drawRect(rectOf(m_taken.box).intersected(n.clip.adjusted(-6, -6, 6, 6)).adjusted(-0.5, -0.5, -0.5, -0.5));
        }
        if (m_chart < 0 && !elsewhere) {
            p->setPen(QPen(m_ink, 1.6));
            if (!m_sel.isEmpty()) {
                if (m_sel.size() > 1 || (m_typing && waitsForRef())) {
                    p->setPen(QPen(m_ink, 1));
                    p->drawRect(rectOf(active).adjusted(-0.5, -0.5, -0.5, -0.5));
                } else {
                    const QRectF q = rectOf(m_sel.last()).intersected(n.clip.adjusted(-8, -8, 8, 8)).adjusted(-0.8, -0.8, -0.4, -0.4);
                    p->setRenderHint(QPainter::Antialiasing);
                    p->drawRoundedRect(q, 1.5, 1.5);
                    if (!m_typing) {
                        const QPointF e = rectOf(m_sel.last()).bottomRight();
                        p->setPen(QPen(m_paper, 1.5));
                        p->setBrush(m_ink);
                        p->drawEllipse(e - QPointF(0.5, 0.5), 3.8, 3.8);
                        p->setBrush(Qt::NoBrush);
                    }
                    p->setRenderHint(QPainter::Antialiasing, false);
                }
            }
        }
        if (m_dropping) {
            QPen pen(i.shade(0.6), 1.4, Qt::DashLine);
            p->setPen(pen);
            p->drawRect(rectOf(m_drop).adjusted(-0.5, -0.5, -0.5, -0.5));
        }
        // The buttons of a filter sit in its headings.
        if (m.filter.on) {
            const Box &b = m.filter.box;
            for (int c = qMax(b.c1, n.b.c1); c <= qMin(b.c2, n.b.c2) && b.r1 >= n.b.r1 && b.r1 <= n.b.r2; ++c) {
                const QRectF q = rectOf({b.r1, c, b.r1, c});
                if (q.width() < 24) continue;
                const QPointF e(q.right() - 11, q.bottom() - qMin(q.height() / 2, 10.0));
                const bool on = m.filter.columns.contains(c - b.c1);
                p->setRenderHint(QPainter::Antialiasing);
                p->setPen(Qt::NoPen);
                p->setBrush(on ? m_ink : i.over(0.1));
                p->drawEllipse(e, 7, 7);
                p->setPen(QPen(on ? m_paper : m_ink, 1.3, Qt::SolidLine, Qt::RoundCap));
                p->drawLine(e + QPointF(-2.6, -1.2), e + QPointF(0, 1.6));
                p->drawLine(e + QPointF(2.6, -1.2), e + QPointF(0, 1.6));
                p->setRenderHint(QPainter::Antialiasing, false);
                p->setBrush(Qt::NoBrush);
            }
        }
        for (const Chart &c : m.charts) {
            const QRectF q = chartRect(c, n.b.c1 < m.freezeCols, n.b.r1 < m.freezeRows);
            if (!q.intersects(n.clip)) continue;
            p->setRenderHint(QPainter::Antialiasing);
            paintChart(*p, q, c, core(), *s, i, z, m_colours);
            if (c.id == m_chart) {
                p->setPen(QPen(m_ink, 1.6));
                p->setBrush(Qt::NoBrush);
                p->drawRoundedRect(q, 10, 10);
                p->setPen(QPen(m_paper, 1.5));
                p->setBrush(m_ink);
                p->drawEllipse(q.bottomRight() - QPointF(3, 3), 4.5, 4.5);
                p->setBrush(Qt::NoBrush);
            }
            p->setRenderHint(QPainter::Antialiasing, false);
        }
        p->restore();
    }
    // ── letters and numbers ─────────────────────────────────────
    QFont f(QStringLiteral("Inter"));
    f.setPixelSize(11);
    QFont fat = f;
    fat.setWeight(QFont::DemiBold);
    const auto rowOn = [&](int r) { for (const Box &b : m_sel) if (r >= b.r1 && r <= b.r2) return b.c1 == 0 && b.c2 == MAX_COLS - 1 ? 2 : 1; return 0; };
    const auto colOn = [&](int c) { for (const Box &b : m_sel) if (c >= b.c1 && c <= b.c2) return b.r1 == 0 && b.r2 == MAX_ROWS - 1 ? 2 : 1; return 0; };
    const bool marks = m_chart < 0 && !elsewhere;
    const auto letters = [&](int from, int to, const QRectF &clip) {
        p->save();
        p->setClipRect(clip);
        for (int c = from; c <= to; ++c) {
            const QRectF q = rectOf({0, c, 0, c});
            const QRectF h(q.left(), HEAD - STRIP, q.width(), STRIP);
            if (h.width() < 1) continue;
            const int on = marks ? colOn(c) : 0;
            if (on) p->fillRect(h.adjusted(0, 0, -1, -1), on == 2 ? m_ink : i.over(0.09));
            p->setFont(on ? fat : f);
            p->setPen(on == 2 ? m_paper : on ? m_ink : m_muted);
            p->drawText(h, Qt::AlignCenter, columnName(c));
            p->setPen(QPen(i.over(0.1), 1));
            p->drawLine(QPointF(h.right() - 0.5, h.top() + 6), QPointF(h.right() - 0.5, h.bottom() - 6));
        }
        p->restore();
    };
    const auto numbers = [&](int from, int to, const QRectF &clip) {
        p->save();
        p->setClipRect(clip);
        // Small ones say only every other, or every fifth.
        const int every = m.rowHeight * z >= 13 ? 1 : m.rowHeight * z >= 7 ? 2 : 5;
        for (int r = from; r <= to; ++r) {
            const QRectF q = rectOf({r, 0, r, 0});
            const QRectF h(0, q.top(), m_headLeft, q.height());
            if (h.height() < 1) continue;
            const int on = marks ? rowOn(r) : 0;
            if (on) p->fillRect(h.adjusted(1, 0, -1, -1), on == 2 ? m_ink : i.over(0.09));
            if (h.height() < (every > 1 ? 4 : 9) || (r + 1) % every) continue;
            p->setFont(on ? fat : f);
            p->setPen(on == 2 ? m_paper : on ? m_ink : m_muted);
            p->drawText(h.adjusted(0, -8, -9, 8), Qt::AlignRight | Qt::AlignVCenter, QString::number(r + 1));
        }
        p->restore();
    };
    letters(c1, c2, QRectF(k.x(), HEAD - STRIP, width() - k.x(), STRIP));
    if (fc) letters(0, m.freezeCols - 1, QRectF(m_headLeft, HEAD - STRIP, k.x() - m_headLeft, STRIP));
    numbers(r1, r2, QRectF(0, k.y(), m_headLeft, height() - k.y()));
    if (fr) numbers(0, m.freezeRows - 1, QRectF(0, HEAD, m_headLeft, k.y() - HEAD));
    p->setPen(QPen(i.over(0.2), 1));
    p->drawLine(QPointF(0, HEAD - 0.5), QPointF(width(), HEAD - 0.5));
    p->drawLine(QPointF(m_headLeft - 0.5, HEAD - STRIP), QPointF(m_headLeft - 0.5, height()));
    if (fr || fc) {
        // Where it is frozen, but not across a chart.
        QRegion clear(0, 0, int(width()), int(height()));
        for (const Chart &c : m.charts) clear -= chartRect(c, true, true).toAlignedRect();
        p->save();
        p->setClipRegion(clear);
        p->setPen(QPen(i.over(0.36), 1));
        if (fr) p->drawLine(QPointF(0, k.y() - 0.5), QPointF(width(), k.y() - 0.5));
        if (fc) p->drawLine(QPointF(k.x() - 0.5, HEAD - STRIP), QPointF(k.x() - 0.5, height()));
        p->restore();
    }
    // How large it gets, while an edge is dragged.
    if (m_down && (m_press.what == Hit::ColumnEdge || m_press.what == Hit::RowEdge)) {
        const bool col = m_press.what == Hit::ColumnEdge;
        const QRectF q = rectOf(col ? Box{0, m_press.c, 0, m_press.c} : Box{m_press.r, 0, m_press.r, 0});
        const double e = (col ? q.left() : q.top()) + m_size * z;
        p->setPen(QPen(m_ink, 1, Qt::DashLine));
        if (col) p->drawLine(QPointF(e - 0.5, HEAD - STRIP), QPointF(e - 0.5, height()));
        else p->drawLine(QPointF(0, e - 0.5), QPointF(width(), e - 0.5));
        const QString t = QString::number(int(m_size));
        const QRectF tag(col ? QPointF(e + 6, HEAD + 6) : QPointF(m_headLeft + 6, e + 6), QSizeF(34, 20));
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(m_ink);
        p->drawRoundedRect(tag, 10, 10);
        p->setPen(m_paper);
        p->setFont(fat);
        p->drawText(tag, Qt::AlignCenter, t);
    }
}

// ── choosing ────────────────────────────────────────────────────────────────
Box SheetGrid::widened(Box b) const
{
    const SheetData *s = sheet();
    if (!s) return b;
    for (bool more = true; more;) {
        more = false;
        for (const Box &m : s->meta.merges)
            if (m.meets(b) && !(b.has(m.r1, m.c1) && b.has(m.r2, m.c2)) && !(b.r1 == 0 && b.r2 == MAX_ROWS - 1) && !(b.c1 == 0 && b.c2 == MAX_COLS - 1)) {
                b = {qMin(b.r1, m.r1), qMin(b.c1, m.c1), qMax(b.r2, m.r2), qMax(b.c2, m.c2)};
                more = true;
            }
    }
    return b;
}

Box SheetGrid::bounded(const Box &b, bool looks) const
{
    int r = 0, c = 0;
    sheet()->used(&r, &c, looks);
    return {b.r1, b.c1, b.r2 == MAX_ROWS - 1 ? qMax(b.r1, qMin(b.r2, r - 1)) : b.r2, b.c2 == MAX_COLS - 1 ? qMax(b.c1, qMin(b.c2, c - 1)) : b.c2};
}

void SheetGrid::chooseBox(const Box &b, int r, int c)
{
    m_sel = {widened(b)};
    m_r = r, m_c = c;
    if (const Box *m = sheet()->mergeAt(r, c)) m_r = m->r1, m_c = m->c1;
    m_tab = m_c;
    m_chart = -1;
    m_counting.start();
    emit chosen();
    update();
}

void SheetGrid::choose(int r, int c, bool extend, bool add)
{
    r = qBound(0, r, MAX_ROWS - 1), c = qBound(0, c, MAX_COLS - 1);
    m_chart = -1;
    if (extend) {
        m_er = r, m_ec = c;
        const Box b = widened({qMin(m_ar, r), qMin(m_ac, c), qMax(m_ar, r), qMax(m_ac, c)});
        if (m_sel.isEmpty()) m_sel << b; else m_sel.last() = b;
    } else {
        if (!add) m_sel.clear();
        m_ar = m_er = r, m_ac = m_ec = c;
        m_sel << widened({r, c, r, c});
        m_r = m_sel.last().r1, m_c = m_sel.last().c1;
        if (!sheet()->mergeAt(r, c)) m_r = r, m_c = c;
        m_tab = m_c;
    }
    m_counting.start();
    emit chosen();
    update();
}

void SheetGrid::chooseAll()
{
    // First what belongs together round this cell, then everything.
    Box b{m_r, m_c, m_r, m_c};
    int ur = 0, uc = 0;
    sheet()->used(&ur, &uc);
    for (bool more = true; more;) {
        more = false;
        const auto any = [&](int r1, int c1, int r2, int c2) { bool f = false; if (r1 >= 0 && c1 >= 0) sheet()->each({r1, c1, r2, c2}, [&](int, int, Cell &x) { f = f || x.kind != Value::Empty; }); return f; };
        if (b.r1 > 0 && any(b.r1 - 1, qMax(0, b.c1 - 1), b.r1 - 1, b.c2 + 1)) { --b.r1; more = true; }
        if (b.r2 < ur && any(b.r2 + 1, qMax(0, b.c1 - 1), b.r2 + 1, b.c2 + 1)) { ++b.r2; more = true; }
        if (b.c1 > 0 && any(qMax(0, b.r1 - 1), b.c1 - 1, b.r2 + 1, b.c1 - 1)) { --b.c1; more = true; }
        if (b.c2 < uc && any(qMax(0, b.r1 - 1), b.c2 + 1, b.r2 + 1, b.c2 + 1)) { ++b.c2; more = true; }
    }
    const bool alone = b.r1 == b.r2 && b.c1 == b.c2;
    if (alone || whole() == widened(b) || whole().rows() * qint64(whole().cols()) > b.rows() * qint64(b.cols())) b = {0, 0, MAX_ROWS - 1, MAX_COLS - 1};
    m_ar = b.r1, m_ac = b.c1, m_er = b.r2, m_ec = b.c2;
    chooseBox(b, m_r, m_c);
}

void SheetGrid::unselectChart()
{
    m_chart = -1;
    emit chosen();
    update();
}

void SheetGrid::step(int dr, int dc, bool extend, bool far)
{
    const SheetData &s = *sheet();
    int r = extend ? m_er : m_r, c = extend ? m_ec : m_c;
    if (!extend) if (const Box *m = s.mergeAt(r, c)) { if (dr > 0) r = m->r2; if (dc > 0) c = m->c2; }
    const int by = qMax(std::abs(dr), std::abs(dc));
    for (int i = 0; i < by; ++i) {
        if (far) (dr ? r : c) = s.leap(r, c, dr > 0 ? 1 : dr < 0 ? -1 : 0, dc > 0 ? 1 : dc < 0 ? -1 : 0);
        else if (dr) r = m_rows.next(r, dr > 0 ? 1 : -1);
        else c = m_cols.next(c, dc > 0 ? 1 : -1);
        if (far) break;
    }
    choose(r, c, extend);
    show(r, c);
}

void SheetGrid::travel(int down, int right)
{
    const Box b = whole();
    const qint64 cells = qint64(b.rows()) * b.cols();
    if (m_sel.size() > 1 || cells < 2 || (sheet()->mergeAt(m_r, m_c) && *sheet()->mergeAt(m_r, m_c) == b)) {
        if (down) {
            const int c = right ? m_c : m_tab;
            const int was = m_tab;
            int r = m_r;
            if (const Box *m = sheet()->mergeAt(m_r, m_c)) if (down > 0) r = m->r2;
            choose(m_rows.next(r, down > 0 ? 1 : -1), c);
            m_tab = was;
        } else if (right) {
            const int was = m_tab;
            int c = m_c;
            if (const Box *m = sheet()->mergeAt(m_r, m_c)) if (right > 0) c = m->c2;
            choose(m_r, m_cols.next(c, right > 0 ? 1 : -1));
            m_tab = was;
        }
        show(m_r, m_c);
        return;
    }
    // Round inside of what is chosen.
    const auto wrap = [](int &a, int &b2, int lo, int hi, int lo2, int hi2, int d) {
        a += d;
        if (a > hi) { a = lo; if (++b2 > hi2) b2 = lo2; }
        if (a < lo) { a = hi; if (--b2 < lo2) b2 = hi2; }
    };
    for (int i = 0; i < 100000; ++i) {
        if (down) wrap(m_r, m_c, b.r1, b.r2, b.c1, b.c2, down); else if (right) wrap(m_c, m_r, b.c1, b.c2, b.r1, b.r2, right);
        const Box *m = sheet()->mergeAt(m_r, m_c);
        if ((!m || (m->r1 == m_r && m->c1 == m_c)) && m_rows.size(m_r) > 0 && m_cols.size(m_c) > 0) break;
    }
    show(m_r, m_c);
    emit chosen();
    update();
}

QString boxName(const Box &b)
{
    if (b.r1 == 0 && b.r2 == MAX_ROWS - 1 && b.c1 == 0 && b.c2 == MAX_COLS - 1) return QStringLiteral("All");
    if (b.r1 == 0 && b.r2 == MAX_ROWS - 1) return columnName(b.c1) + u':' + columnName(b.c2);
    if (b.c1 == 0 && b.c2 == MAX_COLS - 1) return QString::number(b.r1 + 1) + u':' + QString::number(b.r2 + 1);
    return boxText(b);
}

QString SheetGrid::where() const
{
    if (!sheet()) return {};
    const Box b = whole();
    if (m_sel.size() == 1) {
        for (auto i = core().names.begin(); i != core().names.end(); ++i) {
            const QList<Piece> p = pieces(i->means);
            if (p.size() == 1 && p[0].kind == Piece::Reference && !p[0].ref.sheet.compare(sheet()->meta.name, Qt::CaseInsensitive) && Box{p[0].ref.r1, p[0].ref.c1, p[0].ref.r2, p[0].ref.c2} == b)
                return core().nameText.value(i.key());
        }
    }
    if (m_down && m_press.what == Hit::Cell && b.rows() * qint64(b.cols()) > 1) return QStringLiteral("%1 × %2").arg(b.rows()).arg(b.cols());
    return columnName(m_c) + QString::number(m_r + 1);
}

QString SheetGrid::chosenRef() const { return sheet() ? boxName(bounded(whole())) : QString(); }

QString SheetGrid::goTo(const QString &place)
{
    QString t = place.trimmed();
    if (t.startsWith(u'#')) t.remove(0, 1);
    const auto named = core().names.constFind(QStringLiteral("0 ") + t.toUpper());
    if (named != core().names.constEnd()) t = named->means;
    const QList<Piece> p = pieces(t);
    if (p.size() != 1 || p[0].kind != Piece::Reference) return QStringLiteral("There is no such place. Type a cell like B12, a range like B2:D9, or a name");
    const Ref q = p[0].ref;
    if (!q.sheet.isEmpty()) {
        const int i = core().indexOf(q.sheet);
        if (i < 0) return QStringLiteral("There is no sheet of that name");
        m_book->setSheet(i);
    }
    m_ar = q.r1, m_ac = q.c1, m_er = q.r2, m_ec = q.c2;
    chooseBox({q.r1, q.c1, q.r2, q.c2}, q.r1, q.c1);
    show(q.r1, q.c1);
    return {};
}

QString SheetGrid::typed() const { return sheet() ? core().typed(*sheet(), m_r, m_c) : QString(); }

bool SheetGrid::filtered() const { return sheet() && sheet()->meta.filter.on; }
bool SheetGrid::frozen() const { return sheet() && (sheet()->meta.freezeRows || sheet()->meta.freezeCols); }

QString SheetGrid::note() const
{
    const SheetData *s = sheet();
    if (!s) return {};
    Box b;
    const Cell *x = s->at(m_r, m_c);
    if (x && x->spilt && s && core().spillAt(*s, m_r, m_c, &b)) return QStringLiteral("Filled by the formula in ") + columnName(b.c1) + QString::number(b.r1 + 1);
    if (x && x->kind == Value::Error) {
        static const QHash<QString, QString> all{{"#DIV/0!", "Something is divided by nought"}, {"#N/A", "What was looked for is not there"}, {"#NAME?", "There is a name in it that nobody knows"},
            {"#NULL!", "The two ranges do not meet"}, {"#NUM!", "A number is too large, too small or not allowed there"}, {"#REF!", "It refers to a cell that is gone"}, {"#VALUE!", "There is a text where a number is needed"},
            {"#SPILL!", "There is something in the way of what it wants to fill"}, {"#CALC!", "It gives nothing at all"}, {"#CYCLE!", "It depends on itself"}};
        return all.value(x->s);
    }
    if (const auto i = s->meta.links.constFind(quint64(m_r) << 14 | quint64(m_c)); i != s->meta.links.constEnd()) return *i + QStringLiteral("   Ctrl+click opens it");
    for (const Check &c : s->meta.checks)
        if (c.asks && !c.ask.isEmpty()) for (const Box &w : c.where) if (w.has(m_r, m_c)) return c.ask;
    return {};
}

QVariantMap SheetGrid::look() const
{
    if (!sheet()) return {};
    const Style &s = core().style(core().styleAt(*sheet(), m_r, m_c));
    static const char *h[] = {"", "left", "center", "right", "fill", "justify", "across"}, *v[] = {"bottom", "middle", "top"};
    return {{"bold", s.bold}, {"italic", s.italic}, {"underline", s.underline > 0}, {"strike", s.strike}, {"wrap", s.wrap}, {"size", s.size > 0 ? s.size : core().size}, {"font", s.font},
            {"ink", s.ink ? QVariant(QColor::fromRgba(s.ink)) : QVariant()}, {"fill", s.fill ? QVariant(QColor::fromRgba(s.fill)) : QVariant()}, {"h", h[s.h]}, {"v", v[s.v]}, {"indent", s.indent}, {"turn", s.turn}, {"format", s.format},
            {"merged", sheet()->mergeAt(m_r, m_c) != nullptr}, {"grid", sheet()->meta.grid}};
}

void SheetGrid::count()
{
    const SheetData *s = sheet();
    if (!s) return;
    double sum = 0, lo = 0, hi = 0, carry = 0;
    qint64 n = 0, all = 0;
    QString format;
    QSet<quint64> seen;
    const bool more = m_sel.size() > 1;
    for (const Box &b : m_sel)
        s->each(b, [&](int r, int c, Cell &x) {
            if (x.kind == Value::Empty || s->meta.hiddenRows.value(r)) return;
            if (more) { const quint64 k = quint64(r) << 14 | quint64(c); if (seen.contains(k)) return; seen.insert(k); }
            ++all;
            if (x.kind != Value::Number) return;
            if (!n++) { lo = hi = x.n; format = core().style(core().styleAt(*s, r, c)).format; }
            const double y = x.n - carry, t = sum + y;         // so that a tenth added ten times is one
            carry = (t - sum) - y;
            sum = t;
            lo = qMin(lo, x.n), hi = qMax(hi, x.n);
        });
    const auto say = [&](double v) {
        if (isDateFormat(format)) return ::show(Value::num(v), format);
        // As in the cells, but with their digits if there is no format.
        return format.isEmpty() ? QLocale::c().toString(v, 'f', qBound(0, int(QString::number(v, 'g', 10).section(u'.', 1).section(u'e', 0, 0).size()), 6)) : ::show(Value::num(v), format).trimmed();
    };
    m_stats = {{"count", all}, {"numbers", n}};
    if (n) m_stats.insert({{"sum", isDateFormat(format) ? QString() : say(sum)}, {"average", say(sum / double(n))}, {"least", say(lo)}, {"most", say(hi)}});
    emit counted();
}

// ── typing ──────────────────────────────────────────────────────────────────
void SheetGrid::beginTyping(const QString &instead, bool replace)
{
    if (!sheet() || m_typing) return;
    const Cell *x = sheet()->at(m_r, m_c);
    if (x && x->spilt) { emit said(note()); return; }
    show(m_r, m_c);
    m_typing = true;
    m_fresh = replace;
    m_typeSheet = sheet()->id;
    m_taken.on = false;
    m_draft = replace ? instead : typed();
    m_caret = int(m_draft.size());
    m_pointFrom = -1;
    study();
    emit typingChanged();
    emit editMoved();
    emit draftSet(m_draft, m_caret);
    emit draftChanged();
}

void SheetGrid::setDraft(const QString &text, int caret)
{
    if (!m_typing || (text == m_draft && caret == m_caret)) return;
    if (text != m_draft || caret != m_pointTo) m_pointFrom = -1;
    m_draft = text;
    m_caret = qBound(0, caret, int(text.size()));
    study();
    emit draftChanged();
    emit editMoved();
}

void SheetGrid::study()
{
    m_outlines.clear();
    m_offers.clear();
    m_hint.clear();
    if (!m_draft.startsWith(u'=')) return;
    const QList<Piece> all = pieces(m_draft.mid(1));
    QHash<QString, int> seen;
    struct Open { QString name; int arg = 0; };
    QList<Open> open;
    for (int i = 0; i < all.size(); ++i) {
        const Piece &p = all[i];
        if (p.kind == Piece::Reference) {
            const int on = p.ref.sheet.isEmpty() ? 0 : core().indexOf(p.ref.sheet);
            Outline o;
            o.box = {p.ref.r1, p.ref.c1, p.ref.r2, p.ref.c2};
            o.sheet = p.ref.sheet.isEmpty() ? 0 : on < 0 ? -1 : core().sheets[size_t(on)]->id;
            const QString k = boxText(o.box) + QString::number(o.sheet);
            if (!seen.contains(k)) seen.insert(k, int(seen.size()));
            o.nth = seen.value(k);
            o.from = p.from + 1, o.to = p.to + 1;
            m_outlines << o;
        }
        if (p.from + 1 >= m_caret) continue;
        if (p.kind == Piece::Open) open << Open{i && all[i - 1].kind == Piece::Function && all[i - 1].to == p.from ? m_draft.mid(all[i - 1].from + 1, all[i - 1].to - all[i - 1].from).toUpper() : QString(), 0};
        else if (p.kind == Piece::Close && p.to + 1 <= m_caret) { if (!open.isEmpty()) open.removeLast(); }
        else if (p.kind == Piece::Comma && !open.isEmpty()) ++open.last().arg;
        // A name that is not finished yet.
        if (p.to + 1 == m_caret && (p.kind == Piece::Name || p.kind == Piece::Function || (p.kind == Piece::Reference && !p.ref.block && p.ref.sheet.isEmpty() && !p.ref.ac1 && !p.ref.ar1)) && m_pointFrom < 0) {
            const QString start = m_draft.mid(p.from + 1, p.to - p.from).toUpper();
            if (p.kind == Piece::Reference && start.back().isDigit() && !knownFunction(start) && start.size() < 3) continue;
            QStringList names = functionNames();
            // The short ones are the ones that are used most.
            std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) { return a.size() != b.size() ? a.size() < b.size() : a < b; });
            for (auto k = core().names.begin(); k != core().names.end(); ++k)
                if (!k->sheet && !k->hidden && k.key().mid(2).startsWith(start) && m_offers.size() < 3) m_offers << QVariantMap{{"name", core().nameText.value(k.key())}, {"does", k->means}, {"function", false}};
            for (const QString &n : names)
                if (n.startsWith(start) && m_offers.size() < 8) { const FunctionHelp h = functionHelp(n); m_offers << QVariantMap{{"name", n}, {"takes", h.takes}, {"does", h.does}, {"function", true}}; }
            if (m_offers.size() == 1 && m_offers[0].toMap()["name"].toString().toUpper() == start && p.kind == Piece::Function) m_offers.clear();
        }
    }
    while (!open.isEmpty() && open.last().name.isEmpty()) open.removeLast();
    if (!open.isEmpty() && knownFunction(open.last().name)) {
        const FunctionHelp h = functionHelp(open.last().name);
        m_hint = {{"name", h.name}, {"takes", h.takes}, {"does", h.does}, {"arg", open.last().arg}};
    }
}

void SheetGrid::takeOffer(int i)
{
    if (i < 0 || i >= m_offers.size()) return;
    const QVariantMap o = m_offers[i].toMap();
    int from = m_caret;
    while (from > 1 && (m_draft[from - 1].isLetterOrNumber() || m_draft[from - 1] == u'.' || m_draft[from - 1] == u'_')) --from;
    int to = m_caret;
    QString put = o["name"].toString();
    if (o["function"].toBool()) { if (to < m_draft.size() && m_draft[to] == u'(') ++to; put += u'('; }
    m_draft = m_draft.left(from) + put + m_draft.mid(to);
    m_caret = from + int(put.size());
    study();
    m_offers.clear();
    emit draftSet(m_draft, m_caret);
    emit draftChanged();
    emit editMoved();
}

void SheetGrid::turnRef()
{
    for (const Outline &o : m_outlines) {
        if (m_caret < o.from || m_caret > o.to) continue;
        Ref q = pieces(m_draft.mid(o.from, o.to - o.from)).value(0).ref;
        // Both, the row, the column, neither.
        const int now = (q.ar1 ? 1 : 0) + (q.ac1 ? 2 : 0), next = now == 0 ? 3 : now == 3 ? 1 : now == 1 ? 2 : 0;
        q.ar1 = q.ar2 = next & 1;
        q.ac1 = q.ac2 = next & 2;
        const QString t = refText(q);
        const int from = o.from;
        m_draft.replace(from, o.to - o.from, t);
        m_caret = from + int(t.size());
        if (m_pointFrom >= 0) m_pointTo = m_caret;
        study();
        m_offers.clear();
        emit draftSet(m_draft, m_caret);
        emit draftChanged();
        return;
    }
}

bool SheetGrid::waitsForRef() const
{
    if (!m_typing || !m_draft.startsWith(u'=')) return false;
    if (m_pointFrom >= 0 && m_caret == m_pointTo) return true;
    int i = m_caret - 1;
    while (i > 0 && m_draft[i] == u' ') --i;
    return i >= 0 && QStringLiteral("=(,;:+-*/^&<>{").contains(m_draft[i]) && m_draft.left(m_caret).count(u'"') % 2 == 0;
}

void SheetGrid::point(int r, int c, bool extend)
{
    if (m_pointFrom < 0) m_pointFrom = m_pointTo = m_caret;
    if (!extend) m_pr = r, m_pc = c;
    m_pr2 = r, m_pc2 = c;
    const Box b = widened({qMin(m_pr, r), qMin(m_pc, c), qMax(m_pr, r), qMax(m_pc, c)});
    Ref q;
    q.r1 = b.r1, q.c1 = b.c1, q.r2 = b.r2, q.c2 = b.c2;
    q.block = !(b.r1 == b.r2 && b.c1 == b.c2);
    if (const Box *m = sheet()->mergeAt(b.r1, b.c1); m && *m == b) { q.r2 = q.r1; q.c2 = q.c1; q.block = false; }
    q.wholeCols = b.r1 == 0 && b.r2 == MAX_ROWS - 1;
    q.wholeRows = b.c1 == 0 && b.c2 == MAX_COLS - 1;
    if (sheet()->id != m_typeSheet) q.sheet = sheet()->meta.name;
    const QString t = refText(q);
    m_draft.replace(m_pointFrom, m_pointTo - m_pointFrom, t);
    m_pointTo = m_caret = m_pointFrom + int(t.size());
    study();
    m_offers.clear();
    emit draftSet(m_draft, m_caret);
    emit draftChanged();
    show(r, c);
}

bool SheetGrid::pointBy(int down, int right, bool extend)
{
    if (!m_typing) return false;
    if (!waitsForRef()) {
        if (!m_fresh || m_draft.startsWith(u'=')) return false;
        return commit(down, right);
    }
    if (m_pointFrom < 0) m_pr2 = m_pr = m_r, m_pc2 = m_pc = m_c;
    point(down ? m_rows.next(m_pr2, down) : m_pr2, right ? m_cols.next(m_pc2, right) : m_pc2, extend);
    return true;
}

void SheetGrid::cancel()
{
    if (!m_typing) return;
    m_typing = false;
    m_outlines.clear(); m_offers.clear(); m_hint.clear();
    m_draft.clear();
    if (sheet()->id != m_typeSheet)
        for (int i = 0; i < int(core().sheets.size()); ++i) if (core().sheets[size_t(i)]->id == m_typeSheet) m_book->setSheet(i);
    emit typingChanged();
    emit draftChanged();
    forceActiveFocus();
}

/** As it is written everywhere: names in capitals, references without what is not needed. */
static QString tidied(const QString &f)
{
    QString out;
    int from = 0;
    for (const Piece &p : pieces(f)) {
        QString t;
        if (p.kind == Piece::Function) t = f.mid(p.from, p.to - p.from).toUpper();
        else if (p.kind == Piece::Reference) t = refText(p.ref);
        else continue;
        out += QStringView(f).mid(from, p.from - from);
        out += t;
        from = p.to;
    }
    return out + f.mid(from);
}

static QString refused(SheetCore &core, const SheetData &s, const Check &c, int r, int c0, const Value &v)
{
    if (v.kind == Value::Empty) return {};
    const Box &at = c.where[0];
    const auto ask = [&](const QString &f) { return core.ask(SheetCore::carried(f, r - at.r1, c0 - at.c1), s, r, c0); };
    bool ok = true;
    if (c.type == QLatin1String("list")) {
        const Value all = ask(c.a);
        ok = false;
        if (all.kind == Value::Text) { for (const QString &x : all.s.split(u',')) ok = ok || x.trimmed() == show(v, {}); }
        else if (all.kind == Value::Array) { for (const Value &x : *all.cells) ok = ok || !compareValues(x, v); }
        else ok = !compareValues(all, v);
    } else if (c.type == QLatin1String("custom")) {
        ok = true;              // could only be told once it is in there
    } else if (!c.type.isEmpty() && c.type != QLatin1String("none")) {
        Value x = v;
        if (c.type == QLatin1String("textLength")) x = Value::num(double(show(v, {}).size()));
        ok = x.kind == Value::Number && (c.type != QLatin1String("whole") || x.n == std::floor(x.n));
        if (ok) {
            const int a = compareValues(x, ask(c.a)), b = c.b.isEmpty() ? 0 : compareValues(x, ask(c.b));
            ok = c.op == QLatin1String("notBetween") ? a < 0 || b > 0 : c.op == QLatin1String("equal") ? !a : c.op == QLatin1String("notEqual") ? a : c.op == QLatin1String("greaterThan") ? a > 0 : c.op == QLatin1String("lessThan") ? a < 0
                : c.op == QLatin1String("greaterThanOrEqual") ? a >= 0 : c.op == QLatin1String("lessThanOrEqual") ? a <= 0 : a >= 0 && b <= 0;
        }
    }
    return ok || !c.warns ? QString() : c.words.isEmpty() ? QStringLiteral("Only certain values may be typed here") : c.words;
}

bool SheetGrid::commit(int down, int right, bool all)
{
    if (!m_typing) return false;
    SheetData *to = nullptr;
    for (const SheetP &s : core().sheets) if (s->id == m_typeSheet) to = s.get();
    QString t = m_draft;
    if (!to) { cancel(); return false; }
    Content x;
    QString format;
    const Style &old = core().style(core().styleAt(*to, m_r, m_c));
    if (t.size() > 1 && t[0] == u'=' && old.format != QLatin1String("@")) {
        QString f = t.mid(1), why;
        NodeP n = core().parse(f, &why, to->id);
        // Brackets that were only forgotten at the end.
        for (int i = 0; !n && i < 8; ++i) if (NodeP m = core().parse(f + QString(i + 1, u')'), nullptr, to->id)) { n = m; f += QString(i + 1, u')'); }
        if (!n) {
            emit said(QStringLiteral("This formula cannot be read") + (why.isEmpty() ? QString() : QStringLiteral(": ") + why));
            return false;
        }
        x = Content::formula(tidied(f));
    } else if (old.format == QLatin1String("@") && !t.isEmpty()) {
        x = Content::of(Value::text(t));
    } else {
        if (t.size() > 32767) { emit said(QStringLiteral("A cell can hold 32,767 letters, and this is more")); return false; }
        Value v = understand(t, &format);
        if (v.kind == Value::Number && old.format.endsWith(u'%') && !t.contains(u'%')) v.n /= 100;
        x = Content::of(v);
        for (const Check &c : to->meta.checks)
            for (const Box &b : c.where)
                if (b.has(m_r, m_c))
                    if (const QString no = refused(core(), *to, c, m_r, m_c, v); !no.isEmpty()) {
                        emit said(no);
                        if (c.style.isEmpty() || c.style == QLatin1String("stop")) return false;
                    }
    }
    const int r = m_r, c = m_c;
    m_typing = false;
    m_outlines.clear(); m_offers.clear(); m_hint.clear();
    if (sheet() != to)
        for (int i = 0; i < int(core().sheets.size()); ++i) if (core().sheets[size_t(i)].get() == to) m_book->setSheet(i);
    m_r = r, m_c = c;
    QList<Box> where;
    if (all) for (const Box &b : m_sel) where << bounded(b);
    else where << Box{r, c, r, c};
    m_book->run(QStringLiteral("Typing"), [&] {
        for (const Box &b : where) {
            if (qint64(b.rows()) * b.cols() > 1000000) continue;
            for (int cc = b.c1; cc <= b.c2; ++cc)
                for (int rr = b.r1; rr <= b.r2; ++rr) {
                    const Box *m = to->mergeAt(rr, cc);
                    if (m && (m->r1 != rr || m->c1 != cc)) continue;
                    Content y = x;
                    const Cell *was = to->at(rr, cc);
                    y.style = was ? was->style : -1;
                    if (y.kind == Content::Formula) y.s = SheetCore::carried(x.s, rr - r, cc - c);
                    if (x.kind == Content::Text && x.s.contains(u'\n') && !core().style(core().styleAt(*to, rr, cc)).wrap) {
                        Style st = core().style(core().styleAt(*to, rr, cc));
                        st.wrap = true;
                        y.style = core().styleId(st);
                    }
                    if (!format.isEmpty() && core().style(core().styleAt(*to, rr, cc)).format.isEmpty()) {
                        Style st = core().style(core().styleAt(*to, rr, cc));
                        st.format = format;
                        y.style = core().styleId(st);
                    }
                    core().put(*to, rr, cc, y);
                }
            core().recalc();
            fitRows(b);
        }
    });
    emit typingChanged();
    emit draftChanged();
    forceActiveFocus();
    if (down || right) travel(down, right);
    changed();
    return true;
}

QRectF SheetGrid::editRect() const
{
    if (!m_typing || !sheet() || sheet()->id != m_typeSheet) return {-10000, -10000, 10, 10};
    QRectF q = rectOf(widened({m_r, m_c, m_r, m_c}));
    // As wide as what is in it, over the cells beside it.
    double w = 0;
    const QFontMetricsF f(editFont());
    for (const QString &l : m_draft.split(u'\n')) w = qMax(w, f.horizontalAdvance(l));
    const bool wraps = core().style(core().styleAt(*sheet(), m_r, m_c)).wrap && !m_draft.startsWith(u'=');
    if (!wraps) q.setWidth(qBound(q.width(), w + 14, qMax(q.width(), width() - q.left() - 20)));
    const double lines = wraps ? f.boundingRect(QRectF(0, 0, q.width() - 10, 1e5), Qt::TextWordWrap, m_draft + u'|').height() : f.height() * double(m_draft.count(u'\n') + 1 + (w + 14 > q.width() ? std::ceil((w + 14) / q.width()) - 1 : 0));
    q.setHeight(qMax(q.height(), lines + 4));
    return q;
}
QFont SheetGrid::editFont() const
{
    if (!sheet()) return {};
    m_painter->zoom = zoom();
    return m_painter->font(core().style(core().styleAt(*sheet(), m_r, m_c)));
}
QColor SheetGrid::editFill() const
{
    const quint32 f = sheet() ? core().style(core().styleAt(*sheet(), m_r, m_c)).fill : 0;
    return f ? QColor::fromRgba(f) : m_paper;
}
QColor SheetGrid::editInk() const
{
    if (!sheet()) return m_ink;
    const Style &s = core().style(core().styleAt(*sheet(), m_r, m_c));
    return SheetPainter::colorOf(s.ink, inks(), s.fill ? QColor::fromRgba(s.fill) : QColor());
}
int SheetGrid::editAlign() const { return Qt::AlignLeft; }

void SheetGrid::dress(QQuickTextDocument *d)
{
    if (!d || !d->textDocument()) return;
    auto *h = new SheetInk(d->textDocument(), this);
    connect(this, &SheetGrid::draftChanged, h, [h] { h->rehighlight(); });
}

void SheetInk::highlightBlock(const QString &text)
{
    const QString &d = m_grid->m_draft;
    if (!m_grid->m_typing || !d.startsWith(u'=')) return;
    const int at = currentBlock().position();
    static const QTextCharFormat::UnderlineStyle lines[] = {QTextCharFormat::SingleUnderline, QTextCharFormat::DashUnderline, QTextCharFormat::DotLine, QTextCharFormat::DashDotLine};
    for (const SheetGrid::Outline &o : m_grid->m_outlines) {
        const int a = qMax(o.from, at), b = qMin(o.to, at + int(text.size()));
        if (a >= b) continue;
        QTextCharFormat f;
        f.setFontWeight(QFont::DemiBold);
        if (m_grid->m_colours) { QColor c = REFS[o.nth % 6]; f.setForeground(m_grid->inks().dark ? c.lighter(135) : c); }
        else { f.setUnderlineStyle(lines[o.nth % 4]); f.setUnderlineColor(m_grid->m_ink); }
        setFormat(a - at, b - a, f);
    }
    for (const Piece &p : pieces(d.mid(1)))
        if (p.kind == Piece::Function || p.kind == Piece::Text) {
            const int a = qMax(p.from + 1, at), b = qMin(p.to + 1, at + int(text.size()));
            if (a >= b) continue;
            QTextCharFormat f;
            if (p.kind == Piece::Text) f.setForeground(m_grid->m_muted); else f.setFontWeight(QFont::Medium);
            setFormat(a - at, b - a, f);
        }
}

// ── keys ────────────────────────────────────────────────────────────────────
void SheetGrid::keyPressEvent(QKeyEvent *e)
{
    if (!sheet()) return;
    const bool ctrl = e->modifiers() & Qt::ControlModifier, shift = e->modifiers() & Qt::ShiftModifier, alt = e->modifiers() & Qt::AltModifier;
    const int page = qMax(1, rowAt(height() - m_foot) - rowAt(corner().y() + 1) - 1);
    e->accept();
    if (m_chart >= 0) {
        if (e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) return removeChart();
        if (e->key() == Qt::Key_Escape) return unselectChart();
    }
    switch (e->key()) {
    case Qt::Key_Up: return step(-1, 0, shift, ctrl);
    case Qt::Key_Down: if (alt) { emit choicesWanted(rectOf(whole()).left(), rectOf(whole()).bottom(), rectOf(whole()).width()); return; } return step(1, 0, shift, ctrl);
    case Qt::Key_Left: return step(0, -1, shift, ctrl);
    case Qt::Key_Right: return step(0, 1, shift, ctrl);
    case Qt::Key_PageDown: case Qt::Key_PageUp: {
        const int d = e->key() == Qt::Key_PageDown ? 1 : -1;
        if (ctrl) {
            const int n = int(core().sheets.size());
            for (int i = m_book->sheet() + d; i >= 0 && i < n; i += d) if (!core().sheets[size_t(i)]->meta.hidden) { m_book->setSheet(i); break; }
            return;
        }
        setContentY(m_y + d * page * m_rows.size(rowAt(corner().y() + 1)) * zoom());
        return step(d * page, 0, shift, false);
    }
    case Qt::Key_Home: choose(ctrl ? sheet()->meta.freezeRows : shift ? m_er : m_r, ctrl ? sheet()->meta.freezeCols : 0, shift); return show(m_er, m_ec);
    case Qt::Key_End: {
        int r = 0, c = 0;
        sheet()->used(&r, &c);
        choose(ctrl ? qMax(0, r - 1) : shift ? m_er : m_r, qMax(0, c - 1), shift);
        return show(m_er, m_ec);
    }
    case Qt::Key_Return: case Qt::Key_Enter: return travel(shift ? -1 : 1, 0);
    case Qt::Key_Tab: return travel(0, 1);
    case Qt::Key_Backtab: return travel(0, -1);
    case Qt::Key_F2: return beginTyping();
    case Qt::Key_Delete: return clearCells(false, true);
    case Qt::Key_Backspace: return beginTyping(QString(), true);
    case Qt::Key_Escape: if (m_taken.on) { m_taken.on = false; update(); } else e->ignore(); return;
    case Qt::Key_Space:
        if (ctrl && shift) return chooseAll();
        if (ctrl) { const Box b = whole(); m_ar = 0, m_er = MAX_ROWS - 1; return chooseBox({0, b.c1, MAX_ROWS - 1, b.c2}, m_r, m_c); }
        if (shift) { const Box b = whole(); m_ac = 0, m_ec = MAX_COLS - 1; return chooseBox({b.r1, 0, b.r2, MAX_COLS - 1}, m_r, m_c); }
        break;
    default: break;
    }
    if (alt && !ctrl && (e->key() == Qt::Key_Equal || e->text() == QLatin1String("="))) return sum();
    if (ctrl && !alt) {
        const bool rows = whole().c1 == 0 && whole().c2 == MAX_COLS - 1, cols = whole().r1 == 0 && whole().r2 == MAX_ROWS - 1;
        switch (e->key()) {
        case Qt::Key_A: return chooseAll();
        case Qt::Key_C: return copy(false);
        case Qt::Key_X: return copy(true);
        case Qt::Key_V: return paste(shift ? QStringLiteral("values") : QString());
        case Qt::Key_Z: return shift ? m_book->redo() : m_book->undo();
        case Qt::Key_Y: return m_book->redo();
        case Qt::Key_B: return setLook(QStringLiteral("bold"), !look()["bold"].toBool());
        case Qt::Key_I: return setLook(QStringLiteral("italic"), !look()["italic"].toBool());
        case Qt::Key_U: return setLook(QStringLiteral("underline"), !look()["underline"].toBool());
        case Qt::Key_5: return setLook(QStringLiteral("strike"), !look()["strike"].toBool());
        case Qt::Key_D: return fillDown();
        case Qt::Key_R: return fillRight();
        case Qt::Key_Semicolon: return now(false);
        case Qt::Key_Colon: return now(true);
        case Qt::Key_L: if (shift) return toggleFilter(); break;
        case Qt::Key_Exclam: return setLook(QStringLiteral("format"), QStringLiteral("#,##0.00"));
        case Qt::Key_Percent: return setLook(QStringLiteral("format"), QStringLiteral("0%"));
        case Qt::Key_AsciiTilde: return setLook(QStringLiteral("format"), QString());
        case Qt::Key_9: return hideCells(true, true);
        case Qt::Key_0: return hideCells(false, true);
        case Qt::Key_ParenLeft: return hideCells(true, false);
        case Qt::Key_ParenRight: return hideCells(false, false);
        case Qt::Key_Plus: case Qt::Key_Equal: if (rows || cols) return insertCells(rows); emit menuWanted(QStringLiteral("insert"), rectOf(whole()).left(), rectOf(whole()).bottom()); return;
        case Qt::Key_Minus: if (rows || cols) return deleteCells(rows); emit menuWanted(QStringLiteral("delete"), rectOf(whole()).left(), rectOf(whole()).bottom()); return;
        default: break;
        }
        e->ignore();
        return;
    }
    const QString t = e->text();
    if (!t.isEmpty() && t[0].isPrint() && !alt) return beginTyping(t, true);
    e->ignore();
}

void SheetGrid::inputMethodEvent(QInputMethodEvent *e)
{
    // Letters put together from several keys come this way.
    if (!e->commitString().isEmpty()) beginTyping(e->commitString(), true);
    e->accept();
}

QVariant SheetGrid::inputMethodQuery(Qt::InputMethodQuery q) const
{
    if (q == Qt::ImEnabled) return true;
    if (q == Qt::ImCursorRectangle && sheet()) return rectOf({m_r, m_c, m_r, m_c});
    return QQuickPaintedItem::inputMethodQuery(q);
}

// ── the mouse ───────────────────────────────────────────────────────────────
SheetGrid::Hit SheetGrid::hit(QPointF p) const
{
    Hit h;
    const SheetData *s = sheet();
    if (!s || p.y() < HEAD - STRIP) return h;
    const Meta &m = s->meta;
    if (p.y() < HEAD) {
        if (p.x() < m_headLeft) { h.what = Hit::Corner; return h; }
        h.c = colAt(p.x());
        const QRectF q = rectOf({0, h.c, 0, h.c});
        h.what = Hit::Column;
        if (q.right() - p.x() < 5) h.what = Hit::ColumnEdge;
        else if (p.x() - q.left() < 4 && h.c > 0) { h.what = Hit::ColumnEdge; h.c = h.c - 1; }
        return h;
    }
    h.r = rowAt(p.y());
    if (p.x() < m_headLeft) {
        const QRectF q = rectOf({h.r, 0, h.r, 0});
        h.what = Hit::Row;
        if (q.bottom() - p.y() < 4) h.what = Hit::RowEdge;
        else if (p.y() - q.top() < 3 && h.r > 0) { h.what = Hit::RowEdge; h.r = h.r - 1; }
        return h;
    }
    h.c = colAt(p.x());
    for (int i = int(m.charts.size()) - 1; i >= 0; --i) {
        const QRectF q = chartRect(m.charts[i], p.x() < corner().x(), p.y() < corner().y());
        if (!q.contains(p)) continue;
        h.chart = m.charts[i].id;
        h.what = h.chart == m_chart && QLineF(p, q.bottomRight()).length() < 16 ? Hit::ChartCorner : Hit::ChartBody;
        return h;
    }
    h.what = Hit::Cell;
    if (m_typing || m_chart >= 0) return h;
    if (m.filter.on && h.r == m.filter.box.r1 && h.c >= m.filter.box.c1 && h.c <= m.filter.box.c2) {
        const QRectF q = rectOf({h.r, h.c, h.r, h.c});
        if (q.width() >= 24 && p.x() > q.right() - 20 && p.y() > q.bottom() - 19) { h.what = Hit::Funnel; return h; }
    }
    if (m_sel.size() == 1) {
        const QRectF q = rectOf(m_sel[0]);
        if (std::fabs(p.x() - q.right()) < 6 && std::fabs(p.y() - q.bottom()) < 6) h.what = Hit::Handle;
        else if (q.adjusted(-3, -3, 3, 3).contains(p) && !q.adjusted(3, 3, -3, -3).contains(p) && q.width() > 14 && q.height() > 12) h.what = Hit::Rim;
    }
    return h;
}

void SheetGrid::hoverMoveEvent(QHoverEvent *e)
{
    const Hit h = hit(e->position());
    Qt::CursorShape c = Qt::ArrowCursor;
    switch (h.what) {
    case Hit::ColumnEdge: c = Qt::SplitHCursor; break;
    case Hit::RowEdge: c = Qt::SplitVCursor; break;
    case Hit::Handle: c = Qt::CrossCursor; break;
    case Hit::Rim: case Hit::ChartBody: c = Qt::SizeAllCursor; break;
    case Hit::ChartCorner: c = Qt::SizeFDiagCursor; break;
    case Hit::Funnel: c = Qt::PointingHandCursor; break;
    case Hit::Cell: if (e->modifiers() & Qt::ControlModifier && sheet()->meta.links.contains(quint64(h.r) << 14 | quint64(h.c))) c = Qt::PointingHandCursor; break;
    default: break;
    }
    setCursor(c);
}

void SheetGrid::mousePressEvent(QMouseEvent *e)
{
    const Hit h = hit(e->position());
    if (h.what == Hit::Nothing) { e->ignore(); return; }
    const bool shift = e->modifiers() & Qt::ShiftModifier, ctrl = e->modifiers() & Qt::ControlModifier;
    m_from = m_at = e->position();
    // While a formula waits for one, a press on a cell puts it in.
    if (m_typing) {
        if (e->button() == Qt::LeftButton && waitsForRef() && (h.what == Hit::Cell || h.what == Hit::Column || h.what == Hit::Row || h.what == Hit::Handle || h.what == Hit::Rim)) {
            m_press = h;
            m_down = true;
            if (!shift) m_pointFrom = m_pointFrom >= 0 ? m_pointFrom : -1;
            if (h.what == Hit::Column) { point(0, h.c, shift); point(MAX_ROWS - 1, h.c, true); setContentY(m_y); }
            else if (h.what == Hit::Row) { point(h.r, 0, shift); point(h.r, MAX_COLS - 1, true); }
            else point(h.r, h.c, shift);
            return;
        }
        if (!commit(0, 0)) return;
    }
    forceActiveFocus();
    m_press = h;
    m_down = e->button() == Qt::LeftButton;
    m_draggedFar = false;
    if (e->button() == Qt::RightButton) {
        if (h.chart >= 0) { m_chart = h.chart; emit chosen(); update(); emit menuWanted(QStringLiteral("chart"), m_at.x(), m_at.y()); return; }
        bool inside = false;
        for (const Box &b : m_sel) inside = inside || (h.what == Hit::Column || h.what == Hit::ColumnEdge ? h.c >= b.c1 && h.c <= b.c2 && b.r2 == MAX_ROWS - 1 : h.what == Hit::Row || h.what == Hit::RowEdge ? h.r >= b.r1 && h.r <= b.r2 && b.c2 == MAX_COLS - 1 : b.has(h.r, h.c));
        if (!inside || m_chart >= 0) {
            if (h.what == Hit::Column || h.what == Hit::ColumnEdge) { m_ar = 0, m_er = MAX_ROWS - 1, m_ac = m_ec = h.c; chooseBox({0, h.c, MAX_ROWS - 1, h.c}, 0, h.c); }
            else if (h.what == Hit::Row || h.what == Hit::RowEdge) { m_ac = 0, m_ec = MAX_COLS - 1, m_ar = m_er = h.r; chooseBox({h.r, 0, h.r, MAX_COLS - 1}, h.r, 0); }
            else choose(h.r, h.c);
        }
        emit menuWanted(h.what == Hit::Column || h.what == Hit::ColumnEdge ? QStringLiteral("column") : h.what == Hit::Row || h.what == Hit::RowEdge ? QStringLiteral("row") : QStringLiteral("cell"), m_at.x(), m_at.y());
        return;
    }
    switch (h.what) {
    case Hit::Corner: m_ar = m_ac = 0, m_er = MAX_ROWS - 1, m_ec = MAX_COLS - 1; chooseBox({0, 0, MAX_ROWS - 1, MAX_COLS - 1}, m_r, m_c); break;
    case Hit::Column:
        if (!shift) m_ac = h.c;
        if (ctrl) m_sel << Box{};
        m_ar = 0, m_er = MAX_ROWS - 1, m_ec = h.c;
        { const auto keep = m_sel; chooseBox({0, qMin(m_ac, h.c), MAX_ROWS - 1, qMax(m_ac, h.c)}, shift ? m_r : rowAt(corner().y() + 1), shift ? m_c : h.c); if (ctrl) { const Box b = m_sel[0]; m_sel = keep; m_sel.last() = b; } }
        break;
    case Hit::Row:
        if (!shift) m_ar = h.r;
        if (ctrl) m_sel << Box{};
        m_ac = 0, m_ec = MAX_COLS - 1, m_er = h.r;
        { const auto keep = m_sel; chooseBox({qMin(m_ar, h.r), 0, qMax(m_ar, h.r), MAX_COLS - 1}, shift ? m_r : h.r, shift ? m_c : colAt(corner().x() + 1)); if (ctrl) { const Box b = m_sel[0]; m_sel = keep; m_sel.last() = b; } }
        break;
    case Hit::ColumnEdge: m_size = m_cols.size(h.c); update(); break;
    case Hit::RowEdge: m_size = m_rows.size(h.r); update(); break;
    case Hit::Funnel: { const QRectF q = rectOf({h.r, h.c, h.r, h.c}); m_down = false; choose(h.r, h.c); emit filterWanted(h.c - sheet()->meta.filter.box.c1, q.right() - 18, q.bottom()); break; }
    case Hit::ChartBody: case Hit::ChartCorner:
        m_chart = h.chart;
        for (const Chart &c : std::as_const(sheet()->meta.charts)) if (c.id == h.chart) m_chartWas = c;
        emit chosen();
        update();
        break;
    case Hit::Cell:
        if (ctrl && !shift) {
            if (const auto i = sheet()->meta.links.constFind(quint64(h.r) << 14 | quint64(h.c)); i != sheet()->meta.links.constEnd()) { m_down = false; emit linkWanted(*i); return; }
        }
        choose(h.r, h.c, shift, ctrl);
        break;
    default: break;
    }
}

void SheetGrid::drag(QPointF p)
{
    if (!m_down) return;
    if (QLineF(p, m_from).length() > 4) m_draggedFar = true;
    const QPointF in(qBound(m_headLeft + 1, p.x(), width() - 1), qBound(HEAD + 1, p.y(), height() - 1));
    const int r = rowAt(in.y()), c = colAt(in.x());
    const double z = zoom();
    if (m_typing) {
        if (m_press.what == Hit::Column) point(MAX_ROWS - 1, c, true);
        else if (m_press.what == Hit::Row) point(r, MAX_COLS - 1, true);
        else if (r != m_pr2 || c != m_pc2) point(r, c, true);
        return;
    }
    switch (m_press.what) {
    case Hit::Column: m_ec = c; chooseBox({0, qMin(m_ac, c), MAX_ROWS - 1, qMax(m_ac, c)}, m_r, m_c); break;
    case Hit::Row: m_er = r; chooseBox({qMin(m_ar, r), 0, qMax(m_ar, r), MAX_COLS - 1}, m_r, m_c); break;
    case Hit::Cell: if (r != m_er || c != m_ec) choose(r, c, true); break;
    case Hit::ColumnEdge: m_size = qBound(0.0, std::round((p.x() - rectOf({0, m_press.c, 0, m_press.c}).left()) / z), 1790.0); update(); break;
    case Hit::RowEdge: m_size = qBound(0.0, std::round((p.y() - rectOf({m_press.r, 0, m_press.r, 0}).top()) / z), 545.0); update(); break;
    case Hit::Handle: {
        const Box b = m_sel[0];
        // Along the way it was dragged further.
        const int dr = r > b.r2 ? r - b.r2 : r < b.r1 ? r - b.r1 : 0, dc = c > b.c2 ? c - b.c2 : c < b.c1 ? c - b.c1 : 0;
        const double wide = std::fabs(p.x() - m_from.x()), high = std::fabs(p.y() - m_from.y());
        m_drop = b;
        if (dr && (!dc || high >= wide)) (dr > 0 ? m_drop.r2 : m_drop.r1) += dr;
        else if (dc) (dc > 0 ? m_drop.c2 : m_drop.c1) += dc;
        m_dropping = !(m_drop == b);
        update();
        break;
    }
    case Hit::Rim: {
        const Box b = bounded(m_sel[0], true);
        const int r1 = qBound(0, b.r1 + r - rowAt(qBound(HEAD + 1, m_from.y(), height() - 1)), MAX_ROWS - b.rows()), c1 = qBound(0, b.c1 + c - colAt(qBound(m_headLeft + 1, m_from.x(), width() - 1)), MAX_COLS - b.cols());
        m_drop = {r1, c1, r1 + b.rows() - 1, c1 + b.cols() - 1};
        m_dropping = m_draggedFar;
        update();
        break;
    }
    case Hit::ChartBody: case Hit::ChartCorner:
        if (!m_draggedFar) break;
        m_chartMoving = true;
        for (Chart &k : sheet()->meta.charts) {
            if (k.id != m_chart) continue;
            const QPointF d = (p - m_from) / z;
            const auto put = [&](int r0, double y0, int c0, double x0, int &rr, double &yy, int &cc, double &xx) {
                const double x = qMax(0.0, m_cols.at(c0) + x0 + d.x()), y = qMax(0.0, m_rows.at(r0) + y0 + d.y());
                cc = m_cols.of(x), rr = m_rows.of(y);
                xx = std::round(x - m_cols.at(cc)), yy = std::round(y - m_rows.at(rr));
            };
            if (m_press.what == Hit::ChartBody) put(m_chartWas.r1, m_chartWas.y1, m_chartWas.c1, m_chartWas.x1, k.r1, k.y1, k.c1, k.x1);
            put(m_chartWas.r2, m_chartWas.y2, m_chartWas.c2, m_chartWas.x2, k.r2, k.y2, k.c2, k.x2);
            if (m_press.what == Hit::ChartCorner) {
                k.r2 = qMax(k.r2, k.r1 + 3);
                k.c2 = qMax(k.c2, k.c1 + 1);
            }
        }
        update();
        break;
    default: break;
    }
}

void SheetGrid::mouseMoveEvent(QMouseEvent *e)
{
    m_at = e->position();
    drag(m_at);
    const QRectF in(m_headLeft, HEAD, width() - m_headLeft, height() - HEAD);
    const bool out = m_down && !in.contains(m_at) && m_press.what != Hit::ColumnEdge && m_press.what != Hit::RowEdge;
    if (out && !m_edge.isActive()) m_edge.start(40, this);
    if (!out) m_edge.stop();
}

void SheetGrid::timerEvent(QTimerEvent *e)
{
    if (e->timerId() != m_edge.timerId()) return QQuickPaintedItem::timerEvent(e);
    // The further out, the quicker.
    const auto by = [](double p, double lo, double hi) { return p < lo ? (p - lo) * 0.6 - 4 : p > hi ? (p - hi) * 0.6 + 4 : 0.0; };
    const double dx = m_press.what == Hit::Row ? 0 : by(m_at.x(), m_headLeft, width() - 2), dy = m_press.what == Hit::Column ? 0 : by(m_at.y(), HEAD, height() - 2);
    if (dx) setContentX(m_x + dx);
    if (dy) setContentY(m_y + dy);
    drag(m_at);
}

void SheetGrid::mouseReleaseEvent(QMouseEvent *e)
{
    m_edge.stop();
    if (!m_down) return;
    // The last way of it may not have been told before.
    if (m_draggedFar || QLineF(e->position(), m_from).length() > 4) drag(e->position());
    m_down = false;
    if (m_typing) { m_at = e->position(); return; }
    const Hit h = m_press;
    const bool copying = e->modifiers() & Qt::ControlModifier;
    if (m_dropping) {
        m_dropping = false;
        const Box from = bounded(m_sel[0], true), to = m_drop;
        if (h.what == Hit::Handle) {
            fill(m_sel[0], to);
            m_ar = to.r1, m_ac = to.c1, m_er = to.r2, m_ec = to.c2;
            chooseBox(to, m_r, m_c);
        } else if (!(from == to)) {
            m_book->run(copying ? QStringLiteral("Copy cells") : QStringLiteral("Move cells"), [&] {
                if (copying) {
                    std::vector<std::vector<Content>> all;
                    for (int r = from.r1; r <= from.r2; ++r) {
                        all.emplace_back();
                        for (int c = from.c1; c <= from.c2; ++c) {
                            Content x = core().content(*sheet(), r, c);
                            if (x.kind == Content::Formula) x.s = SheetCore::carried(x.s, to.r1 - from.r1, to.c1 - from.c1);
                            all.back().push_back(x);
                        }
                    }
                    putBlock(to.r1, to.c1, all, true, true);
                } else {
                    moveBlock(*sheet(), from, *sheet(), to.r1, to.c1);
                }
            });
            m_ar = to.r1, m_ac = to.c1, m_er = to.r2, m_ec = to.c2;
            chooseBox(to, to.r1, to.c1);
        }
    } else if (h.what == Hit::ColumnEdge || h.what == Hit::RowEdge) {
        const bool rows = h.what == Hit::RowEdge;
        const int i = rows ? h.r : h.c;
        if (m_size != (rows ? m_rows : m_cols).size(i)) {
            const Box b = whole();
            // All that are chosen, if this is one of them.
            const bool with = rows ? b.c2 == MAX_COLS - 1 && b.c1 == 0 && i >= b.r1 && i <= b.r2 : b.r2 == MAX_ROWS - 1 && b.r1 == 0 && i >= b.c1 && i <= b.c2;
            const auto keep = m_sel;
            if (!with) m_sel = {rows ? Box{i, 0, i, MAX_COLS - 1} : Box{0, i, MAX_ROWS - 1, i}};
            resizeCells(rows, m_size);
            m_sel = keep;
        }
    } else if (m_chartMoving) {
        m_chartMoving = false;
        const Meta after = sheet()->meta;
        for (Chart &k : sheet()->meta.charts) if (k.id == m_chart) k = m_chartWas;
        m_book->run(QStringLiteral("Move a chart"), [&] { core().setMeta(*sheet(), after); });
    }
    m_counting.start();
    emit chosen();
    update();
}

void SheetGrid::mouseUngrabEvent()
{
    m_edge.stop();
    if (m_chartMoving && sheet()) for (Chart &k : sheet()->meta.charts) if (k.id == m_chart) k = m_chartWas;
    m_down = m_dropping = m_chartMoving = false;
    update();
}

void SheetGrid::mouseDoubleClickEvent(QMouseEvent *e)
{
    const Hit h = hit(e->position());
    if (m_typing) return;
    if (h.what == Hit::ColumnEdge || h.what == Hit::RowEdge) {
        const bool rows = h.what == Hit::RowEdge;
        const Box b = whole();
        const int i = rows ? h.r : h.c;
        const bool with = rows ? b.c2 == MAX_COLS - 1 && b.c1 == 0 && i >= b.r1 && i <= b.r2 : b.r2 == MAX_ROWS - 1 && b.r1 == 0 && i >= b.c1 && i <= b.c2;
        const auto keep = m_sel;
        if (!with) m_sel = {rows ? Box{i, 0, i, MAX_COLS - 1} : Box{0, i, MAX_ROWS - 1, i}};
        fitCells(rows);
        m_sel = keep;
        update();
    } else if (h.what == Hit::Handle) {
        // Down as far as the column beside it goes.
        const Box b = m_sel[0];
        int to = b.r2;
        for (const int c : {b.c1 - 1, b.c2 + 1}) {
            if (c < 0 || c >= MAX_COLS || !sheet()->full(b.r2 + 1, c)) continue;
            to = qMax(to, sheet()->full(b.r2, c) ? sheet()->leap(b.r2, c, 1, 0) : b.r2);
        }
        if (to > b.r2) {
            fill(b, {b.r1, b.c1, to, b.c2});
            m_ar = b.r1, m_ac = b.c1, m_er = to, m_ec = b.c2;
            chooseBox({b.r1, b.c1, to, b.c2}, m_r, m_c);
        }
    } else if (h.what == Hit::Cell || h.what == Hit::Rim) {
        beginTyping();
    }
}

void SheetGrid::wheelEvent(QWheelEvent *e)
{
    if (!sheet()) return;
    if (e->modifiers() & Qt::ControlModifier) return setZoom(zoom() + (e->angleDelta().y() > 0 ? 0.1 : -0.1));
    QPointF d = e->pixelDelta().isNull() ? QPointF(e->angleDelta()) * 0.6 : QPointF(e->pixelDelta());
    if (e->modifiers() & Qt::ShiftModifier && !d.x()) d = {d.y(), 0};
    setContentX(m_x - d.x());
    setContentY(m_y - d.y());
    e->accept();
}
