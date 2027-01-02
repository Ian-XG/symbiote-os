#pragma once

#include <QFileSystemWatcher>
#include <QMap>
#include <QObject>

/*
 * The driver NVIDIA makes for its cards, put in and taken out.
 *
 * symbiote-nvidia does it as root, in a unit of its own, and writes down how it
 * is going; this starts it and reads that. See there for why it is not on the
 * image and what happens when it does not work.
 */
class CardDriver : public QObject
{
    Q_OBJECT
    /** There is an NVIDIA card in this computer. */
    Q_PROPERTY(bool card READ card CONSTANT)
    /** No card has a driver, and the desktop is drawn on the plain screen. */
    Q_PROPERTY(bool plain READ plain CONSTANT)
    /** "off", "busy", "restart" (in, and waits for it), "on", "idle" (in, and
     *  the computer did not start with it) or "failed" */
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(int percent READ percent NOTIFY changed)
    Q_PROPERTY(QString step READ step NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    /** With Secure Boot: what the blue screen asks for at the next start. */
    Q_PROPERTY(QString code READ code NOTIFY changed)

public:
    explicit CardDriver(QObject *parent = nullptr);

    bool card() const { return m_card; }
    bool plain() const { return qEnvironmentVariableIsSet("SYMBIOTE_BASIC"); }
    QString state() const;
    int percent() const { return m_said.value(QStringLiteral("percent")).toInt(); }
    QString step() const { return m_said.value(QStringLiteral("step")); }
    QString error() const { return m_error.isEmpty() ? m_said.value(QStringLiteral("error")) : m_error; }
    QString code() const { return state() == QLatin1String("restart") || state() == QLatin1String("idle") ? m_said.value(QStringLiteral("code")) : QString(); }

    Q_INVOKABLE void turn(bool on);

signals:
    void changed();

private:
    void readState();

    const QString m_dir, m_sys;
    bool m_card = false, m_asked = false;
    QString m_error;
    QMap<QString, QString> m_said;
    QFileSystemWatcher m_watch;
};
