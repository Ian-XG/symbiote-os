#include "NightLight.h"

#include <QGuiApplication>
#include <QVector>
#include <QtGui/qguiapplication_platform.h>
#include <QtMath>

#include <sys/mman.h>
#include <unistd.h>

#include <wayland-client.h>
#include "wlr-gamma-control-unstable-v1-client-protocol.h"
// One request has an argument by this name, which C++ keeps for itself.
#define namespace name_space
#include "wlr-layer-shell-unstable-v1-client-protocol.h"
#undef namespace

static const int kFrames = 16;

/** A file the compositor can read, holding `bytes`. */
static int sharedCopy(const void *bytes, size_t size)
{
    const int fd = memfd_create("symbiote-night", MFD_CLOEXEC);
    if (fd < 0)
        return -1;
    const char *p = static_cast<const char *>(bytes);
    size_t left = size;
    while (left) {
        const ssize_t n = write(fd, p, left);
        if (n <= 0) {
            close(fd);
            return -1;
        }
        p += n;
        left -= size_t(n);
    }
    lseek(fd, 0, SEEK_SET);
    return fd;
}

NightLight::NightLight(QObject *parent) : QObject(parent)
{
    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    m_display = wayland ? wayland->display() : nullptr;
    if (!m_display)
        return;   // offscreen for a capture, or under X

    // A private queue, for the reasons given in ToplevelManager.
    m_queue = wl_display_create_queue(m_display);
    auto *wrapped = static_cast<wl_display *>(wl_proxy_create_wrapper(m_display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapped), m_queue);
    m_registry = wl_display_get_registry(wrapped);
    wl_proxy_wrapper_destroy(wrapped);

    static const wl_registry_listener listener = { onGlobal, onGlobalRemove };
    wl_registry_add_listener(m_registry, &listener, this);
    wl_display_roundtrip_queue(m_display, m_queue);

    m_fade.setInterval(33);
    connect(&m_fade, &QTimer::timeout, this, &NightLight::step);
    // Monitors come and go. Often enough to dress a new one before it annoys.
    m_pump.setInterval(1000);
    connect(&m_pump, &QTimer::timeout, this, &NightLight::pump);
    m_pump.start();
}

NightLight::~NightLight()
{
    for (Monitor &m : m_monitors)
        release(m);
    if (m_gamma)
        zwlr_gamma_control_manager_v1_destroy(m_gamma);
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

/* The colour of a black body, by Tanner Helland's fit to the CIE tables. Good
   to a per cent or two between 1000 and 6600 K, which is all that is asked. */
QVector3D NightLight::whiteAt(int kelvin)
{
    if (kelvin >= 6500)
        return {1, 1, 1};
    const double t = qMax(1000, kelvin) / 100.0;
    const double g = 0.39008157876901960784 * qLn(t) - 0.63184144378862745098;
    const double b = t <= 19 ? 0 : 0.54320678911019607843 * qLn(t - 10) - 1.19625408914;
    return QVector3D(1, float(qBound(0.0, g, 1.0)), float(qBound(0.0, b, 1.0)));
}

void NightLight::apply(int kelvin, qreal light, bool blockBlue, bool dark)
{
    QVector3D white = whiteAt(kelvin);
    if (blockBlue)
        white.setZ(0);
    // Never so dark that the control that undoes it cannot be found.
    white *= float(qBound(0.25, light, 1.0));
    if (white == m_to && dark == m_dark)
        return;
    m_dark = dark;
    m_from = m_now;
    m_to = white;
    m_frame = 0;
    // A monitor that was asleep may have said no the last time.
    for (Monitor &m : m_monitors)
        m.refused = false;
    if (m_display)
        m_fade.start();
}

void NightLight::step()
{
    const float t = float(++m_frame) / kFrames;
    m_now = m_frame >= kFrames ? m_to : m_from + (m_to - m_from) * (t * t * (3 - 2 * t));
    if (m_frame >= kFrames)
        m_fade.stop();
    show(m_now);
}

void NightLight::pump()
{
    wl_display_dispatch_queue_pending(m_display, m_queue);
    m_monitors.remove_if([this](Monitor &m) {
        if (m.gone)
            release(m);
        return m.gone;
    });
    if (m_fade.isActive() || plain(m_now))
        return;
    for (Monitor &m : m_monitors)
        if (m.closed || (!m.control && !m.layer))
            show(m, m_now);
    wl_display_flush(m_display);
}

bool NightLight::plain(const QVector3D &white)
{
    return white.x() > 0.999f && white.y() > 0.999f && white.z() > 0.999f;
}

bool NightLight::tinted() const
{
    for (const Monitor &m : m_monitors)
        if (m.refused)
            return true;
    return false;
}

void NightLight::show(const QVector3D &white)
{
    for (Monitor &m : m_monitors)
        show(m, white);
    wl_display_flush(m_display);
    if (tinted() != m_wasTinted) {
        m_wasTinted = !m_wasTinted;
        emit changed();
    }
}

void NightLight::show(Monitor &m, const QVector3D &white)
{
    if (m.gone)
        return;
    if (plain(white)) {
        // Giving the table back is what restores the one that was there.
        if (m.control)
            zwlr_gamma_control_v1_destroy(m.control);
        m.control = nullptr;
        m.steps = 0;
        lift(m);
        return;
    }
    if (setTable(m, white))
        return;
    lay(m, white);
}

bool NightLight::setTable(Monitor &m, const QVector3D &white)
{
    if (!m_gamma || m.refused) {
        m.refused = true;
        return false;
    }
    if (!m.control) {
        m.control = zwlr_gamma_control_manager_v1_get_gamma_control(m_gamma, m.output);
        static const zwlr_gamma_control_v1_listener listener = { onSize, onFailed };
        zwlr_gamma_control_v1_add_listener(m.control, &listener, &m);
        wl_display_roundtrip_queue(m_display, m_queue);
    }
    if (m.refused || m.steps < 2)
        return false;

    const quint32 n = m.steps;
    QVector<quint16> table(int(n) * 3);
    for (quint32 i = 0; i < n; ++i) {
        const double in = 65535.0 * i / (n - 1);
        table[int(i)] = quint16(in * white.x());
        table[int(n + i)] = quint16(in * white.y());
        table[int(2 * n + i)] = quint16(in * white.z());
    }
    const int fd = sharedCopy(table.constData(), size_t(table.size()) * sizeof(quint16));
    if (fd < 0)
        return false;
    zwlr_gamma_control_v1_set_gamma(m.control, fd);
    close(fd);
    return true;
}

/* The sheet of glass. Laid over a picture it can only replace part of it, so
   taking all the blue out of white would turn black into orange. It takes half
   of what was asked and keeps black nearly black. */
void NightLight::lay(Monitor &m, const QVector3D &white)
{
    if (!m_shell || !m_compositor || !m_shm)
        return;
    if (m.closed)
        lift(m);
    if (!m.layer) {
        m.surface = wl_compositor_create_surface(m_compositor);
        wl_region *none = wl_compositor_create_region(m_compositor);
        wl_surface_set_input_region(m.surface, none);
        wl_region_destroy(none);
        m.layer = zwlr_layer_shell_v1_get_layer_surface(
            m_shell, m.surface, m.output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "symbiote-night");
        static const zwlr_layer_surface_v1_listener listener = { onConfigure, onClosed };
        zwlr_layer_surface_v1_add_listener(m.layer, &listener, &m);
        zwlr_layer_surface_v1_set_anchor(m.layer,
            ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM
            | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
        zwlr_layer_surface_v1_set_exclusive_zone(m.layer, -1);
        wl_surface_commit(m.surface);
        wl_display_roundtrip_queue(m_display, m_queue);
    }
    if (m.closed || m.width < 1 || m.height < 1)
        return;

    const float top = qMax(white.x(), qMax(white.y(), white.z()));
    const float low = qMin(white.x(), qMin(white.y(), white.z()));
    const float warm = (top - low) * 0.5f;              // how much blue goes
    const float dim = 1 - top;
    const float alpha = qBound(0.0f, dim + warm, 0.75f);
    auto part = [&](float c) {
        return quint32(255 * qBound(0.0f, (c - low) * (m_dark ? 0.09f : 0.32f), alpha));
    };
    const quint32 pixel = quint32(255 * alpha) << 24 | part(white.x()) << 16
                          | part(white.y()) << 8 | part(white.z());

    const QVector<quint32> sheet(m.width * m.height, pixel);
    const int bytes = int(sheet.size()) * 4;
    const int fd = sharedCopy(sheet.constData(), size_t(bytes));
    if (fd < 0)
        return;
    wl_shm_pool *pool = wl_shm_create_pool(m_shm, fd, bytes);
    wl_buffer *buffer = wl_shm_pool_create_buffer(pool, 0, m.width, m.height, m.width * 4,
                                                  WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    static const wl_buffer_listener done = {
        [](void *, wl_buffer *b) { wl_buffer_destroy(b); }
    };
    wl_buffer_add_listener(buffer, &done, nullptr);
    wl_surface_attach(m.surface, buffer, 0, 0);
    wl_surface_damage(m.surface, 0, 0, m.width, m.height);
    wl_surface_commit(m.surface);
}

void NightLight::lift(Monitor &m)
{
    if (m.layer)
        zwlr_layer_surface_v1_destroy(m.layer);
    if (m.surface)
        wl_surface_destroy(m.surface);
    m.layer = nullptr;
    m.surface = nullptr;
    m.width = m.height = 0;
    m.closed = false;
}

void NightLight::release(Monitor &m)
{
    lift(m);
    if (m.control)
        zwlr_gamma_control_v1_destroy(m.control);
    m.control = nullptr;
    if (m.output)
        wl_output_destroy(m.output);
    m.output = nullptr;
}

// ── what the compositor says ───────────────────────────────────────────────

void NightLight::onGlobal(void *data, wl_registry *registry, uint32_t name,
                          const char *iface, uint32_t version)
{
    auto *self = static_cast<NightLight *>(data);
    // Never above what the generated code understands; see ToplevelManager.
    if (qstrcmp(iface, wl_compositor_interface.name) == 0) {
        self->m_compositor = static_cast<wl_compositor *>(
            wl_registry_bind(registry, name, &wl_compositor_interface, 1));
    } else if (qstrcmp(iface, wl_shm_interface.name) == 0) {
        self->m_shm = static_cast<wl_shm *>(
            wl_registry_bind(registry, name, &wl_shm_interface, 1));
    } else if (qstrcmp(iface, zwlr_layer_shell_v1_interface.name) == 0) {
        self->m_shell = static_cast<zwlr_layer_shell_v1 *>(
            wl_registry_bind(registry, name, &zwlr_layer_shell_v1_interface,
                             qMin<uint32_t>(version, 3)));
    } else if (qstrcmp(iface, zwlr_gamma_control_manager_v1_interface.name) == 0) {
        self->m_gamma = static_cast<zwlr_gamma_control_manager_v1 *>(
            wl_registry_bind(registry, name, &zwlr_gamma_control_manager_v1_interface, 1));
    } else if (qstrcmp(iface, wl_output_interface.name) == 0) {
        self->m_monitors.push_back({});
        Monitor &m = self->m_monitors.back();
        m.owner = self;
        m.name = name;
        m.output = static_cast<wl_output *>(
            wl_registry_bind(registry, name, &wl_output_interface, 1));
    }
}

void NightLight::onGlobalRemove(void *data, wl_registry *, uint32_t name)
{
    auto *self = static_cast<NightLight *>(data);
    for (Monitor &m : self->m_monitors)
        if (m.name == name)
            m.gone = true;
}

void NightLight::onSize(void *data, zwlr_gamma_control_v1 *, uint32_t size)
{
    static_cast<Monitor *>(data)->steps = size;
}

void NightLight::onFailed(void *data, zwlr_gamma_control_v1 *control)
{
    // Said of a control that is of no further use, whatever the reason.
    auto *m = static_cast<Monitor *>(data);
    zwlr_gamma_control_v1_destroy(control);
    m->control = nullptr;
    m->refused = true;
}

void NightLight::onConfigure(void *data, zwlr_layer_surface_v1 *layer, uint32_t serial,
                             uint32_t width, uint32_t height)
{
    auto *m = static_cast<Monitor *>(data);
    zwlr_layer_surface_v1_ack_configure(layer, serial);
    const bool resized = m->width && (m->width != int(width) || m->height != int(height));
    m->width = int(width);
    m->height = int(height);
    if (resized)
        m->owner->lay(*m, m->owner->m_now);
}

void NightLight::onClosed(void *data, zwlr_layer_surface_v1 *)
{
    static_cast<Monitor *>(data)->closed = true;
}
