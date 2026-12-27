#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "BusMirror.h"

class BluetoothAgent;

/*
 * Bluetooth through BlueZ. Like the Wi-Fi one it listens and never polls, and
 * no call in here waits for its answer on the thread that draws.
 */
class BluetoothService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool present READ present NOTIFY changed)
    Q_PROPERTY(bool powered READ powered NOTIFY changed)
    /** Off by a switch or a key on the machine, which nothing here can undo. */
    Q_PROPERTY(bool blocked READ blocked NOTIFY changed)
    Q_PROPERTY(bool discovering READ discovering NOTIFY changed)
    /** What others see this machine called, and whether they can see it now. */
    Q_PROPERTY(QString adapterName READ adapterName NOTIFY changed)
    Q_PROPERTY(bool visible READ visible NOTIFY changed)
    /* [{ path, name, address, kind, glyph, paired, connected, battery (-1 when
          it does not say), doing }]. `doing` is "" or what is being waited for.
       Those without a name are left out: there are dozens in any café and none
       is something to connect to. */
    Q_PROPERTY(QVariantList devices READ devices NOTIFY changed)
    /** The connected ones in a few words: "WH-1000XM5 80%". */
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    /** Why the last thing asked for failed, and which device it was about. */
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)
    Q_PROPERTY(QString errorPath READ errorPath NOTIFY changed)
    /* A question from a device, or a code to type on it: { path, name, kind,
       code }, see BluetoothAgent::asked. Empty when there is none. */
    Q_PROPERTY(QVariantMap question READ question NOTIFY questionChanged)

public:
    explicit BluetoothService(QObject *parent = nullptr);

    bool present() const { return !m_adapter.isEmpty(); }
    bool powered() const { return m_powered; }
    bool blocked() const { return m_blocked; }
    bool discovering() const { return m_discovering; }
    QString adapterName() const { return m_adapterName; }
    bool visible() const { return m_visible; }
    QVariantList devices() const { return m_devices; }
    QString summary() const { return m_summary; }
    QString lastError() const { return m_lastError; }
    QString errorPath() const { return m_errorPath; }
    QVariantMap question() const { return m_question; }

    /* Somebody is looking at the list: search for as long as they are. Calls
       are counted, one `false` for every `true`. */
    Q_INVOKABLE void watch(bool looking);
    Q_INVOKABLE void setPowered(bool on);
    /** Let others find this machine. BlueZ ends it by itself after 3 minutes. */
    Q_INVOKABLE void setVisible(bool on);

    /** Use this device, whatever that takes: pair, trust, connect. */
    Q_INVOKABLE void connectDevice(const QString &path);
    /** Stop using it, or stop trying to. */
    Q_INVOKABLE void disconnectDevice(const QString &path);
    Q_INVOKABLE void forget(const QString &path);

    /** Answer the question: a yes or a no, or the code it wants. */
    Q_INVOKABLE void answer(bool yes, const QString &code = QString());
    Q_INVOKABLE void clearError();

signals:
    void changed();
    void questionChanged();
    /** One came or went, with its name. */
    void arrived(const QString &name);
    void departed(const QString &name);
    void batteryLow(const QString &name, int percent);

private slots:
    void rebuild();

private:
    using Reply = std::function<void(const QString &error, const QString &message)>;

    void call(const QString &path, const char *iface, const char *method,
              const QVariantList &args, int patience, const Reply &done = {});
    void set(const QString &path, const char *iface, const char *name,
             const QVariant &value, const Reply &done = {});
    bool isPaired(const QString &path) const;
    QString nameOf(const QString &path) const;
    void search();
    void link(const QString &path, bool again);
    void doing(const QString &path, const QString &what);
    void failed(const QString &path, const QString &error, const QString &message);
    void ask(const QVariantMap &question);
    static QString explain(const QString &name, const QString &error, const QString &message);

    BusMirror m_bus;
    BluetoothAgent *m_agent = nullptr;
    QString m_adapter;
    QString m_adapterName;
    bool m_powered = false;
    bool m_blocked = false;
    bool m_discovering = false;
    bool m_visible = false;
    QVariantList m_devices;
    QString m_summary;
    QString m_lastError;
    QString m_errorPath;
    QVariantMap m_question;

    int m_watching = 0;
    /** This is what started the search, so this has to stop it. */
    bool m_searching = false;
    QStringList m_order;
    QHash<QString, QString> m_doing;
    /** Connected as far as anybody has been told, by path. */
    QHash<QString, QString> m_known;
    QHash<QString, bool> m_warned;
    bool m_settled = false;
};
