#pragma once

#include <QHash>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTemporaryDir>
#include <QVariantList>

#include <functional>
#include <memory>

/* What is inside an archive, and making one.
 *
 * tar reads and writes the tar ones, and 7z all the rest. Three things are kept
 * to, whichever does the work:
 *  - what comes out goes first into a folder of its own, beside where it is
 *    going, and is put in place when all of it is there. Nothing that was
 *    there is written over, and names that point elsewhere have nowhere to go;
 *  - an archive of many things becomes one folder, not a spill of files;
 *  - a password is handed over through a pipe. On the command line anyone who
 *    can list processes could read it. */
class Archive : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString path READ path NOTIFY changed)
    Q_PROPERTY(QString name READ name NOTIFY changed)
    /** "", "reading", "open", "password" or "failed" */
    Q_PROPERTY(QString state MEMBER m_state NOTIFY changed)
    Q_PROPERTY(QString why MEMBER m_why NOTIFY changed)
    /** The folder inside that is seen, "" for the top, and what is in it. */
    Q_PROPERTY(QString folder MEMBER m_folder NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
    Q_PROPERTY(QString search MEMBER m_search WRITE setSearch NOTIFY changed)
    Q_PROPERTY(int count MEMBER m_count NOTIFY changed)
    Q_PROPERTY(qint64 total MEMBER m_total NOTIFY changed)
    Q_PROPERTY(bool locked MEMBER m_locked NOTIFY changed)
    /** May more be put in and taken out? */
    Q_PROPERTY(bool open READ mayChange NOTIFY changed)
    /** What is being done, and how far: 0 to 1, or -1 when nobody knows. */
    Q_PROPERTY(QString doing MEMBER m_doing NOTIFY moved)
    Q_PROPERTY(double portion MEMBER m_portion NOTIFY moved)

public:
    explicit Archive(QObject *parent = nullptr);
    ~Archive() override;

    struct Entry { QString path, raw, link; qint64 size = 0, when = 0; bool dir = false, locked = false; };

    QString path() const { return m_path; }
    QString name() const { return m_path.section(u'/', -1); }
    bool mayChange() const;
    QVariantList entries() const;

    Q_INVOKABLE void read(const QString &path, const QString &password = {});
    Q_INVOKABLE void go(const QString &folder);
    void setSearch(const QString &s);

    /** All of it, or only `names`, into the folder `into`. */
    Q_INVOKABLE void extract(const QStringList &names, const QString &into, const QString &password = {});
    /** One file, out where it can be looked at. It goes when the window does. */
    Q_INVOKABLE void look(const QString &name, const QString &password = {});
    Q_INVOKABLE void add(const QStringList &paths);
    Q_INVOKABLE void remove(const QStringList &names);
    /** A new one. `kind` is an ending: zip, 7z, tar.gz, tar.xz or tar.zst. */
    Q_INVOKABLE void pack(const QStringList &paths, const QString &target, const QString &kind, const QString &password);
    Q_INVOKABLE void stop();

    /** What to call an archive of these, without an ending. */
    Q_INVOKABLE static QString nameFor(const QStringList &paths);
    static QList<Entry> fromTar(const QByteArray &list);
    static QList<Entry> from7z(const QByteArray &list, const QString &ofWhat);
    static bool isTar(const QString &path);
    /** `report.tar.gz` is called `report`. */
    static QString stem(const QString &name);

signals:
    void changed();
    void moved();
    /** Over: where it is now, or why it is not. `needs` when it was the password. */
    void done(const QString &what, const QString &where);
    void failed(const QString &why, bool needs);
    void ready(const QString &file);

private:
    using Then = std::function<void(int code, const QByteArray &out, const QByteArray &err)>;
    void run(const QString &doing, const QString &program, const QStringList &args, const QByteArray &in, const Then &then, const QString &folder = {});
    void listed(const QList<Entry> &all);
    void fail(const QString &why);
    void take(const QStringList &names, const QString &stage, const QString &password, const QString &doing, const Then &then);
    static QString reason(const QByteArray &out, const QByteArray &err, bool *password, bool *damaged = nullptr);

    QString m_path, m_state, m_why, m_folder, m_search, m_password, m_doing;
    double m_portion = -1;
    qint64 m_total = 0, m_weight = 0;
    int m_count = 0;
    bool m_locked = false, m_tar = false, m_hidden = false, m_stopped = false;
    QList<Entry> m_all;
    std::unique_ptr<QProcess> m_work;
    std::unique_ptr<QTemporaryDir> m_looked;
};
