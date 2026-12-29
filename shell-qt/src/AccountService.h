#pragma once

#include <QObject>
#include <QProcess>

/*
 * Whose desktop this is, and their password.
 *
 * The password is changed by passwd, the program that does it in a terminal,
 * which asks for the present one and keeps the rules there are. What is typed
 * goes to it through a pipe: never as an argument, which anybody could read in
 * the list of processes.
 */
class AccountService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString user READ user CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)
    /** "yes", "no", or "" when it could not be read. */
    Q_PROPERTY(QString hasPassword READ hasPassword NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    /** How the last change went: what was wrong with it, or "". */
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool saved READ saved NOTIFY changed)

public:
    explicit AccountService(QObject *parent = nullptr);

    QString user() const { return m_user; }
    QString name() const { return m_name; }
    QString hasPassword() const { return m_has; }
    bool busy() const { return m_change.state() != QProcess::NotRunning; }
    QString error() const { return m_error; }
    bool saved() const { return m_saved; }

    Q_INVOKABLE void change(const QString &now, const QString &wanted, const QString &again);
    /** Forget how the last one went. */
    Q_INVOKABLE void clear();

    /** What passwd said, in the words of this desktop. */
    static QString plain(const QString &said);

signals:
    void changed();

private:
    void look();

    QString m_program;
    QString m_user;
    QString m_name;
    QString m_has;
    QString m_error;
    bool m_saved = false;
    QProcess m_look;
    QProcess m_change;
};
