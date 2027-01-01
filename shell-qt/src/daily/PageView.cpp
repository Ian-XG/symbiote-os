#include "Reader.h"

#include <QHash>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QSGNode>
#include <QSGRectangleNode>

#include <cmath>

static constexpr qreal GAP = 16, SIDE = 20;
static constexpr qreal PAPER = 96.0 / 72;       // what a point is on a screen, at 100 %
static constexpr double MOST = 6'000'000;       // dots of a page drawn whole

PageView::PageView(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    setClip(true);
    connect(this, &PageView::asked, this, &PageView::layOut);
    connect(this, &PageView::moved, this, [this] { polish(); update(); });
    connect(this, &PageView::tinted, this, [this] { m_sheets.clear(); polish(); update(); });
}
PageView::~PageView() { if (m_reader) m_reader->forgetWho(this); }

void PageView::setReader(Reader *r)
{
    if (r == m_reader) return;
    if (m_reader) disconnect(m_reader, nullptr, this, nullptr);
    m_reader = r;
    if (r) {
        connect(r, &Reader::stateChanged, this, [this, path = QString(), count = 0]() mutable {
            if (!m_reader || m_reader->property("state").toString() != QLatin1String("open")) { layOut(); return; }
            // The same file, written again: what was seen stays until it is drawn.
            const QString now = m_reader->property("path").toString();
            if (now != path || count != m_reader->count()) m_sheets.clear();
            else for (Sheet &s : m_sheets) s.stale = true;
            path = now;
            count = m_reader->count();
            select({}, {});
            layOut();
        });
        connect(r, &Reader::pageChanged, this, [this](int p) { if (m_sheets.contains(p)) m_sheets[p].stale = true; polish(); update(); });
        connect(r, &Reader::foundChanged, this, &QQuickItem::update);
    }
    layOut();
}

void PageView::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) layOut();
}
void PageView::itemChange(ItemChange c, const ItemChangeData &d)
{
    if (c == ItemDevicePixelRatioHasChanged || c == ItemSceneChange) polish();
    QQuickItem::itemChange(c, d);
}

// ── where things are ───────────────────────────────────────────────────────

void PageView::layOut()
{
    m_frames.clear();
    const int n = m_reader ? m_reader->count() : 0;
    const bool flat = m_turn % 180 != 0;
    const auto size = [&](int p) { const QSizeF s = m_reader->size(p); return flat ? s.transposed() : s; };
    // In pairs the first page is alone, as in a book.
    const auto row = [&](int p) { return !m_spread || (p == 0 && n > 2) ? 1 : qMin(2, n - p); };
    qreal widest = 1;
    for (int p = 0; p < n; p += row(p)) {
        qreal w = 0;
        for (int k = 0; k < row(p); ++k) w += size(p + k).width();
        widest = qMax(widest, w + (row(p) - 1) * GAP / (m_zoom * PAPER));
    }
    if (n && width() > 1 && !m_fit.isEmpty()) {
        const qreal room = qMax(60.0, width() - 2 * SIDE);
        m_zoom = room / widest / PAPER;
        if (m_fit == QLatin1String("page")) {
            const int p = qBound(0, m_page, n - 1);
            m_zoom = qMin(m_zoom, qMax(60.0, height() - m_head - m_foot - 12) / size(p).height() / PAPER);
        }
        m_zoom = qBound(0.08, m_zoom, m_fit == QLatin1String("width") ? 2.4 : 8.0);
    }
    const qreal k = m_zoom * PAPER;
    qreal y = m_head;
    m_wide = qMax(width(), widest * k + 2 * SIDE);
    for (int p = 0; p < n;) {
        const int r = row(p);
        qreal w = (r - 1) * GAP, h = 0;
        for (int i = 0; i < r; ++i) { w += size(p + i).width() * k; h = qMax(h, size(p + i).height() * k); }
        qreal x = std::round((m_wide - w) / 2);
        for (int i = 0; i < r; ++i, ++p) {
            const QSizeF z = size(p) * k;
            m_frames << QRectF(x, y + std::round((h - z.height()) / 2), z.width(), z.height());
            x += z.width() + GAP;
        }
        y += std::round(h) + GAP;
    }
    m_tall = n ? y - GAP + m_foot : 0;
    emit laid();
    polish();
    update();
}

QRectF PageView::frame(int p) const { return m_frames.value(p).translated(-m_left, -m_above); }

QPair<int, int> PageView::seen() const
{
    int a = -1, b = -2;
    // Found by halves, for a book of a thousand pages.
    int lo = 0, hi = int(m_frames.size());
    while (lo < hi) { const int mid = (lo + hi) / 2; if (m_frames[mid].bottom() < m_above - 400) lo = mid + 1; else hi = mid; }
    for (int p = qMax(0, lo - 1); p < m_frames.size(); ++p) {
        const QRectF f = frame(p);
        if (f.top() > height()) { if (p % 2 || !m_spread) break; else continue; }
        if (f.bottom() < 0) continue;
        if (a < 0) a = p;
        b = p;
    }
    return {a, b};
}

/** From the page as it was made to the page as it is turned, in points, or back. */
QRectF PageView::turned(int page, const QRectF &r, bool back) const
{
    const QSizeF s = m_reader->size(page);
    QTransform t;
    switch (m_turn) {
    case 90: t = QTransform(0, 1, -1, 0, s.height(), 0); break;
    case 180: t = QTransform(-1, 0, 0, -1, s.width(), s.height()); break;
    case 270: t = QTransform(0, -1, 1, 0, 0, s.width()); break;
    }
    return (back ? t.inverted() : t).mapRect(r);
}
QRectF PageView::toView(int page, const QRectF &r) const
{
    if (!m_reader || page < 0 || page >= m_frames.size()) return {};
    const QRectF f = frame(page), t = turned(page, r, false);
    const qreal k = m_zoom * PAPER;
    return QRectF(f.x() + t.x() * k, f.y() + t.y() * k, t.width() * k, t.height() * k);
}
QPointF PageView::toPage(int page, const QPointF &p) const
{
    const QPointF q = (p - frame(page).topLeft()) / (m_zoom * PAPER);
    return turned(page, QRectF(q, QSizeF(0, 0)), true).topLeft();
}

int PageView::under(const QPointF &p, bool nearest) const
{
    const auto [a, b] = seen();
    int best = -1;
    qreal far = 1e9;
    for (int i = a; i >= 0 && i <= b; ++i) {
        const QRectF f = frame(i);
        if (f.contains(p)) return i;
        const qreal d = qMax(0.0, qMax(f.left() - p.x(), p.x() - f.right())) + qMax(0.0, qMax(f.top() - p.y(), p.y() - f.bottom()));
        if (d < far) { far = d; best = i; }
    }
    return nearest ? best : -1;
}

QPointF PageView::zoomTo(qreal zoom, qreal x, qreal y)
{
    const int p = under({x, y}, true);
    if (p < 0) return {m_left, m_above};
    const QRectF f = frame(p);
    const qreal u = (x - f.x()) / f.width(), v = (y - f.y()) / f.height();
    m_zoom = qBound(0.08, zoom, 8.0);
    m_fit.clear();
    emit asked();
    const QRectF g = m_frames[p];
    return {g.x() + u * g.width() - x, g.y() + v * g.height() - y};
}
QPointF PageView::place(int page, qreal top) const
{
    if (page < 0 || page >= m_frames.size()) return {m_left, m_above};
    const QRectF f = m_frames[page];
    if (top <= 0 || m_turn) return {m_left, f.y() - m_head};
    return {m_left, f.y() + top * f.height() - m_head - 8};
}
qreal PageView::down() const
{
    const QRectF f = m_frames.value(m_page);
    return f.height() > 0 ? qBound(0.0, (m_above + m_head + 8 - f.y()) / f.height(), 1.0) : 0;
}
QPointF PageView::show(int page, const QRectF &box) const
{
    const QRectF b = toView(page, box);
    if (b.isNull() && page >= m_frames.size()) return {m_left, m_above};
    const QRectF room(SIDE, m_head + 20, width() - 2 * SIDE, height() - m_head - m_foot - 40);
    QPointF to(m_left, m_above);
    if (b.top() < room.top() || b.bottom() > room.bottom()) to.setY(m_above + b.center().y() - room.top() - room.height() * 0.35);
    if (b.left() < room.left() || b.right() > room.right()) to.setX(m_left + b.center().x() - room.center().x());
    return to;
}
QPointF PageView::showHit() const
{
    const int i = m_reader ? m_reader->property("hit").toInt() : -1;
    if (i < 0 || i >= m_reader->found()) return {m_left, m_above};
    const Reader::Hit &h = m_reader->hits()[i];
    return show(h.page, h.boxes.value(0));
}

static QVariantMap said(int page, const Pdf::Field &f)
{
    return {{"kind", "field"}, {"page", page}, {"id", f.id}, {"is", f.kind}, {"value", f.value}, {"label", f.label}, {"box", f.box},
            {"choices", f.choices}, {"lines", f.lines}, {"locked", f.locked}, {"most", f.most}, {"size", f.size}};
}

QVariantMap PageView::at(qreal x, qreal y) const
{
    const int p = under({x, y}, false);
    if (p < 0) return {{"page", -1}, {"kind", ""}};
    const QPointF q = toPage(p, {x, y});
    if (m_reader->may(QStringLiteral("fill")))
        for (const Pdf::Field &f : m_reader->fields(p))
            if (f.box.contains(q)) return said(p, f);
    const auto &marks = m_reader->marks(p);
    for (auto m = marks.crbegin(); m != marks.crend(); ++m)
        if (m->boxes.value(0).contains(q)) return {{"kind", "mark"}, {"page", p}, {"is", m->kind}, {"name", m->name}, {"text", m->text}, {"box", m->boxes.value(0)}};
    for (const Pdf::Spot &l : m_reader->links(p))
        if (l.box.contains(q)) return {{"kind", "link"}, {"page", p}, {"to", l.page}, {"top", l.top}, {"url", l.url}};
    for (const Pdf::Letter &l : m_reader->letters(p))
        if (l.box.adjusted(-3, -2, 3, 2).contains(q)) return {{"kind", "text"}, {"page", p}};
    return {{"kind", ""}, {"page", p}};
}

QVariantMap PageView::field(int page, int id, int by) const
{
    const auto fits = [](const Pdf::Field &f) { return !f.locked; };
    int i = -1;
    const auto &here = m_reader->fields(page);
    for (int k = 0; k < here.size(); ++k) if (here[k].id == id) i = k;
    for (int p = page, n = 0; n <= m_reader->count(); ++n, p = (p + by + m_reader->count()) % m_reader->count()) {
        const auto &l = m_reader->fields(p);
        for (int k = n ? (by > 0 ? 0 : int(l.size()) - 1) : i + by; k >= 0 && k < l.size(); k += by)
            if (fits(l[k])) return said(p, l[k]);
        if (n > 60) break;          // the next one is not that far away
    }
    return {};
}

// ── what is selected ───────────────────────────────────────────────────────

PageView::Place PageView::nearest(const QPointF &at) const
{
    const int p = under(at, true);
    if (p < 0) return {};
    const QPointF q = toPage(p, at);
    const auto &l = m_reader->letters(p);
    int best = -1;
    qreal far = 1e9;
    for (int i = 0; i < l.size(); ++i) {
        const QRectF &b = l[i].box;
        // Up and down counts for more: one follows the line.
        const qreal dx = qMax(0.0, qMax(b.left() - q.x(), q.x() - b.right())), dy = qMax(0.0, qMax(b.top() - q.y(), q.y() - b.bottom()));
        const qreal d = dx + 6 * dy;
        if (d < far) { far = d; best = i; }
    }
    if (best < 0) return {p, 0};
    return {p, best + (q.x() > l[best].box.center().x() ? 1 : 0)};
}
void PageView::select(const Place &a, const Place &b)
{
    if (!(a != m_from) && !(b != m_to)) return;
    m_from = a;
    m_to = b;
    emit selectionChanged();
    update();
}
void PageView::selectFrom(qreal x, qreal y) { m_press = nearest({x, y}); select(m_press, m_press); }
void PageView::selectTo(qreal x, qreal y)
{
    const Place p = nearest({x, y});
    if (p.page < 0 || m_press.page < 0) return;
    if (p < m_press) select(p, m_press); else select(m_press, p);
}
void PageView::selectHere(qreal x, qreal y, int clicks)
{
    const int p = under({x, y}, false);
    if (p < 0) return;
    const QPointF q = toPage(p, {x, y});
    const auto &l = m_reader->letters(p);
    int i = -1;
    for (int k = 0; k < l.size() && i < 0; ++k) if (l[k].box.adjusted(-1, -2, 1, 2).contains(q)) i = k;
    if (i < 0) return;
    const auto ends = [&](int k) { return l[k].line || (clicks < 3 && (l[k].space || !l[k].text[0].isLetterOrNumber())); };
    int a = i, b = i;
    while (a > 0 && !ends(a - 1)) --a;
    while (b + 1 < l.size() && !ends(b)) ++b;
    if (clicks < 3 && b > i && !l[b].text[0].isLetterOrNumber()) --b;
    m_press = {p, a};
    select(m_press, {p, b + 1});
}
void PageView::selectAll()
{
    const int n = m_reader ? m_reader->count() : 0;
    if (n) select({0, 0}, {n - 1, int(m_reader->letters(n - 1).size())});
}
void PageView::selectNone() { select({}, {}); }

QString PageView::text() const
{
    QString out;
    if (!m_reader || !selected()) return out;
    for (int p = m_from.page; p <= m_to.page; ++p) {
        const auto &l = m_reader->letters(p);
        const int a = p == m_from.page ? m_from.letter : 0, b = p == m_to.page ? m_to.letter : int(l.size());
        for (int i = a; i < qMin<int>(b, int(l.size())); ++i) {
            out += l[i].text;
            if (i + 1 < b) out += l[i].line ? QStringLiteral("\n") : l[i].space ? QStringLiteral(" ") : QString();
        }
        if (p != m_to.page) out += QStringLiteral("\n\n");
    }
    return out;
}

// ── what is put on it ──────────────────────────────────────────────────────

bool PageView::markSelected(const QString &kind, const QColor &colour)
{
    if (!m_reader || !selected()) return false;
    bool done = false;
    for (int p = m_from.page; p <= m_to.page; ++p) {
        const auto l = m_reader->letters(p);
        Pdf::Mark m;
        m.kind = kind;
        m.colour = colour;
        m.boxes = Reader::lines(l, p == m_from.page ? m_from.letter : 0, p == m_to.page ? m_to.letter : int(l.size()));
        if (!m.boxes.isEmpty()) done |= m_reader->mark(p, m);
    }
    if (done) selectNone();
    return done;
}
bool PageView::draw(const QVariantList &points, const QColor &colour, qreal width)
{
    if (points.size() < 1) return false;
    const int p = under(points.first().toPointF(), false);
    if (p < 0) return false;
    Pdf::Mark m;
    m.kind = QStringLiteral("ink");
    m.colour = colour;
    m.width = width;
    QVector<QPointF> l;
    for (const QVariant &v : points) l << toPage(p, v.toPointF());
    if (l.size() == 1) l << l.first() + QPointF(0.1, 0.1);
    m.lines << l;
    return m_reader->mark(p, m);
}
bool PageView::write(qreal x, qreal y, const QString &kind, const QString &text, const QColor &colour, qreal size)
{
    const int p = under({x, y}, false);
    if (p < 0) return false;
    const QPointF q = toPage(p, {x, y});
    Pdf::Mark m;
    m.kind = kind;
    m.text = text;
    m.colour = colour;
    m.width = size;
    int longest = 1, lines = 1;
    for (const QString &l : text.split(u'\n')) longest = qMax(longest, int(l.size()));
    lines = int(text.count(u'\n')) + 1;
    m.boxes << (kind == QLatin1String("note") ? QRectF(q.x(), q.y(), 20, 20) : QRectF(q.x(), q.y(), longest * size * 0.62 + 8, lines * size * 1.25 + 6));
    return m_reader->mark(p, m);
}

// ── how it is seen ─────────────────────────────────────────────────────────

void PageView::updatePolish()
{
    if (!m_reader || m_frames.isEmpty() || width() < 2) return;
    // The page that has most of the window.
    const auto [a, b] = seen();
    int most = m_page;
    qreal share = -1;
    for (int p = a; p >= 0 && p <= b; ++p) {
        const QRectF in = frame(p) & QRectF(0, m_head, width(), qMax(10.0, height() - m_head - m_foot));
        if (in.width() * in.height() > share + 1) { share = in.width() * in.height(); most = p; }
    }
    if (most != m_page) { m_page = most; emit pageChanged(); }
    want();
}

void PageView::want()
{
    const auto [a, b] = seen();
    if (a < 0) return;
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const double scale = m_zoom * PAPER * dpr;
    for (auto i = m_sheets.begin(); i != m_sheets.end();)
        if (i.key() < a - 2 || i.key() > b + 2) i = m_sheets.erase(i); else ++i;
    // Those near by are ready when one gets there.
    for (int p = qMax(0, a - 1); p <= qMin(int(m_frames.size()) - 1, b + 1); ++p) {
        Sheet &s = m_sheets[p];
        const QSizeF z = m_reader->size(p) * scale;
        const double whole = z.width() * z.height() > MOST ? scale * std::sqrt(MOST / (z.width() * z.height())) : scale;
        const bool in = p >= a && p <= b;
        if (s.whole.isNull() || s.stale || std::abs(s.wholeScale - whole) > 1e-6) {
            const QString key = QStringLiteral("%1 %2").arg(whole).arg(s.stale ? ++s.count : s.count);
            if (s.asked != key) {
                s.asked = key;
                s.stale = false;
                m_reader->draw(this, p * 2, {p, whole, {}, m_dark, m_turn}, in ? 1 : 3, [this, p, key](const QImage &i, const Reader::Ask &q) {
                    if (!m_sheets.contains(p) || m_sheets[p].asked != key) return;
                    Sheet &t = m_sheets[p];
                    t.whole = i;
                    t.wholeScale = q.scale;
                    update();
                });
            }
        }
        if (whole >= scale || !in) { s.sharp = {}; s.askedSharp.clear(); continue; }
        // Close up: what is seen of it, and a little around, as sharp as it can be.
        const QRectF f = frame(p), part = (f & boundingRect().adjusted(-120, -120, 120, 120)).translated(-f.topLeft());
        const QRectF now = (f & boundingRect()).translated(-f.topLeft());
        if (part.isEmpty()) continue;
        const QString key = QStringLiteral("%1 %2").arg(scale).arg(s.count);
        if (s.askedSharp.startsWith(key + u' ') && s.sharpAt.contains(now.adjusted(1, 1, -1, -1))) continue;
        const qreal k = m_zoom * PAPER;
        const QRectF pts = turned(p, QRectF(part.x() / k, part.y() / k, part.width() / k, part.height() / k), true);
        const QRect dots = QRectF(pts.x() * scale, pts.y() * scale, pts.width() * scale, pts.height() * scale).toAlignedRect();
        s.askedSharp = key + u' ';
        s.sharpAt = part;
        m_reader->draw(this, p * 2 + 1, {p, scale, dots, m_dark, m_turn}, 2, [this, p, want = s.askedSharp, part](const QImage &i, const Reader::Ask &q) {
            if (!m_sheets.contains(p) || m_sheets[p].askedSharp != want || m_sheets[p].sharpAt != part) return;
            Sheet &t = m_sheets[p];
            t.sharp = i;
            t.sharp.setText(QStringLiteral("at"), QStringLiteral("%1 %2 %3 %4").arg(part.x()).arg(part.y()).arg(part.width()).arg(part.height()));
            t.sharpScale = q.scale;
            update();
        });
    }
}

namespace {
/** The pictures stay in the card from one frame to the next. A plain node would
 *  do, but without a card Qt then loses where the item is. */
struct Root : QSGTransformNode
{
    ~Root() override { for (const auto &t : std::as_const(held)) delete t.second; }
    QHash<int, QPair<qint64, QSGTexture *>> held;
};
}

QSGNode *PageView::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *root = static_cast<Root *>(old);
    if (!root) root = new Root;
    while (QSGNode *c = root->firstChild()) { root->removeChildNode(c); delete c; }
    QSet<int> used;
    const auto rect = [&](const QRectF &r, const QColor &c) {
        if (!r.intersects(boundingRect())) return;
        auto *n = window()->createRectangleNode();
        n->setRect(r & boundingRect());
        n->setColor(c);
        root->appendChildNode(n);
    };
    const auto picture = [&](int key, const QImage &i, const QRectF &r, bool near) {
        auto &h = root->held[key];
        if (h.first != i.cacheKey()) {
            delete h.second;
            h = {i.cacheKey(), window()->createTextureFromImage(i, QQuickWindow::TextureIsOpaque)};
        }
        used.insert(key);
        if (!h.second) return;
        auto *n = window()->createImageNode();
        n->setOwnsTexture(false);
        n->setTexture(h.second);
        n->setFiltering(near ? QSGTexture::Nearest : QSGTexture::Linear);
        n->setRect(r);
        root->appendChildNode(n);
    };
    const auto [a, b] = seen();
    const qreal dpr = window()->effectiveDevicePixelRatio();
    const QColor faint(m_ink.red(), m_ink.green(), m_ink.blue(), 46);
    const int hit = m_reader ? m_reader->property("hit").toInt() : -1;
    for (int p = a; p >= 0 && p <= b; ++p) {
        QRectF f = frame(p);
        f.moveTopLeft({std::round(f.x() * dpr) / dpr, std::round(f.y() * dpr) / dpr});
        rect(f.adjusted(-1, -1, 1, 1), faint);
        rect(f, m_dark ? QColor(20, 20, 20) : QColor(Qt::white));
        const auto s = m_sheets.constFind(p);
        if (s == m_sheets.constEnd()) continue;
        if (!s->whole.isNull()) {
            // Dot for dot when it has the size it was drawn for.
            const QSizeF z = QSizeF(s->whole.size()) / dpr;
            const bool same = std::abs(z.width() - f.width()) < 1.5 && std::abs(z.height() - f.height()) < 1.5;
            picture(p * 2, s->whole, same ? QRectF(f.topLeft(), z) : f, same);
        }
        if (!s->sharp.isNull() && std::abs(s->sharpScale - m_zoom * PAPER * dpr) < 1e-6) {
            const QStringList at = s->sharp.text(QStringLiteral("at")).split(u' ');
            picture(p * 2 + 1, s->sharp, QRectF(f.x() + at.value(0).toDouble(), f.y() + at.value(1).toDouble(), at.value(2).toDouble(), at.value(3).toDouble()), false);
        }
    }
    if (m_reader && a >= 0) {
        const QColor on = m_dark ? QColor(255, 255, 255) : QColor(0, 0, 0);
        const auto shade = [&on](int alpha) { return QColor(on.red(), on.green(), on.blue(), alpha); };
        for (int p = a; p <= b; ++p) {
            if (m_reader->may(QStringLiteral("fill")))
                for (const Pdf::Field &f : m_reader->fields(p)) if (!f.locked) rect(toView(p, f.box), shade(14));
            if (selected() && p >= m_from.page && p <= m_to.page) {
                const auto &l = m_reader->letters(p);
                for (const QRectF &r : Reader::lines(l, p == m_from.page ? m_from.letter : 0, p == m_to.page ? m_to.letter : int(l.size()))) rect(toView(p, r).adjusted(-1, -1, 1, 1), shade(56));
            }
        }
        const auto &hits = m_reader->hits();
        // In the order of the pages, so that the first that is seen is found quickly.
        auto i = std::lower_bound(hits.begin(), hits.end(), a, [](const Reader::Hit &h, int p) { return h.page < p; });
        for (; i != hits.end() && i->page <= b; ++i) {
            const bool now = i - hits.begin() == hit;
            for (const QRectF &r : i->boxes) {
                const QRectF v = toView(i->page, r).adjusted(-2, -1, 2, 1);
                rect(v, shade(now ? 70 : 34));
                if (now) { rect({v.x(), v.bottom(), v.width(), 2}, on); }
            }
        }
    }
    for (auto i = root->held.begin(); i != root->held.end();)
        if (!used.contains(i.key())) { delete i->second; i = root->held.erase(i); } else ++i;
    return root;
}

// ── one page, small ────────────────────────────────────────────────────────

PageThumb::PageThumb(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(this, &PageThumb::changed, this, [this] {
        disconnect(m_on);
        if (m_reader) m_on = connect(m_reader, &Reader::pageChanged, this, [this](int p) { if (p == m_page) polish(); });
        polish();
    });
}
PageThumb::~PageThumb() { if (m_reader) m_reader->forgetWho(this); }
void PageThumb::geometryChange(const QRectF &now, const QRectF &before)
{
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) polish();
}
void PageThumb::updatePolish()
{
    if (!m_reader || m_page < 0 || width() < 2) return;
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    m_reader->draw(this, 0, {m_page, width() * dpr / m_reader->size(m_page).width(), {}, m_dark, 0}, 4, [this, p = m_page](const QImage &i, const Reader::Ask &) {
        if (p != m_page) return;
        m_image = i;
        m_new = true;
        update();
    });
}
QSGNode *PageThumb::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *n = static_cast<QSGImageNode *>(old);
    if (m_image.isNull()) { delete n; return nullptr; }
    if (!n) { n = window()->createImageNode(); n->setOwnsTexture(true); n->setFiltering(QSGTexture::Linear); m_new = true; }
    if (std::exchange(m_new, false)) n->setTexture(window()->createTextureFromImage(m_image, QQuickWindow::TextureIsOpaque));
    n->setRect(boundingRect());
    return n;
}
