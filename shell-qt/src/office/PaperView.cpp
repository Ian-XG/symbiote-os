#include "PaperView.h"

#include <QCursor>
#include <QGuiApplication>
#include <QInputMethod>
#include <QPainter>
#include <QStyleHints>
#include <QTextBlock>
#include <QTextLayout>

static constexpr qreal GAP = 22;                // between the sheets, on the screen
static constexpr qreal SIDE = 26;

PaperView::PaperView(QQuickItem *parent) : QQuickPaintedItem(parent)
{
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
    setAcceptHoverEvents(true);
    setFlag(ItemAcceptsInputMethod);
    setFlag(ItemIsFocusScope, false);
    setActiveFocusOnTab(true);
    setCursor(Qt::IBeamCursor);
    setAntialiasing(true);
}

void PaperView::setPaper(Paper *p)
{
    if (m_paper == p)
        return;
    m_paper = p;
    if (p) {
        const auto resized = [this] { measure(); emit sized(); locate(); update(); };
        connect(p, &Paper::repaint, this, resized);
        connect(p, &Paper::sheetsChanged, this, [this] { fitColumn(); emit sized(); follow(); });
        connect(p, &Paper::adopted, this, [this] { m_composing = QTextBlock(); m_table.clear(); m_x = -1; measure(); fitColumn(); emit sized(); update(); });
        connect(p, &Paper::caretMoved, this, [this](bool f) { locate(); if (f) follow(); update(); });
        measure();
        fitColumn();
    }
    emit paperChanged();
    emit sized();
    update();
}

/** Told only when it is another size: how far in one is hangs on it. */
void PaperView::measure()
{
    const QSizeF now(sheetWidth(), sheetHeight());
    if (now != m_sheet) {
        m_sheet = now;
        emit sheetChanged();
    }
}

void PaperView::setZoom(qreal z)
{
    z = qBound(0.25, z, 5.0);
    if (qFuzzyCompare(z, m_zoom))
        return;
    m_zoom = z;
    fitColumn();
    emit zoomChanged();
    emit sized();
    locate();
    update();
}

void PaperView::setScrollX(qreal v) { if (v != m_sx) { m_sx = v; locate(); emit scrolled(); update(); } }
void PaperView::setScrollY(qreal v) { if (v != m_sy) { m_sy = v; locate(); emit scrolled(); update(); } }
void PaperView::setAbove(qreal v) { if (v != m_above) { m_above = v; locate(); emit scrolled(); emit sized(); update(); } }
void PaperView::setDark(bool on) { if (on != m_dark) { m_dark = on; emit darkChanged(); update(); } }

void PaperView::geometryChange(const QRectF &now, const QRectF &was)
{
    QQuickPaintedItem::geometryChange(now, was);
    if (now.size() == was.size())
        return;
    fitColumn();
    emit sized();
    locate();
    update();
}

/** Without sheets the text is as wide as reads well. */
void PaperView::fitColumn()
{
    if (m_paper && !m_paper->sheets() && width() > 0)
        m_paper->model()->layout()->setWidth(qMax(200.0, qMin(660 * m_zoom, width() - 80)) / scale());
}

qreal PaperView::sheetWidth() const
{
    qreal w = 0;
    if (m_paper)
        for (const Section &s : m_paper->model()->s.sections)
            w = qMax(w, s.paper.width());
    return w * 96 / 72;
}
qreal PaperView::sheetHeight() const { return m_paper ? m_paper->model()->s.sections.first().paper.height() * 96 / 72 : 1; }

qreal PaperView::contentHeight() const
{
    if (!m_paper)
        return 0;
    const PaperLayout *l = m_paper->model()->layout();
    if (!l->sheets())
        return m_above + l->height() * scale() + height() * 0.5;
    return m_above + l->height() * scale() + (l->pageCount() - 1) * GAP + 64;
}
qreal PaperView::contentWidth() const { return m_paper && m_paper->sheets() ? qMax(width(), sheetWidth() * m_zoom + 2 * SIDE) : width(); }

QPointF PaperView::pageCorner(int i) const
{
    const PaperLayout *l = m_paper->model()->layout();
    if (!l->sheets())
        return {qRound((width() - l->documentSize().width() * scale()) / 2) - 0.0, m_above + 14 - m_sy};
    const PageBox &p = l->page(i);
    return {qreal(qRound((contentWidth() - p.size.width() * scale()) / 2 - m_sx)), qreal(qRound(m_above + p.top * scale() + i * GAP - m_sy))};
}

PaperView::Spot PaperView::spotAt(const QPointF &v) const
{
    const PaperLayout *l = m_paper->model()->layout();
    if (!l->sheets())
        return {0, (v - pageCorner(0)) / scale()};
    int lo = 0, hi = l->pageCount() - 1;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        if (pageCorner(mid).y() + l->page(mid).size.height() * scale() + GAP / 2 < v.y())
            lo = mid + 1;
        else
            hi = mid;
    }
    const PageBox &p = l->page(lo);
    const QPointF in = (v - pageCorner(lo)) / scale();
    return {lo, {in.x(), p.top + qBound(0.0, in.y(), p.size.height() - 1)}};
}

QPointF PaperView::viewOf(int page, const QPointF &at) const
{
    const PaperLayout *l = m_paper->model()->layout();
    return pageCorner(page) + QPointF(at.x(), at.y() - (l->sheets() ? l->page(page).top : 0)) * scale();
}

int PaperView::page() const { return m_paper && m_paper->sheets() ? spotAt({width() / 2, height() / 2}).page + 1 : 1; }
qreal PaperView::topOf(int page) const
{
    if (!m_paper || !m_paper->sheets())
        return 0;
    const int i = qBound(1, page, m_paper->model()->layout()->pageCount()) - 1;
    return i ? pageCorner(i).y() + m_sy - m_above + 4 : 0;
}

QRectF PaperView::areaRect() const
{
    const int id = m_paper->area();
    if (!id)
        return {};
    PaperLayout *l = m_paper->model()->layout();
    const int page = qBound(0, m_paper->areaPage(), l->pageCount() - 1);
    if (l->strip(page, false) == id)
        return l->stripRect(page, false);
    if (l->strip(page, true) == id)
        return l->stripRect(page, true);
    for (int i = 0; i < l->pageCount(); ++i)
        if (l->page(i).notes.contains(id)) {
            if (i != page)
                m_paper->enter(id, i);
            return l->noteRect(i, id);
        }
    return {};
}

// ── painting ───────────────────────────────────────────────────

void PaperView::paint(QPainter *p)
{
    if (!m_paper)
        return;
    PaperLayout *l = m_paper->model()->layout();
    PaperLook look;
    look.dark = m_dark;
    look.marks = true;
    look.pages = l->pageCount();
    const QTextCursor c = m_paper->cursor();
    look.remark = m_paper->remarkHere();
    look.area = m_paper->area();
    look.areaPage = m_paper->areaPage();
    if (look.area) {
        look.areaFrom = c.selectionStart(), look.areaTo = c.selectionEnd();
        look.areaStrip = l->sheets() && (l->strip(look.areaPage, false) == look.area || l->strip(look.areaPage, true) == look.area);
    } else if (c.hasComplexSelection()) {
        look.table = c.currentTable();
        c.selectedTableCells(&look.row, &look.rows, &look.col, &look.cols);
    } else {
        look.from = c.selectionStart(), look.to = c.selectionEnd();
    }
    look.found = m_paper->found();
    const QRectF dirty = p->clipBoundingRect().isEmpty() ? boundingRect() : p->clipBoundingRect();
    p->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    if (!l->sheets()) {
        const QPointF at = pageCorner(0);
        p->save();
        p->translate(at);
        p->scale(scale(), scale());
        look.clip = QRectF((dirty.topLeft() - at) / scale(), dirty.size() / scale());
        l->drawFlow(p, look);
        p->restore();
    }
    for (int i = l->sheets() ? spotAt({0, dirty.top()}).page : INT_MAX; i < l->pageCount(); ++i) {
        const PageBox &pg = l->page(i);
        const QRectF sheet(pageCorner(i), QSizeF(qRound(pg.size.width() * scale()), qRound(pg.size.height() * scale())));
        if (sheet.top() > dirty.bottom())
            break;
        if (sheet.bottom() < dirty.top() - 20)
            continue;
        // It lies on the desk: a thin edge, and a little shadow under it.
        p->setPen(Qt::NoPen);
        for (int s = 1; s <= 5; ++s) {
            p->setBrush(QColor(0, 0, 0, m_dark ? 16 : 7));
            p->drawRoundedRect(sheet.adjusted(-s * 1.4, -s * 0.6, s * 1.4, s * 2.2), 2 + s, 2 + s);
        }
        p->setRenderHint(QPainter::Antialiasing, false);
        p->fillRect(sheet, look.sheet());
        p->setPen(m_dark ? QColor(255, 255, 255, 30) : QColor(0, 0, 0, 34));
        p->setBrush(Qt::NoBrush);
        p->drawRect(sheet.adjusted(-1, -1, 0, 0));
        p->setRenderHint(QPainter::Antialiasing);
        p->save();
        p->setClipRect(sheet, Qt::IntersectClip);
        p->translate(sheet.topLeft());
        p->scale(scale(), scale());
        look.clip = QRectF(QPointF(0, pg.top + (dirty.top() - sheet.top()) / scale()), QSizeF(pg.size.width(), dirty.height() / scale()))
                        .intersected(QRectF(0, pg.top, pg.size.width(), pg.size.height()));
        l->drawPage(p, i, look);
        p->restore();
        if (look.areaStrip && i == look.areaPage) {
            const QRectF r = areaRect();
            const bool foot = l->strip(i, true) == look.area;
            QColor line = look.ink();
            line.setAlphaF(0.35);
            p->setPen(QPen(line, 1, Qt::DashLine));
            const qreal y = viewOf(i, foot ? r.topLeft() - QPointF(0, 120) : r.bottomLeft() + QPointF(0, 120)).y();
            p->drawLine(QPointF(viewOf(i, r.topLeft()).x(), y), QPointF(viewOf(i, r.topRight()).x(), y));
        }
    }
    const QColor ink = look.ink();
    if (const QRectF r = m_handle >= 0 ? m_size : pictureRect(); r.isValid()) {
        p->setPen(QPen(ink, 1));
        p->setBrush(Qt::NoBrush);
        p->drawRect(r);
        p->setBrush(look.sheet());
        for (const QPointF &q : {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()})
            p->drawRect(QRectF(q - QPointF(3.5, 3.5), QSizeF(7, 7)));
        if (m_handle >= 0) {
            const QString t = QStringLiteral("%1 × %2 mm").arg(qRound(r.width() / m_zoom / 96 * 25.4)).arg(qRound(r.height() / m_zoom / 96 * 25.4));
            QFont f(QStringLiteral("Inter"));
            f.setPixelSize(10);
            p->setFont(f);
            const QRectF b(r.center() - QPointF(42, 11), QSizeF(84, 22));
            p->setBrush(ink);
            p->drawRoundedRect(b, 7, 7);
            p->setPen(look.sheet());
            p->drawText(b, Qt::AlignCenter, t);
        }
    }
    if (m_edge >= 0 && m_table)
        if (const TableBox *tb = l->tableBox(m_table)) {
            const int first = l->pageAt(tb->top);
            p->setPen(QPen(ink, 1, Qt::DashLine));
            const qreal x = m_edgeNow;
            p->drawLine(QPointF(x, viewOf(first, {0, tb->top}).y()), QPointF(x, viewOf(l->pageAt(tb->bottom - 1), {0, tb->bottom}).y()));
        }
}

// ── the caret ──────────────────────────────────────────────────

bool PaperView::caretShown() const { return m_paper && hasActiveFocus() && !m_paper->cursor().hasSelection(); }

void PaperView::locate()
{
    if (!m_paper || m_settling)
        return;
    m_settling = true;
    PaperLayout *l = m_paper->model()->layout();
    const QTextCursor c = m_paper->cursor();
    QRectF r;
    if (m_paper->area()) {
        const QRectF a = areaRect();
        r = m_paper->areaLayout()->caret(c.position());
        const int page = m_paper->areaPage();
        r = QRectF(viewOf(page, a.topLeft() + r.topLeft()), r.size() * scale());
    } else {
        r = l->caret(c.position());
        r = QRectF(viewOf(l->sheets() ? l->pageAt(r.center().y()) : 0, r.topLeft()), r.size() * scale());
    }
    m_settling = false;
    r.setWidth(qMax(1.0, qRound(m_zoom * 1.3) * 1.0));
    r.moveLeft(qRound(r.left() - r.width() / 2));
    if (r != m_caret) {
        m_caret = r;
        updateInputMethod(Qt::ImCursorRectangle | Qt::ImCursorPosition | Qt::ImAnchorPosition | Qt::ImSurroundingText);
    }
    emit caretChanged();
}

void PaperView::follow()
{
    if (!m_paper || height() <= 0)
        return;
    locate();
    qreal y = m_sy, x = m_sx;
    const qreal top = qMin(m_above, height() / 3) + 6, end = height() - 48;
    if (m_caret.top() < top)
        y += m_caret.top() - top;
    else if (m_caret.bottom() > end)
        y += m_caret.bottom() - end;
    if (contentWidth() > width() + 1) {
        if (m_caret.left() < 20)
            x += m_caret.left() - 40;
        else if (m_caret.left() > width() - 20)
            x += m_caret.left() - width() + 40;
    }
    if (y != m_sy || x != m_sx)
        emit wants(y, x);
}

int PaperView::posAt(const QPointF &v) const
{
    const Spot s = spotAt(v);
    if (m_paper->area())
        return m_paper->areaLayout()->hitTest(s.at - areaRect().topLeft(), Qt::FuzzyHit);
    return m_paper->model()->layout()->hitTest(s.at, Qt::FuzzyHit);
}

void PaperView::moveTo(int pos, bool keep)
{
    QTextCursor c = m_paper->cursor();
    c.setPosition(qBound(0, pos, c.document()->characterCount() - 1), keep ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor);
    m_paper->setCursor(c);
}

void PaperView::placeAt(qreal x, qreal y)
{
    m_paper->enter(0, 0);
    moveTo(posAt({x, y}), false);
}

QRectF PaperView::pictureRect() const
{
    if (!m_paper || m_paper->area() || !m_paper->here().value(QStringLiteral("picture")).toBool())
        return {};
    const PaperLayout *l = m_paper->model()->layout();
    const QRectF r = l->objectRect(m_paper->cursor().selectionStart());
    return {viewOf(l->sheets() ? l->pageAt(r.center().y()) : 0, r.topLeft()), r.size() * scale()};
}

int PaperView::handleAt(const QPointF &v) const
{
    const QRectF r = pictureRect();
    if (!r.isValid())
        return -1;
    const QPointF at[] = {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()};
    for (int i = 0; i < 4; ++i)
        if (qAbs(at[i].x() - v.x()) < 8 && qAbs(at[i].y() - v.y()) < 8)
            return i;
    return -1;
}

// ── the mouse ──────────────────────────────────────────────────

void PaperView::mousePressEvent(QMouseEvent *e)
{
    if (!m_paper)
        return;
    forceActiveFocus(Qt::MouseFocusReason);
    endCompose(true);
    e->accept();
    const QPointF v = e->position();
    m_x = -1;
    PaperLayout *l = m_paper->model()->layout();
    const qint64 now = qint64(e->timestamp());
    const bool again = now - m_pressWhen < QGuiApplication::styleHints()->mouseDoubleClickInterval()
                    && (v - m_pressAt).manhattanLength() < 8;
    m_clicks = again && e->button() == Qt::LeftButton ? m_clicks % 3 + 1 : 1;
    m_pressWhen = now;
    m_pressAt = m_dragAt = v;
    if (e->button() == Qt::LeftButton) {
        if ((m_handle = handleAt(v)) >= 0) {
            m_size = pictureRect();
            return;
        }
        int edge;
        if (!m_paper->area())
            if (QTextTable *t = l->edgeAt(spotAt(v).at, 4 / scale(), &edge)) {
                m_table = t;
                m_edge = edge;
                m_edgeFrom = m_edgeNow = v.x();
                return;
            }
    }
    // Which of the texts is it?
    const Spot s = spotAt(v);
    if (l->sheets()) {
        const PageBox &pg = l->page(s.page);
        int in = 0;
        for (int id : pg.notes)
            if (l->noteRect(s.page, id).adjusted(-400, 0, 400, 0).contains(s.at))
                in = id;
        const bool head = s.at.y() < pg.bodyTop - 60, foot = s.at.y() > pg.bodyEnd + 60;
        if (!in && (head || foot)) {
            const int id = l->strip(s.page, foot);
            const bool strip = m_paper->area() && (l->strip(m_paper->areaPage(), false) == m_paper->area() || l->strip(m_paper->areaPage(), true) == m_paper->area());
            if (m_clicks == 2 && !id) {
                moveTo(posAt(v), false);
                m_paper->act(foot ? QStringLiteral("footer") : QStringLiteral("header"));
                m_clicks = 0;
                return;
            }
            if (id && (m_clicks == 2 || strip))
                in = id;
        }
        if (in != m_paper->area() || (in && s.page != m_paper->areaPage())) {
            m_paper->enter(in, s.page);
            locate();
            m_clicks = 1;
        }
    }
    const int pos = posAt(v);
    QTextCursor c = m_paper->cursor();
    if (e->button() == Qt::RightButton) {
        if (!(c.hasSelection() && pos >= c.selectionStart() && pos <= c.selectionEnd()))
            moveTo(pos, false);
        emit menuAsked(v.x(), v.y());
        return;
    }
    if (e->button() == Qt::MiddleButton)
        return;
    QTextCursor at(c.document());
    at.setPosition(pos);
    if (e->modifiers() & Qt::ControlModifier && at.charFormat().isAnchor()) {
        emit linkPressed(at.charFormat().anchorHref());
        return;
    }
    // On a picture: that picture.
    for (int k : {pos, pos - 1}) {
        if (k < 0 || m_paper->area())
            continue;
        at.setPosition(k);
        if (at.document()->characterAt(k) != QChar::ObjectReplacementCharacter)
            continue;
        at.setPosition(k + 1);
        if (at.charFormat().isImageFormat() && l->objectRect(k).contains(s.at)) {
            at.setPosition(k);
            at.setPosition(k + 1, QTextCursor::KeepAnchor);
            m_paper->setCursor(at);
            return;
        }
    }
    m_pressed = true;
    if (m_clicks == 1) {
        moveTo(pos, e->modifiers() & Qt::ShiftModifier);
    } else {
        c.setPosition(pos);
        c.select(m_clicks == 2 ? QTextCursor::WordUnderCursor : QTextCursor::BlockUnderCursor);
        if (m_clicks == 3) {
            c.setPosition(c.document()->findBlock(pos).position());
            c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        }
        m_wordFrom = c.selectionStart(), m_wordTo = c.selectionEnd();
        m_paper->setCursor(c);
    }
    if (!m_scroller)
        m_scroller = startTimer(40);
}

void PaperView::mouseDoubleClickEvent(QMouseEvent *e)
{
    // The second press has usually been told of already.
    if (qint64(e->timestamp()) == m_pressWhen)
        e->accept();
    else
        mousePressEvent(e);
}

void PaperView::dragTo(const QPointF &v)
{
    const int pos = posAt(v);
    QTextCursor c = m_paper->cursor();
    if (m_clicks < 2) {
        if (pos != c.position())
            moveTo(pos, true);
        return;
    }
    // By whole words or paragraphs, once it began with one.
    QTextCursor w(c.document());
    w.setPosition(pos);
    w.select(m_clicks == 2 ? QTextCursor::WordUnderCursor : QTextCursor::BlockUnderCursor);
    const bool back = pos < m_wordFrom;
    c.setPosition(back ? m_wordTo : m_wordFrom);
    c.setPosition(back ? w.selectionStart() : qMax(m_wordTo, w.selectionEnd()), QTextCursor::KeepAnchor);
    m_paper->setCursor(c);
}

void PaperView::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_paper)
        return;
    m_dragAt = e->position();
    if (m_handle >= 0) {
        const QRectF r = pictureRect();
        const bool left = m_handle % 2 == 0;
        const qreal w = qMax(8.0, left ? r.right() - m_dragAt.x() : m_dragAt.x() - r.left());
        const qreal h = r.height() * w / r.width();
        m_size = QRectF(left ? r.right() - w : r.left(), m_handle < 2 ? r.bottom() - h : r.top(), w, h);
        update();
    } else if (m_edge >= 0) {
        m_edgeNow = m_dragAt.x();
        update();
    } else if (m_pressed && (m_dragAt - m_pressAt).manhattanLength() > 2) {
        dragTo(m_dragAt);
    }
}

void PaperView::mouseReleaseEvent(QMouseEvent *)
{
    m_pressed = false;
    if (m_scroller)
        killTimer(m_scroller);
    m_scroller = 0;
    if (m_handle >= 0 && m_paper) {
        const QRectF r = m_size, was = pictureRect();
        m_handle = -1;
        if (r != was)
            m_paper->sizePicture(m_paper->cursor().selectionStart(), r.width() / scale() / TWIP, r.height() / scale() / TWIP);
        update();
    }
    if (m_edge >= 0 && m_paper) {
        const int edge = m_edge;
        m_edge = -1;
        if (m_table && qAbs(m_edgeNow - m_edgeFrom) > 1)
            m_paper->setColumn(m_table, edge, (m_edgeNow - m_edgeFrom) / scale() / TWIP);
        update();
    }
}

/** Held past the edge, the text goes on by. */
void PaperView::timerEvent(QTimerEvent *e)
{
    if (e->timerId() != m_scroller || !m_pressed || !m_paper)
        return;
    const qreal over = m_dragAt.y() < 40 ? m_dragAt.y() - 40 : m_dragAt.y() > height() - 20 ? m_dragAt.y() - height() + 20 : 0;
    if (over == 0 || (m_dragAt - m_pressAt).manhattanLength() < 3)
        return;
    emit wants(m_sy + qBound(-60.0, over * 0.7, 60.0), m_sx);
    dragTo({m_dragAt.x(), qBound(42.0, m_dragAt.y(), height() - 22)});
}

void PaperView::hoverMoveEvent(QHoverEvent *e)
{
    if (!m_paper)
        return;
    const QPointF v = e->position();
    const PaperLayout *l = m_paper->model()->layout();
    int edge = -1;
    const int h = handleAt(v);
    Qt::CursorShape shape = Qt::IBeamCursor;
    if (h >= 0) {
        shape = h == 0 || h == 3 ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
    } else {
        const Spot s = spotAt(v);
        const QRectF sheet(0, l->page(s.page).top, l->page(s.page).size.width(), l->page(s.page).size.height());
        if (l->sheets() && !sheet.contains(s.at))
            shape = Qt::ArrowCursor;
        else if (l->edgeAt(s.at, 4 / scale(), &edge) && !m_paper->area())
            shape = Qt::SplitHCursor;
        else if (e->modifiers() & Qt::ControlModifier && !m_paper->area()) {
            QTextCursor c(m_paper->doc());
            c.setPosition(l->hitTest(s.at, Qt::FuzzyHit));
            if (c.charFormat().isAnchor())
                shape = Qt::PointingHandCursor;
        }
    }
    if (cursor().shape() != shape)
        setCursor(shape);
}

// ── the keyboard ───────────────────────────────────────────────

void PaperView::vertical(int lines, bool keep)
{
    const PaperLayout *l = m_paper->areaLayout();
    const int pos = m_paper->cursor().position();
    const qreal x = m_x >= 0 ? m_x : l->caret(pos).x();
    moveTo(l->beside(pos, lines, x), keep);
    m_x = x;
}

void PaperView::keyPressEvent(QKeyEvent *e)
{
    if (!m_paper)
        return;
    const bool shift = e->modifiers() & Qt::ShiftModifier, ctrl = e->modifiers() & Qt::ControlModifier, alt = e->modifiers() & Qt::AltModifier;
    QTextCursor c = m_paper->cursor();
    const auto keep = shift ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
    const auto move = [&](QTextCursor::MoveOperation op) {
        c.movePosition(op, keep);
        // Nothing to stop at in the paragraph that only holds a table.
        while (c.block().blockFormat().boolProperty(Prop::Hidden) && c.block().length() == 1 && c.position() > 0 && c.movePosition(op, keep)) { }
        m_paper->setCursor(c);
    };
    const qreal x = m_x;
    m_x = -1;
    e->accept();
    switch (e->key()) {
    case Qt::Key_Left:
        if (!shift && !ctrl && c.hasSelection())
            return moveTo(c.selectionStart(), false);
        return move(ctrl ? QTextCursor::PreviousWord : QTextCursor::Left);
    case Qt::Key_Right:
        if (!shift && !ctrl && c.hasSelection())
            return moveTo(c.selectionEnd(), false);
        return move(ctrl ? QTextCursor::NextWord : QTextCursor::Right);
    case Qt::Key_Up:
        if (ctrl)
            return move(QTextCursor::PreviousBlock);
        m_x = x;
        return vertical(-1, shift);
    case Qt::Key_Down:
        if (ctrl)
            return move(QTextCursor::NextBlock);
        m_x = x;
        return vertical(1, shift);
    case Qt::Key_PageUp:
    case Qt::Key_PageDown: {
        m_x = x;
        const int n = qMax(1, int((height() - m_above - 60) / qMax(8.0, m_caret.height() * 1.25)));
        return vertical(e->key() == Qt::Key_PageUp ? -n : n, shift);
    }
    case Qt::Key_Home:
        return moveTo(ctrl ? 0 : m_paper->areaLayout()->lineEdge(c.position(), false), shift);
    case Qt::Key_End:
        return moveTo(ctrl ? INT_MAX : m_paper->areaLayout()->lineEdge(c.position(), true), shift);
    case Qt::Key_Backspace:
        return m_paper->erase(true, ctrl);
    case Qt::Key_Delete:
        return shift ? m_paper->copy(true) : m_paper->erase(false, ctrl);
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (ctrl)
            return m_paper->act(QStringLiteral("pageBreak"));
        return m_paper->newLine(shift);
    case Qt::Key_Tab:
        if (ctrl)
            return m_paper->type(QStringLiteral("\t"));
        if (!m_paper->tab(false))
            m_paper->type(QStringLiteral("\t"));
        return;
    case Qt::Key_Backtab:
        m_paper->tab(true);
        return;
    case Qt::Key_Insert:
        if (shift)
            return m_paper->paste(false);
        if (ctrl)
            return m_paper->copy(false);
        break;
    case Qt::Key_Escape:
        if (m_paper->area())
            return m_paper->enter(0, 0);
        if (c.hasSelection())
            return moveTo(c.position(), false);
        return emit escaped();
    default:
        break;
    }
    if (e->matches(QKeySequence::Copy))
        return m_paper->copy(false);
    if (e->matches(QKeySequence::Cut))
        return m_paper->copy(true);
    if (e->matches(QKeySequence::Paste))
        return m_paper->paste(false);
    if (e->matches(QKeySequence::Undo))
        return m_paper->undo();
    if (e->matches(QKeySequence::Redo) || (ctrl && e->key() == Qt::Key_Y))
        return m_paper->redo();
    if (e->matches(QKeySequence::SelectAll))
        return m_paper->act(QStringLiteral("selectAll"));
    if (ctrl && shift && e->key() == Qt::Key_V)
        return m_paper->paste(true);
    const QString t = e->text();
    // AltGr comes as both, and is how half of Europe writes a bracket.
    if (!t.isEmpty() && t[0].isPrint() && (ctrl == alt || !ctrl))
        return m_paper->type(t);
    e->ignore();
}

void PaperView::endCompose(bool take)
{
    if (!m_composing.isValid() || !m_paper)
        return;
    if (take)
        QGuiApplication::inputMethod()->commit();
    else
        QGuiApplication::inputMethod()->reset();
}

void PaperView::inputMethodEvent(QInputMethodEvent *e)
{
    if (!m_paper)
        return;
    if (m_composing.isValid()) {
        m_composing.layout()->setPreeditArea(-1, QString());
        m_paper->areaLayout()->compose(m_composing);
        m_composing = QTextBlock();
    }
    QTextCursor c = m_paper->cursor();
    if (e->replacementLength() > 0) {
        c.setPosition(c.selectionStart() + e->replacementStart());
        c.setPosition(c.position() + e->replacementLength(), QTextCursor::KeepAnchor);
        m_paper->setCursor(c);
    }
    if (!e->commitString().isEmpty() || e->replacementLength() > 0) {
        if (e->commitString().isEmpty())
            m_paper->erase(true, false);
        else
            m_paper->type(e->commitString());
    }
    if (!e->preeditString().isEmpty()) {
        if (m_paper->cursor().hasSelection())
            m_paper->erase(true, false);
        c = m_paper->cursor();
        m_composing = c.block();
        m_composing.layout()->setPreeditArea(c.positionInBlock(), e->preeditString());
        m_paper->areaLayout()->compose(m_composing);
    }
    locate();
    follow();
    update();
    e->accept();
}

QVariant PaperView::inputMethodQuery(Qt::InputMethodQuery q) const
{
    if (!m_paper)
        return QQuickPaintedItem::inputMethodQuery(q);
    const QTextCursor c = m_paper->cursor();
    switch (q) {
    case Qt::ImEnabled:
        return true;
    case Qt::ImCursorRectangle:
        return m_caret;
    case Qt::ImFont:
        return c.charFormat().font();
    case Qt::ImCursorPosition:
        return c.positionInBlock();
    case Qt::ImAnchorPosition:
        return qBound(0, c.anchor() - c.block().position(), c.block().length() - 1);
    case Qt::ImSurroundingText:
        return c.block().text();
    case Qt::ImCurrentSelection:
        return c.selectedText();
    default:
        return QQuickPaintedItem::inputMethodQuery(q);
    }
}

void PaperView::focusInEvent(QFocusEvent *) { emit caretChanged(); }
void PaperView::focusOutEvent(QFocusEvent *) { endCompose(true); emit caretChanged(); }

void PaperThumb::paint(QPainter *p)
{
    if (!m_model) {
        m_model = std::make_unique<PaperModel>();
        m_model->doc()->setUndoRedoEnabled(false);
        fillTemplate(m_model.get(), m_kind);
        m_model->layout()->setSheets(true);
    }
    PaperLook look;
    look.dark = m_dark;
    look.forPrint = true;
    look.pages = m_model->layout()->pageCount();
    p->fillRect(boundingRect(), look.sheet());
    p->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    const qreal k = width() / m_model->layout()->page(0).size.width();
    p->scale(k, k);
    m_model->layout()->drawPage(p, 0, look);
}
