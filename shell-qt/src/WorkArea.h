#pragma once

#include <QObject>
#include <QRectF>
#include <QString>

class QScreen;
class QWindow;
struct wl_buffer;
struct wl_compositor;
struct wl_display;
struct wl_event_queue;
struct wl_output;
struct wl_registry;
struct wl_shm;
struct wl_surface;
struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;

/*
 * Keeps other windows off the taskbar.
 *
 * The shell is an ordinary fullscreen window kept below the others, so the
 * compositor cannot tell that one edge of it is a taskbar, and a maximised
 * window used to cover it. Wayland panels solve this by being layer surfaces
 * with an exclusive zone. Qt cannot make its windows into one, but the zone
 * does not have to come from the window that draws the bar: this keeps one
 * transparent pixel on the same edge of the same monitor, underneath
 * everything, that takes no input and asks for the room.
 *
 * If the shell goes away the pixel goes with it, and so does the reservation.
 */
class WorkArea : public QObject
{
    Q_OBJECT
public:
    explicit WorkArea(QObject *parent = nullptr);
    ~WorkArea() override;

    /** Reserve `thickness` of the shell's own pixels along one edge of the
        monitor `window` is on. Safe to call again with the same values. */
    Q_INVOKABLE void reserve(QWindow *window, const QString &edge, qreal thickness);

    /** Let clicks outside `area` through to whatever is behind `window`. An
        empty one means the window keeps them all. */
    Q_INVOKABLE void catchInside(QWindow *window, const QRectF &area);

private:
    static wl_output *outputOf(QScreen *screen);
    bool connectOnce();
    bool createSurface(wl_output *output);
    void destroySurface();

    static void onGlobal(void *, wl_registry *, uint32_t, const char *, uint32_t);
    static void onGlobalRemove(void *, wl_registry *, uint32_t);
    static void onConfigure(void *, zwlr_layer_surface_v1 *, uint32_t, uint32_t, uint32_t);
    static void onClosed(void *, zwlr_layer_surface_v1 *);

    bool m_tried = false;
    wl_display *m_display = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_registry *m_registry = nullptr;
    wl_compositor *m_compositor = nullptr;
    wl_shm *m_shm = nullptr;
    zwlr_layer_shell_v1 *m_shell = nullptr;

    wl_output *m_output = nullptr;   // Qt's; only compared and passed on
    wl_surface *m_surface = nullptr;
    zwlr_layer_surface_v1 *m_layer = nullptr;
    wl_buffer *m_pixel = nullptr;
    bool m_configured = false;
    bool m_closed = false;
};
