#pragma once

#include <QObject>
#include <QStringList>

class Desk;

/*
 * Starts things for the apps that are held to what they need.
 *
 * Reader, Pictures, Player and the others that open what strangers send run
 * inside an AppArmor profile (etc/apparmor.d/symbiote-*). "Open with" and a link
 * start something that is not in it, and if they could do that themselves,
 * whoever got the better of one of them could too, with a file of their own
 * making or a PATH of their own. So they ask the desktop, which starts what is
 * installed, and nothing that only the asker says is a program.
 */
class Starter : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.symbiote.Start")

public:
    /** In the desktop: answers on the session's bus. */
    explicit Starter(QObject *parent = nullptr);

    /** In an app: it is held, and has to ask. */
    static bool held();
    /** Asks the desktop. False when it does not answer or says no. */
    static bool ask(const char *what, const QVariantList &args);

    /** What may be said to one of our own apps: files, and a few words. */
    static bool fitting(const QString &app, const QStringList &args);
    /** An entry of a menu that was installed, and runs in a window. */
    static bool installed(const QString &file);
    /** A page or an address, and nothing that starts a program. */
    static bool page(const QString &url);

public slots:
    Q_SCRIPTABLE bool App(const QString &name, const QStringList &args);
    Q_SCRIPTABLE bool With(const QString &file, const QStringList &paths);
    Q_SCRIPTABLE bool Open(const QString &path);
    Q_SCRIPTABLE bool Page(const QString &url);
    Q_SCRIPTABLE bool Send(const QStringList &paths);

signals:
    /** What was asked for did not work, which the asker no longer hears. */
    void trouble(const QString &why);

private:
    Desk *desk();
    Desk *m_desk = nullptr;
};
