#pragma once

#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QHash>
#include <QMap>
#include <QObject>
#include <QTimer>
#include <QVariantMap>

using BusInterfaces = QMap<QString, QVariantMap>;
using BusObjects = QMap<QDBusObjectPath, BusInterfaces>;

/*
 * Everything a system service has to say, kept up to date by itself.
 *
 * NetworkManager and BlueZ both hang their whole state on one ObjectManager.
 * This asks for it once and from then on listens, so there is nothing to poll
 * and nothing to wait for: reading a property is reading a hash. The services
 * used to ask for one property at a time with calls that stopped the interface
 * until they were answered, several dozen of them every few seconds.
 *
 * A service that stops takes its objects with it, and is asked again when it
 * comes back.
 */
class BusMirror : public QObject
{
    Q_OBJECT

public:
    BusMirror(const QString &service, const QString &root, QObject *parent = nullptr);

    /** It is there and has answered. */
    bool alive() const { return m_alive; }

    bool has(const QString &path, const char *iface) const;
    QVariant value(const QString &path, const char *iface, const char *name,
                   const QVariant &otherwise = {}) const;
    /** The same for an object path; "/" and nothing at all are both empty. */
    QString pathValue(const QString &path, const char *iface, const char *name) const;
    /** Every object with this interface, oldest first. */
    QStringList paths(const char *iface) const;

signals:
    /** Something is different. Gathered up, so a burst arrives as one. */
    void changed();
    /* The service has stopped, or another has taken its place, which can be
       over before changed() is out. Whatever it was asked for is forgotten. */
    void gone();

private slots:
    void onAdded(const QDBusMessage &m);
    void onRemoved(const QDBusMessage &m);
    void onProperties(const QDBusMessage &m);

private:
    void ask();
    void touch() { if (!m_tell.isActive()) m_tell.start(); }

    QString m_service;
    QString m_root;
    bool m_alive = false;
    int m_asked = 0;
    QHash<QString, BusInterfaces> m_objects;
    QTimer m_tell;
};
