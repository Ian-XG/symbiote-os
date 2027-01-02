#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantMap>

#include "Monitors.h"

/*
 * Volume and screen brightness.
 *
 * A laptop desktop without these is missing something people reach for every
 * day, and there was nowhere in the interface to change either. The keyboard's
 * own media keys did nothing, because nothing was listening.
 *
 * Volume goes through wpctl, which is WirePlumber's own tool and already
 * installed — talking to PipeWire directly would mean carrying a client
 * library to do what one command does.
 *
 * Brightness is written straight to sysfs. brightnessctl exists and is
 * installed as the fallback for machines where the sysfs node is not writable,
 * but on this one a udev rule hands the `video` group write access, and the
 * operator is in that group. A monitor on a cable has none of that and is asked
 * over the cable: see Monitors. Where there is no backlight, "the brightness",
 * its keys and its slider are those of the monitors.
 */
class MediaService : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int volume READ volume NOTIFY changed)
    Q_PROPERTY(bool muted READ muted NOTIFY changed)
    Q_PROPERTY(bool audioAvailable READ audioAvailable NOTIFY changed)

    Q_PROPERTY(int brightness READ brightness NOTIFY changed)
    /** There is no screen of its own, and more than one monitor: "the brightness" is that of all. */
    Q_PROPERTY(bool together READ together NOTIFY changed)
    Q_PROPERTY(bool backlightAvailable READ backlightAvailable NOTIFY changed)
    /** Monitors that have a brightness of their own besides that one: [{ id, name }] */
    Q_PROPERTY(QVariantList monitors READ monitors NOTIFY monitorsChanged)
    /** What each of them has, by its id */
    Q_PROPERTY(QVariantMap lights READ lights NOTIFY changed)

public:
    explicit MediaService(QObject *parent = nullptr);

    int volume() const { return m_volume; }
    bool muted() const { return m_muted; }
    bool audioAvailable() const { return m_audioAvailable; }

    int brightness() const { return m_backlightPath.isEmpty() && !m_monitors.all().isEmpty() ? m_monitors.light(m_monitors.all().first().bus) : m_brightness; }
    bool together() const { return m_backlightPath.isEmpty() && m_monitors.all().size() > 1; }
    bool backlightAvailable() const { return !m_backlightPath.isEmpty() || !m_monitors.all().isEmpty(); }
    QVariantList monitors() const;
    QVariantMap lights() const;

    Q_INVOKABLE void setVolume(int percent);
    Q_INVOKABLE void toggleMute();
    /* Say which state you want rather than asking for the other one.
       A toggle driven from a button that also reflects the state races with
       the two-second poll: press it twice quickly and the second press acts on
       a reading taken before the first one landed. */
    Q_INVOKABLE void setMuted(bool muted);
    Q_INVOKABLE void setBrightness(int percent);
    Q_INVOKABLE void setLight(const QString &id, int percent) { m_monitors.setLight(id, percent); }
    /** Somebody may have used the buttons below the screen. */
    Q_INVOKABLE void lookAtMonitors() { m_monitors.look(); }
    /** Nudge by a step, for the media keys. */
    Q_INVOKABLE void stepVolume(int delta);
    Q_INVOKABLE void stepBrightness(int delta);

signals:
    void changed();
    void monitorsChanged();

private slots:
    void refresh();

private:
    void findBacklight();

    int m_volume = 0;
    bool m_muted = false;
    bool m_audioAvailable = false;

    QString m_backlightPath;
    qint64 m_backlightMax = 0;
    int m_brightness = 0;
    Monitors m_monitors;

    QTimer m_timer;
};
