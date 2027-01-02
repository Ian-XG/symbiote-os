// GIO calls some of its fields what Qt calls its keywords.
#undef signals
#undef slots
#undef emit
#include <gio/gio.h>
#define signals Q_SIGNALS
#define slots Q_SLOTS
#define emit

#include "Elsewhere.h"

#include <QAbstractEventDispatcher>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>

#define s QStringLiteral

/* One thing being opened: what it asks goes through here, and what it was about
 * is known when it answers. It outlives the window only to be told to stop. */
struct Elsewhere::Trip {
    QPointer<Elsewhere> me;
    QString uri, id, user;
    GMountOperation *op;
    GCancellable *stop;
    int asked = 0;
    bool silent = false, nobody = false;
};

static QString text(const char *t) { return QString::fromUtf8(t ? t : ""); }
static QString take(char *t) { const QString q = text(t); g_free(t); return q; }
static QSettings keeps() { return QSettings(QSettings::IniFormat, QSettings::UserScope, s("symbiote"), s("files")); }

QString Elsewhere::tidy(const QString &typed)
{
    QString a = typed.trimmed();
    if (a.isEmpty() || a.contains(QRegularExpression(s("[\\x00-\\x1f]")))) return {};
    static const QRegularExpression drive(s("^[A-Za-z]:([\\\\/]|$)")), scheme(s("^([A-Za-z][A-Za-z0-9+.-]*)://(.*)$")), scp(s("^([^@/:\\s]+@[^/:\\s]+|[^@/:\\s]+):(/.*|~.*)?$"));
    if (drive.match(a).hasMatch() || a.startsWith(QLatin1String("~")) || (a.startsWith('/') && !a.startsWith(QLatin1String("//")))) return {};
    const auto m = scheme.match(a);
    if (m.hasMatch()) {
        static const QMap<QString, QString> known{{s("smb"), s("smb")}, {s("cifs"), s("smb")}, {s("sftp"), s("sftp")}, {s("ssh"), s("sftp")}, {s("ftp"), s("ftp")}, {s("ftps"), s("ftps")},
            {s("dav"), s("dav")}, {s("davs"), s("davs")}, {s("http"), s("dav")}, {s("https"), s("davs")}, {s("webdav"), s("dav")}, {s("nfs"), s("nfs")}, {s("afp"), s("afp")}};
        const QString k = known.value(m.captured(1).toLower());
        if (k.isEmpty()) return {};
        a = k + s("://") + m.captured(2);
    } else if (a.startsWith(QLatin1String("\\\\")) || a.startsWith(QLatin1String("//"))) {
        a = s("smb://") + a.mid(2).replace('\\', '/');
    } else if (const auto c = scp.match(a); c.hasMatch()) {
        a = s("sftp://") + c.captured(1) + (c.captured(2).startsWith('/') ? c.captured(2) : s("/"));
    } else {
        a = s("smb://") + a.replace('\\', '/');
    }
    const QUrl u(a, QUrl::TolerantMode);
    if (!u.isValid() || u.host().isEmpty()) return {};
    // A password in an address ends up in lists and in histories.
    QUrl out = u;
    out.setPassword({});
    if (out.path().isEmpty()) out.setPath(s("/"));
    return out.toString(QUrl::FullyEncoded);
}

QString Elsewhere::nameOf(const QString &uri)
{
    const QUrl u(uri);
    const QString last = u.path().split('/', Qt::SkipEmptyParts).value(u.scheme() == s("smb") ? 0 : -1, u.path().section('/', -1, -1, QString::SectionSkipEmpty));
    return last.isEmpty() ? u.host() : s("%1 on %2").arg(last, u.host());
}

QString Elsewhere::why(void *error, const QString &uri)
{
    const auto *e = static_cast<GError *>(error);
    const QString host = QUrl(uri).host();
    if (e->domain == G_IO_ERROR) switch (e->code) {
        case G_IO_ERROR_FAILED_HANDLED: case G_IO_ERROR_CANCELLED: return {};
        case G_IO_ERROR_HOST_NOT_FOUND: return s("There is no computer called %1 on this network").arg(host);
        case G_IO_ERROR_HOST_UNREACHABLE: case G_IO_ERROR_NETWORK_UNREACHABLE: case G_IO_ERROR_TIMED_OUT: return s("%1 does not answer. Is it on, and on the same network?").arg(host);
        case G_IO_ERROR_CONNECTION_REFUSED: return s("%1 is there, and does not share anything this way").arg(host);
        case G_IO_ERROR_PERMISSION_DENIED: return s("It did not let you in: the name or the password is another");
        case G_IO_ERROR_NOT_SUPPORTED: case G_IO_ERROR_NOT_MOUNTED: return s("This kind of address cannot be opened");
        case G_IO_ERROR_BUSY: return s("Something is still using it. Close what has files open on it and try again");
        default: break;
    }
    const QString scheme = uri.section(':', 0, 0);
    if (scheme == s("afc")) return s("Unlock it, say yes to trusting this computer, and try again");
    if (scheme == s("mtp") || scheme == s("gphoto2")) return s("Unlock it, allow it to share files over the cable, and try again");
    if (text(e->message).contains(s("Connection refused"))) return s("%1 is there, and does not share anything this way").arg(host);
    if (text(e->message).contains(s("Invalid argument"))) return s("%1 did not let you in").arg(host);
    if (text(e->message).contains(s("No such file"))) return s("%1 is there, and has no folder with that name").arg(host);
    const QString t = text(e->message).simplified().left(200);
    return t.isEmpty() ? s("It could not be opened") : t;
}

Elsewhere::Elsewhere(QObject *parent) : QObject(parent)
{
    m_saved = keeps().value(s("servers")).toStringList();
    m_soon.setSingleShot(true);
    m_soon.setInterval(60);
    connect(&m_soon, &QTimer::timeout, this, &Elsewhere::look);
    m_forget.setSingleShot(true);
    m_forget.setInterval(120000);
    connect(&m_forget, &QTimer::timeout, this, [this] { m_said = {}; });
    look();
    // Asking for the first time starts five services: after the window is there.
    QTimer::singleShot(350, this, &Elsewhere::start);
    /* GIO answers on GLib's own loop. Qt runs on it here; where it does not, it
       is given its turn. */
    const auto *d = QAbstractEventDispatcher::instance();
    if (!d || !QByteArray(d->metaObject()->className()).contains("Glib")) {
        connect(&m_turn, &QTimer::timeout, this, [] { for (int i = 0; i < 50 && g_main_context_iteration(nullptr, FALSE); ++i) {} });
        m_turn.start(40);
    }
}

Elsewhere::~Elsewhere()
{
    if (m_trip) { m_trip->me = nullptr; g_cancellable_cancel(m_trip->stop); }
    for (const auto &[id, v] : m_volumes) g_object_unref(v);
    for (const auto &[id, v] : m_mounts) g_object_unref(v);
    if (m_monitor) { g_signal_handlers_disconnect_by_data(m_monitor, this); g_object_unref(m_monitor); }
}

void Elsewhere::start()
{
    m_monitor = g_volume_monitor_get();
    const auto soon = +[](GVolumeMonitor *, void *, void *me) { static_cast<Elsewhere *>(me)->m_soon.start(); };
    for (const char *what : {"volume-added", "volume-removed", "volume-changed", "mount-added", "mount-removed", "mount-changed"})
        g_signal_connect(m_monitor, what, G_CALLBACK(soon), this);
    look();
}

void Elsewhere::look()
{
    for (const auto &[id, v] : m_volumes) g_object_unref(v);
    for (const auto &[id, v] : m_mounts) g_object_unref(v);
    m_volumes.clear();
    m_mounts.clear();
    QVariantList out;
    const auto add = [&](const QString &id, const QString &name, const QString &kind, GMount *at, bool saved) {
        QString path;
        if (at) {
            GFile *root = g_mount_get_root(at);
            path = take(g_file_get_path(root));
            g_object_unref(root);
        }
        out.append(QVariantMap{{s("id"), id}, {s("t"), name}, {s("kind"), kind}, {s("glyph"), kind == s("server") ? s("network") : kind}, {s("path"), path},
                               {s("open"), at != nullptr}, {s("busy"), m_trip && m_trip->id == id}, {s("saved"), saved}});
    };
    QStringList phones;
    if (m_monitor) {
        GList *volumes = g_volume_monitor_get_volumes(G_VOLUME_MONITOR(m_monitor));
        // An iPhone is also a camera: as a phone it shows more.
        for (int round = 0; round < 2; ++round) for (GList *l = volumes; l; l = l->next) {
            auto *v = static_cast<GVolume *>(l->data);
            GFile *root = g_volume_get_activation_root(v);
            if (!root) continue;
            const QString uri = take(g_file_get_uri(root)), scheme = uri.section(':', 0, 0), name = take(g_volume_get_name(v)).simplified();
            g_object_unref(root);
            const bool phone = scheme == s("mtp") || scheme == s("afc"), camera = scheme == s("gphoto2");
            if (round == 0 ? !phone : !camera || (phones.size() && name.contains(QRegularExpression(s("iPhone|iPad|Apple"))))) continue;
            if (phone) phones << name;
            // Of an iPhone there are two: what is on it, and what each app keeps.
            const bool inside = scheme == s("afc") && QUrl(uri).port() > 0;
            const QString id = uri;
            if (m_volumes.count(id)) continue;
            m_volumes[id] = g_object_ref(v);
            GMount *at = g_volume_get_mount(v);
            if (at) m_mounts[id] = at;
            add(id, inside ? s("Apps of %1").arg(name.section(s(" on "), -1)) : name, phone ? s("phone") : s("camera"), at, false);
        }
        g_list_free_full(volumes, g_object_unref);
        GList *mounts = g_volume_monitor_get_mounts(G_VOLUME_MONITOR(m_monitor));
        for (GList *l = mounts; l; l = l->next) {
            auto *at = static_cast<GMount *>(l->data);
            GVolume *of = g_mount_get_volume(at);
            if (of) { g_object_unref(of); continue; }
            GFile *root = g_mount_get_root(at);
            const QString uri = take(g_file_get_uri(root)), scheme = uri.section(':', 0, 0), path = take(g_file_get_path(root));
            const bool ours = g_file_is_native(root);
            g_object_unref(root);
            static const QStringList far{s("smb"), s("sftp"), s("dav"), s("davs"), s("ftp"), s("ftps"), s("nfs"), s("afp")};
            // The list of what a server shares is open too, and is not a folder.
            if (ours || path.isEmpty() || !far.contains(scheme) || g_mount_is_shadowed(at) || path.contains(s("/smb-server:"))) continue;
            m_mounts[uri] = g_object_ref(at);
            const bool saved = std::any_of(m_saved.cbegin(), m_saved.cend(), [&](const QString &a) { return a.startsWith(uri) || uri.startsWith(a); });
            add(uri, nameOf(uri), s("server"), at, saved);
        }
        g_list_free_full(mounts, g_object_unref);
    }
    for (const QString &a : std::as_const(m_saved)) {
        bool there = false;
        for (const auto &[id, v] : m_mounts) there = there || a.startsWith(id) || id.startsWith(a);
        if (!there) add(a, nameOf(a), s("server"), nullptr, true);
    }
    if (out == m_list) return;
    // What was open and is not: a phone that was pulled out.
    QStringList now;
    for (const QVariant &v : std::as_const(out)) now << v.toMap().value(s("path")).toString();
    const QVariantList before = std::exchange(m_list, out);
    Q_EMIT changed();
    for (const QVariant &v : before)
        if (const QString p = v.toMap().value(s("path")).toString(); !p.isEmpty() && !now.contains(p)) Q_EMIT closed(p);
}

Elsewhere::Trip *Elsewhere::begin(const QString &uri, const QString &id)
{
    cancel();
    auto *t = new Trip{this, uri, id, {}, g_mount_operation_new(), g_cancellable_new()};
    m_trip = t;
    g_signal_connect(t->op, "ask-password", G_CALLBACK(+[](GMountOperation *op, const char *, const char *user, const char *domain, GAskPasswordFlags f, void *data) {
        auto *t = static_cast<Trip *>(data);
        if (!t->me) return g_mount_operation_reply(op, G_MOUNT_OPERATION_ABORTED);
        // Or GLib answers by itself, as soon as it is idle, that nobody is here.
        g_signal_stop_emission_by_name(op, "ask-password");
        if (!t->asked && !t->me->m_said.host.isEmpty() && t->me->m_said.host == QUrl(t->uri).host()) {
            const auto was = std::exchange(t->me->m_said, {});
            ++t->asked;
            t->nobody = f & G_ASK_PASSWORD_ANONYMOUS_SUPPORTED;
            return t->me->answer(was.user, was.domain, was.password, was.keep);
        }
        t->nobody = f & G_ASK_PASSWORD_ANONYMOUS_SUPPORTED;
        Q_EMIT t->me->asked({{s("host"), QUrl(t->uri).host()}, {s("user"), t->user.isEmpty() ? text(user) : t->user}, {s("domain"), text(domain)}, {s("needsUser"), bool(f & G_ASK_PASSWORD_NEED_USERNAME)},
                             {s("needsDomain"), bool(f & G_ASK_PASSWORD_NEED_DOMAIN)}, {s("needsPassword"), bool(f & G_ASK_PASSWORD_NEED_PASSWORD)}, {s("canKeep"), bool(f & G_ASK_PASSWORD_SAVING_SUPPORTED)}, {s("again"), t->asked++ > 0}});
    }), t);
    g_signal_connect(t->op, "ask-question", G_CALLBACK(+[](GMountOperation *op, const char *message, char **choices, void *data) {
        auto *t = static_cast<Trip *>(data);
        if (!t->me) return g_mount_operation_reply(op, G_MOUNT_OPERATION_ABORTED);
        g_signal_stop_emission_by_name(op, "ask-question");
        QStringList l;
        for (; choices && *choices; ++choices) l << text(*choices);
        Q_EMIT t->me->questioned(text(message), l);
    }), t);
    m_soon.start();
    return t;
}

void Elsewhere::end(Trip *t)
{
    if (t->me && t->me->m_trip == t) { t->me->m_trip = nullptr; t->me->m_soon.start(); }
    g_signal_handlers_disconnect_by_data(t->op, t);
    g_object_unref(t->op);
    g_object_unref(t->stop);
    delete t;
}

void Elsewhere::arrived(Trip *t, void *error)
{
    const QString uri = t->uri, id = t->id;
    auto *e = static_cast<GError *>(error);
    const bool was = t->silent;
    const bool fine = !e || g_error_matches(e, G_IO_ERROR, G_IO_ERROR_ALREADY_MOUNTED);
    const QString said = fine ? QString() : why(e, uri);
    end(t);
    if (!fine) { if (!said.isEmpty() && !was) Q_EMIT failed(said); return; }
    if (uri.startsWith(s("smb://")) && QUrl(uri).path().count('/') <= 1 && QUrl(uri).path().size() <= 1) return listShares(uri);
    GFile *f = g_file_new_for_uri(uri.toUtf8().constData());
    // A phone is opened where its things are, and a server where one's own are.
    GMount *at = g_file_find_enclosing_mount(f, nullptr, nullptr);
    if (at && QUrl(uri).path().size() <= 1) { GFile *start = g_mount_get_default_location(at); g_object_unref(f); f = start; }
    if (at) g_object_unref(at);
    const QString path = take(g_file_get_path(f));
    g_object_unref(f);
    look();
    if (path.isEmpty()) return Q_EMIT failed(s("It is open, and there is no way to show it: gvfs-fuse is not running"));
    if (!uri.startsWith(s("mtp:")) && !uri.startsWith(s("afc:")) && !uri.startsWith(s("gphoto2:")) && !m_saved.contains(uri)) {
        m_saved << uri;
        keeps().setValue(s("servers"), m_saved);
        m_soon.start();
    }
    Q_EMIT opened(path);
}

void Elsewhere::open(const QString &id)
{
    const auto v = m_volumes.find(id);
    if (v == m_volumes.end()) return go(id, id);
    if (m_mounts.count(id)) { Trip *t = begin(id, id); return arrived(t, nullptr); }
    Trip *t = begin(id, id);
    g_volume_mount(G_VOLUME(v->second), G_MOUNT_MOUNT_NONE, t->op, t->stop, +[](GObject *o, GAsyncResult *r, void *data) {
        auto *t = static_cast<Trip *>(data);
        GError *e = nullptr;
        g_volume_mount_finish(G_VOLUME(o), r, &e);
        if (t->me) t->me->arrived(t, e); else { g_object_unref(t->op); g_object_unref(t->stop); delete t; }
        g_clear_error(&e);
    }, t);
}

void Elsewhere::connectTo(const QString &address)
{
    const QString uri = tidy(address);
    if (uri.isEmpty()) return Q_EMIT failed(s("That is not the address of a computer"));
    go(uri, uri);
}

void Elsewhere::go(const QString &uri, const QString &id)
{
    Trip *t = begin(uri, id);
    t->user = QUrl(uri).userName();
    GFile *f = g_file_new_for_uri(uri.toUtf8().constData());
    g_file_mount_enclosing_volume(f, G_MOUNT_MOUNT_NONE, t->op, t->stop, +[](GObject *o, GAsyncResult *r, void *data) {
        auto *t = static_cast<Trip *>(data);
        GError *e = nullptr;
        g_file_mount_enclosing_volume_finish(G_FILE(o), r, &e);
        if (t->me) t->me->arrived(t, e); else { g_object_unref(t->op); g_object_unref(t->stop); delete t; }
        g_clear_error(&e);
    }, t);
    g_object_unref(f);
}

namespace {
struct Look { QPointer<Elsewhere> me; QString uri; QVariantList out; };
}

/* In pieces, because GVfs gives nothing at once of what was asked for later. */
void Elsewhere::moreShares(void *enumerator, void *look)
{
    g_file_enumerator_next_files_async(G_FILE_ENUMERATOR(enumerator), 64, G_PRIORITY_DEFAULT, nullptr, +[](GObject *o, GAsyncResult *r, void *data) {
        auto *l = static_cast<Look *>(data);
        GError *e = nullptr;
        GList *some = g_file_enumerator_next_files_finish(G_FILE_ENUMERATOR(o), r, &e);
        const QUrl server(l->uri);
        for (GList *i = some; i; i = i->next) {
            auto *info = static_cast<GFileInfo *>(i->data);
            const QString name = text(g_file_info_get_display_name(info));
            // Those with a $ are for the computers and not for people.
            if (name.isEmpty() || name.endsWith('$')) continue;
            QUrl at = server;       // with its port, which what GVfs says has lost
            at.setPath('/' + name);
            l->out.append(QVariantMap{{s("t"), name}, {s("uri"), at.toString(QUrl::FullyEncoded)}});
        }
        const bool more = some && !e && l->me;
        g_list_free_full(some, g_object_unref);
        if (more) return moreShares(o, l);
        if (l->me) {
            if (e) Q_EMIT l->me->failed(why(e, l->uri));
            else if (l->out.isEmpty()) Q_EMIT l->me->failed(s("%1 shares no folders").arg(server.host()));
            else Q_EMIT l->me->shares(server.host(), l->out);
        }
        g_clear_error(&e);
        g_object_unref(o);
        delete l;
    }, look);
}

void Elsewhere::listShares(const QString &uri)
{
    GFile *f = g_file_new_for_uri(uri.toUtf8().constData());
    g_file_enumerate_children_async(f, "standard::name,standard::display-name", G_FILE_QUERY_INFO_NONE, G_PRIORITY_DEFAULT, nullptr, +[](GObject *o, GAsyncResult *r, void *data) {
        auto *l = static_cast<Look *>(data);
        GError *e = nullptr;
        if (GFileEnumerator *en = g_file_enumerate_children_finish(G_FILE(o), r, &e)) return moreShares(en, l);
        if (l->me) Q_EMIT l->me->failed(why(e, l->uri));
        g_clear_error(&e);
        delete l;
    }, new Look{this, uri, {}});
    g_object_unref(f);
}

void Elsewhere::close(const QString &id)
{
    const auto m = m_mounts.find(id);
    if (m == m_mounts.end()) return;
    struct Shut { QPointer<Elsewhere> me; QString id; };
    GMountOperation *op = g_mount_operation_new();
    g_mount_unmount_with_operation(G_MOUNT(m->second), G_MOUNT_UNMOUNT_NONE, op, nullptr, +[](GObject *o, GAsyncResult *r, void *data) {
        const std::unique_ptr<Shut> h(static_cast<Shut *>(data));
        GError *e = nullptr;
        g_mount_unmount_with_operation_finish(G_MOUNT(o), r, &e);
        if (h->me) {
            if (e) Q_EMIT h->me->failed(why(e, h->id));
            h->me->m_soon.start();
        }
        g_clear_error(&e);
    }, new Shut{this, id});
    g_object_unref(op);
}

void Elsewhere::forget(const QString &id)
{
    m_saved.removeIf([&](const QString &a) { return a.startsWith(id) || id.startsWith(a); });
    keeps().setValue(s("servers"), m_saved);
    look();
}

void Elsewhere::answer(const QString &user, const QString &domain, const QString &password, bool keep)
{
    if (!m_trip) return;
    GMountOperation *op = m_trip->op;
    m_trip->user = user;
    if (const QUrl u(m_trip->uri); u.scheme() == s("smb") && u.path().size() <= 1) {
        m_said = {u.host(), user, domain, password, keep};
        m_forget.start();
    }
    if (!user.isEmpty()) g_mount_operation_set_username(op, user.toUtf8().constData());
    if (!domain.isEmpty()) g_mount_operation_set_domain(op, domain.toUtf8().constData());
    g_mount_operation_set_anonymous(op, m_trip->nobody && user.isEmpty() && password.isEmpty());
    g_mount_operation_set_password(op, password.toUtf8().constData());
    g_mount_operation_set_password_save(op, keep ? G_PASSWORD_SAVE_PERMANENTLY : G_PASSWORD_SAVE_NEVER);
    g_mount_operation_reply(op, G_MOUNT_OPERATION_HANDLED);
}

void Elsewhere::choose(int which)
{
    if (!m_trip) return;
    g_mount_operation_set_choice(m_trip->op, which);
    g_mount_operation_reply(m_trip->op, G_MOUNT_OPERATION_HANDLED);
}

void Elsewhere::cancel()
{
    Trip *t = std::exchange(m_trip, nullptr);
    if (!t) return;
    t->silent = true;
    g_mount_operation_reply(t->op, G_MOUNT_OPERATION_ABORTED);
    g_cancellable_cancel(t->stop);
    m_soon.start();
}
