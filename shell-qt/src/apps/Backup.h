#pragma once

#include "../Awake.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QVariantList>

#include <functional>

/* Copies of somebody's own folder on a drive of theirs, and getting things back.
 *
 * restic makes them: encrypted, only what changed since the last one, and on any
 * kind of drive, also the FAT ones sticks come with. Each copy is whole, as the
 * folder was at that moment. What is brought back goes into a new folder and
 * never over anything.
 *
 * The password is kept on this machine, where the files themselves are, so that
 * the next copy is one press. On another machine it is asked for. */
class Backup : public QObject
{
    Q_OBJECT
    /** Where a drive is mounted, or empty. */
    Q_PROPERTY(QString place READ place WRITE setPlace NOTIFY changed)
    /** "" no drive, "none" nothing on it yet, "locked", "looking", "ready", "broken" */
    Q_PROPERTY(QString state MEMBER m_state NOTIFY changed)
    /** "" or "backup", "restore", "browse", "open": what is going on. */
    Q_PROPERTY(QString busy MEMBER m_busy NOTIFY changed)
    Q_PROPERTY(QString doing MEMBER m_doing NOTIFY changed)
    Q_PROPERTY(qreal portion MEMBER m_portion NOTIFY changed)
    Q_PROPERTY(QString error MEMBER m_error NOTIFY changed)
    /** Newest first: [{ id, time, files, bytes, host, user, root, mine }] */
    Q_PROPERTY(QVariantList copies MEMBER m_copies NOTIFY copiesChanged)
    /** What is in the folder that is being looked at: [{ name, path, folder, size, time }] */
    Q_PROPERTY(QVariantList inside MEMBER m_inside NOTIFY insideChanged)
    Q_PROPERTY(QString at MEMBER m_at NOTIFY insideChanged)
    Q_PROPERTY(bool installed READ installed CONSTANT)

public:
    explicit Backup(QObject *parent = nullptr);
    ~Backup() override;

    QString place() const { return m_place; }
    void setPlace(const QString &mount);
    bool installed() const;

    /** Why this cannot be a password for it, or nothing. */
    Q_INVOKABLE QString wrong(const QString &password, const QString &again) const;
    /** The first one: makes the place for them, and goes on to copy. */
    Q_INVOKABLE void begin(const QString &password);
    Q_INVOKABLE void unlock(const QString &password);
    Q_INVOKABLE void run();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void browse(const QString &copy, const QString &folder);
    /** One thing out of a copy, or with no path all of it. Into a new folder, or
     *  with `home` where it was, if there is nothing there now. */
    Q_INVOKABLE void bringBack(const QString &copy, const QString &path, bool folder, bool home = false);
    /** { when, name, place } of the last one made here, if any was. */
    Q_INVOKABLE static QVariantMap last();
    static QString folderIn(const QString &mount) { return mount + QStringLiteral("/Symbiote Backup"); }

signals:
    void changed();
    void copiesChanged();
    void insideChanged();
    void done(const QString &text);
    void broughtBack(const QString &folder);

private:
    using Then = std::function<void(int code, const QString &why)>;
    void restic(const QStringList &args, const std::function<void(const QJsonObject &)> &line, const Then &then);
    void look();
    void tidy();
    void finish(const QString &error = {});
    QString keyFile() const;
    void set(const QString &busy, const QString &doing);

    QString m_place, m_state, m_busy, m_doing, m_error, m_at, m_password;
    qreal m_portion = 0;
    QVariantList m_copies, m_inside;
    QPointer<QProcess> m_run;
    bool m_stopped = false;
    int m_missed = 0;
    qint64 m_added = 0, m_files = 0;
    QString m_folder;
    bool m_home = false;
    QElapsedTimer m_since;
    Awake m_awake{QStringLiteral("Symbiote OS")};
};
