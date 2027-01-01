#pragma once

#include <QFileSystemWatcher>
#include <QMap>
#include <QObject>
#include <QVariantList>

/*
 * Printers, for Settings and for the apps that print.
 *
 * symbiote-printing turns printing on and off as root, in a unit of its own, and
 * writes down how it is going; this starts it and reads that. The printers
 * themselves are asked of CUPS, which also finds those on the network.
 */
class Printers : public QObject
{
    Q_OBJECT
    /** "off", "installing", "on" or "failed" */
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    /** Asking who is there: it takes some seconds to hear them all. */
    Q_PROPERTY(bool looking MEMBER m_looking NOTIFY listChanged)
    /** [{ name, title, here, first }]: `here` was set up, `first` is the one used
     *  unless told otherwise. */
    Q_PROPERTY(QVariantList list MEMBER m_list NOTIFY listChanged)

public:
    explicit Printers(QObject *parent = nullptr);

    QString state() const;
    bool busy() const { return m_asked || state() == QLatin1String("installing"); }
    int percent() const { return m_said.value(QStringLiteral("percent")).toInt(); }
    QString step() const { return m_said.value(QStringLiteral("step")); }
    QString error() const { return m_error.isEmpty() ? m_said.value(QStringLiteral("error")) : m_error; }

    Q_INVOKABLE void turn(bool on);
    Q_INVOKABLE void look();
    Q_INVOKABLE void prefer(const QString &name);
    /** The window in which one is added by hand, or changed. */
    Q_INVOKABLE void setUp();
    Q_INVOKABLE void testPage(const QString &name);

    /** What lpstat says, as the list above. */
    static QVariantList read(const QString &names, const QString &first);
    /** What lp is given for { printer, copies, pages, sides, grey, landscape }. */
    static QStringList options(const QVariantMap &how);
    /** Whether "1-3, 5" says which pages; then without the spaces, else "". */
    Q_INVOKABLE static QString pages(const QString &said);
    /** Send a file. "" if the printer took it, or why not. */
    static QString send(const QString &file, const QString &title, const QVariantMap &how);
    /** A picture, as large as the sheet takes it. */
    Q_INVOKABLE static QString sendPicture(const QString &file, const QVariantMap &how);

signals:
    void changed();
    void listChanged();

private:
    void readState();
    QString m_dir, m_error;
    QMap<QString, QString> m_said;
    QVariantList m_list;
    bool m_asked = false, m_looking = false;
    QFileSystemWatcher m_watch;
};
