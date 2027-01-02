#pragma once

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>

/*
 * The light of the monitors on a cable.
 *
 * They have no backlight in /sys. Most of them take it over the cable itself
 * (DDC/CI), as the buttons below the screen would, and ddcutil knows how to
 * talk to each. It is slow, so nothing is asked unless there is such a screen,
 * and while one change is on its way only the last one waits.
 */
class Monitors : public QObject
{
    Q_OBJECT
public:
    struct One { QString bus, name; int now = 0, most = 100; };

    explicit Monitors(QObject *parent = nullptr);

    const QList<One> &all() const { return m_all; }
    /** Per cent. */
    int light(const QString &bus) const;
    void setLight(const QString &bus, int percent);
    /** Look for them again, as when a cable went in. */
    void look();

    /** What `ddcutil detect --brief` says: those that answer, without a light yet. */
    static QList<One> read(const QString &said);
    /** What `ddcutil getvcp 10 --brief` says; false when it has no such thing. */
    static bool readLight(const QString &said, int &now, int &most);
    /** Something other than the screen of a laptop is plugged in. */
    static bool outside(const QString &drm = QStringLiteral("/sys/class/drm"));

signals:
    /** Others are there, or none. */
    void changed();
    void lightChanged();

private:
    void ask(QList<One> left, QList<One> good);
    void send(const QString &bus);

    QList<One> m_all;
    /** What each was asked for last, and has not got yet */
    QHash<QString, int> m_wanted, m_sending;
    QTimer m_soon;
    bool m_looking = false, m_again = false;
};
