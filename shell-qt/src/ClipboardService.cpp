#include "ClipboardService.h"

#include <QAbstractEventDispatcher>
#include <QBuffer>
#include <QGuiApplication>
#include <QImageReader>
#include <QProcess>
#include <QSocketNotifier>
#include <QTimer>
#include <QUrl>
#include <QtGui/qguiapplication_platform.h>

#include <csignal>
#include <fcntl.h>
#include <thread>
#include <unistd.h>

#include <wayland-client.h>
#include "wlr-data-control-unstable-v1-client-protocol.h"

namespace {
constexpr int MOST = 40;
constexpr qsizetype LARGEST = 32 << 20, ALL = 96 << 20;
/** On what this service puts there itself, to know it again. */
const char OURS[] = "application/x-symbiote-clipboard";
const char TEXT[] = "text/plain;charset=utf-8";

/** What is worth having, in the order it is asked for. */
QStringList wanted(const QStringList &types)
{
    QStringList out;
    if (types.contains(QLatin1String("image/png")))
        out << QStringLiteral("image/png");
    for (const char *t : {"text/uri-list", "x-special/gnome-copied-files", "application/x-kde-cutselection", "text/html"})
        if (types.contains(QLatin1String(t)))
            out << QLatin1String(t);
    for (const char *t : {TEXT, "UTF8_STRING", "text/plain", "TEXT", "STRING"})
        if (types.contains(QLatin1String(t))) {
            out << QLatin1String(t);
            break;
        }
    return out;
}

bool isText(const QString &t)
{
    return t == QLatin1String(TEXT) || t == QLatin1String("UTF8_STRING") || t == QLatin1String("text/plain")
        || t == QLatin1String("TEXT") || t == QLatin1String("STRING");
}
} // namespace

/** One copy, being read down as many pipes as it has kinds. */
struct ClipboardService::Reading {
    QList<QPair<QString, QByteArray>> parts;
    int open = 0;
    bool dropped = false;
};

struct ClipboardEvents
{
    static void global(void *data, wl_registry *r, uint32_t name, const char *iface, uint32_t version)
    {
        auto *self = static_cast<ClipboardService *>(data);
        if (!qstrcmp(iface, wl_seat_interface.name) && !self->m_seat)
            self->m_seat = static_cast<wl_seat *>(wl_registry_bind(r, name, &wl_seat_interface, 1));
        else if (!qstrcmp(iface, zwlr_data_control_manager_v1_interface.name))
            self->m_manager = static_cast<zwlr_data_control_manager_v1 *>(
                wl_registry_bind(r, name, &zwlr_data_control_manager_v1_interface, qMin<uint32_t>(version, 1)));
    }
    static void globalRemove(void *, wl_registry *, uint32_t) {}

    static void offered(void *data, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *o)
    {
        auto *self = static_cast<ClipboardService *>(data);
        self->m_offers.push_back({o, {}});
        static const zwlr_data_control_offer_v1_listener listener = { type };
        zwlr_data_control_offer_v1_add_listener(o, &listener, self);
    }
    static void type(void *data, zwlr_data_control_offer_v1 *o, const char *mime)
    {
        for (auto &offer : static_cast<ClipboardService *>(data)->m_offers)
            if (offer.handle == o && offer.types.size() < 200)
                offer.types << QString::fromUtf8(mime);
    }
    static void selection(void *data, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *o)
    {
        static_cast<ClipboardService *>(data)->selected(o);
    }
    static void finished(void *data, zwlr_data_control_device_v1 *d)
    {
        auto *self = static_cast<ClipboardService *>(data);
        zwlr_data_control_device_v1_destroy(d);
        self->m_device = nullptr;
    }
    static void primary(void *, zwlr_data_control_device_v1 *, zwlr_data_control_offer_v1 *) {}

    static void send(void *data, zwlr_data_control_source_v1 *, const char *mime, int32_t fd)
    {
        const QString want = QString::fromUtf8(mime);
        QByteArray give;
        for (const auto &p : std::as_const(static_cast<ClipboardService *>(data)->m_offered))
            if (p.first == want || (isText(want) && isText(p.first))) {
                give = p.second;
                break;
            }
        // Whoever reads takes the time it takes, and may stop half way.
        std::thread([fd, give] {
            sigset_t pipe;
            sigemptyset(&pipe);
            sigaddset(&pipe, SIGPIPE);
            pthread_sigmask(SIG_BLOCK, &pipe, nullptr);
            qsizetype done = 0;
            while (done < give.size()) {
                const ssize_t n = ::write(fd, give.constData() + done, size_t(give.size() - done));
                if (n < 0 && errno == EINTR)
                    continue;
                if (n <= 0)
                    break;
                done += n;
            }
            ::close(fd);
        }).detach();
    }
    static void cancelled(void *data, zwlr_data_control_source_v1 *s)
    {
        auto *self = static_cast<ClipboardService *>(data);
        if (self->m_source == s)
            self->m_source = nullptr;
        zwlr_data_control_source_v1_destroy(s);
    }
};

ClipboardService::ClipboardService(QObject *parent) : QObject(parent)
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
    static const wl_registry_listener listener = { ClipboardEvents::global, ClipboardEvents::globalRemove };
    wl_registry_add_listener(m_registry, &listener, this);
    wl_display_roundtrip_queue(m_display, m_queue);
    if (!m_manager || !m_seat)
        return;
    m_device = zwlr_data_control_manager_v1_get_data_device(m_manager, m_seat);
    static const zwlr_data_control_device_v1_listener device = {
        ClipboardEvents::offered, ClipboardEvents::selection, ClipboardEvents::finished, ClipboardEvents::primary
    };
    zwlr_data_control_device_v1_add_listener(m_device, &device, this);
    wl_display_flush(m_display);
    // Qt reads the socket; what is ours then waits in our queue.
    connect(QAbstractEventDispatcher::instance(), &QAbstractEventDispatcher::awake, this, &ClipboardService::pump);
}

ClipboardService::~ClipboardService()
{
    for (const Offer &o : m_offers)
        zwlr_data_control_offer_v1_destroy(o.handle);
    if (m_source)
        zwlr_data_control_source_v1_destroy(m_source);
    if (m_device)
        zwlr_data_control_device_v1_destroy(m_device);
    if (m_manager)
        zwlr_data_control_manager_v1_destroy(m_manager);
    if (m_seat)
        wl_seat_destroy(m_seat);
    if (m_registry)
        wl_registry_destroy(m_registry);
    if (m_queue)
        wl_event_queue_destroy(m_queue);
}

void ClipboardService::pump()
{
    if (wl_display_dispatch_queue_pending(m_display, m_queue) > 0)
        wl_display_flush(m_display);
}

void ClipboardService::selected(zwlr_data_control_offer_v1 *handle)
{
    Offer now;
    // Offers are for the primary selection too, and only the last of each counts.
    for (auto it = m_offers.begin(); it != m_offers.end();) {
        if (it->handle == handle)
            now = *it;
        else
            zwlr_data_control_offer_v1_destroy(it->handle);
        it = m_offers.erase(it);
    }
    if (!handle) {
        // Whoever had it has gone. Not a moment without it, if we know it.
        if (m_known && !m_entries.isEmpty()) {
            m_known = false;
            QTimer::singleShot(0, this, [this] { if (!m_entries.isEmpty() && !m_source) offerAgain(m_entries.first()); });
        }
        return;
    }
    if (!now.types.contains(QLatin1String(OURS))) {
        if (m_reading)
            m_reading->dropped = true;
        m_reading.reset();
        m_known = false;
        if (!now.types.contains(QLatin1String("x-kde-passwordManagerHint")))
            read(now);
    }
    zwlr_data_control_offer_v1_destroy(handle);
}

void ClipboardService::read(const Offer &offer)
{
    auto all = std::make_shared<Reading>();
    m_reading = all;
    for (const QString &type : wanted(offer.types)) {
        int ends[2];
        if (pipe2(ends, O_CLOEXEC | O_NONBLOCK) != 0)
            return;
        // Whoever writes expects an ordinary pipe.
        fcntl(ends[1], F_SETFL, 0);
        zwlr_data_control_offer_v1_receive(offer.handle, type.toUtf8().constData(), ends[1]);
        ::close(ends[1]);
        const int at = int(all->parts.size());
        all->parts.append({type, {}});
        ++all->open;
        const int fd = ends[0];
        auto *in = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        const auto end = [this, all, in, fd, at](bool good) {
            in->setEnabled(false);
            in->deleteLater();
            ::close(fd);
            if (!good)
                all->parts[at].second.clear();
            if (--all->open == 0 && !all->dropped) {
                m_reading.reset();
                add(all->parts);
            }
        };
        // Somebody who promises and never writes.
        QTimer::singleShot(8000, in, [end] { end(false); });
        connect(in, &QSocketNotifier::activated, in, [all, at, fd, end] {
            char buffer[65536];
            for (;;) {
                const ssize_t n = ::read(fd, buffer, sizeof buffer);
                if (n > 0) {
                    all->parts[at].second.append(buffer, n);
                    if (all->parts[at].second.size() > LARGEST || all->dropped)
                        return end(false);
                    continue;
                }
                if (n < 0 && errno == EINTR)
                    continue;
                if (n < 0 && errno == EAGAIN)
                    return;
                return end(n == 0);
            }
        });
    }
    wl_display_flush(m_display);
}

void ClipboardService::add(QList<QPair<QString, QByteArray>> parts)
{
    parts.removeIf([](const auto &p) { return p.second.isEmpty(); });
    if (parts.isEmpty())
        return;
    Entry e;
    e.id = m_next++;
    e.parts = parts;
    for (const auto &p : std::as_const(parts)) {
        e.bytes += p.second.size();
        if (p.first == QLatin1String("image/png")) {
            QBuffer b;
            b.setData(p.second);
            e.size = QImageReader(&b, "png").size();
            if (e.size.isValid())
                e.kind = QStringLiteral("image");
        } else if (p.first == QLatin1String("text/uri-list") && e.kind.isEmpty()) {
            QStringList names;
            for (const QByteArray &l : p.second.split('\n'))
                if (!l.trimmed().isEmpty() && !l.startsWith('#'))
                    names << QUrl::fromEncoded(l.trimmed()).fileName();
            if (!names.isEmpty()) {
                e.kind = QStringLiteral("files");
                e.text = names.join(QStringLiteral(", "));
            }
        } else if (isText(p.first) && e.kind.isEmpty()) {
            e.kind = QStringLiteral("text");
            e.text = QString::fromUtf8(p.second);
        }
    }
    if (e.kind.isEmpty() || (e.kind == QLatin1String("text") && e.text.trimmed().isEmpty()))
        return;
    e.text.truncate(20000);
    // Copied again: it moves up, and stays kept if it was.
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].kind == e.kind && m_entries[i].bytes == e.bytes && m_entries[i].parts == e.parts) {
            e.kept = m_entries[i].kept;
            m_entries.removeAt(i);
            break;
        }
    m_entries.prepend(e);
    m_known = true;
    trim();
    emit changed();
}

void ClipboardService::trim()
{
    qsizetype sum = 0;
    int n = 0;
    for (int i = 0; i < m_entries.size(); ++i) {
        sum += m_entries[i].bytes;
        ++n;
        if (i && !m_entries[i].kept && (n > MOST || sum > ALL)) {
            sum -= m_entries[i].bytes;
            --n;
            m_entries.removeAt(i--);
        }
    }
}

void ClipboardService::offerAgain(const Entry &e)
{
    if (!m_device)
        return;
    m_offered = e.parts;
    m_known = false;
    auto *source = zwlr_data_control_manager_v1_create_data_source(m_manager);
    static const zwlr_data_control_source_v1_listener listener = { ClipboardEvents::send, ClipboardEvents::cancelled };
    zwlr_data_control_source_v1_add_listener(source, &listener, this);
    zwlr_data_control_source_v1_offer(source, OURS);
    for (const auto &p : e.parts) {
        if (isText(p.first)) {
            for (const char *t : {TEXT, "UTF8_STRING", "text/plain", "TEXT", "STRING"})
                zwlr_data_control_source_v1_offer(source, t);
        } else {
            zwlr_data_control_source_v1_offer(source, p.first.toUtf8().constData());
        }
    }
    // The one before is told so, and destroyed then.
    m_source = source;
    zwlr_data_control_device_v1_set_selection(m_device, source);
    wl_display_flush(m_display);
}

const ClipboardService::Entry *ClipboardService::find(int id) const
{
    for (const Entry &e : m_entries)
        if (e.id == id)
            return &e;
    return nullptr;
}

QVariantList ClipboardService::entries() const
{
    QVariantList out;
    for (const Entry &e : m_entries) {
        QString more;
        if (e.kind == QLatin1String("image"))
            more = QStringLiteral("%1 × %2").arg(e.size.width()).arg(e.size.height());
        else if (e.kind == QLatin1String("text"))
            if (const auto lines = e.text.trimmed().count(QLatin1Char('\n')) + 1; lines > 1)
                more = QStringLiteral("%1 lines").arg(lines);
        out << QVariantMap{{"id", e.id}, {"kind", e.kind}, {"text", e.text.left(600)}, {"more", more},
                           {"kept", e.kept}, {"wide", e.size.width()}, {"high", e.size.height()}};
    }
    return out;
}

void ClipboardService::use(int id)
{
    for (int i = 0; i < m_entries.size(); ++i)
        if (m_entries[i].id == id) {
            m_entries.move(i, 0);
            offerAgain(m_entries.first());
            emit changed();
            return;
        }
}

void ClipboardService::paste(int id, bool terminal)
{
    use(id);
    // The keyboard is on its way back to the window that had it.
    QTimer::singleShot(60, this, [terminal] {
        QProcess::startDetached(QStringLiteral("wtype"), terminal
            ? QStringList{"-M", "ctrl", "-M", "shift", "v", "-m", "shift", "-m", "ctrl"}
            : QStringList{"-M", "ctrl", "v", "-m", "ctrl"});
    });
}

void ClipboardService::keep(int id, bool on)
{
    for (Entry &e : m_entries)
        if (e.id == id)
            e.kept = on;
    emit changed();
}

void ClipboardService::remove(int id)
{
    const bool first = !m_entries.isEmpty() && m_entries.first().id == id;
    m_entries.removeIf([id](const Entry &e) { return e.id == id; });
    if (first) {
        // Gone from the list means gone, and not still there to be pasted.
        m_known = false;
        m_offered.clear();
        if (m_device) {
            zwlr_data_control_device_v1_set_selection(m_device, nullptr);
            wl_display_flush(m_display);
        }
    }
    emit changed();
}

void ClipboardService::clear()
{
    if (m_entries.isEmpty())
        return;
    if (!m_entries.first().kept)
        remove(m_entries.first().id);
    m_entries.removeIf([](const Entry &e) { return !e.kept; });
    emit changed();
}

QByteArray ClipboardService::picture(int id) const
{
    if (const Entry *e = find(id))
        for (const auto &p : e->parts)
            if (p.first == QLatin1String("image/png"))
                return p.second;
    return {};
}

QImage ClipProvider::requestImage(const QString &id, QSize *size, const QSize &wanted)
{
    QBuffer b;
    b.setData(m_from->picture(id.toInt()));
    QImageReader r(&b, "png");
    const QSize whole = r.size();
    if (!whole.isValid() || qint64(whole.width()) * whole.height() > 200000000)
        return {};
    if (wanted.isValid() && (whole.width() > wanted.width() || whole.height() > wanted.height()))
        r.setScaledSize(whole.scaled(wanted, Qt::KeepAspectRatio));
    const QImage out = r.read();
    if (size)
        *size = out.size();
    return out;
}
