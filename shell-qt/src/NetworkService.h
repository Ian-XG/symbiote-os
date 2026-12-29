#pragma once

#include <QDBusMessage>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

#include "BusMirror.h"

/*
 * Wi-Fi, and what else the machine is connected by, through NetworkManager.
 *
 * It listens and never asks twice (see BusMirror), and no call in here waits
 * for its answer on the thread that draws. What a connection is doing comes
 * from the adapter itself: which step it is at, and, when it fails, why.
 */
class NetworkService : public QObject
{
    Q_OBJECT
    /** There is a Wi-Fi adapter NetworkManager can use. */
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    /** Off by a switch or a key on the machine, which nothing here can undo. */
    Q_PROPERTY(bool blocked READ blocked NOTIFY changed)
    Q_PROPERTY(QString device READ device NOTIFY changed)
    /* [{ ssid, strength, bars, band, secure, security, label, connected,
          joining, saved, autoJoin, ownAddress }], one for each name, not for each radio. */
    Q_PROPERTY(QVariantList networks READ networks NOTIFY changed)
    /* The one in use: { ssid, bars, strength, band, label, speed, address,
       prefix, gateway, dns, address6, mac }. Empty when there is none. */
    Q_PROPERTY(QVariantMap current READ current NOTIFY changed)
    /** The cable, when one is in: { name, connected, speed, address }. */
    Q_PROPERTY(QVariantMap wired READ wired NOTIFY changed)
    /** The network being joined, by hand or by itself, and the step it is at. */
    Q_PROPERTY(QString joining READ joining NOTIFY changed)
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    /** The network wants something signed on a web page first. */
    Q_PROPERTY(bool portal READ portal NOTIFY changed)
    Q_PROPERTY(bool scanning READ scanning NOTIFY changed)
    /* Why the last attempt failed, which network it was about, and whether it
       was the password. Kept until the next attempt or clearError(). */
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)
    Q_PROPERTY(QString errorSsid READ errorSsid NOTIFY changed)
    Q_PROPERTY(bool badPassword READ badPassword NOTIFY changed)

public:
    explicit NetworkService(QObject *parent = nullptr);

    bool available() const { return !m_device.isEmpty(); }
    bool enabled() const { return m_enabled; }
    bool blocked() const { return m_blocked; }
    QString device() const { return m_deviceName; }
    QVariantList networks() const { return m_networks; }
    QVariantMap current() const { return m_current; }
    QVariantMap wired() const { return m_wired; }
    QString joining() const { return m_joining; }
    QString stage() const { return m_stage; }
    bool portal() const { return m_portal; }
    bool scanning() const { return m_scanning; }
    QString lastError() const { return m_lastError; }
    QString errorSsid() const { return m_errorSsid; }
    bool badPassword() const { return m_badPassword; }

    /* Somebody is looking at the list. While they are, it is kept fresh; the
       order it is in is settled when they start and does not change under
       their hand. Calls are counted, one `false` for every `true`. */
    Q_INVOKABLE void watch(bool looking);
    Q_INVOKABLE void scan();

    /* Join a network. An empty password means "with what is already known":
       nothing for an open one, the saved password for one joined before. */
    Q_INVOKABLE void connectTo(const QString &ssid, const QString &password);
    /** One that signs people in by name, as at a company or a university. */
    Q_INVOKABLE void connectAs(const QString &ssid, const QString &user,
                               const QString &password, bool checkServer);
    /** One that does not say it is there. security: "open", "psk", "sae", "wep". */
    Q_INVOKABLE void connectHidden(const QString &ssid, const QString &security,
                                   const QString &password);
    /** Leave it, or stop trying. It will not be rejoined until asked for. */
    Q_INVOKABLE void disconnect();
    Q_INVOKABLE void setEnabled(bool on);
    Q_INVOKABLE void forget(const QString &ssid);
    Q_INVOKABLE void setAutoJoin(const QString &ssid, bool on);
    /** Go by an address made up for this network alone, always the same there,
        in place of the one the radio was made with. */
    Q_INVOKABLE void setOwnAddress(const QString &ssid, bool on);

    /** What is wrong with this as a password for that kind of network, or "". */
    Q_INVOKABLE QString passwordProblem(const QString &security, const QString &password) const;

    /* Whether anything saved here outlives a reboot. On a live image without
       persistence the profiles are in memory, and a network joined today is
       gone tomorrow: worth saying, or it looks like a fault in this panel. */
    Q_INVOKABLE bool profilesPersist() const { return m_persists; }

    Q_INVOKABLE void clearError();

signals:
    void changed();

private slots:
    void rebuild();
    void onDeviceState(const QDBusMessage &m);
    void onProfileUpdated(const QDBusMessage &m);

private:
    struct Profile {
        QString ssid;
        bool autoJoin = true;
        bool ownAddress = false;
        quint64 lastUsed = 0;
    };
    /** What somebody asked for and is waiting to see happen. */
    struct Attempt {
        QString ssid;
        bool gavePassword = false;
        bool secured = false;
        /** Never joined before. It is not a known network until it has worked. */
        bool first = false;
        /** The profile written for it, to be thrown away if it does not work. */
        QString fresh;
    };
    using Reply = std::function<void(const QDBusMessage &)>;

    void call(const QString &path, const char *iface, const char *method,
              const QVariantList &args, const Reply &done = {});
    void set(const QString &path, const char *iface, const char *name, const QVariant &value);
    void readProfiles();
    void readProfile(const QString &path);
    /** The saved profile for a network: the one last used, if there are several. */
    QString profileFor(const QString &ssid) const;
    /** The strongest access point with this name; `row` gets what it is like. */
    QString bestPoint(const QString &ssid) const;
    QString securityOf(const QString &ssid) const;

    void begin(const QString &ssid, const QString &security, const QString &user,
               const QString &password, bool checkServer, bool hidden);
    void activate(const QString &profile, const QString &point);
    void fail(const QString &why, bool password = false);
    void succeed();
    static QVariantMap pointRow(uint flags, uint wpa, uint rsn);
    static QMap<QString, QVariantMap> settingsFor(const QString &ssid, const QString &security,
                                                  const QString &user, const QString &password,
                                                  bool checkServer, bool hidden);

    BusMirror m_nm;
    QString m_device;
    QString m_deviceName;
    bool m_enabled = false;
    bool m_blocked = false;
    bool m_portal = false;
    bool m_persists = true;
    QVariantList m_networks;
    QVariantMap m_current;
    QVariantMap m_wired;
    QString m_joining;
    QString m_stage;

    QHash<QString, Profile> m_profiles;
    QSet<QString> m_reading;

    int m_watching = 0;
    bool m_scanning = false;
    QStringList m_order;
    QSet<QString> m_justOn;     // turned up while the list was being looked at
    bool m_settled = false;     // the first look around is done
    QTimer m_rescan;
    QTimer m_scanEnds;
    qlonglong m_scanSeen = 0;

    bool m_trying = false;
    Attempt m_try;
    QTimer m_patience;
    QString m_lastError;
    QString m_errorSsid;
    bool m_badPassword = false;
};
