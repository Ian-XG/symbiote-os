#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QVariantList>

/*
 * Who is coming in: the conversation with greetd behind the sign-in screen.
 *
 * greetd runs as root and does the checking, through PAM. This side only
 * carries questions one way and answers the other, over the socket named in
 * GREETD_SOCK: a length in four bytes, then that much JSON. Nothing here ever
 * learns whether a password was right in any other way than greetd saying so.
 *
 * An account without a password is let in without a question, and that is how it
 * is told apart: nobody but root can read which ones those are.
 */
class Greeter : public QObject
{
    Q_OBJECT
    /** [{ name, full }], the last one to have come in first. */
    Q_PROPERTY(QVariantList people READ people CONSTANT)
    Q_PROPERTY(QString who READ who NOTIFY changed)
    /** "wait", "ask", "open" (nothing to ask), "shut" (not let in, whatever is
        typed), "in" (on the way) or "lost" (greetd is not there). */
    Q_PROPERTY(QString state READ state NOTIFY changed)
    /** What PAM calls what it wants to know, without its colon. */
    Q_PROPERTY(QString question READ question NOTIFY changed)
    Q_PROPERTY(bool secret READ secret NOTIFY changed)
    /** The answer was not right. */
    Q_PROPERTY(QString error READ error NOTIFY changed)
    /** Something PAM wanted said. */
    Q_PROPERTY(QString note READ note NOTIFY changed)
    Q_PROPERTY(QString keyboard READ keyboard CONSTANT)
    /** Caps Lock is on, as far as the last letter typed tells. */
    Q_PROPERTY(bool caps READ caps NOTIFY capsChanged)

public:
    explicit Greeter(QObject *parent = nullptr);

    QVariantList people() const { return m_people; }
    QString who() const { return m_next; }
    QString state() const { return m_state; }
    QString question() const { return m_question; }
    bool secret() const { return m_secret; }
    QString error() const { return m_error; }
    QString note() const { return m_note; }
    QString keyboard() const { return m_keyboard; }
    bool caps() const { return m_caps; }
    bool eventFilter(QObject *to, QEvent *e) override;

    /** This one. Drops whatever was being asked of somebody else. */
    Q_INVOKABLE void choose(const QString &name);
    Q_INVOKABLE void answer(const QString &text);
    /** Come in, where nothing had to be asked. */
    Q_INVOKABLE void enter();

    Q_INVOKABLE void powerOff();
    Q_INVOKABLE void restart();

signals:
    void changed();
    void capsChanged();
    /** The answer was wrong, once each time. */
    void refused();
    /** greetd starts the desktop as soon as this process is gone. */
    void done();
    void lost();

private:
    void send(const QJsonObject &what);
    void heard();
    void take(const QJsonObject &said);
    void ask();
    void readPeople();
    void become(const QString &state);

    // What the next answer from greetd is an answer to.
    enum class Turn { None, Create, Answer, Cancel, Start };

    QLocalSocket m_line;
    QByteArray m_heard;
    Turn m_turn = Turn::None;
    QVariantList m_people;
    QString m_who, m_next, m_state, m_question, m_error, m_note, m_keyboard;
    bool m_secret = true;
    bool m_again = false;       // a session is open that has to be closed first
    bool m_caps = false;
};
