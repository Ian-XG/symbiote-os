#pragma once

#include <QObject>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QTimer>

/*
 * Where the operator's choices live between runs.
 *
 * Everything in Settings — the accent, the scale, which icons are on the
 * desktop, what is pinned to the bar — was held in QML properties and lost the
 * moment the shell restarted. On a live image that was academic; with a
 * persistence partition it is the difference between settings that mean
 * something and settings that are theatre.
 *
 * Deliberately dumb: a flat key/value file. Nothing here is worth a schema,
 * and a corrupt file should cost the defaults, not the session.
 */
class PrefsStore : public QObject
{
    Q_OBJECT

public:
    /* The desktop writes this file and nobody else does. An app opened with
       `readOnly` follows it, and wears what was chosen as it is chosen. */
    explicit PrefsStore(bool readOnly = false, QObject *parent = nullptr)
        : QObject(parent)
        , m_settings(configPath(), QSettings::IniFormat)
        , m_readOnly(readOnly)
    {
        if (!readOnly)
            return;
        m_soon.setSingleShot(true);
        m_soon.setInterval(60);
        const auto poke = [this] { m_soon.start(); };
        connect(&m_watch, &QFileSystemWatcher::fileChanged, this, poke);
        connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, poke);
        connect(&m_soon, &QTimer::timeout, this, [this] {
            // Written by putting a new file in its place: the old watch is on the old one.
            if (QFile::exists(path()) && !m_watch.files().contains(path()))
                m_watch.addPath(path());
            m_settings.sync();
            emit changed();
        });
        m_watch.addPath(QFileInfo(path()).path());
        if (QFile::exists(path()))
            m_watch.addPath(path());
    }

signals:
    void changed();

public:

    Q_INVOKABLE QVariant value(const QString &key, const QVariant &fallback) const
    {
        QVariant v = m_settings.value(key, fallback);
        /* The file holds nothing but text, and to QML the text "false" is
           something rather than nothing: every switch that had been turned off
           was on again after a restart. The fallback knows the type. */
        if (v.metaType() != fallback.metaType() && !v.convert(fallback.metaType()))
            return fallback;
        return v;
    }

    Q_INVOKABLE void setValue(const QString &key, const QVariant &v)
    {
        if (m_readOnly || m_settings.value(key) == v)
            return;
        m_settings.setValue(key, v);
        /* Written through on every change rather than at exit. A shell that is
           killed — or a machine whose power button is held — must not be the
           reason a setting is forgotten. */
        m_settings.sync();
    }

    /** Where the file actually is, for the About panel to state plainly. */
    Q_INVOKABLE QString path() const { return m_settings.fileName(); }

    /** True when the file survives a reboot, which on a live image it may not. */
    Q_INVOKABLE bool persistent() const
    {
        // live-boot mounts the persistence overlay over /; if the config
        // directory is on a tmpfs, nothing written here outlives the session.
        QFile mounts(QStringLiteral("/proc/mounts"));
        if (!mounts.open(QIODevice::ReadOnly | QIODevice::Text))
            return false;
        const QString all = QString::fromUtf8(mounts.readAll());
        return all.contains(QLatin1String("/lib/live/mount/persistence"))
               || all.contains(QLatin1String("persistence"));
    }

private:
    static QString configPath()
    {
        const QString dir =
            QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
        QDir().mkpath(dir);
        return dir + QStringLiteral("/shell.conf");
    }

    QSettings m_settings;
    const bool m_readOnly;
    QFileSystemWatcher m_watch;
    QTimer m_soon;
};
