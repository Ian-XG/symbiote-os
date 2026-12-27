#include "ToplevelManager.h"

#include <QAbstractEventDispatcher>
#include <QDBusConnection>
#include <QGuiApplication>
#include <QtGui/qguiapplication_platform.h>

#include <algorithm>
#include <utility>

#include <wayland-client.h>
#include "wlr-foreign-toplevel-management-client-protocol.h"

ToplevelManager::ToplevelManager(QObject *parent) : QObject(parent)
{
    auto *wayland = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    if (!wayland) {
        // Not on Wayland — running offscreen for a capture, or under X.
        return;
    }

    m_display = wayland->display();
    m_seat = wayland->seat();
    if (!m_display)
        return;

    /* A private queue. Sharing Qt's default queue would mean our callbacks
       run at whatever moment Qt happens to dispatch, from whichever thread it
       chooses. */
    m_queue = wl_display_create_queue(m_display);

    m_registry = wl_display_get_registry(m_display);
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_registry), m_queue);

    static const wl_registry_listener listener = {
        ToplevelManager::onGlobal, ToplevelManager::onGlobalRemove
    };
    wl_registry_add_listener(m_registry, &listener, this);

    /* One roundtrip so the globals are known before the first frame. Bounded
       and at startup only; the periodic pump below never blocks. */
    wl_display_roundtrip_queue(m_display, m_queue);

    /* Qt's reader has already sorted our events into the queue by the time it
       wakes this thread, so they are picked up on the way back to sleep. That
       is at once; the timer is only a net under it. */
    connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::aboutToBlock,
            this, &ToplevelManager::drain);
    QDBusConnection::sessionBus().registerObject(QStringLiteral("/windows"), this,
                                                 QDBusConnection::ExportScriptableSlots);
    connect(&m_pump, &QTimer::timeout, this, &ToplevelManager::drain);
    m_pump.start(1000);
}

ToplevelManager::~ToplevelManager()
{
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it)
        zwlr_foreign_toplevel_handle_v1_destroy(it.key());
    if (m_manager)
        zwlr_foreign_toplevel_manager_v1_stop(m_manager);
    if (m_registry)
        wl_registry_destroy(m_registry);
    if (m_queue)
        wl_event_queue_destroy(m_queue);
}

void ToplevelManager::drain()
{
    if (m_display && m_queue)
        wl_display_dispatch_queue_pending(m_display, m_queue);
}

// ── registry ───────────────────────────────────────────────────────────────

void ToplevelManager::onGlobal(void *data, wl_registry *registry, uint32_t name,
                               const char *iface, uint32_t version)
{
    auto *self = static_cast<ToplevelManager *>(data);

    if (qstrcmp(iface, zwlr_foreign_toplevel_manager_v1_interface.name) != 0)
        return;

    /* Bind no higher than we were built against: asking for a newer version
       than the generated code understands is a protocol error, which kills
       the client outright. */
    const uint32_t want = qMin<uint32_t>(version, 3);
    self->m_manager = static_cast<zwlr_foreign_toplevel_manager_v1 *>(
        wl_registry_bind(registry, name,
                         &zwlr_foreign_toplevel_manager_v1_interface, want));

    static const zwlr_foreign_toplevel_manager_v1_listener listener = {
        ToplevelManager::onToplevel, ToplevelManager::onFinished
    };
    zwlr_foreign_toplevel_manager_v1_add_listener(self->m_manager, &listener, self);
    emit self->changed();
}

void ToplevelManager::onGlobalRemove(void *, wl_registry *, uint32_t) {}

// ── toplevels ──────────────────────────────────────────────────────────────

void ToplevelManager::onToplevel(void *data, zwlr_foreign_toplevel_manager_v1 *,
                                 zwlr_foreign_toplevel_handle_v1 *handle)
{
    auto *self = static_cast<ToplevelManager *>(data);

    static const zwlr_foreign_toplevel_handle_v1_listener listener = {
        ToplevelManager::hTitle,      ToplevelManager::hAppId,
        ToplevelManager::hOutputEnter, ToplevelManager::hOutputLeave,
        ToplevelManager::hState,      ToplevelManager::hDone,
        ToplevelManager::hClosed,     ToplevelManager::hParent
    };

    Entry e;
    e.handle = handle;
    e.opened = ++self->m_count;
    self->m_entries.insert(handle, e);
    zwlr_foreign_toplevel_handle_v1_add_listener(handle, &listener, self);
}

void ToplevelManager::onFinished(void *data, zwlr_foreign_toplevel_manager_v1 *)
{
    auto *self = static_cast<ToplevelManager *>(data);
    self->m_manager = nullptr;
    self->m_front = nullptr;
    self->m_entries.clear();
    self->rebuild();
}

void ToplevelManager::hTitle(void *data, zwlr_foreign_toplevel_handle_v1 *h, const char *t)
{
    auto *self = static_cast<ToplevelManager *>(data);
    if (auto it = self->m_entries.find(h); it != self->m_entries.end())
        it->title = QString::fromUtf8(t);
}

void ToplevelManager::hAppId(void *data, zwlr_foreign_toplevel_handle_v1 *h, const char *a)
{
    auto *self = static_cast<ToplevelManager *>(data);
    if (auto it = self->m_entries.find(h); it != self->m_entries.end())
        it->appId = QString::fromUtf8(a);
}

void ToplevelManager::hState(void *data, zwlr_foreign_toplevel_handle_v1 *h, wl_array *state)
{
    auto *self = static_cast<ToplevelManager *>(data);
    auto it = self->m_entries.find(h);
    if (it == self->m_entries.end())
        return;

    const bool was = it->activated;
    it->activated = it->minimized = it->maximized = false;
    // The state arrives as a flat array of uint32 enum values.
    const auto *begin = static_cast<const uint32_t *>(state->data);
    const size_t count = state->size / sizeof(uint32_t);
    for (size_t i = 0; i < count; ++i) {
        switch (begin[i]) {
        case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_ACTIVATED: it->activated = true; break;
        case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MINIMIZED: it->minimized = true; break;
        case ZWLR_FOREIGN_TOPLEVEL_HANDLE_V1_STATE_MAXIMIZED: it->maximized = true; break;
        default: break;
        }
    }
    if (it->activated && !was)
        it->arrived = true;
    if (it->minimized && self->m_front == h)
        self->m_front = nullptr;
}

void ToplevelManager::hParent(void *data, zwlr_foreign_toplevel_handle_v1 *h,
                              zwlr_foreign_toplevel_handle_v1 *parent)
{
    auto *self = static_cast<ToplevelManager *>(data);
    if (auto it = self->m_entries.find(h); it != self->m_entries.end())
        it->parent = parent;
}

/* `done` is the compositor saying "that batch of property changes is
   complete". Rebuilding on every individual title or state event instead would
   show the list mid-update. */
void ToplevelManager::hDone(void *data, zwlr_foreign_toplevel_handle_v1 *h)
{
    auto *self = static_cast<ToplevelManager *>(data);
    if (auto it = self->m_entries.find(h); it != self->m_entries.end() && it->arrived) {
        it->arrived = false;
        /* Our own menus open in a window too when there are others about.
           What was in front before them still is. */
        if (nameable(*it)) {
            it->fronted = ++self->m_count;
            // A dialogue in front is its window in front.
            self->m_front = it->parent && self->m_entries.contains(it->parent) ? it->parent : h;
            self->m_entries[self->m_front].fronted = it->fronted;
        }
    }
    self->rebuild();
}

bool ToplevelManager::nameable(const Entry &e)
{
    // A window with neither a title nor an app id has not finished
    // announcing itself; showing a blank button helps nobody.
    return !(e.title.isEmpty() && e.appId.isEmpty())
           && e.appId != QGuiApplication::desktopFileName();
}

void ToplevelManager::hClosed(void *data, zwlr_foreign_toplevel_handle_v1 *h)
{
    auto *self = static_cast<ToplevelManager *>(data);
    self->m_entries.remove(h);
    if (self->m_front == h)
        self->m_front = nullptr;
    for (Entry &e : self->m_entries)
        if (e.parent == h)
            e.parent = nullptr;
    zwlr_foreign_toplevel_handle_v1_destroy(h);
    self->rebuild();
}

// ── exposed model ──────────────────────────────────────────────────────────

void ToplevelManager::rebuild()
{
    QList<Entry> order = m_entries.values();
    /* As they were opened. Sorted by title, every tab changed in a browser and
       every command typed in a terminal moved the buttons about. */
    std::sort(order.begin(), order.end(),
              [](const Entry &a, const Entry &b) { return a.opened < b.opened; });

    QVariantList out;
    for (const Entry &e : std::as_const(order)) {
        if (!nameable(e))
            continue;
        if (e.parent && m_entries.contains(e.parent))
            continue;

        QVariantMap m;
        // The pointer, as an opaque key. QML never dereferences it; it hands
        // it straight back to activate().
        m["key"] = QString::number(reinterpret_cast<quintptr>(e.handle), 16);
        m["title"] = e.title.isEmpty() ? e.appId : e.title;
        m["appId"] = e.appId;
        m["activated"] = e.handle == m_front;
        m["minimized"] = e.minimized;
        m["maximized"] = e.maximized;
        m["fronted"] = e.fronted;
        out.append(m);
    }

    if (out == m_windows)
        return;
    m_windows = out;
    emit changed();
}

zwlr_foreign_toplevel_handle_v1 *ToplevelManager::handleOf(const QString &key) const
{
    bool ok = false;
    auto *h = reinterpret_cast<zwlr_foreign_toplevel_handle_v1 *>(key.toULongLong(&ok, 16));
    // Looked up, never trusted: the window may have gone since the list was drawn.
    return ok && m_entries.contains(h) ? h : nullptr;
}

void ToplevelManager::activate(const QString &key)
{
    auto *h = handleOf(key);
    if (!h || !m_seat)
        return;
    /* Unminimise first: activating a minimised window on labwc raises it
       without restoring it, which looks like the click did nothing. */
    if (m_entries[h].minimized)
        zwlr_foreign_toplevel_handle_v1_unset_minimized(h);
    zwlr_foreign_toplevel_handle_v1_activate(h, m_seat);
    wl_display_flush(m_display);
}

void ToplevelManager::closeWindow(const QString &key)
{
    auto *h = handleOf(key);
    if (!h)
        return;
    zwlr_foreign_toplevel_handle_v1_close(h);
    wl_display_flush(m_display);
}

void ToplevelManager::minimize(const QString &key)
{
    auto *h = handleOf(key);
    if (!h)
        return;
    zwlr_foreign_toplevel_handle_v1_set_minimized(h);
    wl_display_flush(m_display);
}

void ToplevelManager::toggleMaximized(const QString &key)
{
    auto *h = handleOf(key);
    if (!h)
        return;
    if (m_entries[h].maximized)
        zwlr_foreign_toplevel_handle_v1_unset_maximized(h);
    else
        zwlr_foreign_toplevel_handle_v1_set_maximized(h);
    activate(key);
}

void ToplevelManager::leaveFront()
{
    if (!m_front)
        return;
    m_front = nullptr;
    rebuild();
}

void ToplevelManager::Press(int number)
{
    emit numberPressed(number);
}

void ToplevelManager::Open(const QString &what)
{
    emit asked(what);
}

void ToplevelManager::ShowDesktop()
{
    QList<zwlr_foreign_toplevel_handle_v1 *> up;
    for (auto it = m_entries.cbegin(); it != m_entries.cend(); ++it)
        if (!it->minimized && !it->parent && nameable(*it))
            up << it.key();
    if (up.isEmpty()) {
        const auto away = std::exchange(m_away, {});
        for (auto *h : away)
            if (m_entries.contains(h))      // or it has been closed since
                activate(QString::number(quintptr(h), 16));
        return;
    }
    std::sort(up.begin(), up.end(), [this](auto *a, auto *b) {
        return m_entries[a].fronted < m_entries[b].fronted;
    });
    m_away = up;
    for (auto *h : std::as_const(up))
        zwlr_foreign_toplevel_handle_v1_set_minimized(h);
    wl_display_flush(m_display);
}
