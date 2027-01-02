#pragma once

#include <QObject>
#include <QProcess>

/*
 * Shutdown, restart, log out.
 *
 * The shell had no way to turn the machine off. On a live image the only exit
 * was holding the power button, which on a laptop running from a USB stick is
 * how you corrupt the stick.
 *
 * systemctl talks to logind, which authorises through polkit; the rule shipped
 * in /etc/polkit-1/rules.d grants these three to the operator. Nothing here
 * runs through a shell, so no argument can be interpreted as one.
 */
class PowerActions : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    /* Lock and capture are not systemctl verbs; they are the session's own
       helpers, and they run detached so the shell is not their parent. */
    Q_INVOKABLE void lockScreen()
    {
        QProcess::startDetached(QStringLiteral("symbiote-lock"), {});
    }
    Q_INVOKABLE void screenshot(const QString &mode)
    {
        QProcess::startDetached(QStringLiteral("symbiote-shot"), {mode});
    }
    /** What can be done with a picture that was just taken. */
    Q_INVOKABLE void withPicture(const QString &what, const QString &path)
    {
        if (what == QLatin1String("edit"))
            QProcess::startDetached(QStringLiteral("symbiote-app"), {QStringLiteral("capture"), path});
        else if (what == QLatin1String("show"))
            QProcess::startDetached(QStringLiteral("symbiote-app"), {QStringLiteral("files"), QStringLiteral("--select"), path});
        else if (what == QLatin1String("send"))
            QProcess::startDetached(QStringLiteral("symbiote-drop"), {path});
        else if (what == QLatin1String("delete"))
            QProcess::startDetached(QStringLiteral("gio"), {QStringLiteral("trash"), path});
    }

    Q_INVOKABLE void powerOff() { run(QStringLiteral("poweroff")); }
    Q_INVOKABLE void sleep()    { run(QStringLiteral("suspend")); }
    Q_INVOKABLE void restart()  { run(QStringLiteral("reboot")); }
    /* Ends the compositor, and everything on the screen with it. greetd is told
       that the session is over and shows the sign-in screen; on the live image,
       where there is one operator and nobody to ask, it starts a fresh one. */
    Q_INVOKABLE void logOut()   { QProcess::startDetached(QStringLiteral("labwc"), {QStringLiteral("--exit")}); }

private:
    void run(const QString &verb)
    {
        QProcess::startDetached(QStringLiteral("systemctl"), {verb});
    }
};
