#include "Above.h"

#include "PixelIcons.h"

#include <QAbstractEventDispatcher>
#include <QGuiApplication>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QtGui/qguiapplication_platform.h>

#include <linux/input-event-codes.h>
#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>
#define namespace name_space
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace

static constexpr int WIDE = 320, SHOT = 228, EDGE = 10, GAP = 8, STEP = 250;

struct AboveEvents
{
    static void global(void *data, wl_registry *r, uint32_t name, const char *iface, uint32_t version)
    {
        auto *s = static_cast<Above *>(data);
        if (!qstrcmp(iface, wl_compositor_interface.name))
            s->m_compositor = static_cast<wl_compositor *>(wl_registry_bind(r, name, &wl_compositor_interface, qMin<uint32_t>(version, 4)));
        else if (!qstrcmp(iface, wl_shm_interface.name))
            s->m_shm = static_cast<wl_shm *>(wl_registry_bind(r, name, &wl_shm_interface, 1));
        else if (!qstrcmp(iface, wl_seat_interface.name) && !s->m_seat)
            s->m_seat = static_cast<wl_seat *>(wl_registry_bind(r, name, &wl_seat_interface, 1));
        else if (!qstrcmp(iface, zwlr_layer_shell_v1_interface.name))
            s->m_shell = static_cast<zwlr_layer_shell_v1 *>(wl_registry_bind(r, name, &zwlr_layer_shell_v1_interface, qMin<uint32_t>(version, 3)));
    }
    static void globalRemove(void *, wl_registry *, uint32_t) {}
    static void capabilities(void *data, wl_seat *seat, uint32_t caps)
    {
        auto *s = static_cast<Above *>(data);
        if ((caps & WL_SEAT_CAPABILITY_POINTER) && !s->m_pointer) {
            s->m_pointer = wl_seat_get_pointer(seat);
            static const wl_pointer_listener listener = { enter, leave, motion, button, axis, nullptr, nullptr, nullptr, nullptr,
#ifdef WL_POINTER_AXIS_VALUE120_SINCE_VERSION
                nullptr,
#endif
#ifdef WL_POINTER_AXIS_RELATIVE_DIRECTION_SINCE_VERSION
                nullptr,
#endif
            };
            wl_pointer_add_listener(s->m_pointer, &listener, s);
        } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && s->m_pointer) {
            wl_pointer_destroy(s->m_pointer);
            s->m_pointer = nullptr;
        }
    }
    static void seatName(void *, wl_seat *, const char *) {}
    // Every surface of this program is told of here, Qt's too.
    static void enter(void *data, wl_pointer *, uint32_t, wl_surface *surface, wl_fixed_t x, wl_fixed_t y)
    {
        auto *s = static_cast<Above *>(data);
        s->m_over = s->m_surface && surface == s->m_surface;
        if (s->m_over)
            motion(data, nullptr, 0, x, y);
    }
    static void leave(void *data, wl_pointer *, uint32_t, wl_surface *)
    {
        auto *s = static_cast<Above *>(data);
        if (!s->m_over)
            return;
        s->m_over = false;
        s->m_at = {-1, -1};
        s->refresh();
    }
    static void motion(void *data, wl_pointer *, uint32_t, wl_fixed_t x, wl_fixed_t y)
    {
        auto *s = static_cast<Above *>(data);
        if (!s->m_over)
            return;
        s->m_at = {wl_fixed_to_double(x), wl_fixed_to_double(y)};
        if (s->light())
            s->refresh();
    }
    static void button(void *data, wl_pointer *, uint32_t, uint32_t, uint32_t which, uint32_t state)
    {
        auto *s = static_cast<Above *>(data);
        if (s->m_over && which == BTN_LEFT && state == WL_POINTER_BUTTON_STATE_RELEASED)
            QMetaObject::invokeMethod(s, [s] { s->press(); }, Qt::QueuedConnection);
    }
    static void axis(void *, wl_pointer *, uint32_t, uint32_t, wl_fixed_t) {}
    static void configure(void *data, zwlr_layer_surface_v1 *layer, uint32_t serial, uint32_t, uint32_t)
    {
        auto *s = static_cast<Above *>(data);
        zwlr_layer_surface_v1_ack_configure(layer, serial);
        s->m_ready = true;
        s->draw();
    }
    static void closed(void *data, zwlr_layer_surface_v1 *)
    {
        auto *s = static_cast<Above *>(data);
        QMetaObject::invokeMethod(s, [s] { s->m_cards.clear(); s->drop(); }, Qt::QueuedConnection);
    }
};

Above::Above(QObject *parent) : QObject(parent)
{
    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    m_display = wayland ? wayland->display() : nullptr;
    if (!m_display)
        return;
    m_queue = wl_display_create_queue(m_display);
    auto *wrapped = static_cast<wl_display *>(wl_proxy_create_wrapper(m_display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapped), m_queue);
    m_registry = wl_display_get_registry(wrapped);
    wl_proxy_wrapper_destroy(wrapped);
    static const wl_registry_listener listener = { AboveEvents::global, AboveEvents::globalRemove };
    wl_registry_add_listener(m_registry, &listener, this);
    wl_display_roundtrip_queue(m_display, m_queue);
    if (m_seat) {
        static const wl_seat_listener seat = { AboveEvents::capabilities, AboveEvents::seatName };
        wl_seat_add_listener(m_seat, &seat, this);
        wl_display_roundtrip_queue(m_display, m_queue);
    }
    connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::awake, this, &Above::pump);
    m_clock.setInterval(STEP);
    connect(&m_clock, &QTimer::timeout, this, &Above::tick);
}

Above::~Above()
{
    drop();
    if (m_pointer) wl_pointer_destroy(m_pointer);
    if (m_seat) wl_seat_destroy(m_seat);
    if (m_shell) zwlr_layer_shell_v1_destroy(m_shell);
    if (m_shm) wl_shm_destroy(m_shm);
    if (m_compositor) wl_compositor_destroy(m_compositor);
    if (m_registry) wl_registry_destroy(m_registry);
    if (m_queue) wl_event_queue_destroy(m_queue);
}

void Above::pump()
{
    if (wl_display_dispatch_queue_pending(m_display, m_queue) > 0)
        wl_display_flush(m_display);
}

void Above::message(const QString &text, bool error)
{
    if (text.trimmed().isEmpty())
        return;
    Card c;
    c.text = text.simplified();
    c.error = error;
    c.left = error ? 9000 : 5000;
    push(c);
}

void Above::picture(const QString &path)
{
    QImageReader r(path);
    const QSize whole = r.size();
    if (!whole.isValid())
        return message(QStringLiteral("The picture could not be read back"), true);
    const int dots = (SHOT - 2 * EDGE) * 2;
    r.setScaledSize(whole.scaled(dots, dots, Qt::KeepAspectRatio).expandedTo(QSize(40, 40)));
    Card c;
    c.thumb = r.read();
    c.path = path;
    c.left = 8000;
    m_cards.removeIf([](const Card &o) { return !o.path.isEmpty(); });
    push(c);
}

void Above::ask(const QString &id, const QString &text, const QStringList &words)
{
    m_cards.removeIf([&id](const Card &c) { return c.id == id; });
    Card c;
    c.id = id;
    c.text = text.simplified();
    c.words = words;
    c.since.start();
    push(c);
}

void Above::withdraw(const QString &id)
{
    if (m_cards.removeIf([&id](const Card &c) { return c.id == id; }))
        refresh();
}

void Above::push(Card c)
{
    if (!available())
        return;
    m_cards << std::move(c);
    for (int i = 0; m_cards.size() > 4 && i < m_cards.size();)
        m_cards[i].id.isEmpty() ? m_cards.removeAt(i) : void(++i);
    m_clock.start();
    refresh();
}

void Above::tick()
{
    if (m_over)
        return;                     // nothing goes away from under the pointer
    const auto before = m_cards.size();
    for (Card &c : m_cards)
        c.left -= STEP;
    m_cards.removeIf([](const Card &c) { return c.id.isEmpty() && c.left <= 0; });
    if (m_cards.size() != before)
        refresh();
}

/** Whether what lies under the pointer is another button than before. */
bool Above::light()
{
    QString lit;
    for (const Card &c : std::as_const(m_cards))
        for (const auto &p : c.parts)
            if (p.second.contains(m_at))
                lit = p.first + c.path + c.id;
    return std::exchange(m_lit, lit) != lit;
}

void Above::press()
{
    // The cards move up to fill a gap: the second half of a double click is
    // not meant for the one that has just come under the pointer.
    if (m_pressed.isValid() && m_pressed.elapsed() < 400)
        return;
    for (int i = 0; i < m_cards.size(); ++i) {
        const Card c = m_cards[i];
        if (!c.box.contains(m_at))
            continue;
        QString what = c.path.isEmpty() ? QString() : QStringLiteral("edit");
        for (const auto &p : c.parts)
            if (p.second.contains(m_at))
                what = p.first;
        if (!c.id.isEmpty() && what.isEmpty())
            return;                 // it wants an answer, and that was none
        // One question may come right where another was, and a second press meant
        // for that one would answer this one unread.
        if (!c.id.isEmpty() && c.since.elapsed() < 800)
            return;
        m_cards.removeAt(i);
        m_pressed.start();
        refresh();
        if (!c.id.isEmpty())
            emit answered(c.id, int(c.words.indexOf(what)));
        else if (!what.isEmpty() && what != QLatin1String("close"))
            emit wanted(what, c.path);
        return;
    }
}

static QFont face(const QString &family, qreal px, int weight = QFont::Normal)
{
    QFont f(family);
    f.setPixelSize(int(px));
    f.setWeight(QFont::Weight(weight));
    return f;
}

QSize Above::layout()
{
    qreal y = 12;                   // room for the shadow
    int wide = 0;
    for (const Card &c : std::as_const(m_cards))
        wide = qMax(wide, c.path.isEmpty() ? WIDE : SHOT);
    for (Card &c : m_cards) {
        c.parts.clear();
        qreal w, h;
        if (c.path.isEmpty()) {
            const QFontMetricsF m(face(m_family, 12));
            const QRectF t = m.boundingRect(QRectF(0, 0, WIDE - 32, 54), Qt::TextWordWrap, c.text);
            w = qMin<qreal>(WIDE, t.width() + 34);
            h = qMin<qreal>(54, t.height()) + 20;
            if (!c.words.isEmpty()) {
                w = WIDE;
                h += 36;
            }
        } else {
            w = SHOT;
            h = EDGE + qreal(SHOT - 2 * EDGE) * c.thumb.height() / qMax(1, c.thumb.width());
            h = qMin<qreal>(h, 190) + 38;
        }
        c.box = QRectF(wide - w + 12, y, w, h);
        qreal right = c.box.right() - 10;
        for (int i = int(c.words.size()) - 1; i >= 0; --i) {
            const qreal wide_ = QFontMetricsF(face(m_family, 11, QFont::Medium)).horizontalAdvance(c.words[i]) + 26;
            c.parts << qMakePair(c.words[i], QRectF(right - wide_, c.box.bottom() - 36, wide_, 26));
            right -= wide_ + 6;
        }
        if (!c.path.isEmpty()) {
            const char *const all[] = {"edit", "show", "send", "delete", "close"};
            for (int i = 0; i < 5; ++i)
                c.parts << qMakePair(QString::fromLatin1(all[i]),
                    QRectF(c.box.x() + EDGE + i * (SHOT - 2 * EDGE) / 5.0, c.box.bottom() - 33, (SHOT - 2 * EDGE) / 5.0, 28));
        }
        y += h + GAP;
    }
    return m_cards.isEmpty() ? QSize() : QSize(wide + 24, int(y) + 12);
}

void Above::refresh()
{
    if (!available())
        return;
    const QSize size = layout();
    if (size.isEmpty()) {
        m_clock.stop();
        drop();
        return;
    }
    if (!m_surface) {
        m_surface = wl_compositor_create_surface(m_compositor);
        m_layer = zwlr_layer_shell_v1_get_layer_surface(m_shell, m_surface, nullptr, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "symbiote-messages");
        static const zwlr_layer_surface_v1_listener listener = { AboveEvents::configure, AboveEvents::closed };
        zwlr_layer_surface_v1_add_listener(m_layer, &listener, this);
        zwlr_layer_surface_v1_set_anchor(m_layer, ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        m_ready = false;
        m_size = {};
    }
    if (size != m_size) {
        // It hangs from the corner below, so what is under a pointer that stays
        // still is another place of it now, and nobody tells us.
        if (m_over && m_ready) {
            m_at += QPointF(size.width() - m_size.width(), size.height() - m_size.height());
            light();
        }
        m_size = size;
        zwlr_layer_surface_v1_set_size(m_layer, uint32_t(size.width()), uint32_t(size.height()));
        if (!m_ready)
            wl_surface_commit(m_surface);
    }
    if (m_ready)
        draw();
    wl_display_flush(m_display);
}

void Above::drop()
{
    if (m_layer) zwlr_layer_surface_v1_destroy(m_layer);
    if (m_surface) wl_surface_destroy(m_surface);
    m_layer = nullptr;
    m_surface = nullptr;
    m_over = m_ready = false;
    m_at = {-1, -1};
    m_lit.clear();
    if (m_display) wl_display_flush(m_display);
}

void Above::draw()
{
    if (!m_surface || m_size.isEmpty())
        return;
    const int scale = qMax(1, qCeil(qGuiApp->devicePixelRatio()));
    const int w = m_size.width() * scale, h = m_size.height() * scale, bytes = w * h * 4;
    const int fd = memfd_create("symbiote-messages", MFD_CLOEXEC);
    if (fd < 0)
        return;
    void *map = ftruncate(fd, bytes) == 0 ? mmap(nullptr, size_t(bytes), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (map == MAP_FAILED) {
        close(fd);
        return;
    }
    {
        QImage out(static_cast<uchar *>(map), w, h, w * 4, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        QPainter p(&out);
        p.scale(scale, scale);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        const QColor paper = m_dark ? QColor(10, 10, 10) : Qt::white, ink = m_dark ? Qt::white : Qt::black;
        for (const Card &c : std::as_const(m_cards)) {
            const qreal r = c.path.isEmpty() ? qMin<qreal>(16, c.box.height() / 2) : 16;
            p.setPen(Qt::NoPen);
            for (int i = 6; i > 0; --i) {
                p.setBrush(QColor(0, 0, 0, 5));
                p.drawRoundedRect(c.box.adjusted(-i, -i + 2, i, i + 2), r + i, r + i);
            }
            QColor fill = c.error ? ink : paper;
            fill.setAlphaF(c.error ? 1 : 0.94);
            QColor line = ink;
            line.setAlphaF(0.22);
            p.setBrush(fill);
            p.setPen(QPen(line, 1));
            p.drawRoundedRect(c.box.adjusted(0.5, 0.5, -0.5, -0.5), r, r);
            if (c.path.isEmpty()) {
                p.setPen(c.error ? paper : ink);
                p.setFont(face(m_family, 12));
                p.drawText(c.box.adjusted(17, 9, -15, c.words.isEmpty() ? -9 : -42), Qt::TextWordWrap | Qt::AlignVCenter, c.text);
                for (const auto &part : c.parts) {
                    const bool lit = m_lit == part.first + c.id;
                    p.setPen(QPen(lit ? ink : line, 1));
                    p.setBrush(lit ? QBrush(ink) : QBrush(Qt::NoBrush));
                    p.drawRoundedRect(part.second.adjusted(0.5, 0.5, -0.5, -0.5), 12.5, 12.5);
                    p.setPen(lit ? paper : ink);
                    p.setFont(face(m_family, 11, QFont::Medium));
                    p.drawText(part.second, Qt::AlignCenter, part.first);
                }
                continue;
            }
            const QRectF at(c.box.x() + EDGE, c.box.y() + EDGE, c.box.width() - 2 * EDGE, c.box.height() - EDGE - 38);
            QPainterPath clip;
            clip.addRoundedRect(at, 8, 8);
            p.save();
            p.setClipPath(clip);
            // Of a tall one, the top.
            const qreal high = at.width() * c.thumb.height() / qMax(1, c.thumb.width());
            p.drawImage(QRectF(at.x(), at.y(), at.width(), high), c.thumb);
            p.restore();
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(line, 1));
            p.drawRoundedRect(at, 8, 8);
            static const QHash<QString, QString> glyphs{{"edit", "edit"}, {"show", "files"}, {"send", "drop"}, {"delete", "trash"}, {"close", "close"}};
            PixelProvider pixels;
            for (const auto &part : c.parts) {
                const bool lit = m_lit == part.first + c.path;
                if (lit) {
                    p.setPen(Qt::NoPen);
                    p.setBrush(ink);
                    p.drawRoundedRect(QRectF(part.second.center().x() - 15, part.second.y(), 30, 28), 9, 9);
                }
                const QColor of = lit ? paper : ink;
                const QString id = glyphs[part.first] + QStringLiteral("/%1").arg(
                    quint32(of.red()) << 24 | quint32(of.green()) << 16 | quint32(of.blue()) << 8 | 255, 8, 16, QLatin1Char('0'));
                p.setRenderHint(QPainter::SmoothPixmapTransform, false);
                p.drawImage(QRectF(qRound(part.second.center().x() - 5.5), qRound(part.second.center().y() - 5.5), 11, 11), pixels.requestImage(id, nullptr, {}));
                p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            }
        }
    }
    munmap(map, size_t(bytes));
    wl_shm_pool *pool = wl_shm_create_pool(m_shm, fd, bytes);
    wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4, WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    static const wl_buffer_listener done = { [](void *, wl_buffer *b) { wl_buffer_destroy(b); } };
    wl_buffer_add_listener(buffer, &done, nullptr);
    wl_surface_set_buffer_scale(m_surface, scale);
    wl_surface_attach(m_surface, buffer, 0, 0);
    wl_surface_damage(m_surface, 0, 0, m_size.width(), m_size.height());
    wl_surface_commit(m_surface);
    wl_display_flush(m_display);
}
