#include "WorkArea.h"

#include <QGuiApplication>
#include <QScreen>
#include <QWindow>
#include <QtGui/qguiapplication_platform.h>
#include <QtGui/qscreen_platform.h>
#include <QtMath>

#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>
// One request has an argument by this name, which C++ keeps for itself.
#define namespace name_space
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace

/* The generated code refers to xdg-shell's popup for a request that is never
   made here. Naming it is enough to link; the rest of xdg-shell is not needed. */
extern "C" const wl_interface xdg_popup_interface = { "xdg_popup", 1, 0, nullptr, 0, nullptr };

WorkArea::WorkArea(QObject *parent) : QObject(parent) {}

WorkArea::~WorkArea()
{
    destroySurface();
    if (m_pixel)
        wl_buffer_destroy(m_pixel);
    if (m_shell)
        zwlr_layer_shell_v1_destroy(m_shell);
    if (m_shm)
        wl_shm_destroy(m_shm);
    if (m_compositor)
        wl_compositor_destroy(m_compositor);
    if (m_registry)
        wl_registry_destroy(m_registry);
    if (m_queue)
        wl_event_queue_destroy(m_queue);
}

wl_output *WorkArea::outputOf(QScreen *screen)
{
    auto *native = screen ? screen->nativeInterface<QNativeInterface::QWaylandScreen>() : nullptr;
    return native ? native->output() : nullptr;
}

bool WorkArea::connectOnce()
{
    if (m_tried)
        return m_shell && m_compositor && m_pixel;
    m_tried = true;

    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    m_display = wayland ? wayland->display() : nullptr;
    if (!m_display)
        return false;   // offscreen for a capture, or under X

    // A private queue, for the reasons given in ToplevelManager.
    m_queue = wl_display_create_queue(m_display);
    auto *wrapped = static_cast<wl_display *>(wl_proxy_create_wrapper(m_display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapped), m_queue);
    m_registry = wl_display_get_registry(wrapped);
    wl_proxy_wrapper_destroy(wrapped);

    static const wl_registry_listener listener = { onGlobal, onGlobalRemove };
    wl_registry_add_listener(m_registry, &listener, this);
    wl_display_roundtrip_queue(m_display, m_queue);

    if (m_shm) {
        // One pixel, all zeroes, which in this format is transparent.
        const int fd = memfd_create("symbiote-work-area", MFD_CLOEXEC);
        if (fd >= 0 && ftruncate(fd, 4) == 0) {
            wl_shm_pool *pool = wl_shm_create_pool(m_shm, fd, 4);
            m_pixel = wl_shm_pool_create_buffer(pool, 0, 1, 1, 4, WL_SHM_FORMAT_ARGB8888);
            wl_shm_pool_destroy(pool);
        }
        if (fd >= 0)
            close(fd);
    }

    const bool ok = m_shell && m_compositor && m_pixel;
    if (!ok)
        qWarning("work area: no layer shell, so maximised windows will cover the taskbar");
    return ok;
}

bool WorkArea::createSurface(wl_output *output)
{
    m_surface = wl_compositor_create_surface(m_compositor);
    // Nothing to click on.
    wl_region *none = wl_compositor_create_region(m_compositor);
    wl_surface_set_input_region(m_surface, none);
    wl_region_destroy(none);

    // With no output the compositor picks one, which is right with one monitor.
    m_layer = zwlr_layer_shell_v1_get_layer_surface(
        m_shell, m_surface, output, ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "symbiote-work-area");
    static const zwlr_layer_surface_v1_listener listener = { onConfigure, onClosed };
    zwlr_layer_surface_v1_add_listener(m_layer, &listener, this);
    zwlr_layer_surface_v1_set_size(m_layer, 1, 1);
    m_output = output;
    m_configured = m_closed = false;
    return m_surface && m_layer;
}

void WorkArea::destroySurface()
{
    if (m_layer)
        zwlr_layer_surface_v1_destroy(m_layer);
    if (m_surface)
        wl_surface_destroy(m_surface);
    m_layer = nullptr;
    m_surface = nullptr;
    m_output = nullptr;
}

void WorkArea::reserve(QWindow *window, const QString &edge, qreal thickness)
{
    if (!window || !connectOnce())
        return;

    // Whether our monitor was unplugged since the last time.
    wl_display_dispatch_queue_pending(m_display, m_queue);

    wl_output *output = outputOf(window->screen());
    if (m_layer && (m_closed || output != m_output))
        destroySurface();
    if (!m_layer && !createSurface(output))
        return;

    /* The session scales Qt with QT_SCALE_FACTOR, which the compositor knows
       nothing about: one of our pixels is that many of its own. */
    bool ok = false;
    const qreal factor = qEnvironmentVariable("QT_SCALE_FACTOR").toDouble(&ok);
    const int px = qCeil(thickness * (ok && factor > 0 ? factor : 1.0));

    const uint32_t anchor = edge == QLatin1String("left")  ? ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT
                          : edge == QLatin1String("right") ? ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT
                          : edge == QLatin1String("top")   ? ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP
                                                           : ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM;
    zwlr_layer_surface_v1_set_anchor(m_layer, anchor);
    zwlr_layer_surface_v1_set_exclusive_zone(m_layer, px);
    wl_surface_commit(m_surface);

    if (!m_configured) {
        // The first commit asks for a size, and only the reply may be drawn on.
        wl_display_roundtrip_queue(m_display, m_queue);
        if (!m_configured || m_closed)
            return;
        wl_surface_attach(m_surface, m_pixel, 0, 0);
        wl_surface_damage(m_surface, 0, 0, 1, 1);
        wl_surface_commit(m_surface);
    }
    wl_display_flush(m_display);
}

void WorkArea::catchInside(QWindow *window, const QRectF &area)
{
    if (window)
        window->setMask(area.isEmpty() ? QRegion() : QRegion(area.toAlignedRect()));
}

void WorkArea::onGlobal(void *data, wl_registry *registry, uint32_t name,
                        const char *iface, uint32_t version)
{
    auto *self = static_cast<WorkArea *>(data);
    // Never above what the generated code understands; see ToplevelManager.
    if (qstrcmp(iface, wl_compositor_interface.name) == 0)
        self->m_compositor = static_cast<wl_compositor *>(
            wl_registry_bind(registry, name, &wl_compositor_interface, 1));
    else if (qstrcmp(iface, wl_shm_interface.name) == 0)
        self->m_shm = static_cast<wl_shm *>(
            wl_registry_bind(registry, name, &wl_shm_interface, 1));
    else if (qstrcmp(iface, zwlr_layer_shell_v1_interface.name) == 0)
        self->m_shell = static_cast<zwlr_layer_shell_v1 *>(
            wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface,
                             qMin<uint32_t>(version, 3)));
}

void WorkArea::onGlobalRemove(void *, wl_registry *, uint32_t) {}

void WorkArea::onConfigure(void *data, zwlr_layer_surface_v1 *layer, uint32_t serial,
                           uint32_t, uint32_t)
{
    static_cast<WorkArea *>(data)->m_configured = true;
    zwlr_layer_surface_v1_ack_configure(layer, serial);
}

void WorkArea::onClosed(void *data, zwlr_layer_surface_v1 *)
{
    static_cast<WorkArea *>(data)->m_closed = true;
}
