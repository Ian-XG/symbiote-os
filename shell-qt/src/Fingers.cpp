#include "Fingers.h"

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

static QString s(const char *t) { return QString::fromLatin1(t); }
static const QString WHO = s("net.reactivated.Fprint"), DEVICE = s("net.reactivated.Fprint.Device");

// The ones people use come first.
static const QStringList ALL{s("right-index-finger"), s("left-index-finger"), s("right-thumb"), s("left-thumb"), s("right-middle-finger"), s("left-middle-finger"),
                             s("right-ring-finger"), s("left-ring-finger"), s("right-little-finger"), s("left-little-finger")};

/** What symbiote-lock reads to say that a finger opens it: asking the reader
    there would keep the screen open meanwhile. symbiote-finger corrects it. */
static QString noted() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + s("/symbiote/finger-known"); }
static QString setting() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + s("/symbiote/finger-lock"); }

QString Fingers::name(const QString &f)
{
    QString t = f;
    t.replace(u'-', u' ');
    if (!t.isEmpty()) t[0] = t[0].toUpper();
    return t;
}

QString Fingers::plain(const QString &e)
{
    const QString last = e.section(u'.', -1);
    if (last == QLatin1String("PermissionDenied") || last == QLatin1String("AccessDenied") || last == QLatin1String("InteractiveAuthorizationRequired")) return s("It needs your password.");
    if (last == QLatin1String("AlreadyInUse")) return s("Something else is using the reader.");
    if (last == QLatin1String("NoSuchDevice")) return s("The reader is gone.");
    if (last == QLatin1String("NoReply") || last == QLatin1String("Timeout")) return s("The reader does not answer.");
    return s("The reader did not do it.");
}

Fingers::Fingers(QObject *parent) : QObject(parent), m_bus(QDBusConnection::systemBus()) {}

Fingers::~Fingers() { stop(); }

QVariantList Fingers::known() const
{
    QVariantList l;
    for (const QString &f : m_known) l << QVariantMap{{s("v"), f}, {s("t"), name(f)}};
    return l;
}

QVariantList Fingers::others() const
{
    QVariantList l;
    for (const QString &f : ALL) if (!m_known.contains(f)) l << QVariantMap{{s("v"), f}, {s("t"), name(f)}};
    return l;
}

bool Fingers::locks() const
{
    QFile f(setting());
    return !f.open(QIODevice::ReadOnly) || f.read(10).trimmed() != "off";
}

void Fingers::setLocks(bool on)
{
    QDir().mkpath(setting().section(u'/', 0, -2));
    if (QFile f(setting()); f.open(QIODevice::WriteOnly)) f.write(on ? "on\n" : "off\n");
    emit changed();
}

bool Fingers::sudo() const
{
    QFile f(qEnvironmentVariable("SYMBIOTE_PAM", s("/etc/pam.d")) + s("/sudo"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &l : f.readAll().split('\n'))
        if (l.startsWith("auth") && l.contains("pam_fprintd.so")) return true;
    return false;
}

void Fingers::setSudo(bool on)
{
    QDBusMessage m = QDBusMessage::createMethodCall(s("org.freedesktop.systemd1"), s("/org/freedesktop/systemd1"), s("org.freedesktop.systemd1.Manager"), s("RestartUnit"));
    m << (s("symbiote-finger@") + (on ? s("on") : s("off")) + s(".service")) << s("replace");
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, 180000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, on] {
        w->deleteLater();
        m_error = w->isError() ? plain(w->error().name()) : QString();
        emit changed();
        // It is done a moment after it was taken on.
        if (!w->isError()) for (const int ms : {300, 1000, 3000}) QTimer::singleShot(ms, this, [this, on, ms] { if (ms == 3000 && sudo() != on) m_error = s("It could not be changed."); emit changed(); });
    });
}

void Fingers::ask(const QString &method, const QVariantList &args, int ms, const std::function<void(const QVariantList &, const QString &)> &then)
{
    QDBusMessage m = QDBusMessage::createMethodCall(WHO, m_at, DEVICE, method);
    m.setArguments(args);
    m.setInteractiveAuthorizationAllowed(true);
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, ms), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, then] {
        w->deleteLater();
        then(w->reply().arguments(), w->isError() ? w->error().name() : QString());
    });
}

void Fingers::look()
{
    const QDBusMessage m = QDBusMessage::createMethodCall(WHO, s("/net/reactivated/Fprint/Manager"), s("net.reactivated.Fprint.Manager"), s("GetDefaultDevice"));
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m, 20000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            if (m_learning.isEmpty() && !m_at.isEmpty()) m_at.clear(), m_known.clear(), emit changed();
            return;
        }
        const QString at = r.value().path();
        if (at != m_at) {
            if (!m_at.isEmpty()) m_bus.disconnect(WHO, m_at, DEVICE, s("EnrollStatus"), this, SLOT(status(QString, bool)));
            m_at = at;
            m_bus.connect(WHO, m_at, DEVICE, s("EnrollStatus"), this, SLOT(status(QString, bool)));
        }
        QDBusMessage p = QDBusMessage::createMethodCall(WHO, m_at, s("org.freedesktop.DBus.Properties"), s("GetAll"));
        p << DEVICE;
        auto *q = new QDBusPendingCallWatcher(m_bus.asyncCall(p, 10000), this);
        connect(q, &QDBusPendingCallWatcher::finished, this, [this, q] {
            q->deleteLater();
            const QDBusPendingReply<QVariantMap> r = *q;
            const QVariantMap v = r.value();
            m_reader = v.value(s("name")).toString().simplified().left(80);
            m_swipe = v.value(s("scan-type")).toString() == QLatin1String("swipe");
            emit changed();
        });
        // "" is whoever asks. None at all is an error to it.
        ask(s("ListEnrolledFingers"), {QString()}, 10000, [this](const QVariantList &a, const QString &) {
            m_known.clear();
            const QStringList has = a.value(0).toStringList();
            for (const QString &f : ALL) if (has.contains(f)) m_known << f;
            if (m_known.isEmpty()) QFile::remove(noted());
            else if (QDir().mkpath(QFileInfo(noted()).path())) { if (QFile f(noted()); f.open(QIODevice::WriteOnly)) f.write("yes\n"); }
            emit changed();
        });
    });
}

void Fingers::learn(const QString &finger)
{
    if (!present() || !m_learning.isEmpty() || !ALL.contains(finger)) return;
    const int turn = ++m_turn;
    m_learning = finger;
    m_step = m_steps = 0;
    m_error.clear();
    m_say.clear();
    emit changed();
    const auto wrong = [this](const QString &e) { m_error = plain(e); letGo(); };
    ask(s("Claim"), {QString()}, 20000, [this, turn, finger, wrong](const QVariantList &, const QString &e) {
        if (turn != m_turn) { if (e.isEmpty()) ask(s("Release"), {}, 5000, [](const QVariantList &, const QString &) {}); return; }
        if (!e.isEmpty()) return wrong(e);
        m_claimed = true;
        // It waits for the password to be typed.
        ask(s("EnrollStart"), {finger}, 180000, [this, turn, wrong](const QVariantList &, const QString &e) {
            if (turn != m_turn) return;
            if (!e.isEmpty()) return wrong(e);
            m_started = true;
            m_say = m_swipe ? s("Slide the finger over the reader") : s("Touch the reader, and lift the finger when it says so");
            emit changed();
            // How many times is only known while it has the reader.
            QDBusMessage p = QDBusMessage::createMethodCall(WHO, m_at, s("org.freedesktop.DBus.Properties"), s("Get"));
            p << DEVICE << s("num-enroll-stages");
            auto *q = new QDBusPendingCallWatcher(m_bus.asyncCall(p, 5000), this);
            connect(q, &QDBusPendingCallWatcher::finished, this, [this, q, turn] {
                q->deleteLater();
                const QDBusPendingReply<QDBusVariant> r = *q;
                if (turn == m_turn && !r.isError()) m_steps = qBound(0, r.value().variant().toInt(), 60), emit changed();
            });
        });
    });
}

void Fingers::status(const QString &result, bool done)
{
    if (m_learning.isEmpty()) return;
    const auto is = [&](const char *t) { return result == QLatin1String(t); };
    const QString again = m_swipe ? s("Slide it once more") : s("Lift it, and touch again");
    if (is("enroll-completed")) {
        const QString f = m_learning;
        m_step = m_steps;
        letGo();
        emit learnt(f);
        return;
    }
    if (is("enroll-stage-passed")) ++m_step, m_say = again;
    else if (is("enroll-retry-scan")) m_say = s("It did not see that one. ") + again;
    else if (is("enroll-swipe-too-short")) m_say = s("That was too short. Slide it slower, and all of it");
    else if (is("enroll-finger-not-centered")) m_say = s("Put it in the middle of the reader");
    else if (is("enroll-remove-and-retry")) m_say = s("Lift it, wait a moment, and touch again");
    else if (is("enroll-duplicate")) m_error = s("It knows that finger already.");
    else if (is("enroll-data-full")) m_error = s("There is no room in the reader for one more.");
    else if (is("enroll-disconnected")) m_error = s("The reader is gone.");
    else if (done) m_error = s("It did not work. Clean the reader and try again.");
    if (done || !m_error.isEmpty()) letGo();
    else emit changed();
}

void Fingers::letGo()
{
    const auto nothing = [](const QVariantList &, const QString &) {};
    ++m_turn;
    if (m_started) ask(s("EnrollStop"), {}, 5000, nothing);
    if (m_claimed) ask(s("Release"), {}, 5000, nothing);
    m_started = m_claimed = false;
    m_learning.clear();
    m_say.clear();
    emit changed();
    look();
}

void Fingers::stop()
{
    if (m_learning.isEmpty()) return;
    m_error.clear();
    letGo();
}

void Fingers::forget(const QString &finger)
{
    if (!present() || !m_learning.isEmpty() || !m_known.contains(finger)) return;
    m_error.clear();
    ask(s("Claim"), {QString()}, 20000, [this, finger](const QVariantList &, const QString &e) {
        if (!e.isEmpty()) { m_error = plain(e); emit changed(); return; }
        ask(s("DeleteEnrolledFinger"), {finger}, 180000, [this](const QVariantList &, const QString &e) {
            if (!e.isEmpty()) m_error = plain(e);
            ask(s("Release"), {}, 5000, [this](const QVariantList &, const QString &) { look(); });
            emit changed();
        });
    });
}
