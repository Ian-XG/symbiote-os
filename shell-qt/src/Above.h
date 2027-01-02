#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QTimer>

struct wl_display;
struct wl_registry;
struct wl_event_queue;
struct wl_compositor;
struct wl_shm;
struct wl_seat;
struct wl_pointer;
struct wl_surface;
struct zwlr_layer_shell_v1;
struct zwlr_layer_surface_v1;

/* Messages over the windows, in the corner by the tray.
 *
 * The desktop is behind everything, and so were its messages. A window of its
 * own would take the keyboard and be on the bar; a layer surface does neither,
 * and Qt cannot make one, so this small one is drawn by hand. */
class Above : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(bool dark MEMBER m_dark)
    Q_PROPERTY(QString family MEMBER m_family)

public:
    explicit Above(QObject *parent = nullptr);
    ~Above() override;
    bool available() const { return m_shell && m_shm && m_compositor; }

    Q_INVOKABLE void message(const QString &text, bool error);
    /** A picture that was just taken, small, with what can be done with it. */
    Q_INVOKABLE void picture(const QString &path);
    /** Stays until one of `words` is pressed, or it is withdrawn. */
    Q_INVOKABLE void ask(const QString &id, const QString &text, const QStringList &words);
    Q_INVOKABLE void withdraw(const QString &id);
    /** Out of the way, for the next picture. What was asked stays asked. */
    Q_INVOKABLE void hush() { m_cards.removeIf([](const Card &c) { return c.id.isEmpty(); }); refresh(); }

signals:
    /** "edit", "show", "send" or "delete", for a picture. */
    void wanted(const QString &what, const QString &path);
    void answered(const QString &id, int which);

private:
    struct Card {
        QString text, path, id;
        QStringList words;
        QImage thumb;
        bool error = false;
        int left = 0;               // ms
        QElapsedTimer since;        // a question, on the screen
        QRectF box;
        QList<QPair<QString, QRectF>> parts;
    };
    void push(Card c);
    QSize layout();
    void draw();
    void refresh();
    void tick();
    void press();
    bool light();
    void pump();
    void drop();

    wl_display *m_display = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_registry *m_registry = nullptr;
    wl_compositor *m_compositor = nullptr;
    wl_shm *m_shm = nullptr;
    wl_seat *m_seat = nullptr;
    wl_pointer *m_pointer = nullptr;
    zwlr_layer_shell_v1 *m_shell = nullptr;
    wl_surface *m_surface = nullptr;
    zwlr_layer_surface_v1 *m_layer = nullptr;
    QList<Card> m_cards;
    QSize m_size;
    QPointF m_at{-1, -1};
    bool m_over = false, m_ready = false, m_dark = false;
    QString m_family = QStringLiteral("Inter"), m_lit;
    QTimer m_clock;
    QElapsedTimer m_pressed;
    friend struct AboveEvents;
};
