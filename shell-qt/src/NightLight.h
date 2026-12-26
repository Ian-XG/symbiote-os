#pragma once

#include <QObject>
#include <QTimer>
#include <QVector3D>

#include <list>

struct wl_buffer;
struct wl_compositor;
struct wl_display;
struct wl_event_queue;
struct wl_output;
struct wl_registry;
struct wl_shm;
struct wl_surface;
struct zwlr_gamma_control_manager_v1;
struct zwlr_gamma_control_v1;
struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;

/*
 * Night shift, the blue light filter and extra dimming.
 *
 * All three are the same thing: how much of the red, the green and the blue
 * the screen lets through. The graphics card has a table for exactly that, and
 * wlr-gamma-control hands it over, so a filtered screen costs nothing to draw
 * and screenshots keep their true colours.
 *
 * Not every driver has the table; virtual machines usually do not. There a
 * sheet of tinted glass is laid over the whole monitor instead. It cannot do
 * as much: it takes blue out of white, but only by adding a little amber to
 * black. `tinted` says which of the two is in use, and Settings passes it on.
 *
 * If the shell goes away the compositor puts the screen back as it was.
 */
class NightLight : public QObject
{
    Q_OBJECT
    /** At least one monitor is being filtered with the sheet of glass. */
    Q_PROPERTY(bool tinted READ tinted NOTIFY changed)
    /** Whether anything can be done here at all. */
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    explicit NightLight(QObject *parent = nullptr);
    ~NightLight() override;

    bool tinted() const;
    bool available() const { return m_gamma || m_shell; }

    /** The colour of white, in kelvin (6500 is untouched), how much of the
        light to let through, and whether to let any blue through at all.
        `dark` is whether the picture is mostly black, which the sheet of
        glass has to be careful with. */
    Q_INVOKABLE void apply(int kelvin, qreal light, bool blockBlue, bool dark);

    static QVector3D whiteAt(int kelvin);

signals:
    void changed();

private:
    struct Monitor {
        NightLight *owner = nullptr;
        quint32 name = 0;
        wl_output *output = nullptr;
        zwlr_gamma_control_v1 *control = nullptr;
        quint32 steps = 0;
        bool refused = false;

        wl_surface *surface = nullptr;
        zwlr_layer_surface_v1 *layer = nullptr;
        int width = 0, height = 0;
        bool closed = false;
        bool gone = false;   // unplugged; dropped when nobody is going through the list
    };

    void pump();
    void step();
    void show(const QVector3D &white);
    void show(Monitor &m, const QVector3D &white);
    bool setTable(Monitor &m, const QVector3D &white);
    void lay(Monitor &m, const QVector3D &white);
    void lift(Monitor &m);
    void release(Monitor &m);
    static bool plain(const QVector3D &white);

    static void onGlobal(void *, wl_registry *, uint32_t, const char *, uint32_t);
    static void onGlobalRemove(void *, wl_registry *, uint32_t);
    static void onSize(void *, zwlr_gamma_control_v1 *, uint32_t);
    static void onFailed(void *, zwlr_gamma_control_v1 *);
    static void onConfigure(void *, zwlr_layer_surface_v1 *, uint32_t, uint32_t, uint32_t);
    static void onClosed(void *, zwlr_layer_surface_v1 *);

    wl_display *m_display = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_registry *m_registry = nullptr;
    wl_compositor *m_compositor = nullptr;
    wl_shm *m_shm = nullptr;
    zwlr_layer_shell_v1 *m_shell = nullptr;
    zwlr_gamma_control_manager_v1 *m_gamma = nullptr;
    std::list<Monitor> m_monitors;   // addresses are handed to the listeners

    QVector3D m_now{1, 1, 1}, m_from{1, 1, 1}, m_to{1, 1, 1};
    bool m_dark = false;
    int m_frame = 0;
    QTimer m_fade, m_pump;
    bool m_wasTinted = false;
};
