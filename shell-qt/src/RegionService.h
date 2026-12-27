#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QVariantList>

/*
 * The country the Wi-Fi radio has been told it is in.
 *
 * symbiote-country works it out from the networks in reach and writes it down;
 * this reads that, and asks for another when somebody chooses one. Which
 * channels are looked at depends on it, those on 5 GHz above all.
 */
class RegionService : public QObject
{
    Q_OBJECT
    /** The two letters, or "" when it is not known yet. */
    Q_PROPERTY(QString code READ code NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    /** Where it comes from: "networks", "zone" or "chosen". */
    Q_PROPERTY(QString source READ source NOTIFY changed)
    Q_PROPERTY(QString lastError READ lastError NOTIFY changed)

public:
    explicit RegionService(QObject *parent = nullptr);

    QString code() const { return m_code; }
    QString name() const { return m_names.value(m_code, m_code); }
    QString source() const { return m_source; }
    QString lastError() const { return m_lastError; }

    /** Choose a country by its two letters, or "auto" to leave it to the networks. */
    Q_INVOKABLE void choose(const QString &code);
    /** [{ code, name }] whose name begins with, or contains, what was typed. */
    Q_INVOKABLE QVariantList search(const QString &text, int limit = 5) const;

signals:
    void changed();

private:
    void read();

    QString m_dir;
    QMap<QString, QString> m_names;
    QString m_code;
    QString m_source;
    QString m_lastError;
    QFileSystemWatcher m_watch;
};
