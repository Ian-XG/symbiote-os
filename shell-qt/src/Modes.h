#pragma once

#include <QDBusContext>
#include <QObject>
#include <QProcess>
#include <QVariantList>

/*
 * How hard the machine works: saver, balanced or performance.
 *
 * power-profiles-daemon knows which of them this machine has and how each is
 * asked of its processor, and remembers the choice. Where it is not there, or
 * the machine has only one, there is nothing to choose and nothing is shown.
 */
class Modes : public QObject, protected QDBusContext
{
    Q_OBJECT
    /** [{ v, t }], the quietest first; empty where there is no choice */
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    Q_PROPERTY(QString now READ now NOTIFY changed)
    /** Why performance is held back at the moment, in words, or "" */
    Q_PROPERTY(QString held READ held NOTIFY changed)

public:
    explicit Modes(QObject *parent = nullptr);

    QVariantList list() const { return m_list.size() > 1 ? m_list : QVariantList(); }
    QString now() const { return m_now; }
    QString held() const { return m_held; }

    Q_INVOKABLE void set(const QString &mode);
    /** What is done when nobody is there was changed: whoever watches starts again. */
    Q_INVOKABLE void idleChanged() { QProcess::startDetached(QStringLiteral("symbiote-idle"), {QStringLiteral("--again")}); }

signals:
    void changed();
    void refused(const QString &why);

private slots:
    void news(const QString &face, const QVariantMap &what, const QStringList &gone);
    void owned(const QString &name, const QString &before, const QString &after);

private:
    void ask();
    void take(const QVariantMap &all);

    QVariantList m_list;
    QString m_now, m_held;
};
