#include "DeckView.h"

#include <QCache>
#include <QCoreApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QInputMethod>
#include <QQuickWindow>
#include <QSGImageNode>
#include <QStyleHints>
#include <QThreadPool>
#include <QtMath>

using namespace deck;

namespace {

QCache<QString, QImage> &pictures()
{
    static QCache<QString, QImage> c(96 * 1024);        // kB
    return c;
}

QThreadPool *pool()
{
    static QThreadPool *p = [] { auto *q = new QThreadPool(qApp); q->setMaxThreadCount(2); q->setThreadPriority(QThread::LowPriority); return q; }();
    return p;
}

double mix(double a, double b, double t) { return a + (b - a) * t; }
QRectF mix(const QRectF &a, const QRectF &b, double t) { return {mix(a.x(), b.x(), t), mix(a.y(), b.y(), t), mix(a.width(), b.width(), t), mix(a.height(), b.height(), t)}; }

/** The same thing on two slides: by its number, or else by what it is. */
const Element *twin(const Element &e, const QVector<Element> &all, const QSet<int> &taken)
{
    const Element *best = nullptr;
    for (const Element &o : all) {
        if (o.kind != e.kind || taken.contains(o.id) || o.hidden)
            continue;
        if (e.isHolder() ? roleKind(o.role) == roleKind(e.role) && o.index == e.index && roleKind(e.role) == QLatin1String("title")
                         : !o.isHolder() && (e.kind == Element::Picture ? o.media && e.media && o.media->hash == e.media->hash
                               : e.hasText() || o.hasText()             ? o.words.plain() == e.words.plain()
                                                                        : o.id == e.id && o.geom == e.geom))
            return &o;
        if (!best && o.id == e.id && o.name == e.name && o.geom == e.geom && o.words.plain() == e.words.plain())
            best = &o;
    }
    return best;
}

QImage morph(const State &s, int from, int to, double t, int width)
{
    const Scene a(s, from), b(s, to);
    const double k = width / s.size.width();
    QImage im(width, qMax(1, qRound(s.size.height() * k)), QImage::Format_RGB32);
    QPainter p(&im);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.scale(k, k);
    Slide blank = *b.slide;
    blank.elements.clear();
    Slide wasBlank = *a.slide;
    wasBlank.elements.clear();
    Scene ga = a, gb = b;
    ga.slide = &wasBlank;
    gb.slide = &blank;
    paintSlide(p, ga);
    const bool same = a.master == b.master && a.layout == b.layout && a.slide->grounded == b.slide->grounded && (!a.slide->grounded || a.slide->ground == b.slide->ground);
    if (!same) {
        QImage over(im.size(), QImage::Format_ARGB32_Premultiplied);
        over.fill(Qt::transparent);
        QPainter q(&over);
        q.setRenderHints(p.renderHints());
        q.scale(k, k);
        paintSlide(q, gb);
        q.end();
        p.save();
        p.resetTransform();
        p.setOpacity(t);
        p.drawImage(0, 0, over);
        p.restore();
    }
    // What goes, goes first; what comes, comes last; what stays moves all the while.
    QSet<int> taken;
    QVector<QPair<const Element *, const Element *>> pairs;
    for (const Element &e : b.slide->elements) {
        const Element *o = e.hidden ? nullptr : twin(e, a.slide->elements, taken);
        if (o)
            taken.insert(o->id);
        pairs << qMakePair(o, &e);
    }
    const auto faded = [&](const Scene &in, const Element &e, double by) {
        if (by <= 0 || e.hidden)
            return;
        p.save();
        p.setOpacity(p.opacity() * qMin(1., by));
        paintElement(p, in, e);
        p.restore();
    };
    for (const Element &e : a.slide->elements)
        if (!taken.contains(e.id))
            faded(a, e, 1 - t * 2);
    for (const auto &m : pairs) {
        if (!m.first) {
            faded(b, *m.second, t * 2 - 1);
            continue;
        }
        Element x = *m.first, y = *m.second;
        const QRectF at = mix(a.place(x), b.place(y), t);
        const double turn = std::remainder(y.angle - x.angle, 360.);
        const float angle = float(x.angle + turn * t), alpha = float(mix(x.opacity, y.opacity, t));
        const auto put = [&](const Scene &in, Element e, double by) {
            const double sx = in.place(e).width() > 0 ? at.width() / in.place(e).width() : 1;
            const bool text = e.hasText();
            e.angle = angle;
            e.opacity = alpha;
            if (text && std::fabs(sx - 1) > .002) {     // letters grow with their box, without being broken anew
                const QRectF own = in.place(e);
                const double sy = own.height() > 0 ? at.height() / own.height() : 1, z = roleKind(e.role) == QLatin1String("title") ? qMin(sx, sy) : sx;
                p.save();
                p.setOpacity(p.opacity() * by);
                p.translate(at.center());
                p.scale(z, z);
                p.translate(-own.center());
                paintElement(p, in, e);
                p.restore();
                return;
            }
            refit(e, at);
            faded(in, e, by);
        };
        Element plain = x;
        plain.box = y.box; plain.angle = y.angle; plain.opacity = y.opacity; plain.id = y.id;
        const bool alike = plain.fill == y.fill && plain.line == y.line && plain.geom == y.geom && plain.adj == y.adj && plain.crop == y.crop && a.master == b.master && a.layout == b.layout && plain.kind != Element::Grid && plain.kind != Element::Graph
                        && (!y.hasText() || [&] { for (int i = 0; i < y.words.paras.size(); ++i) for (int r = 0; r < y.words.paras[i].runs.size(); ++r) if (!(x.words.paras.value(i).runs.value(r).look == y.words.paras[i].runs[r].look)) return false; return true; }());
        if (alike) {
            put(b, y, 1);
        } else if (x.kind == Element::Shape && y.kind == Element::Shape && x.fill.kind == Fill::Solid && y.fill.kind == Fill::Solid && !y.hasText() && !x.hasText() && x.geom == y.geom) {
            const QColor c = a.colour(x.fill.ink), d = b.colour(y.fill.ink);
            y.fill = Fill::of(Ink::of(QColor::fromRgbF(float(mix(c.redF(), d.redF(), t)), float(mix(c.greenF(), d.greenF(), t)), float(mix(c.blueF(), d.blueF(), t)), float(mix(c.alphaF(), d.alphaF(), t)))));
            put(b, y, 1);
        } else if (x.kind == Element::Picture && x.media == y.media) {
            y.crop = mix(x.crop, y.crop, t);
            put(b, y, 1);
        } else {
            put(a, x, 1 - t);
            put(b, y, t);
        }
    }
    // The same place in the layout, seen through both.
    p.end();
    return im;
}

} // namespace

// ── a slide as a picture ───────────────────────────────────────────────────

DeckSlide::DeckSlide(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(this, &DeckSlide::asked, this, &QQuickItem::polish);
}

void DeckSlide::setDeck(Deck *d)
{
    if (d == m_deck)
        return;
    if (m_deck)
        m_deck->disconnect(this);
    m_deck = d;
    if (d)
        connect(d, &Deck::changed, this, &QQuickItem::polish);
    emit asked();
}

void DeckSlide::geometryChange(const QRectF &now, const QRectF &was)
{
    QQuickItem::geometryChange(now, was);
    polish();
    update();
}
void DeckSlide::itemChange(ItemChange c, const ItemChangeData &d)
{
    QQuickItem::itemChange(c, d);
    if (c == ItemVisibleHasChanged || c == ItemSceneChange)
        polish();
}

void DeckSlide::updatePolish()
{
    const int w = qRound(width() * (window() ? window()->effectiveDevicePixelRatio() : 1));
    if (!m_deck || !isVisible() || w < 4 || height() < 4 || m_busy)
        return;
    const State &s = m_deck->state();
    if (m_from >= 0 && m_from < s.slides.size() && m_index >= 0 && m_index < s.slides.size()) {
        m_key.clear();
        m_image = morph(s, m_from, m_index, m_t, w);
        m_fresh = true;
        update();
        return;
    }
    QString key;
    State one;
    int at = m_index;
    if (!m_theme.isEmpty()) {
        key = QStringLiteral("theme:%1:%2:%3").arg(m_theme).arg(w).arg(s.size.width() / s.size.height());
        one.size = s.size;
    } else if (m_layout >= 0) {
        if (!m_deck->count() || m_layout >= m_deck->state().masterOf(m_deck->slide()).layouts.size())
            return;
        key = QStringLiteral("layout:%1:%2:%3").arg(m_deck->state().masterOf(m_deck->slide()).stamp).arg(m_layout).arg(w);
    } else {
        if (at < 0 || at >= s.slides.size()) {
            m_key.clear();
            m_image = {};
            m_fresh = true;
            update();
            return;
        }
        key = QStringLiteral("%1:%2:%3:%4").arg(s.slides.at(at)->stamp).arg(s.masterOf(*s.slides.at(at)).stamp).arg(at).arg(w);
    }
    if (key == m_key)
        return;
    if (const QImage *have = pictures().object(key)) {
        m_key = key;
        m_image = *have;
        m_fresh = true;
        update();
        return;
    }
    if (m_theme.isEmpty() && m_layout >= 0) {
        one = s;
        one.slides = {fromLayout(s, m_deck->slide().master, m_layout)};
        at = 0;
    } else if (m_theme.isEmpty()) {
        one = s;
    }
    const auto draw = [one, at, w, theme = m_theme, places = m_layout >= 0]() {
        Manner how;
        how.places = places;
        if (theme.isEmpty())
            return paintImage(one, at, w, how);
        State s = deck::begin(theme, one.size);
        for (const ThemeInfo &t : themes())     // it says its name in its own letters
            if (t.key == theme)
                for (Element &e : s.slides[0]->elements)
                    if (roleKind(e.role) == QLatin1String("title") || e.role == QLatin1String("subTitle"))
                        e.words.insert(0, e.role == QLatin1String("subTitle") ? t.about : t.name);
        return paintImage(s, 0, w, how);
    };
    const auto keep = [](const QString &k, const QImage &i) { pictures().insert(k, new QImage(i), int(i.sizeInBytes() / 1024) + 1); };
    if (m_wait) {
        m_image = draw();
        m_key = key;
        keep(key, m_image);
        m_fresh = true;
        update();
        return;
    }
    // One at a time each; if it changed meanwhile it is asked for again after.
    m_busy = true;
    QPointer<DeckSlide> self(this);
    pool()->start([self, draw, key, keep] {
        const QImage i = draw();
        QMetaObject::invokeMethod(qApp, [self, i, key, keep] {
            keep(key, i);
            if (!self)
                return;
            self->m_busy = false;
            self->m_image = i;
            self->m_key = key;
            self->m_fresh = true;
            self->update();
            self->polish();
        });
    });
}

QSGNode *DeckSlide::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    auto *n = static_cast<QSGImageNode *>(old);
    if (m_image.isNull()) {
        delete n;
        return nullptr;
    }
    if (!n) {
        n = window()->createImageNode();
        n->setOwnsTexture(true);
        n->setFiltering(QSGTexture::Linear);
        m_fresh = true;
    }
    if (m_fresh)
        n->setTexture(window()->createTextureFromImage(m_image));
    m_fresh = false;
    n->setRect(boundingRect());
    n->setSourceRect(QRectF(QPointF(), n->texture()->textureSize()));
    return n;
}

void DeckShape::paint(QPainter *p)
{
    Element e;
    const bool arrow = m_shape == QLatin1String("arrow");
    e.geom = arrow ? QStringLiteral("line") : m_shape;
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(m_ink, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    const QSizeF z(width() - 1.5, height() - 1.5);
    p->translate(.75, .75);
    if (e.isLine()) {
        p->drawLine(QPointF(0, z.height()), QPointF(z.width(), 0));
        if (arrow)
            p->drawPolyline(QPolygonF({QPointF(z.width() - 6, 0), QPointF(z.width(), 0), QPointF(z.width(), 6)}));
        return;
    }
    for (const Piece &k : outline(e, z))
        p->drawPath(k.path);
}

// ── the canvas ─────────────────────────────────────────────────────────────

DeckCanvas::DeckCanvas(QQuickItem *parent) : QQuickItem(parent)
{
    setFlags(ItemHasContents | ItemAcceptsInputMethod | ItemIsFocusScope);
    setAcceptedMouseButtons(Qt::LeftButton | Qt::RightButton | Qt::MiddleButton);
    setAcceptHoverEvents(true);
    m_blink.setInterval(530);
    connect(&m_blink, &QTimer::timeout, this, [this] { m_caretOn = !m_caretOn; m_over = true; polish(); });
}

void DeckCanvas::setDeck(Deck *d)
{
    if (d == m_deck)
        return;
    if (m_deck)
        m_deck->disconnect(this);
    m_deck = d;
    if (d) {
        connect(d, &Deck::changed, this, [this] { place(); slideDirty(); });
        connect(d, &Deck::currentChanged, this, &DeckCanvas::slideDirty);
        connect(d, &Deck::selChanged, this, [this] {
            const bool w = m_deck->writing();
            m_caretOn = true;
            if (w && !m_blink.isActive()) m_blink.start();
            if (!w) { m_blink.stop(); m_preedit.clear(); }
            if (m_cropping && (m_deck->selection().size() != 1 || w)) setCropping(false);
            slideDirty();
            updateInputMethod();
        });
    }
    place();
    slideDirty();
    emit viewChanged();
}

void DeckCanvas::setTool(const QString &t)
{
    if (t == m_tool)
        return;
    m_tool = t;
    if (m_deck && !t.isEmpty())
        m_deck->select({});
    setCursor(t.isEmpty() ? Qt::ArrowCursor : Qt::CrossCursor);
    emit toolChanged();
}

void DeckCanvas::setCropping(bool on)
{
    if (on) {
        const Element *e = m_deck && m_deck->selection().size() == 1 ? m_deck->find(m_deck->selection()[0]) : nullptr;
        on = e && e->kind == Element::Picture && !e->locked;
    }
    if (on == m_cropping)
        return;
    m_cropping = on;
    slideDirty();
    emit toolChanged();
}

void DeckCanvas::setRoom(const QRectF &r)
{
    if (r == m_room)
        return;
    m_room = r;
    place();
    slideDirty();
    emit viewChanged();
}

void DeckCanvas::setZoom(double z)
{
    z = z <= 0 ? 0 : qBound(.1, z, 8.);
    if (qFuzzyCompare(z + 1, m_zoom + 1))
        return;
    const QPointF mid = m_room.isEmpty() ? QPointF(width() / 2, height() / 2) : m_room.center(), was = toSlide(mid.x(), mid.y());
    if (!m_zoom)
        m_pan = {};
    m_zoom = z;
    place();
    if (z) {
        m_pan += mid - fromSlide(was);
        place();
    }
    slideDirty();
    emit viewChanged();
}

/** Where the slide is on the item. */
void DeckCanvas::place(bool)
{
    if (!m_deck)
        return;
    const QRectF r = m_room.isEmpty() ? QRectF(0, 0, width(), height()) : m_room;
    const double w = m_deck->slideWidth(), h = m_deck->slideHeight(), fit = qMax(.02, qMin(r.width() / w, r.height() / h));
    m_scale = m_zoom > 0 ? m_zoom / .75 : fit;
    if (m_zoom <= 0)
        m_pan = {};
    // Never so far away that it cannot be found again.
    const double mx = qMax(0., (w * m_scale - r.width()) / 2 + r.width() * .5), my = qMax(0., (h * m_scale - r.height()) / 2 + r.height() * .5);
    m_pan = {qBound(-mx, m_pan.x(), mx), qBound(-my, m_pan.y(), my)};
    m_at = r.center() - QPointF(w, h) * m_scale / 2 + m_pan;
    const double d = window() ? window()->effectiveDevicePixelRatio() : 1;
    m_at = QPointF(std::round(m_at.x() * d) / d, std::round(m_at.y() * d) / d);
}

QRectF DeckCanvas::slideRect() const
{
    return m_deck ? QRectF(m_at, QSizeF(m_deck->slideWidth(), m_deck->slideHeight()) * m_scale) : QRectF();
}

void DeckCanvas::geometryChange(const QRectF &now, const QRectF &was)
{
    QQuickItem::geometryChange(now, was);
    place();
    slideDirty();
    emit viewChanged();
}

void DeckCanvas::updatePolish()
{
    if (!m_deck || !m_deck->count() || width() < 8 || height() < 8 || !(m_slide || m_over))
        return;
    const double d = window() ? window()->effectiveDevicePixelRatio() : 1;
    const QSize size(qCeil(width() * d), qCeil(height() * d));
    const auto ready = [&](QImage &im, QPainter &p) {
        if (im.size() != size)
            im = QImage(size, QImage::Format_ARGB32_Premultiplied);
        im.fill(Qt::transparent);
        p.begin(&im);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform | QPainter::TextAntialiasing);
        p.scale(d, d);
    };
    if (m_slide) {
        QPainter p;
        ready(m_below, p);
        const Scene in = m_deck->scene();
        Manner how;
        how.places = true;
        how.writing = m_deck->spot().id;
        const QRectF r = slideRect();
        p.save();
        p.translate(m_at);
        p.scale(m_scale, m_scale);
        paintSlide(p, in, how);
        p.restore();
        // What hangs over the edge is there, but will not be seen in the show.
        QPainterPath out;
        out.addRect(QRectF(0, 0, width(), height()));
        QPainterPath hole;
        hole.addRect(r);
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.fillPath(out.subtracted(hole), QColor(0, 0, 0, 70));
        p.end();
        m_newSlide = true;
    }
    if (m_over || m_slide) {
        QPainter p;
        ready(m_above, p);
        drawOver(p);
        p.end();
        m_newOver = true;
    }
    m_slide = m_over = false;
    update();
}

QSGNode *DeckCanvas::updatePaintNode(QSGNode *old, UpdatePaintNodeData *)
{
    if (m_below.isNull())
        return old;
    if (!old) {
        old = new QSGNode;
        for (int i = 0; i < 2; ++i) {
            QSGImageNode *n = window()->createImageNode();
            n->setOwnsTexture(true);
            n->setFiltering(QSGTexture::Nearest);
            old->appendChildNode(n);
        }
        m_newSlide = m_newOver = true;
    }
    auto *a = static_cast<QSGImageNode *>(old->firstChild()), *b = static_cast<QSGImageNode *>(a->nextSibling());
    const double d = window()->effectiveDevicePixelRatio();
    const auto give = [&](QSGImageNode *n, QImage &im, bool &fresh) {
        if (fresh)
            n->setTexture(window()->createTextureFromImage(im, QQuickWindow::TextureHasAlphaChannel));
        fresh = false;
        n->setRect(QRectF(0, 0, im.width() / d, im.height() / d));
        n->setSourceRect(QRectF(QPointF(), im.size()));
    };
    give(a, m_below, m_newSlide);
    give(b, m_above, m_newOver);
    return old;
}

// ── what is over the slide ─────────────────────────────────────────────────

QVector<DeckCanvas::Handle> DeckCanvas::handles() const
{
    QVector<Handle> h;
    if (!m_deck || m_deck->selection().isEmpty() || !m_tool.isEmpty())
        return h;
    const QVector<int> &ids = m_deck->selection();
    if (ids.size() == 1) {
        QTransform outer;
        const Element *e = m_deck->find(ids[0], &outer);
        if (!e || e->locked)
            return h;
        const Scene in = m_deck->scene();
        Element k = *e;
        k.box = in.place(*e);
        const QTransform t = k.turn() * outer;
        const QRectF b = k.box;
        const auto on = [&](double x, double y) { return fromSlide(t.map(QPointF(x, y))); };
        if (e->isLine()) {
            h.append({End, 0, 0, on(b.left(), b.top())});
            h.append({End, 1, 0, on(b.right(), b.bottom())});
            return h;
        }
        const double w = b.width() * m_scale, ht = b.height() * m_scale;
        const bool flat = (e->isText && k.words.fit == Words::Grow) || e->kind == Element::Grid;
        for (int y = -1; y <= 1; ++y)
            for (int x = -1; x <= 1; ++x) {
                if ((!x && !y) || (!x && w < 36) || (!y && ht < 30 && !flat) || (flat && y) || (m_deck->writing() && !flat && x && y && w < 24))
                    continue;
                h.append({m_cropping ? Crop : Size, x, y, on(b.center().x() + x * b.width() / 2, b.center().y() + y * b.height() / 2)});
            }
        if (!m_cropping && e->kind != Element::Grid) {
            const QPointF top = on(b.center().x(), k.flipV ? b.bottom() : b.top()), mid = on(b.center().x(), b.center().y());
            QPointF dir = top - mid;
            const double len = std::hypot(dir.x(), dir.y());
            dir = len > .5 ? dir / len : QPointF(0, -1);
            h.append({Turn, 0, 0, top + dir * 24});
        }
        if (!m_cropping && e->geom == QLatin1String("roundRect") && w > 50 && ht > 30)
            h.append({Knob, 0, 0, on(b.left() + k.knob("adj", 16667) / 100000 * qMin(b.width(), b.height()), b.top())});
        return h;
    }
    QRectF all;
    for (int id : ids) {
        QTransform t;
        if (const Element *e = m_deck->find(id, &t))
            all |= t.mapRect(e->seen());
    }
    for (int y = -1; y <= 1; y += 2)
        for (int x = -1; x <= 1; x += 2)
            h.append({Size, x, y, fromSlide({all.center().x() + x * all.width() / 2, all.center().y() + y * all.height() / 2})});
    return h;
}

void DeckCanvas::drawOver(QPainter &p)
{
    const Scene in = m_deck->scene();
    const QColor dark(20, 20, 20), light(255, 255, 255);
    // Two lines, a pale and a dark one: seen on any ground.
    const auto line = [&](const QPainterPath &path, Qt::PenStyle style = Qt::SolidLine) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 170), 3));
        p.drawPath(path);
        p.setPen(QPen(dark, 1.25, style));
        p.drawPath(path);
    };
    const auto frame = [&](const Element &e, const QTransform &outer) {
        Element k = e;
        k.box = in.place(e);
        QPainterPath path;
        path.addPolygon((k.turn() * outer).map(QPolygonF(k.box)));
        path.closeSubpath();
        return QTransform::fromScale(m_scale, m_scale).map(path).translated(m_at);
    };
    const QVector<int> &ids = m_deck->selection();
    if (ids.size() == 1) {
        QTransform outer;
        if (const Element *e = m_deck->find(ids[0], &outer)) {
            if (m_cropping && e->media) {
                // All of the picture, faint, around the part that is kept.
                const QRectF c = e->crop, b = e->box;
                const QRectF whole(b.x() - c.x() * b.width() / c.width(), b.y() - c.y() * b.height() / c.height(), b.width() / c.width(), b.height() / c.height());
                p.save();
                p.translate(m_at);
                p.scale(m_scale, m_scale);
                p.setTransform(e->turn() * outer, true);
                QPainterPath away;
                away.addRect(whole);
                QPainterPath keep;
                keep.addRect(b);
                p.setClipPath(away.subtracted(keep));
                p.setOpacity(.45);
                const QImage im = e->media->at((whole.size() * m_scale).toSize());
                p.drawImage(whole, im, QRectF(im.rect()));
                p.setOpacity(.35);
                p.fillRect(whole, Qt::black);
                p.restore();
            }
            if (m_deck->writing() && e->kind != Element::Grid) {
                p.setPen(QPen(QColor(128, 128, 128, 200), 1, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawPath(frame(*e, outer));
            } else if (!e->isLine()) {
                line(frame(*e, outer), e->locked ? Qt::DotLine : Qt::SolidLine);
            }
            if (e->kind == Element::Grid && m_deck->writing() && e->table) {
                const Spread sp = spread(in, *e);
                const QRect c = m_deck->cells();
                QRectF r;
                for (int y = c.top(); y <= c.bottom(); ++y)
                    for (int x = c.left(); x <= c.right(); ++x)
                        r |= sp.cell(*e->table, y, x);
                QPainterPath path;
                path.addPolygon((e->turn() * outer).map(QPolygonF(r.translated(e->box.topLeft()))));
                path.closeSubpath();
                path = QTransform::fromScale(m_scale, m_scale).map(path).translated(m_at);
                if (c.width() * c.height() > 1)
                    p.fillPath(path, QColor(128, 128, 128, 70));
                line(path);
            }
        }
    } else {
        QRectF all;
        for (int id : ids) {
            QTransform outer;
            if (const Element *e = m_deck->find(id, &outer)) {
                QPainterPath path = frame(*e, outer);
                all |= path.boundingRect();
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(QColor(255, 255, 255, 150), 2));
                p.drawPath(path);
                p.setPen(QPen(dark, 1));
                p.drawPath(path);
            }
        }
        if (ids.size() > 1) {
            QPainterPath path;
            path.addRect(all);
            p.setPen(QPen(QColor(128, 128, 128, 220), 1, Qt::DashLine));
            p.drawPath(path);
        }
    }

    // The words being written: what is marked, and the caret.
    if (const LaidP l = m_deck->laid()) {
        QTransform outer;
        const Element *e = m_deck->find(m_deck->spot().id, &outer);
        Element k = *e;
        k.box = in.place(*e);
        const Spread sp = e->kind == Element::Grid ? spread(in, *e, true) : Spread();
        const QPointF cell = e->kind == Element::Grid ? sp.cell(*e->table, m_deck->spot().r, m_deck->spot().c).topLeft() : QPointF();
        const QTransform t = l->place * QTransform::fromTranslate(k.box.x() + cell.x(), k.box.y() + cell.y()) * k.turn() * outer * QTransform::fromScale(m_scale, m_scale) * QTransform::fromTranslate(m_at.x(), m_at.y());
        if (m_deck->caret() != m_deck->anchor()) {
            for (const QRectF &r : l->marked(qMin(m_deck->caret(), m_deck->anchor()), qMax(m_deck->caret(), m_deck->anchor()))) {
                QPainterPath path;
                path.addPolygon(t.map(QPolygonF(r)));
                p.fillPath(path, QColor(125, 135, 150, 110));
            }
        } else if (m_caretOn || !m_preedit.isEmpty()) {
            const QRectF c = l->caret(m_deck->caret());
            const QLineF at(t.map(QPointF(c.x(), c.top())), t.map(QPointF(c.x(), c.bottom())));
            const QColor ink(m_deck->sel().value(QStringLiteral("ink")).toString());
            p.setPen(QPen(ink.isValid() ? ink : dark, 1.6));
            p.drawLine(at);
            if (!m_preedit.isEmpty()) {
                QFont f = p.font();
                f.setPixelSize(qMax(8, int(at.length() * .8)));
                f.setUnderline(true);
                p.setFont(f);
                const QRectF r(at.p1(), QSizeF(QFontMetricsF(f).horizontalAdvance(m_preedit) + 6, at.length()));
                p.fillRect(r, QColor(255, 255, 255, 235));
                p.setPen(dark);
                p.drawText(r, Qt::AlignCenter, m_preedit);
            }
        }
    }

    for (const Handle &h : handles()) {
        if (m_act == Move || (m_act == Turn && h.act != Turn))
            break;
        p.setPen(QPen(dark, 1.25));
        p.setBrush(h.act == Knob ? dark : light);
        const bool side = h.act == Size && (!h.x || !h.y);
        const double r = h.act == Turn || h.act == End ? 5 : side ? 3.5 : 4.5;
        if (h.act == Crop) {
            p.setPen(QPen(light, 6));
            p.drawPoint(h.at);
            p.fillRect(QRectF(h.at - QPointF(4, 4), QSizeF(8, 8)), light);
            p.fillRect(QRectF(h.at - QPointF(2.5, 2.5), QSizeF(5, 5)), dark);
        } else {
            p.drawEllipse(h.at, r, r);
        }
    }

    for (const Guide &g : std::as_const(m_guides)) {
        const QPointF a = fromSlide(g.a), b = fromSlide(g.b);
        p.setPen(QPen(QColor(255, 255, 255, 160), 3));
        p.drawLine(a, b);
        p.setPen(QPen(QColor(230, 60, 40), 1));
        p.drawLine(a, b);
        if (g.gap) {
            const QPointF n = std::fabs(a.x() - b.x()) > std::fabs(a.y() - b.y()) ? QPointF(0, 4) : QPointF(4, 0);
            p.drawLine(a - n, a + n);
            p.drawLine(b - n, b + n);
        }
    }
    if (m_act == Band) {
        const QRectF r = QRectF(m_fromItem, m_to).normalized();
        p.fillRect(r, QColor(128, 128, 128, 45));
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(110, 110, 110), 1));
        p.drawRect(r);
    }
    if (m_act == Draw) {
        QPainterPath path;
        if (m_tool == QLatin1String("line") || m_tool == QLatin1String("arrow")) {
            path.moveTo(m_fromItem);
            path.lineTo(m_to);
        } else if (m_tool != QLatin1String("text")) {
            Element e;
            e.geom = m_tool;
            e.box = QRectF(m_fromItem, m_to).normalized();
            for (const Piece &k : outline(e, e.box.size()))
                path.addPath(k.path.translated(e.box.topLeft()));
        } else {
            path.addRect(QRectF(m_fromItem, m_to).normalized());
        }
        line(path);
    }
    if (m_act == Pen && m_points.size() > 1) {
        QPainterPath path(fromSlide(m_points[0]));
        for (const QPointF &q : std::as_const(m_points))
            path.lineTo(fromSlide(q));
        p.setPen(QPen(in.colour(Ink::of(Tx1)), 2.5 * m_scale, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
    }
    if (!m_hint.isEmpty() && m_act != None) {
        QFont f(QStringLiteral("Inter"));
        f.setPixelSize(11);
        p.setFont(f);
        const double w = QFontMetricsF(f).horizontalAdvance(m_hint) + 16;
        QRectF r(m_to + QPointF(16, 18), QSizeF(w, 22));
        r.moveRight(qMin(r.right(), width() - 4));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 20, 20, 225));
        p.drawRoundedRect(r, 11, 11);
        p.setPen(light);
        p.drawText(r, Qt::AlignCenter, m_hint);
    }
}

// ── where the mouse is ─────────────────────────────────────────────────────

int DeckCanvas::hit(const QPointF &p, bool inside) const
{
    const Scene in = m_deck->scene();
    const double near = 5 / m_scale;
    const std::function<int(const QVector<Element> &, const QTransform &)> look = [&](const QVector<Element> &all, const QTransform &outer) -> int {
        for (int i = all.size() - 1; i >= 0; --i) {
            const Element &e = all[i];
            if (e.hidden)
                continue;
            Element k = e;
            k.box = in.place(e);
            const QTransform t = k.turn() * outer;
            const QPointF q = t.inverted().map(p);
            if (e.kind == Element::Group) {
                if (const int id = look(e.parts, t))
                    return inside ? id : e.id;
                continue;
            }
            if (!k.box.adjusted(-near - e.line.width, -near - e.line.width, near + e.line.width, near + e.line.width).contains(q))
                continue;
            if (e.kind != Element::Shape || e.isHolder() || e.isText || (e.hasText() && k.box.contains(q)))  {
                if (k.box.contains(q))
                    return e.id;
                continue;
            }
            const bool full = in.fill(e).kind != Fill::None;
            for (const Piece &s : outline(k, k.box.size())) {
                const QPointF o = q - k.box.topLeft();
                if (full && s.fill && s.path.contains(o))
                    return e.id;
                QPainterPathStroker w;
                w.setWidth(qMax(double(e.line.width), 2 * near));
                if (w.createStroke(s.path).contains(o))
                    return e.id;
            }
        }
        return 0;
    };
    // Something chosen inside a group is found before the group is.
    if (!inside && m_deck->selection().size() == 1) {
        const int id = look(m_deck->slide().elements, {});
        bool child = true;
        for (const Element &e : m_deck->slide().elements)
            child &= e.id != m_deck->selection()[0];
        if (child && id) {
            const Element *g = m_deck->find(id);
            if (g && findElement(g->parts, m_deck->selection()[0]))
                return hit(p, true);
        }
        return id;
    }
    return look(m_deck->slide().elements, {});
}

bool DeckCanvas::cellAt(const Element &e, const QPointF &p, int *r, int *c) const
{
    if (e.kind != Element::Grid || !e.table)
        return false;
    QTransform outer;
    m_deck->find(e.id, &outer);
    const QPointF q = (e.turn() * outer).inverted().map(p) - e.box.topLeft();
    const Spread sp = spread(m_deck->scene(), e);
    const auto in = [](const QVector<double> &v, double x) { int i = 0; while (i + 2 < v.size() && x >= v[i + 1]) ++i; return i; };
    *r = in(sp.y, q.y());
    *c = in(sp.x, q.x());
    // Under a wider one: that one is meant.
    if (e.table->at(*r, *c).covered)
        for (int i = *r; i >= 0; --i)
            for (int j = *c; j >= 0; --j)
                if (const Cell &k = std::as_const(*e.table).at(i, j); !k.covered && i + k.down > *r && j + k.across > *c) {
                    *r = i;
                    *c = j;
                    return true;
                }
    return true;
}

bool DeckCanvas::borderAt(const QPointF &p, Act *act, int *which) const
{
    if (m_deck->selection().size() != 1)
        return false;
    QTransform outer;
    const Element *e = m_deck->find(m_deck->selection()[0], &outer);
    if (!e || e->kind != Element::Grid || e->locked)
        return false;
    const QPointF q = (e->turn() * outer).inverted().map(p) - e->box.topLeft();
    const Spread sp = spread(m_deck->scene(), *e);
    const double near = 4 / m_scale;
    if (q.x() < -near || q.y() < -near || q.x() > sp.x.last() + near || q.y() > sp.y.last() + near)
        return false;
    for (int i = 1; i < sp.x.size(); ++i)
        if (std::fabs(q.x() - sp.x[i]) < near) {
            *act = Column;
            *which = i - 1;
            return true;
        }
    for (int i = 1; i < sp.y.size(); ++i)
        if (std::fabs(q.y() - sp.y[i]) < near) {
            *act = Row;
            *which = i - 1;
            return true;
        }
    return false;
}

int DeckCanvas::textAt(const QPointF &p) const
{
    const LaidP l = m_deck->laid();
    QTransform outer;
    const Element *e = m_deck->find(m_deck->spot().id, &outer);
    if (!l || !e)
        return 0;
    Element k = *e;
    k.box = m_deck->scene().place(*e);
    QPointF q = (k.turn() * outer).inverted().map(p) - k.box.topLeft();
    if (e->kind == Element::Grid)
        q -= spread(m_deck->scene(), *e, true).cell(*e->table, m_deck->spot().r, m_deck->spot().c).topLeft();
    return l->at(q);
}

/** Lines to meet, for a box at `r`: how far it has to go. */
QPointF DeckCanvas::snap(const QRectF &r, bool x, bool y, const QVector<double> &ownX, const QVector<double> &ownY)
{
    m_guides.clear();
    if (!m_snapping)
        return {};
    const double near = 6 / m_scale;
    const QSizeF z = m_deck->state().size;
    QVector<QRectF> others;
    const Scene in = m_deck->scene();
    for (const Element &e : m_deck->slide().elements)
        if (!m_deck->selection().contains(e.id) && !e.hidden && others.size() < 400) {
            Element k = e;
            k.box = in.place(e);
            others << k.seen();
        }
    others.append(QRectF({}, z));
    const auto axis = [&](bool across) {
        double best = near, by = 0;
        const QVector<double> &own = across ? ownX : ownY;
        const auto low = [&](const QRectF &b) { return across ? b.left() : b.top(); };
        const auto high = [&](const QRectF &b) { return across ? b.right() : b.bottom(); };
        for (const QRectF &o : std::as_const(others))
            for (double to : {low(o), (low(o) + high(o)) / 2, high(o)})
                for (double from : own)
                    if (std::fabs(to - from) < best) {
                        best = std::fabs(to - from);
                        by = to - from;
                    }
        // As far from one neighbour as from the other, or as they are from each other.
        double gap = 0;
        bool even = false;
        QRectF left, right, further;
        if (own.size() == 3) {
            QVector<QRectF> row;
            for (int i = 0; i + 1 < others.size(); ++i)
                if (across ? others[i].top() < r.bottom() && others[i].bottom() > r.top() : others[i].left() < r.right() && others[i].right() > r.left())
                    row << others[i];
            for (const QRectF &o : std::as_const(row)) {
                if (high(o) <= low(r) + near && (left.isNull() || high(o) > high(left))) left = o;
                if (low(o) >= high(r) - near && (right.isNull() || low(o) < low(right))) right = o;
            }
            const double size = high(r) - low(r);
            const auto offer = [&](double to, double g) {
                if (std::fabs(to - low(r)) < best - .01 && g > 0) {
                    best = std::fabs(to - low(r));
                    by = to - low(r);
                    gap = g;
                    even = true;
                }
            };
            if (!left.isNull() && !right.isNull())
                offer((high(left) + low(right) - size) / 2, (low(right) - high(left) - size) / 2);
            for (const QRectF &o : std::as_const(row)) {
                if (!left.isNull() && high(o) < low(left)) offer(high(left) + low(left) - high(o), low(left) - high(o));
                if (!right.isNull() && low(o) > high(right)) offer(low(right) - (low(o) - high(right)) - size, low(o) - high(right));
            }
        }
        if (even) {
            const QRectF at = across ? r.translated(by, 0) : r.translated(0, by);
            const auto mark = [&](double a, double b) {
                const double m = across ? at.center().y() : at.center().x();
                m_guides.append(across ? Guide{{a, m}, {b, m}, true} : Guide{{m, a}, {m, b}, true});
            };
            if (!left.isNull() && std::fabs(low(at) - high(left) - gap) < .5) mark(high(left), low(at));
            if (!right.isNull() && std::fabs(low(right) - high(at) - gap) < .5) mark(high(at), low(right));
        }
        return by;
    };
    const QPointF by(x ? axis(true) : 0, y ? axis(false) : 0);
    const QRectF at = r.translated(by);
    for (int way = 0; way < 2; ++way) {
        const bool across = way == 0;
        if (across ? !x : !y)
            continue;
        for (double own : across ? ownX : ownY) {
            const double v = own + (across ? by.x() : by.y());
            double a = 1e9, b = -1e9;
            for (const QRectF &o : std::as_const(others))
                for (double to : {across ? o.left() : o.top(), across ? o.center().x() : o.center().y(), across ? o.right() : o.bottom()})
                    if (std::fabs(to - v) < .05) {
                        a = qMin(a, across ? o.top() : o.left());
                        b = qMax(b, across ? o.bottom() : o.right());
                    }
            if (a < b) {
                a = qMin(a, across ? at.top() : at.left());
                b = qMax(b, across ? at.bottom() : at.right());
                m_guides << (across ? Guide{{v, a}, {v, b}, false} : Guide{{a, v}, {b, v}, false});
            }
        }
    }
    return by;
}

// ── the mouse ──────────────────────────────────────────────────────────────

void DeckCanvas::toWord(int at)
{
    const Words *w = m_deck->words();
    if (!w)
        return;
    const QString t = w->plain();
    int a = qBound(0, at, int(t.size())), b = a;
    const auto in = [&](int i) { return i >= 0 && i < t.size() && (t[i].isLetterOrNumber() || t[i] == u'_' || t[i] == u'\'' || t[i] == u'’'); };
    if (!in(a) && in(a - 1)) --a, --b;
    while (in(a - 1)) --a;
    while (in(b)) ++b;
    if (a == b && b < t.size() && t[b] != u'\n') ++b;
    m_deck->setCaret(a, false);
    m_deck->setCaret(b, true);
}

void DeckCanvas::toParagraph(int at)
{
    const QString t = m_deck->words() ? m_deck->words()->plain() : QString();
    const int a = at > 0 ? t.lastIndexOf(u'\n', at - 1) + 1 : 0;
    int b = t.indexOf(u'\n', at);
    m_deck->setCaret(a, false);
    m_deck->setCaret(b < 0 ? t.size() : b, true);
}

void DeckCanvas::mousePressEvent(QMouseEvent *e)
{
    if (!m_deck || !m_deck->count())
        return;
    forceActiveFocus(Qt::MouseFocusReason);
    if (qGuiApp->inputMethod() && !m_preedit.isEmpty())
        qGuiApp->inputMethod()->commit();
    const QPointF at = e->position(), p = toSlide(at.x(), at.y());
    const bool again = m_last.isValid() && m_last.elapsed() < QGuiApplication::styleHints()->mouseDoubleClickInterval() && (at - m_to).manhattanLength() < 8;
    m_clicks = again && e->button() == Qt::LeftButton ? m_clicks + 1 : 1;
    m_last.restart();
    m_from = p;
    m_fromItem = m_to = at;
    m_guides.clear();
    m_hint.clear();
    ++m_serial;
    m_copy = false;
    m_keepX = -1;
    e->accept();
    if (e->button() == Qt::MiddleButton) {
        m_act = Pan;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (e->button() == Qt::RightButton) {
        const int id = hit(p, false);
        if (m_deck->writing() && (id == m_deck->spot().id || hit(p, true) == m_deck->spot().id)) {
            ;                                   // the menu is about the words
        } else if (id && !m_deck->selection().contains(id)) {
            m_deck->select({id});
        } else if (!id) {
            m_deck->select({});
        }
        m_act = None;
        emit menuWanted(at.x(), at.y());
        return;
    }
    if (!m_tool.isEmpty()) {
        m_act = m_tool == QLatin1String("pen") ? Pen : Draw;
        m_points = {p};
        return;
    }
    for (const Handle &h : handles())
        if ((h.at - at).manhattanLength() < (h.act == Turn || h.act == Knob ? 11 : 9)) {
            m_handle = h;
            m_act = h.act;
            return;
        }
    if (m_cropping) {
        if (hit(p, true) == m_deck->selection().value(0)) {
            m_act = Slip;
            return;
        }
        setCropping(false);
    }
    if (Act b; borderAt(p, &b, &m_which)) {
        m_act = b;
        return;
    }
    const int id = hit(p, false);
    if (m_deck->writing() && (id == m_deck->spot().id || (id && hit(p, true) == m_deck->spot().id))) {
        const Element *k = m_deck->find(m_deck->spot().id);
        int r = -1, c = -1;
        if (cellAt(*k, p, &r, &c) && (r != m_deck->spot().r || c != m_deck->spot().c)) {
            if (e->modifiers() & Qt::ShiftModifier) {
                m_deck->reach(r, c);
                m_act = Cells;
                return;
            }
            m_deck->write(k->id, r, c);
        }
        const int t = textAt(p);
        if (m_clicks == 2) toWord(t);
        else if (m_clicks >= 3) toParagraph(t);
        else m_deck->setCaret(t, e->modifiers() & Qt::ShiftModifier);
        m_act = Writing;
        return;
    }
    m_hit = id;
    m_was = m_deck->selection().contains(id);
    if (!id) {
        if (!(e->modifiers() & Qt::ShiftModifier))
            m_deck->select({});
        m_act = Band;
        return;
    }
    if (e->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
        QVector<int> ids = m_deck->selection();
        if (m_was) ids.removeAll(id);
        else ids << id;
        m_deck->select(ids);
        m_act = m_was ? None : Press;
        m_was = false;
        return;
    }
    if (!m_was)
        m_deck->select({id});
    m_act = Press;
}

void DeckCanvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    // It comes between the second press and its release.
    if (!m_deck || e->button() != Qt::LeftButton || !m_tool.isEmpty() || m_deck->writing())
        return;
    const QPointF p = toSlide(e->position().x(), e->position().y());
    const int id = hit(p, false), deep = hit(p, true);
    const Element *k = m_deck->find(id);
    if (!k || k->locked)
        return;
    if (k->kind == Element::Group && deep) {
        m_deck->select({deep});
        m_act = None;
        return;
    }
    if (k->kind == Element::Picture) {
        setCropping(true);
        m_act = None;
    } else if (k->kind == Element::Graph) {
        m_act = None;
        emit chartWanted();
    } else if (k->kind == Element::Grid) {
        int r, c;
        cellAt(*k, p, &r, &c);
        m_deck->write(k->id, r, c);
        toWord(textAt(p));
        m_act = Writing;
    } else if (!k->isLine()) {
        m_deck->write(k->id);
        toWord(textAt(p));
        m_act = Writing;
    }
}

void DeckCanvas::mouseMoveEvent(QMouseEvent *e)
{
    if (!m_deck)
        return;
    const QPointF at = e->position();
    if (m_act == Press && (at - m_fromItem).manhattanLength() < QGuiApplication::styleHints()->startDragDistance() * .6)
        return;
    if (m_act == Press) {
        const Element *k = m_deck->find(m_hit);
        m_act = k && k->locked ? None : Move;
        m_copy = e->modifiers() & Qt::AltModifier;
    }
    dragTo(at, e->modifiers());
}

void DeckCanvas::dragTo(const QPointF &at, Qt::KeyboardModifiers mods)
{
    const QPointF was = m_to, p = toSlide(at.x(), at.y());
    m_to = at;
    const QString key = QStringLiteral("drag%1").arg(m_serial);
    const auto number = [](double v) { return QString::number(qRound(v)); };
    switch (m_act) {
    case Pan:
        m_pan += at - was;
        if (!m_zoom)
            setZoom(shownZoom());
        place();
        slideDirty();
        emit viewChanged();
        return;
    case Band: {
        const QRectF r = QRectF(m_from, p).normalized();
        QVector<int> ids;
        const Scene in = m_deck->scene();
        for (const Element &e : m_deck->slide().elements) {
            Element k = e;
            k.box = in.place(e);
            if (!e.locked && !e.hidden && r.intersects(k.seen().adjusted(-.01, -.01, .01, .01)) && (!k.seen().contains(r) || !k.isHolder()))
                ids << e.id;
        }
        m_deck->select(ids);
        break;
    }
    case Draw:
        if (mods & Qt::ShiftModifier) {
            QPointF d = at - m_fromItem;
            if (m_tool == QLatin1String("line") || m_tool == QLatin1String("arrow")) {
                const double a = qRound(std::atan2(d.y(), d.x()) / (M_PI / 12)) * (M_PI / 12), l = std::hypot(d.x(), d.y());
                d = {l * std::cos(a), l * std::sin(a)};
            } else {
                const double k = qMax(std::fabs(d.x()), std::fabs(d.y()));
                d = {d.x() < 0 ? -k : k, d.y() < 0 ? -k : k};
            }
            m_to = m_fromItem + d;
        }
        m_hint = number(std::fabs(m_to.x() - m_fromItem.x()) / m_scale) + QStringLiteral(" × ") + number(std::fabs(m_to.y() - m_fromItem.y()) / m_scale);
        break;
    case Pen:
        if (m_points.isEmpty() || (fromSlide(m_points.last()) - at).manhattanLength() > 2)
            m_points << p;
        break;
    case Writing: {
        const Element *k = m_deck->find(m_deck->spot().id);
        int r, c;
        if (k && cellAt(*k, p, &r, &c) && (r != m_deck->spot().r || c != m_deck->spot().c)) {
            m_act = Cells;
            m_deck->reach(r, c);
        } else if (m_clicks < 2) {
            m_deck->setCaret(textAt(p), true);
        }
        break;
    }
    case Cells: {
        const Element *k = m_deck->find(m_deck->spot().id);
        int r, c;
        if (k && cellAt(*k, p, &r, &c))
            m_deck->reach(r, c);
        break;
    }
    case Move: {
        QPointF d = p - m_from;
        if (mods & Qt::ShiftModifier)
            (std::fabs(d.x()) > std::fabs(d.y()) ? d.ry() : d.rx()) = 0;
        // Measured from where it was when it was taken hold of.
        m_deck->drag(key, [](Slide &) {});
        QRectF all;
        for (int id : m_deck->selection()) {
            QTransform t;
            if (const Element *e = m_deck->find(id, &t)) {
                Element k = *e;
                k.box = m_deck->scene().place(*e);
                all |= t.mapRect(k.seen());
            }
        }
        m_guides.clear();
        if (!(mods & Qt::ControlModifier)) {
            const QRectF r = all.translated(d);
            d += snap(r, !(mods & Qt::ShiftModifier) || d.x() != 0, !(mods & Qt::ShiftModifier) || d.y() != 0, {r.left(), r.center().x(), r.right()}, {r.top(), r.center().y(), r.bottom()});
        }
        const bool twice = m_copy;
        const QVector<int> ids = m_deck->selection();
        m_deck->drag(key, [&](Slide &s) {
            const Scene in = m_deck->scene();
            if (twice)
                for (int i = 0; i < s.elements.size(); ++i)
                    if (ids.contains(s.elements[i].id)) {
                        Element c = m_deck->baked(s.elements[i]);
                        renumber(s, c);
                        s.elements.insert(i++, c);
                    }
            for (int id : ids) {
                QTransform t;
                m_deck->find(id, &t);
                if (Element *e = findElement(s.elements, id); e && !e->locked) {
                    const QTransform back = t.inverted();
                    const QRectF b = in.place(*e);
                    e->box = b;
                    refit(*e, b.translated(back.map(d) - back.map(QPointF())));
                    e->placed = true;
                }
            }
        });
        m_hint = number(all.x() + d.x()) + QStringLiteral(", ") + number(all.y() + d.y());
        break;
    }
    case Turn:
        m_deck->drag(key, [&](Slide &s) {
            QTransform outer;
            m_deck->find(m_deck->selection().value(0), &outer);
            Element *e = findElement(s.elements, m_deck->selection().value(0));
            if (!e)
                return;
            const QPointF v = outer.inverted().map(p) - m_deck->scene().place(*e).center();
            double a = qRadiansToDegrees(std::atan2(v.y(), v.x())) + 90;
            const double step = mods & Qt::ShiftModifier ? 15 : 45, to = std::round(a / step) * step;
            if (mods & Qt::ShiftModifier || std::fabs(a - to) < 3)
                a = to;
            e->angle = float(std::fmod(a + 720, 360));
            m_hint = number(e->angle) + u'°';
        });
        break;
    case Knob:
        m_deck->drag(key, [&](Slide &s) {
            QTransform outer;
            const Element *k = m_deck->find(m_deck->selection().value(0), &outer);
            Element *e = findElement(s.elements, m_deck->selection().value(0));
            if (!e || !k)
                return;
            const double side = qMin(e->box.width(), e->box.height()), r = qBound(0., (k->turn() * outer).inverted().map(p).x() - e->box.left(), side / 2);
            e->setKnob("adj", side > 0 ? r / side * 100000 : 0);
            m_hint = number(r);
        });
        break;
    case Size: case End: case Crop: case Slip:
        sizeTo(p, mods);
        break;
    case Column: case Row:
        m_deck->drag(key, [&](Slide &s) {
            QTransform outer;
            const Element *k = m_deck->find(m_deck->selection().value(0), &outer);
            Element *e = findElement(s.elements, m_deck->selection().value(0));
            if (!e || !k || !e->table)
                return;
            const QTransform back = (k->turn() * outer).inverted();
            const QPointF d = back.map(p) - back.map(m_from);
            Table &t = *e->table;
            if (m_act == Column) {
                float &w = t.cols[m_which];
                double by = qMax(12. - w, d.x());
                if (m_which + 1 < t.cols.size() && !(mods & Qt::ShiftModifier)) {
                    by = qMin(by, t.cols[m_which + 1] - 12.);
                    t.cols[m_which + 1] -= float(by);
                } else {
                    e->box.setWidth(e->box.width() + by);
                }
                w += float(by);
            } else {
                float &h = t.rows[m_which];
                h = float(qMax(4., h + d.y()));
            }
            m_deck->fitText(s, e->id);
        });
        break;
    default:
        return;
    }
    m_over = true;
    polish();
}

void DeckCanvas::sizeTo(const QPointF &to, Qt::KeyboardModifiers mods)
{
    const QString key = QStringLiteral("drag%1").arg(m_serial);
    const auto number = [](double v) { return QString::number(qRound(v)); };
    const QVector<int> ids = m_deck->selection();
    QPointF p = to;
    m_deck->drag(key, [](Slide &) {});
    m_guides.clear();
    if (ids.size() > 1) {
        QRectF all;
        for (int id : ids)
            if (const Element *e = m_deck->find(id)) {
                Element k = *e;
                k.box = m_deck->scene().place(*e);
                all |= k.seen();
            }
        const QPointF fixed(m_handle.x > 0 ? all.left() : all.right(), m_handle.y > 0 ? all.top() : all.bottom());
        const double k = qMax(.02, qMax(std::fabs(p.x() - fixed.x()) / qMax(1., all.width()), std::fabs(p.y() - fixed.y()) / qMax(1., all.height())));
        m_deck->drag(key, [&](Slide &s) {
            const Scene in = m_deck->scene();
            for (int id : ids)
                if (Element *e = findElement(s.elements, id); e && !e->locked) {
                    const QRectF b = in.place(*e);
                    e->box = b;
                    refit(*e, QRectF(fixed + (b.topLeft() - fixed) * k, b.size() * k));
                    m_deck->fitText(s, id);
                }
        });
        m_hint = number(all.width() * k) + QStringLiteral(" × ") + number(all.height() * k);
        return;
    }
    const int id = ids.value(0);
    QTransform outer;
    const Element *found = m_deck->find(id, &outer);
    if (!found)
        return;
    Element base = *found;
    base.box = m_deck->scene().place(base);
    const QTransform t = base.turn() * outer;
    const bool upright = base.angle == 0 && outer.isIdentity();
    if (m_act == End) {
        if (upright && !(mods & Qt::ControlModifier))
            p += snap(QRectF(p, QSizeF()), true, true, {p.x()}, {p.y()});
        const QPointF other = m_handle.x ? t.map(base.box.topLeft()) : t.map(base.box.bottomRight());
        if (mods & Qt::ShiftModifier) {
            const QPointF d = p - other;
            const double a = qRound(std::atan2(d.y(), d.x()) / (M_PI / 12)) * (M_PI / 12), l = std::hypot(d.x(), d.y());
            p = other + QPointF(l * std::cos(a), l * std::sin(a));
        }
        const QPointF a = outer.inverted().map(m_handle.x ? other : p), b = outer.inverted().map(m_handle.x ? p : other);
        m_deck->drag(key, [&](Slide &s) {
            Element *e = findElement(s.elements, id);
            e->angle = 0;
            e->box = QRectF(a, b).normalized();
            e->flipH = b.x() < a.x();
            e->flipV = b.y() < a.y();
            e->placed = true;
        });
        m_hint = number(std::hypot(b.x() - a.x(), b.y() - a.y()));
        return;
    }
    const QTransform back = t.inverted();
    QPointF d = back.map(p) - back.map(m_from);
    QRectF b = base.box;
    if (m_act == Slip) {                        // the picture moves behind its frame
        m_deck->drag(key, [&](Slide &s) {
            Element *e = findElement(s.elements, id);
            QRectF c = base.crop;
            c.translate(-d.x() / b.width() * c.width(), -d.y() / b.height() * c.height());
            c.moveLeft(qBound(0., c.left(), 1 - c.width()));
            c.moveTop(qBound(0., c.top(), 1 - c.height()));
            e->crop = c;
        });
        return;
    }
    const int hx = m_handle.x, hy = m_handle.y;
    if (m_act == Size && upright && !(mods & Qt::ControlModifier)) {
        QRectF r = b;
        if (hx > 0) r.setRight(r.right() + d.x()); else if (hx < 0) r.setLeft(r.left() + d.x());
        if (hy > 0) r.setBottom(r.bottom() + d.y()); else if (hy < 0) r.setTop(r.top() + d.y());
        // For flipped ones the handles are the other way round as well.
        if (!base.flipH && !base.flipV)
            d += snap(r.normalized(), hx, hy, hx > 0 ? QVector<double>{r.right()} : QVector<double>{r.left()}, hy > 0 ? QVector<double>{r.bottom()} : QVector<double>{r.top()});
    }
    if (mods & Qt::AltModifier && m_act == Size)
        d *= 2;
    double w = b.width() + hx * d.x(), h = b.height() + hy * d.y();
    const double least = 4;
    if (m_act == Crop) {
        const QRectF c = base.crop;
        const double kx = b.width() / c.width(), ky = b.height() / c.height();
        const QRectF whole(b.x() - c.x() * kx, b.y() - c.y() * ky, kx, ky);
        QRectF n = b;
        if (hx > 0) n.setRight(qBound(b.left() + least, b.right() + d.x(), whole.right()));
        else if (hx < 0) n.setLeft(qBound(whole.left(), b.left() + d.x(), b.right() - least));
        if (hy > 0) n.setBottom(qBound(b.top() + least, b.bottom() + d.y(), whole.bottom()));
        else if (hy < 0) n.setTop(qBound(whole.top(), b.top() + d.y(), b.bottom() - least));
        m_deck->drag(key, [&](Slide &s) {
            Element *e = findElement(s.elements, id);
            e->crop = QRectF((n.x() - whole.x()) / kx, (n.y() - whole.y()) / ky, n.width() / kx, n.height() / ky);
            const QPointF fixed(hx > 0 ? n.left() : n.right(), hy > 0 ? n.top() : n.bottom());
            const QPointF was = base.turn().map(fixed);
            e->box = n;
            e->box.translate(was - e->turn().map(fixed));
        });
        m_hint = number(n.width()) + QStringLiteral(" × ") + number(n.height());
        return;
    }
    const bool corner = hx && hy, keep = corner && (base.kind == Element::Picture) != bool(mods & Qt::ShiftModifier);
    if (keep && b.width() > 0 && b.height() > 0) {
        const double k = qMax(qMax(w / b.width(), h / b.height()), least / qMin(b.width(), b.height()));
        w = b.width() * k;
        h = b.height() * k;
    }
    w = qMax(least, w);
    h = qMax(hy || base.kind == Element::Shape ? qMin(least, qMax(least, h)) : h, h);
    m_deck->drag(key, [&](Slide &s) {
        Element *e = findElement(s.elements, id);
        const QPointF fixed(mods & Qt::AltModifier || !hx ? b.center().x() : hx > 0 ? b.left() : b.right(), mods & Qt::AltModifier || !hy ? b.center().y() : hy > 0 ? b.top() : b.bottom());
        const double fx = (fixed.x() - b.left()) / qMax(1e-9, b.width()), fy = (fixed.y() - b.top()) / qMax(1e-9, b.height());
        QRectF n(fixed.x() - fx * w, fixed.y() - fy * h, w, h);
        const QPointF was = base.turn().map(fixed);
        e->box = b;
        if (e->kind == Element::Grid && e->table) {
            for (float &c : e->table->cols)
                c = float(c * w / qMax(1e-9, b.width()));
        }
        refit(*e, n);
        e->box.translate(was - e->turn().map(fixed));
        for (Element &part : e->parts)
            refit(part, part.box.translated(e->box.topLeft() - n.topLeft()));
        if (e->isText && hx) {                  // now it has a width of its own
            e->words.set |= Words::Wrap;
            e->words.wrap = true;
        }
        m_deck->fitText(s, id);
        m_hint = number(e->box.width()) + QStringLiteral(" × ") + number(e->box.height());
    });
}

void DeckCanvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (!m_deck)
        return;
    const Act act = m_act;
    m_act = None;
    m_guides.clear();
    m_hint.clear();
    const QPointF p = toSlide(e->position().x(), e->position().y());
    if (act == Press) {
        // A click, not a drag. On something chosen already it goes into its text.
        const Element *k = m_deck->find(m_hit);
        if (k && !k->locked) {
            const bool empty = k->isHolder() && k->words.empty() && k->kind == Element::Shape;
            if (empty && k->role == QLatin1String("pic")) {
                emit pictureWanted(k->id);
            } else if (k->kind == Element::Grid && m_was) {
                int r, c;
                if (cellAt(*k, p, &r, &c)) {
                    m_deck->write(k->id, r, c);
                    m_deck->setCaret(textAt(p), false);
                }
            } else if (k->kind == Element::Shape && !k->isLine() && (empty || (m_was && (k->hasText() || k->isText)))) {
                m_deck->write(k->id);
                m_deck->setCaret(textAt(p), false);
            } else if (m_was && m_deck->selection().size() > 1) {
                m_deck->select({k->id});
            }
        }
    } else if (act == Draw) {
        const QString tool = m_tool;
        setTool({});
        const QPointF a = m_from, b = toSlide(m_to.x(), m_to.y());
        QRectF r = QRectF(a, b).normalized();
        const bool small = (m_to - m_fromItem).manhattanLength() < 6;
        Element k;
        if (tool == QLatin1String("text")) {
            k.isText = true;
            k.name = QStringLiteral("Text");
            k.words.set = Words::FitS | Words::Wrap;
            k.words.fit = Words::Grow;
            k.words.wrap = !small;
            k.words.paras << Para();
            k.box = small ? QRectF(a - QPointF(7, 16), QSizeF(20, 32)) : r;
            m_deck->put(k, true);
        } else {
            const bool lined = tool == QLatin1String("line") || tool == QLatin1String("arrow");
            k.geom = lined ? QStringLiteral("line") : tool;
            k.name = QStringLiteral("Shape");
            m_deck->dress(k);
            if (small)
                r = lined ? QRectF(a, QSizeF(180, 0)) : QRectF(a - QPointF(70, 50), QSizeF(140, 100));
            k.box = r;
            if (lined && !small) {
                k.flipH = b.x() < a.x();
                k.flipV = b.y() < a.y();
            }
            if (tool == QLatin1String("arrow"))
                k.line.tail = Line::Triangle;
            m_deck->put(k);
        }
    } else if (act == Pen) {
        m_deck->putStroke(m_points);
        m_points.clear();                       // the pen stays in the hand
        m_deck->select({});
    } else if (act == Pan) {
        setCursor(m_tool.isEmpty() ? Qt::ArrowCursor : Qt::CrossCursor);
    }
    m_deck->rest();
    m_over = true;
    polish();
}

void DeckCanvas::mouseUngrabEvent()
{
    m_act = None;
    m_guides.clear();
    m_over = true;
    polish();
}

void DeckCanvas::hoverMoveEvent(QHoverEvent *e)
{
    if (!m_deck || !m_deck->count() || !m_tool.isEmpty())
        return;
    const QPointF at = e->position(), p = toSlide(at.x(), at.y());
    Qt::CursorShape c = Qt::ArrowCursor;
    bool on = false;
    for (const Handle &h : handles())
        if ((h.at - at).manhattanLength() < 9) {
            on = true;
            double a = 0;
            if (m_deck->selection().size() == 1)
                a = m_deck->find(m_deck->selection()[0]) ? m_deck->find(m_deck->selection()[0])->angle : 0;
            const int way = int(std::floor((qRadiansToDegrees(std::atan2(h.y, h.x)) + a + 360 + 22.5) / 45)) % 4;
            static const Qt::CursorShape turned[] = {Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor, Qt::SizeBDiagCursor};
            c = h.act == Turn ? Qt::PointingHandCursor : h.act == Knob || h.act == End ? Qt::CrossCursor : turned[way];
        }
    if (!on) {
        Act b;
        int which;
        const int id = hit(p, false);
        if (borderAt(p, &b, &which)) c = b == Column ? Qt::SplitHCursor : Qt::SplitVCursor;
        else if (id) {
            const Element *k = m_deck->find(id);
            const bool chosen = m_deck->selection().contains(id);
            const bool text = m_deck->spot().id == id || (k->isHolder() && k->kind == Element::Shape && k->words.empty() && k->role != QLatin1String("pic"));
            c = text ? Qt::IBeamCursor : k->locked ? Qt::ArrowCursor : chosen ? Qt::SizeAllCursor : Qt::PointingHandCursor;
        }
    }
    if (cursor().shape() != c)
        setCursor(c);
}

void DeckCanvas::wheelEvent(QWheelEvent *e)
{
    const QPointF d = e->pixelDelta().isNull() ? QPointF(e->angleDelta()) / 120 * 60 : QPointF(e->pixelDelta());
    if (e->modifiers() & Qt::ControlModifier) {
        const QPointF at = e->position(), was = toSlide(at.x(), at.y());
        setZoom(qBound(.1, shownZoom() * std::pow(1.0018, d.y() * 2), 8.));
        m_pan += at - fromSlide(was);
    } else {
        // Nothing to see further away: the wheel turns the slides.
        const QRectF r = slideRect(), room = m_room.isEmpty() ? boundingRect() : m_room;
        if (m_zoom <= 0 || (r.height() <= room.height() + 1 && r.width() <= room.width() + 1)) {
            e->ignore();
            return;
        }
        m_pan += e->modifiers() & Qt::ShiftModifier ? QPointF(d.y(), d.x()) : d;
    }
    place();
    slideDirty();
    emit viewChanged();
    e->accept();
}

// ── the keyboard ───────────────────────────────────────────────────────────

/** The caret has to be where it can be seen. */
void DeckCanvas::see()
{
    if (m_zoom <= 0)
        return;
    const QRectF c = inputMethodQuery(Qt::ImCursorRectangle).toRectF(), room = (m_room.isEmpty() ? boundingRect() : m_room).adjusted(20, 20, -20, -20);
    if (c.isNull() || room.contains(c.center()))
        return;
    if (c.top() < room.top()) m_pan.ry() += room.top() - c.top();
    if (c.bottom() > room.bottom()) m_pan.ry() -= c.bottom() - room.bottom();
    if (c.left() < room.left()) m_pan.rx() += room.left() - c.left();
    if (c.right() > room.right()) m_pan.rx() -= c.right() - room.right();
    place();
    slideDirty();
    emit viewChanged();
}

void DeckCanvas::keyPressEvent(QKeyEvent *e)
{
    if (!m_deck || !m_deck->count())
        return;
    const bool shift = e->modifiers() & Qt::ShiftModifier, ctrl = e->modifiers() & Qt::ControlModifier, alt = e->modifiers() & Qt::AltModifier;
    Deck &d = *m_deck;
    e->accept();
    if (ctrl && !alt) {
        const QVariantMap s = d.sel();
        const auto flip = [&](const char *what) { d.set(QLatin1String(what), !s.value(QLatin1String(what)).toBool()); };
        switch (e->key()) {
        case Qt::Key_A: d.selectAll(); return;
        case Qt::Key_C: case Qt::Key_Insert: d.copy(); return;
        case Qt::Key_X: d.cut(); return;
        case Qt::Key_V: d.paste(); see(); return;
        case Qt::Key_Z: shift ? d.redo() : d.undo(); return;
        case Qt::Key_Y: d.redo(); return;
        case Qt::Key_D: d.selection().isEmpty() ? d.duplicateSlides() : d.duplicate(); return;
        case Qt::Key_G: shift ? d.ungroup() : d.group(); return;
        case Qt::Key_B: flip("bold"); return;
        case Qt::Key_I: flip("italic"); return;
        case Qt::Key_U: flip("under"); return;
        case Qt::Key_L: if (shift) { d.lock(!s.value(QStringLiteral("locked")).toBool()); return; } d.set(QStringLiteral("align"), 0); return;
        case Qt::Key_E: d.set(QStringLiteral("align"), 1); return;
        case Qt::Key_R: d.set(QStringLiteral("align"), 2); return;
        case Qt::Key_J: d.set(QStringLiteral("align"), 3); return;
        case Qt::Key_BracketRight: d.order(shift ? 2 : 1); return;
        case Qt::Key_BracketLeft: d.order(shift ? -2 : -1); return;
        case Qt::Key_BraceRight: d.order(2); return;
        case Qt::Key_BraceLeft: d.order(-2); return;
        case Qt::Key_Greater: d.set(QStringLiteral("bigger"), 1); return;
        case Qt::Key_Less: d.set(QStringLiteral("smaller"), 1); return;
        case Qt::Key_Period: if (shift) { d.set(QStringLiteral("bigger"), 1); return; } break;
        case Qt::Key_Comma: if (shift) { d.set(QStringLiteral("smaller"), 1); return; } break;
        default: break;
        }
    }
    if (d.writing()) {
        const LaidP l = d.laid();
        const int now = d.caret();
        const auto to = [&](int at) { d.setCaret(at, shift); see(); };
        const bool sideways = e->key() == Qt::Key_Up || e->key() == Qt::Key_Down;
        if (!sideways)
            m_keepX = -1;
        switch (e->key()) {
        case Qt::Key_Escape: { const int id = d.spot().id; d.stop(); if (d.find(id)) d.select({id}); return; }
        case Qt::Key_Return: case Qt::Key_Enter:
            if (ctrl) { d.stop(); return; }
            d.newline(shift);
            see();
            return;
        case Qt::Key_Backspace: d.erase(true, ctrl); see(); return;
        case Qt::Key_Delete: d.erase(false, ctrl); see(); return;
        case Qt::Key_Tab: case Qt::Key_Backtab: {
            const bool back = shift || e->key() == Qt::Key_Backtab;
            const Element *k = d.find(d.spot().id);
            if (k && k->kind == Element::Grid) {
                const int C = k->table->cols.size(), n = C * k->table->rows.size();
                int i = d.spot().r * C + d.spot().c;
                do i += back ? -1 : 1; while (i >= 0 && i < n && std::as_const(k->table->cells)[i].covered);
                if (i >= n) {                   // past the last one there is another row
                    const int id = k->id, r = i / C;
                    d.table(QStringLiteral("rowBelow"));
                    d.write(id, r, 0);
                } else if (i >= 0) {
                    d.write(k->id, i / C, i % C);
                    d.selectAll();
                }
                return;
            }
            int p, o;
            d.words()->find(now, &p, &o);
            if (back || !o || d.caret() != d.anchor()) d.indent(back ? -1 : 1);
            else d.type(QStringLiteral("\t"));
            return;
        }
        case Qt::Key_Left: case Qt::Key_Right: {
            const bool back = e->key() == Qt::Key_Left;
            if (!shift && d.caret() != d.anchor()) { to(back ? qMin(d.caret(), d.anchor()) : qMax(d.caret(), d.anchor())); return; }
            if (l) to(l->next(now, back, ctrl));
            return;
        }
        case Qt::Key_Up: case Qt::Key_Down: {
            if (!l)
                return;
            if (m_keepX < 0) m_keepX = l->caret(now).x();
            const int at = l->beside(now, e->key() == Qt::Key_Up ? -1 : 1, m_keepX);
            to(at < 0 ? (e->key() == Qt::Key_Up ? 0 : d.words()->size()) : at);
            return;
        }
        case Qt::Key_Home: if (l) to(ctrl ? 0 : l->rowStart(l->rowOf(now))); return;
        case Qt::Key_End: if (l) to(ctrl ? d.words()->size() : l->rowEnd(l->rowOf(now))); return;
        default: break;
        }
        if (!ctrl && !e->text().isEmpty() && e->text().at(0).isPrint()) {
            d.type(e->text());
            see();
            return;
        }
        e->ignore();
        return;
    }
    const double step = ctrl ? .25 : shift ? 10 : 1;
    const bool any = !d.selection().isEmpty();
    switch (e->key()) {
    case Qt::Key_Escape:
        if (!m_tool.isEmpty()) setTool({});
        else if (m_cropping) setCropping(false);
        else if (any) d.select({});
        else e->ignore();
        return;
    case Qt::Key_Left: any ? d.nudge(-step, 0) : d.setCurrent(d.current() - 1); return;
    case Qt::Key_Right: any ? d.nudge(step, 0) : d.setCurrent(d.current() + 1); return;
    case Qt::Key_Up: any ? d.nudge(0, -step) : d.setCurrent(d.current() - 1); return;
    case Qt::Key_Down: any ? d.nudge(0, step) : d.setCurrent(d.current() + 1); return;
    case Qt::Key_PageUp: d.setCurrent(d.current() - 1); return;
    case Qt::Key_PageDown: d.setCurrent(d.current() + 1); return;
    case Qt::Key_Home: if (!any) d.setCurrent(0); return;
    case Qt::Key_End: if (!any) d.setCurrent(d.count() - 1); return;
    case Qt::Key_Delete: case Qt::Key_Backspace:    // a slide is only deleted where the slides are
        if (any)
            d.removeSelected();
        return;
    case Qt::Key_Tab: case Qt::Key_Backtab: {
        const auto &all = d.slide().elements;
        if (all.isEmpty())
            return;
        int i = 0;
        const bool back = e->key() == Qt::Key_Backtab;
        for (int k = 0; k < all.size(); ++k)
            if (any && all[k].id == d.selection()[0])
                i = (k + (back ? all.size() - 1 : 1)) % all.size();
        d.select({all[i].id});
        return;
    }
    case Qt::Key_Return: case Qt::Key_Enter:
        if (m_cropping) { setCropping(false); return; }
        if (d.selection().size() == 1) {
            const Element *k = d.find(d.selection()[0]);
            if (k && k->kind == Element::Picture) setCropping(true);
            else if (k && k->kind == Element::Graph) emit chartWanted();
            else if (k && k->kind == Element::Grid) d.write(k->id, 0, 0);
            else if (k && !k->isLine()) { d.write(k->id); d.selectAll(); }
            return;
        }
        break;
    default: break;
    }
    // Letters go into what is chosen, in place of what is there.
    if (!ctrl && !alt && !e->text().isEmpty() && e->text().at(0).isPrint() && d.selection().size() == 1) {
        const Element *k = d.find(d.selection()[0]);
        if (k && k->kind == Element::Shape && !k->isLine() && !k->locked) {
            d.write(k->id);
            d.selectAll();
            d.type(e->text());
            return;
        }
    }
    e->ignore();
}

void DeckCanvas::inputMethodEvent(QInputMethodEvent *e)
{
    if (!m_deck || !m_deck->writing()) {
        e->ignore();
        return;
    }
    m_preedit = e->preeditString();
    if (!e->commitString().isEmpty())
        m_deck->type(e->commitString());
    m_over = true;
    polish();
    e->accept();
}

QVariant DeckCanvas::inputMethodQuery(Qt::InputMethodQuery q) const
{
    switch (q) {
    case Qt::ImEnabled: return m_deck && m_deck->writing();
    case Qt::ImCursorRectangle: {
        const LaidP l = m_deck ? m_deck->laid() : nullptr;
        if (!l)
            return QRectF();
        QTransform outer;
        const Element *e = m_deck->find(m_deck->spot().id, &outer);
        Element k = *e;
        k.box = m_deck->scene().place(*e);
        const QPointF cell = e->kind == Element::Grid ? spread(m_deck->scene(), *e, true).cell(*e->table, m_deck->spot().r, m_deck->spot().c).topLeft() : QPointF();
        const QRectF r = (l->place * QTransform::fromTranslate(k.box.x() + cell.x(), k.box.y() + cell.y()) * k.turn() * outer).mapRect(l->caret(m_deck->caret()));
        return QRectF(fromSlide(r.topLeft()), r.size() * m_scale);
    }
    case Qt::ImSurroundingText: return m_deck && m_deck->words() ? m_deck->words()->plain() : QString();
    case Qt::ImCursorPosition: return m_deck ? m_deck->caret() : 0;
    case Qt::ImAnchorPosition: return m_deck ? m_deck->anchor() : 0;
    case Qt::ImCurrentSelection: return m_deck ? m_deck->marked() : QString();
    default: return QQuickItem::inputMethodQuery(q);
    }
}
