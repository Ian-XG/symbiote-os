#pragma once

#include <QObject>
#include <QVariantList>

/*
 * What this computer is made of, and whether the system can drive it.
 *
 * Silent speakers look the same whatever the reason. This tells the reasons
 * apart: no driver took the part, the driver asked for a firmware that is not
 * here, or all is well below and it is a matter of choosing an output. And it
 * writes it down, for whoever is asked to help.
 */
class Hardware : public QObject
{
    Q_OBJECT
    /** "MacBookPro14,1 · Apple Inc." */
    Q_PROPERTY(QString computer MEMBER m_computer NOTIFY changed)
    /** [{ kind, glyph, title, driver, state, note }]; `state` is "ok", "none" (no driver),
     *  "firmware" or "silent" (known to be taken and not to work) */
    Q_PROPERTY(QVariantList parts MEMBER m_parts NOTIFY changed)
    Q_PROPERTY(int troubles MEMBER m_troubles NOTIFY changed)
    Q_PROPERTY(bool looking MEMBER m_looking NOTIFY changed)

public:
    explicit Hardware(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE void look();
    /** Everything above and more, in a file. Its path, or "". No serial numbers. */
    Q_INVOKABLE QString report();

    /** What `lspci -Dvmmnnk` says. `kernel` is its log, for what it missed. */
    static QVariantList pci(const QString &said, const QString &kernel);
    /** Whether a fingerprint reader ("06cb:00bd") is one that can be used. */
    static bool readsFingers(const QString &id, const QString &list = QStringLiteral("/usr/lib/udev/hwdb.d/60-autosuspend-fingerprint-reader.hwdb"));
    static QVariantList usb(const QString &root = QStringLiteral("/sys/bus/usb/devices"));

signals:
    void changed();

private:
    void judge();

    QString m_computer, m_pci, m_kernel;
    QVariantList m_parts;
    int m_troubles = 0;
    bool m_looking = false;
};
