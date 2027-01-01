#pragma once

#include <QMap>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantList>

#include <atomic>
#include <functional>

class QThread;

/* The drives in this computer, through udisks2: what is on them, how they are
 * doing, and emptying or writing one.
 *
 * udisks does the work and asks for the password when one is needed. What the
 * system runs from is marked `ours`, and nothing here empties it. */
class Disks : public QObject
{
    Q_OBJECT
    /** { key, name, device, size, kind, removable, serial, ours, fixed, table,
     *    parts: [{ key, device, what, label, fs, size, offset, at, used, locked, ours, free }] } */
    Q_PROPERTY(QVariantList drives READ drives NOTIFY changed)
    Q_PROPERTY(bool known READ known NOTIFY changed)
    /** What is being done, in words, or nothing. */
    Q_PROPERTY(QString doing READ doing NOTIFY doingChanged)
    /** Of 1, or -1 when there is no saying. */
    Q_PROPERTY(double progress READ progress NOTIFY doingChanged)
    Q_PROPERTY(bool canStop READ canStop NOTIFY doingChanged)

public:
    using Faces = QMap<QString, QVariantMap>;
    using Objects = QMap<QString, Faces>;
    using Then = std::function<void(const QString &why, const QVariant &out)>;

    explicit Disks(QObject *parent = nullptr);
    ~Disks() override;

    QVariantList drives() const { return m_drives; }
    bool known() const { return m_known; }
    QString doing() const { return m_doing; }
    double progress() const { return m_progress; }
    bool canStop() const { return m_writer != nullptr; }

    Q_INVOKABLE void read();
    Q_INVOKABLE void open(const QString &part);
    Q_INVOKABLE void close(const QString &part);
    Q_INVOKABLE void unlock(const QString &part, const QString &password);
    Q_INVOKABLE void rename(const QString &part, const QString &label);
    /** One part is made anew. fs: exfat, vfat, ntfs or ext4. */
    Q_INVOKABLE void format(const QString &part, const QString &fs, const QString &label, const QString &password);
    /** Everything goes, and one part as big as the drive takes its place. */
    Q_INVOKABLE void erase(const QString &drive, const QString &fs, const QString &label, const QString &password);
    /** In a space with nothing on it. */
    Q_INVOKABLE void make(const QString &space, const QString &fs, const QString &label, const QString &password);
    Q_INVOKABLE void remove(const QString &part);
    Q_INVOKABLE void check(const QString &part);
    /** A disc image onto the whole of it, and then it is read back. */
    Q_INVOKABLE void write(const QString &drive, const QString &file);
    Q_INVOKABLE void stop() { m_stop = true; }
    Q_INVOKABLE void eject(const QString &drive);
    /** [[what, how it is]], and first "ok", "bad" or "" in `health()`. */
    Q_INVOKABLE void health(const QString &drive);

    /** Why it cannot be called that, or nothing. */
    Q_INVOKABLE static QString badLabel(const QString &fs, const QString &label);
    Q_INVOKABLE static QString fsName(const QString &fs);
    /** Is it an image that can be written, and what is wrong with it if not. */
    Q_INVOKABLE static QString badImage(const QString &file, double room);

    static QVariantList parse(const Objects &all, const QSet<QString> &system);
    static QVariantMap judge(const Faces &drive, const QVariantMap &nvme);
    /** Names of the devices that what is running lives on. */
    static QSet<QString> systemDevices();
    /** Copies and reads back. Says why it failed. */
    static QString copy(const QString &file, int to, qint64 room, std::atomic<double> &part, std::atomic<int> &step, std::atomic<bool> &stop);
    static QString reason(const QString &name, const QString &message);

signals:
    void changed();
    void doingChanged();
    void said(const QString &text);
    void failed(const QString &why);
    void opened(const QString &path);
    /** The password was not that one. */
    void refused(const QString &part);
    void healthIs(const QString &drive, const QVariantMap &how);

private slots:
    void soon();

private:
    void call(const QString &path, const QString &face, const QString &method, const QVariantList &args, Then then);
    void begin(const QString &what);
    void end(const QString &why, const QString &ok);
    void tick();
    QVariantMap find(const QString &key) const;
    /** Closes and locks every one of these, and then. */
    void shut(QVariantList parts, std::function<void(const QString &why)> then);
    static QVariantMap dressing(const QString &fs, const QString &label, const QString &password);

    Objects m_all;
    QVariantList m_drives;
    QString m_doing;
    double m_progress = -1;
    bool m_known = false, m_asked = false, m_again = false;
    QThread *m_writer = nullptr;
    std::atomic<double> m_part{0};
    std::atomic<int> m_step{0};
    std::atomic<bool> m_stop{false};
};
