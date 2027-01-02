#pragma once

#include <QDBusContext>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusServiceWatcher>
#include <QObject>
#include <QProcess>
#include <QVariantMap>

class QDBusArgument;

/*
 * The administrator's password, asked for by programs.
 *
 * A program that wants something only an administrator may do, such as writing
 * an image to a drive, asks polkit, and polkit asks whoever said they would
 * ask the person. With nobody registered the answer is a no without a word.
 *
 * What is typed goes straight to polkit's own small program, which is the one
 * that checks it with PAM and tells polkit. Nothing here can say yes.
 */
class Authority : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.PolicyKit1.AuthenticationAgent")
    /** message, who (whose password), program, command, prompt, hidden, said,
        bad (the last one was wrong), busy. Empty when nothing is asked. */
    Q_PROPERTY(QVariantMap question READ question NOTIFY changed)

public:
    /* (sa{sv}), which is both who asks and whose password will do. */
    struct Party { QString kind; QVariantMap details; };

    explicit Authority(QObject *parent = nullptr);
    ~Authority() override;

    /** Tell polkit that this is who to ask. */
    void enrol();
    QVariantMap question() const { return m_question; }
    Q_INVOKABLE void answer(const QString &text);
    Q_INVOKABLE void cancel();

    /** Whose password to ask for: mine if it will do, or the first that does. */
    static QString whom(const QList<Party> &parties, uint me);
    /** One line of polkit's helper: what it is, and the words. */
    /** What is asked for in words a person knows, where the program's own are
        about its insides; otherwise those. */
    static QString plain(const QString &action, const QString &text, const QString &unit);
    static QString line(const QString &raw, QString *kind);

signals:
    void changed();

public slots:
    // org.freedesktop.PolicyKit1.AuthenticationAgent
    void BeginAuthentication(const QString &action, const QString &message, const QString &icon,
                             const QMap<QString, QString> &details, const QString &cookie,
                             const QList<Authority::Party> &identities);
    void CancelAuthentication(const QString &cookie);

private:
    struct Ask { QString action, message, cookie, who; QMap<QString, QString> details; QDBusMessage call; int tries = 0; };
    bool fromPolkit();
    void next();
    void begin();
    void hear();
    void over(bool yes);
    void done(bool yes);
    void set(const QVariantMap &more);

    QList<Ask> m_asks;
    QVariantMap m_question;
    QProcess m_helper;
    QByteArray m_heard;
    QDBusServiceWatcher m_there;
};

Q_DECLARE_METATYPE(Authority::Party)
Q_DECLARE_METATYPE(QList<Authority::Party>)
QDBusArgument &operator<<(QDBusArgument &a, const Authority::Party &p);
const QDBusArgument &operator>>(const QDBusArgument &a, Authority::Party &p);
