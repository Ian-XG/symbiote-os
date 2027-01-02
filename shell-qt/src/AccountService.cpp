#include "AccountService.h"

#include <QTimer>

#include <pwd.h>
#include <unistd.h>

AccountService::AccountService(QObject *parent)
    : QObject(parent)
    , m_program(qEnvironmentVariable("SYMBIOTE_PASSWD_PROGRAM", QStringLiteral("passwd")))
{
    if (const passwd *me = getpwuid(getuid())) {
        m_user = QString::fromLocal8Bit(me->pw_name);
        m_name = QString::fromUtf8(me->pw_gecos).section(QLatin1Char(','), 0, 0).trimmed();
    }
    if (m_name.isEmpty())
        m_name = m_user;

    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    m_look.setProcessEnvironment(env);
    m_change.setProcessEnvironment(env);
    m_change.setProcessChannelMode(QProcess::MergedChannels);

    connect(&m_look, &QProcess::finished, this, [this](int code) {
        // "ana P 2026-12-28 0 99999 7 -1": P is one, NP is none, L is locked.
        const QString how = QString::fromUtf8(m_look.readAllStandardOutput()).section(QLatin1Char(' '), 1, 1);
        m_has = code != 0 ? QString() : how == QLatin1String("NP") ? QStringLiteral("no") : QStringLiteral("yes");
        emit changed();
    });
    connect(&m_change, &QProcess::finished, this, [this](int code, QProcess::ExitStatus how) {
        const QString said = QString::fromUtf8(m_change.readAll());
        m_saved = code == 0 && how == QProcess::NormalExit;
        m_error = m_saved ? QString() : plain(said);
        emit changed();
        look();
        // On the live system the consoles open by themselves, which was fine
        // while there was no password. It does nothing on an installed one.
        if (m_saved)
            QProcess::startDetached(QStringLiteral("sudo"), {QStringLiteral("-n"), QStringLiteral("/usr/local/bin/symbiote-consoles")});
    });
    connect(&m_change, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        m_error = QStringLiteral("The program that changes passwords is missing.");
        emit changed();
    });
    look();
}

void AccountService::look()
{
    if (m_look.state() == QProcess::NotRunning)
        m_look.start(m_program, {QStringLiteral("-S")});
}

void AccountService::clear()
{
    // It may have been changed somewhere else, as in a terminal.
    if (!busy()) look();
    if (m_error.isEmpty() && !m_saved)
        return;
    m_error.clear();
    m_saved = false;
    emit changed();
}

QString AccountService::plain(const QString &said)
{
    const auto has = [&said](const char *what) { return said.contains(QLatin1String(what), Qt::CaseInsensitive); };
    // It ends with "password unchanged" whatever the reason, so that says nothing.
    if (has("longer password") || has("too short"))
        return QStringLiteral("That is too short. Six characters is the least.");
    if (has("has not been changed") || has("is the same as") || has("already used"))
        return QStringLiteral("That is the password you have now.");
    if (has("too similar") || has("too simple") || has("palindrome") || has("case changes") || has("rotated"))
        return QStringLiteral("That is too easy to guess, or too close to the one you have now.");
    if (has("Authentication failure") || has("Authentication token manipulation"))
        return QStringLiteral("The current password is not right.");
    if (has("lock busy") || has("try again later"))
        return QStringLiteral("Something else is changing accounts. Try again in a moment.");
    return QStringLiteral("The password was not changed.");
}

void AccountService::change(const QString &now, const QString &wanted, const QString &again)
{
    if (busy())
        return;
    m_saved = false;
    m_error.clear();
    if (wanted.isEmpty())
        m_error = QStringLiteral("Write the new password.");
    else if (wanted != again)
        m_error = QStringLiteral("The two new passwords are not the same.");
    else if (wanted.contains(QLatin1Char('\n')) || now.contains(QLatin1Char('\n')))
        m_error = QStringLiteral("A password is one line.");
    if (!m_error.isEmpty()) {
        emit changed();
        return;
    }
    m_change.start(m_program, QStringList());
    // It asks for the present one only where there is one.
    QByteArray answers;
    if (m_has != QLatin1String("no"))
        answers += now.toUtf8() + '\n';
    answers += wanted.toUtf8() + '\n' + wanted.toUtf8() + '\n';
    m_change.write(answers);
    m_change.closeWriteChannel();
    // Refused, it asks again, finds nothing more to read, and ends. If not:
    QTimer::singleShot(20000, &m_change, [this] {
        if (busy())
            m_change.kill();
    });
    emit changed();
}
