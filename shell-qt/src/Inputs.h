#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantMap>

/*
 * The mouse, the touchpad, and how the keys behave.
 *
 * The compositor owns all three, and reads them from rc.xml and from its
 * environment file, both in the home. What is chosen here goes between two
 * marks in the first, so a file somebody wrote by hand stays theirs, and in one
 * line of the second. It is told to read them again, and it holds at once.
 */
class Inputs : public QObject
{
    Q_OBJECT
    /** What was chosen, with the defaults for the rest:
     *  mouseSpeed padSpeed (-100..100), mouseScroll padScroll (per cent),
     *  mouseNatural padNatural left steady tap corners typing alone,
     *  delay (ms) rate (per second), mac, caps ("", "escape", "ctrl"),
     *  also (a second layout, or "") */
    Q_PROPERTY(QVariantMap now READ now NOTIFY changed)
    /** There is a touchpad in this computer */
    Q_PROPERTY(bool pad READ pad NOTIFY changed)

public:
    explicit Inputs(QObject *parent = nullptr);

    QVariantMap now() const { return m_now; }
    bool pad() const { return m_pad; }

    Q_INVOKABLE void set(const QString &what, const QVariant &value);
    /** A touchpad may have been plugged in. */
    Q_INVOKABLE void look();
    /** The layout was changed: the second one goes after it. */
    void again() { if (!m_now.value(QStringLiteral("also")).toString().isEmpty()) m_soon.start(); }

    /** What goes between the marks. */
    static QString block(const QVariantMap &now);
    /** `file` with the block in it, in place of the one that was there. Empty if that is not an rc.xml. */
    static QString put(const QString &file, const QString &block);
    static QString options(const QVariantMap &now);
    /** From /proc/bus/input/devices. */
    static bool hasPad(const QByteArray &devices);
    static QVariantMap defaults();
    /** The terminal, where Control is not Command: the same file with that in it, or without it. */
    static QString terminal(const QString &file, bool mac);
    /** Lines of the compositor's environment, changed or added; an empty value takes the line out. */
    static bool environment(const QMap<QString, QString> &lines);

signals:
    void changed();
    void refused(const QString &why);

private:
    void write();

    QVariantMap m_now;
    bool m_pad = false;
    QTimer m_soon;
};
