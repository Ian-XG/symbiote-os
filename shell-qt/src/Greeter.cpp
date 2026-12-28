#include "Greeter.h"

#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QProcess>

#include <cstring>

namespace {

const auto SESSION = "/usr/local/bin/symbiote-session";

QString lastFile()
{
    return qEnvironmentVariable("SYMBIOTE_SIGNIN_DIR", QStringLiteral("/var/lib/symbiote-signin"))
           + QStringLiteral("/last");
}

} // namespace

Greeter::Greeter(QObject *parent) : QObject(parent), m_state(QStringLiteral("wait"))
{
    readPeople();
    qApp->installEventFilter(this);
    m_keyboard = qEnvironmentVariable("XKB_DEFAULT_LAYOUT").section(QLatin1Char(','), 0, 0).toUpper();

    connect(&m_line, &QLocalSocket::readyRead, this, &Greeter::heard);
    connect(&m_line, &QLocalSocket::disconnected, this, [this] {
        // After the last yes it is greetd that hangs up, and that is as it should be.
        if (m_state == QLatin1String("in"))
            return;
        become(QStringLiteral("lost"));
        emit lost();
    });
    connect(&m_line, &QLocalSocket::errorOccurred, this, [this](QLocalSocket::LocalSocketError e) {
        if (e == QLocalSocket::PeerClosedError || m_state == QLatin1String("in"))
            return;
        qWarning("sign-in: greetd cannot be reached: %s", qPrintable(m_line.errorString()));
        become(QStringLiteral("lost"));
        emit lost();
    });
    m_line.connectToServer(qEnvironmentVariable("GREETD_SOCK"));
}

/* Whoever is a person: an ordinary number, and a shell to work in. */
void Greeter::readPeople()
{
    QFile last(lastFile());
    const QString before = last.open(QIODevice::ReadOnly) ? QString::fromUtf8(last.readLine(256)).trimmed() : QString();

    QFile f(qEnvironmentVariable("SYMBIOTE_PASSWD", QStringLiteral("/etc/passwd")));
    if (!f.open(QIODevice::ReadOnly))
        return;
    for (const QString &line : QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))) {
        const QStringList p = line.split(QLatin1Char(':'));
        if (p.size() < 7)
            continue;
        const int uid = p[2].toInt();
        if (uid < 1000 || uid >= 60000 || p[6].endsWith(QLatin1String("nologin")) || p[6].endsWith(QLatin1String("false")))
            continue;
        const QString full = p[4].section(QLatin1Char(','), 0, 0).trimmed();
        const QVariantMap one{{QStringLiteral("name"), p[0]}, {QStringLiteral("full"), full.isEmpty() ? p[0] : full}};
        if (p[0] == before)
            m_people.prepend(one);
        else
            m_people.append(one);
    }
}

/* Wayland says which keys are down, not which lights are on. A letter gives it
   away: large without Shift, or small with it. */
bool Greeter::eventFilter(QObject *to, QEvent *e)
{
    if (e->type() == QEvent::KeyPress) {
        const auto *k = static_cast<QKeyEvent *>(e);
        bool now = m_caps;
        if (k->key() == Qt::Key_CapsLock) {
            now = !now;
        } else if (k->text().size() == 1 && k->text()[0].isLetter()) {
            const QChar c = k->text()[0];
            if (c.isUpper() != c.isLower())
                now = c.isUpper() != k->modifiers().testFlag(Qt::ShiftModifier);
        }
        if (now != m_caps) {
            m_caps = now;
            // Not from inside the event: a binding may move what it is going to.
            QMetaObject::invokeMethod(this, &Greeter::capsChanged, Qt::QueuedConnection);
        }
    }
    return QObject::eventFilter(to, e);
}

void Greeter::become(const QString &state)
{
    m_state = state;
    emit changed();
}

void Greeter::send(const QJsonObject &what)
{
    const QByteArray body = QJsonDocument(what).toJson(QJsonDocument::Compact);
    const quint32 size = quint32(body.size());      // in the machine's own order
    m_line.write(reinterpret_cast<const char *>(&size), sizeof size);
    m_line.write(body);
}

void Greeter::choose(const QString &name)
{
    if (m_state == QLatin1String("in") || m_state == QLatin1String("lost"))
        return;
    m_error.clear();
    m_note.clear();
    m_next = name;
    /* greetd answers one thing at a time. If it is still busy with somebody
       else, this one waits for that answer; see take(). */
    if (m_turn == Turn::None)
        ask();
    else
        emit changed();
}

void Greeter::ask()
{
    if (m_state == QLatin1String("ask") || m_state == QLatin1String("open") || m_again) {
        // Something is open already. It has to be closed before the next one.
        m_again = false;
        m_state = QStringLiteral("wait");
        m_turn = Turn::Cancel;
        send({{QStringLiteral("type"), QStringLiteral("cancel_session")}});
        emit changed();
        return;
    }
    m_who = m_next;
    m_turn = Turn::Create;
    send({{QStringLiteral("type"), QStringLiteral("create_session")}, {QStringLiteral("username"), m_who}});
    become(QStringLiteral("wait"));
}

void Greeter::answer(const QString &text)
{
    if (m_state != QLatin1String("ask") || m_turn != Turn::None)
        return;
    m_error.clear();
    m_turn = Turn::Answer;
    send({{QStringLiteral("type"), QStringLiteral("post_auth_message_response")}, {QStringLiteral("response"), text}});
    become(QStringLiteral("wait"));
}

void Greeter::enter()
{
    if (m_state != QLatin1String("open") || m_turn != Turn::None)
        return;
    m_turn = Turn::Start;
    send({{QStringLiteral("type"), QStringLiteral("start_session")},
          {QStringLiteral("cmd"), QJsonArray{QString::fromLatin1(SESSION)}},
          {QStringLiteral("env"), QJsonArray{}}});
    become(QStringLiteral("in"));
}

void Greeter::heard()
{
    m_heard += m_line.readAll();
    while (m_heard.size() >= 4) {
        quint32 size;
        std::memcpy(&size, m_heard.constData(), sizeof size);
        if (size > 1024 * 1024) {       // not greetd's language
            m_line.abort();
            return;
        }
        if (quint32(m_heard.size()) < 4 + size)
            return;
        const QJsonObject said = QJsonDocument::fromJson(m_heard.mid(4, int(size))).object();
        m_heard.remove(0, int(4 + size));
        take(said);
    }
}

void Greeter::take(const QJsonObject &said)
{
    const Turn turn = m_turn;
    m_turn = Turn::None;
    const QString type = said.value(QLatin1String("type")).toString();
    const bool other = !m_next.isEmpty() && m_next != m_who;    // chosen meanwhile

    if (type == QLatin1String("auth_message")) {
        const QString kind = said.value(QLatin1String("auth_message_type")).toString();
        QString text = said.value(QLatin1String("auth_message")).toString().trimmed();
        if (other) {
            m_again = true;
            ask();
            return;
        }
        if (kind == QLatin1String("info") || kind == QLatin1String("error")) {
            // Said, not asked. It still wants to be told that it was heard.
            m_note = text;
            m_turn = Turn::Answer;
            send({{QStringLiteral("type"), QStringLiteral("post_auth_message_response")}});
            emit changed();
            return;
        }
        while (text.endsWith(QLatin1Char(':')))
            text.chop(1);
        m_question = text.isEmpty() ? QStringLiteral("Password") : text;
        m_secret = kind != QLatin1String("visible");
        become(QStringLiteral("ask"));
        return;
    }

    if (type == QLatin1String("success")) {
        if (turn == Turn::Cancel || other) {
            m_again = other && turn != Turn::Cancel;
            m_state = QStringLiteral("wait");
            ask();
            return;
        }
        if (turn == Turn::Start) {
            QFile last(lastFile());
            if (last.open(QIODevice::WriteOnly))
                last.write(m_who.toUtf8() + '\n');
            // For symbiote-signin, which otherwise asks again on the console.
            QFile mark(qEnvironmentVariable("SYMBIOTE_SIGNIN_DONE"));
            if (!mark.fileName().isEmpty() && !mark.open(QIODevice::WriteOnly))
                qWarning("sign-in: %s could not be written", qPrintable(mark.fileName()));
            emit done();
            return;
        }
        // Let in. Answered, straight on; never asked, only when they say so.
        become(QStringLiteral("open"));
        if (turn == Turn::Answer)
            enter();
        return;
    }

    // An error. The session it belongs to is closed, and another one opened.
    if (turn == Turn::Cancel) {         // there was none to close
        m_state = QStringLiteral("wait");
        ask();
        return;
    }
    if (said.value(QLatin1String("error_type")).toString() == QLatin1String("auth_error")) {
        if (turn == Turn::Create) {
            // Refused before being asked anything: asking again would go round for ever.
            m_error = QStringLiteral("This account cannot come in here.");
            m_state = QStringLiteral("shut");
            m_again = true;
            emit changed();
            return;
        }
        m_error = QStringLiteral("That is not the password.");
    } else {
        m_error = said.value(QLatin1String("description")).toString();
        qWarning("sign-in: %s", qPrintable(m_error));
        if (turn == Turn::Create) {
            m_state = QStringLiteral("shut");
            m_again = true;
            emit changed();
            return;
        }
    }
    emit refused();
    m_again = true;
    ask();
}

void Greeter::powerOff() { QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("poweroff")}); }
void Greeter::restart() { QProcess::startDetached(QStringLiteral("systemctl"), {QStringLiteral("reboot")}); }
