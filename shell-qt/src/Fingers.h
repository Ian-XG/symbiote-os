#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QVariantList>

#include <functional>

/*
 * Fingers that open the screen in place of the password.
 *
 * fprintd reads them and keeps them, as root; this asks it. The pictures of a
 * finger never come here. The password stays: a finger can be refused, and one
 * is asked for the password after the computer was off.
 */
class Fingers : public QObject
{
    Q_OBJECT
    /** There is a reader, and something that speaks with it. */
    Q_PROPERTY(bool present READ present NOTIFY changed)
    Q_PROPERTY(QString reader READ reader NOTIFY changed)
    /** [{ v, t }]: the ones it knows, and the ones it does not. */
    Q_PROPERTY(QVariantList known READ known NOTIFY changed)
    Q_PROPERTY(QVariantList others READ others NOTIFY changed)
    /** The one being learnt, or "". */
    Q_PROPERTY(QString learning READ learning NOTIFY changed)
    /** It has the reader, and the finger can go on it. */
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(int step READ step NOTIFY changed)
    Q_PROPERTY(int steps READ steps NOTIFY changed)
    /** What to do with the finger, in words. */
    Q_PROPERTY(QString say READ say NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool locks READ locks WRITE setLocks NOTIFY changed)
    Q_PROPERTY(bool sudo READ sudo NOTIFY changed)

public:
    explicit Fingers(QObject *parent = nullptr);
    ~Fingers() override;

    bool present() const { return !m_at.isEmpty(); }
    QString reader() const { return m_reader; }
    QVariantList known() const;
    QVariantList others() const;
    QString learning() const { return m_learning; }
    bool ready() const { return m_started; }
    int step() const { return m_step; }
    int steps() const { return m_steps; }
    QString say() const { return m_say; }
    QString error() const { return m_error; }
    bool locks() const;
    void setLocks(bool on);
    bool sudo() const;

    Q_INVOKABLE void look();
    Q_INVOKABLE void learn(const QString &finger);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void forget(const QString &finger);
    /** It asks for the password. */
    Q_INVOKABLE void setSudo(bool on);

    static QString name(const QString &finger);

signals:
    void changed();
    /** One more finger is known. */
    void learnt(const QString &finger);

private slots:
    void status(const QString &result, bool done);

private:
    void ask(const QString &method, const QVariantList &args, int ms, const std::function<void(const QVariantList &, const QString &)> &then);
    void letGo();
    static QString plain(const QString &error);

    QDBusConnection m_bus;
    QString m_at, m_reader, m_learning, m_say, m_error;
    QStringList m_known;
    bool m_swipe = false, m_started = false, m_claimed = false;
    int m_step = 0, m_steps = 0, m_turn = 0;
};
