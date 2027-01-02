#include "Authority.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QFileInfo>
#include <QLocale>

#include <pwd.h>
#include <unistd.h>

static const char POLKIT[] = "org.freedesktop.PolicyKit1";
static const char PATH[] = "/org/symbiote/Authority";
static const char HELPER[] = "/usr/lib/polkit-1/polkit-agent-helper-1";
static constexpr int TRIES = 3;

static QString s(const char *t) { return QString::fromLatin1(t); }

QDBusArgument &operator<<(QDBusArgument &a, const Authority::Party &p)
{
    a.beginStructure();
    a << p.kind << p.details;
    a.endStructure();
    return a;
}

const QDBusArgument &operator>>(const QDBusArgument &a, Authority::Party &p)
{
    a.beginStructure();
    a >> p.kind >> p.details;
    a.endStructure();
    return a;
}

Authority::Authority(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<Party>("Authority::Party");
    qRegisterMetaType<QList<Party>>("QList<Authority::Party>");
    qDBusRegisterMetaType<Party>();
    qDBusRegisterMetaType<QList<Party>>();
    qDBusRegisterMetaType<QMap<QString, QString>>();

    m_helper.setProcessChannelMode(QProcess::SeparateChannels);
    connect(&m_helper, &QProcess::readyReadStandardOutput, this, &Authority::hear);
    connect(&m_helper, &QProcess::finished, this, [this] {
        // Gone without saying either: that is a no.
        if (!m_asks.isEmpty() && m_question.value(s("busy")).toBool())
            over(false);
    });
    connect(&m_helper, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart && !m_asks.isEmpty())
            done(false);
    });

    // polkit forgets everybody when it is restarted, as an update does.
    m_there.setConnection(QDBusConnection::systemBus());
    m_there.setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    m_there.addWatchedService(s(POLKIT));
    connect(&m_there, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &now) {
        m_asks.clear();
        next();
        if (!now.isEmpty())
            enrol();
    });
}

Authority::~Authority()
{
    m_helper.disconnect(this);
    m_helper.kill();
    m_helper.waitForFinished(300);
}

void Authority::enrol()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected())
        return;
    bus.registerObject(s(PATH), this, QDBusConnection::ExportAllSlots);

    const auto tell = [this](const Party &subject) {
        QDBusMessage m = QDBusMessage::createMethodCall(s(POLKIT), s("/org/freedesktop/PolicyKit1/Authority"),
                                                        s("org.freedesktop.PolicyKit1.Authority"), s("RegisterAuthenticationAgent"));
        m.setArguments({QVariant::fromValue(subject), QLocale().name(), s(PATH)});
        auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [w] {
            w->deleteLater();
            if (w->isError())
                qWarning("authority: %s", qPrintable(w->error().message()));
        });
    };
    const QString id = qEnvironmentVariable("XDG_SESSION_ID");
    if (!id.isEmpty()) {
        tell({s("unix-session"), {{s("session-id"), id}}});
        return;
    }
    // Which session this is, as logind counts them.
    QDBusMessage m = QDBusMessage::createMethodCall(s("org.freedesktop.login1"), s("/org/freedesktop/login1"),
                                                    s("org.freedesktop.login1.Manager"), s("GetSessionByPID"));
    m.setArguments({uint(getpid())});
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [tell, w] {
        w->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            qWarning("authority: no session: %s", qPrintable(r.error().message()));
            return;
        }
        const QString id = QDBusInterface(s("org.freedesktop.login1"), r.value().path(), s("org.freedesktop.login1.Session"),
                                          QDBusConnection::systemBus()).property("Id").toString();
        if (!id.isEmpty())
            tell({s("unix-session"), {{s("session-id"), id}}});
    });
}

/* Anybody on the bus who can find this could otherwise put a window of theirs
   in front of somebody, with words of theirs, that asks for a password. */
bool Authority::fromPolkit()
{
    const QString owner = connection().interface()->serviceOwner(s(POLKIT)).value();
    if (!owner.isEmpty() && message().service() == owner)
        return true;
    sendErrorReply(s("org.freedesktop.PolicyKit1.Error.NotAuthorized"), s("Only polkit asks here."));
    return false;
}

QString Authority::whom(const QList<Party> &parties, uint me)
{
    QString first;
    for (const Party &p : parties) {
        if (p.kind != QLatin1String("unix-user"))
            continue;
        const uint uid = p.details.value(s("uid")).toUInt();
        const passwd *w = getpwuid(uid);
        if (!w)
            continue;
        const QString name = QString::fromLocal8Bit(w->pw_name);
        if (uid == me)
            return name;
        // root has no password here; anybody else comes before.
        if (first.isEmpty() || (first == QLatin1String("root") && uid))
            first = name;
    }
    return first;
}

QString Authority::plain(const QString &action, const QString &text, const QString &unit)
{
    if (action == QLatin1String("net.reactivated.fprint.device.enroll"))
        return s("Change which fingers this computer knows");
    if (action == QLatin1String("org.freedesktop.systemd1.manage-units")) {
        if (unit == QLatin1String("symbiote-finger@on.service"))
            return s("Let a finger stand for the password in a terminal");
        if (unit == QLatin1String("symbiote-finger@off.service"))
            return s("Ask for the password in a terminal, and not a finger");
    }
    return text;
}

QString Authority::line(const QString &raw, QString *kind)
{
    const int cut = raw.indexOf(u' ');
    *kind = cut < 0 ? raw : raw.left(cut);
    const QByteArray in = (cut < 0 ? QString() : raw.mid(cut + 1)).toUtf8();
    QByteArray out;                     // it is escaped as a C string is
    for (qsizetype i = 0; i < in.size(); ++i) {
        if (in[i] != '\\' || i + 1 == in.size()) { out += in[i]; continue; }
        const char c = in[++i];
        if (c >= '0' && c <= '7') {
            int v = 0, n = 0;
            for (; n < 3 && i < in.size() && in[i] >= '0' && in[i] <= '7'; ++n, ++i)
                v = v * 8 + in[i] - '0';
            --i;
            out += char(v);
        } else {
            out += c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c;
        }
    }
    return QString::fromUtf8(out).trimmed();
}

void Authority::BeginAuthentication(const QString &action, const QString &text, const QString &,
                                    const QMap<QString, QString> &details, const QString &cookie, const QList<Party> &identities)
{
    if (!fromPolkit())
        return;
    const QString who = whom(identities, getuid());
    if (who.isEmpty()) {
        sendErrorReply(s("org.freedesktop.PolicyKit1.Error.Failed"), s("Nobody here may allow that."));
        return;
    }
    setDelayedReply(true);
    m_asks.append({action, text, cookie, who, details, message()});
    if (m_asks.size() == 1)
        next();
}

void Authority::CancelAuthentication(const QString &cookie)
{
    if (!fromPolkit())
        return;
    for (qsizetype i = 0; i < m_asks.size(); ++i) {
        if (m_asks[i].cookie != cookie)
            continue;
        QDBusConnection::systemBus().send(m_asks[i].call.createErrorReply(s("org.freedesktop.PolicyKit1.Error.Cancelled"), s("It was called off.")));
        m_asks.removeAt(i);
        if (i == 0)
            next();
        return;
    }
}

/** The one in front, or none. */
void Authority::next()
{
    m_question.clear();
    if (m_helper.state() != QProcess::NotRunning) {
        m_helper.kill();
        m_helper.waitForFinished(500);
    }
    if (m_asks.isEmpty()) {
        emit changed();
        return;
    }
    const Ask &a = m_asks.first();
    /* Who wants it, as the kernel knows it and not as it calls itself. */
    const QString pid = a.details.value(s("polkit.caller-pid"), a.details.value(s("polkit.subject-pid")));
    QString program;
    bool number = false;
    if (pid.toInt(&number) > 0 && number)
        program = QFileInfo(QFile::symLinkTarget(s("/proc/%1/exe").arg(pid))).fileName();
    set({{"message", plain(a.action, a.message, a.details.value(s("unit")))}, {"action", a.action}, {"who", a.who}, {"program", program},
         {"command", a.details.value(s("command_line"))}, {"prompt", s("Password")}, {"hidden", true}, {"busy", true}});
    begin();
}

void Authority::begin()
{
    m_heard.clear();
    m_helper.start(s(HELPER), {m_asks.first().who});
    // By its input, where nobody else can read it in the list of programs.
    m_helper.write(m_asks.first().cookie.toUtf8() + '\n');
}

void Authority::hear()
{
    m_heard += m_helper.readAllStandardOutput();
    for (qsizetype n; (n = m_heard.indexOf('\n')) >= 0;) {
        const QString raw = QString::fromUtf8(m_heard.left(n));
        m_heard.remove(0, n + 1);
        if (m_asks.isEmpty())
            return;
        QString kind;
        const QString text = line(raw, &kind);
        if (kind == QLatin1String("PAM_PROMPT_ECHO_OFF") || kind == QLatin1String("PAM_PROMPT_ECHO_ON")) {
            QString prompt = text;
            while (prompt.endsWith(u':') || prompt.endsWith(u' '))
                prompt.chop(1);
            set({{"prompt", prompt.isEmpty() ? s("Password") : prompt}, {"hidden", kind == QLatin1String("PAM_PROMPT_ECHO_OFF")}, {"busy", false}});
        } else if (kind == QLatin1String("PAM_ERROR_MSG") || kind == QLatin1String("PAM_TEXT_INFO")) {
            set({{"said", text}});
            m_helper.write("\n");
        } else if (kind == QLatin1String("SUCCESS")) {
            over(true);
            return;
        } else if (kind == QLatin1String("FAILURE")) {
            over(false);
            return;
        }
    }
}

void Authority::answer(const QString &text)
{
    if (m_asks.isEmpty() || m_question.value(s("busy")).toBool())
        return;
    QByteArray line = text.toUtf8();
    line.replace('\n', ' ');
    set({{"busy", true}, {"said", QString()}});
    line += '\n';
    m_helper.write(line);
    line.fill(0);
}

void Authority::cancel()
{
    if (m_asks.isEmpty())
        return;
    const Ask a = m_asks.takeFirst();
    QDBusConnection::systemBus().send(a.call.createErrorReply(s("org.freedesktop.PolicyKit1.Error.Cancelled"), s("They said no.")));
    next();
}

/** One try is over. */
void Authority::over(bool yes)
{
    if (yes || ++m_asks.first().tries >= TRIES) {
        done(yes);
        return;
    }
    m_question.insert(s("busy"), true);
    m_helper.blockSignals(true);
    m_helper.kill();
    m_helper.waitForFinished(500);
    m_helper.readAllStandardOutput();
    m_helper.blockSignals(false);
    set({{"bad", m_asks.first().tries}, {"said", QString()}});
    begin();
}

void Authority::done(bool yes)
{
    const Ask a = m_asks.takeFirst();
    // The helper has told polkit already; this only says that it is over.
    QDBusConnection::systemBus().send(yes ? a.call.createReply()
        : a.call.createErrorReply(s("org.freedesktop.PolicyKit1.Error.Failed"), s("The password was not right.")));
    if (yes)
        m_helper.waitForFinished(500);
    next();
}

void Authority::set(const QVariantMap &more)
{
    for (auto i = more.cbegin(); i != more.cend(); ++i)
        m_question.insert(i.key(), i.value());
    emit changed();
}
