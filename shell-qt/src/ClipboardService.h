#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QObject>
#include <QPair>
#include <QQuickImageProvider>
#include <QSize>
#include <QVariantList>

#include <list>
#include <memory>

struct wl_display;
struct wl_registry;
struct wl_event_queue;
struct wl_seat;
struct wl_array;
struct zwlr_data_control_manager_v1;
struct zwlr_data_control_device_v1;
struct zwlr_data_control_offer_v1;
struct zwlr_data_control_source_v1;

/* What has been copied.
 *
 * Under Wayland a copy lives in the program it was made in, and closing that
 * program takes it along. So it is read as soon as it is made, and offered
 * again when whoever made it is gone; and since it is here anyway, the ones
 * before it can be had back too.
 *
 * It stays in memory and never touches a disk. What a password manager marks
 * as a secret is not read at all. */
class ClipboardService : public QObject
{
    Q_OBJECT
    /** [{ id, kind: "text"|"image"|"files", text, more, kept, wide, high }], the newest first. */
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(bool available READ available CONSTANT)

public:
    explicit ClipboardService(QObject *parent = nullptr);
    ~ClipboardService() override;

    QVariantList entries() const;
    bool available() const { return m_device != nullptr; }

    /** Make it what a paste gives. */
    Q_INVOKABLE void use(int id);
    /** And paste it, into whatever is in front once the menu has gone. */
    Q_INVOKABLE void paste(int id, bool terminal);
    Q_INVOKABLE void keep(int id, bool on);
    Q_INVOKABLE void remove(int id);
    /** All but what is kept. */
    Q_INVOKABLE void clear();

    QByteArray picture(int id) const;

signals:
    void changed();

private:
    struct Entry {
        int id = 0;
        QString kind, text;
        QList<QPair<QString, QByteArray>> parts;    // by MIME type
        bool kept = false;
        QSize size;
        qsizetype bytes = 0;
    };
    struct Offer {
        zwlr_data_control_offer_v1 *handle = nullptr;
        QStringList types;
    };
    struct Reading;

    void pump();
    void selected(zwlr_data_control_offer_v1 *offer);
    void read(const Offer &offer);
    void add(QList<QPair<QString, QByteArray>> parts);
    void offerAgain(const Entry &e);
    void trim();
    const Entry *find(int id) const;

    wl_display *m_display = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_registry *m_registry = nullptr;
    wl_seat *m_seat = nullptr;
    zwlr_data_control_manager_v1 *m_manager = nullptr;
    zwlr_data_control_device_v1 *m_device = nullptr;
    zwlr_data_control_source_v1 *m_source = nullptr;
    std::list<Offer> m_offers;
    std::shared_ptr<Reading> m_reading;
    QList<Entry> m_entries;
    QList<QPair<QString, QByteArray>> m_offered;
    int m_next = 1;
    /** What is on the clipboard now may be given again once its owner is gone. */
    bool m_known = false;
    friend struct ClipboardEvents;
};

/** image://clip/<id>, no larger than asked for. */
class ClipProvider : public QQuickImageProvider
{
public:
    explicit ClipProvider(ClipboardService *from) : QQuickImageProvider(Image), m_from(from) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &wanted) override;

private:
    ClipboardService *m_from;
};
