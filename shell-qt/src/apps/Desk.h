#pragma once

#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <atomic>
#include <functional>
#include <memory>

/* What the apps share: places and drives, the clipboard, what a file is and
 * what opens it, and how sizes and times are written. */
class Desk : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString home READ home CONSTANT)
    Q_PROPERTY(QVariantList places READ places NOTIFY drivesChanged)
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    /** Whether there are files to paste. */
    Q_PROPERTY(bool canPaste READ canPaste NOTIFY clipboardChanged)
    Q_PROPERTY(QStringList cut READ cut NOTIFY clipboardChanged)

public:
    explicit Desk(QObject *parent = nullptr);
    ~Desk() override;

    QString home() const;
    QVariantList places() const;
    QVariantList drives() const { return m_drives; }
    bool canPaste() const;
    QStringList cut() const;

    /** Look for drives coming and going. Only Files has a use for it. */
    Q_INVOKABLE void watchDrives();
    /** `look`: only to read what is on it. Also opens a Windows that is asleep. */
    Q_INVOKABLE void mount(const QString &device, bool look = false);
    /** Opens an encrypted drive and mounts what is in it; `locked` when not. */
    Q_INVOKABLE void unlock(const QString &device, const QString &passphrase, bool look = false);
    /** Of a kind that runs, rather than is looked at. */
    static bool program(const QString &mime);
    /** Closed, and not turned off: it is a part of this computer. */
    Q_INVOKABLE void unmount(const QString &device);
    /** The same as the last thing a window does: it goes on without it. */
    Q_INVOKABLE void letGo(const QString &device);
    Q_INVOKABLE void eject(const QString &device);

    Q_INVOKABLE void putFiles(const QStringList &paths, bool cut);
    Q_INVOKABLE void putText(const QString &text);
    /** { paths, cut } */
    Q_INVOKABLE QVariantMap clipFiles() const;
    Q_INVOKABLE void clearClip();

    /** Opens with what is meant for it. Never runs it. */
    Q_INVOKABLE void open(const QString &path);
    /** [{ name, file }], the usual one first. Answers through handlers(). */
    Q_INVOKABLE void askHandlers(const QString &path);
    Q_INVOKABLE void openWith(const QString &desktopFile, const QStringList &paths);
    Q_INVOKABLE void app(const QString &name, const QStringList &args);
    Q_INVOKABLE void terminal(const QString &folder);
    Q_INVOKABLE void sendWithDrop(const QStringList &paths);
    Q_INVOKABLE void archive(const QStringList &paths);
    Q_INVOKABLE void extract(const QStringList &paths);

    /** A document of a Mac that is a folder with its parts in it: which of our apps opens it. */
    Q_INVOKABLE static QString bundle(const QString &path);
    Q_INVOKABLE bool isFolder(const QString &path) const;
    Q_INVOKABLE bool exists(const QString &path) const;
    Q_INVOKABLE bool writable(const QString &folder) const;
    Q_INVOKABLE bool sameDrive(const QString &a, const QString &b) const;
    Q_INVOKABLE QString parentOf(const QString &path) const;
    Q_INVOKABLE QString nameOf(const QString &path) const;
    /** "~/x" or "file:///x" as a path. */
    Q_INVOKABLE QString toPath(const QString &typed) const;
    Q_INVOKABLE QString toUrl(const QString &path) const;
    Q_INVOKABLE QStringList toPaths(const QList<QUrl> &urls) const;
    /** On a phone or another computer, and not on a drive of this one. */
    Q_INVOKABLE bool away(const QString &path) const;
    Q_INVOKABLE qint64 freeSpace(const QString &path) const;
    /** Rows of { t, v } about one file. */
    Q_INVOKABLE QVariantList facts(const QString &path) const;
    /** Size of folders and all in them; and a file's SHA-256. */
    Q_INVOKABLE void weigh(const QStringList &paths);
    Q_INVOKABLE void hash(const QString &path);
    Q_INVOKABLE void stopWork();
    /** The start of a text, or nothing if it is not one. */
    Q_INVOKABLE QString peek(const QString &path) const;
    /** How a window was left, apart from what the desktop is set to. */
    Q_INVOKABLE void remember(const QString &key, const QVariant &v);
    Q_INVOKABLE QVariant recall(const QString &key, const QVariant &otherwise) const;

    Q_INVOKABLE QString size(qint64 bytes) const;
    Q_INVOKABLE QString when(qint64 ms) const;

private:
    void openDisc(const QString &path);

signals:
    void drivesChanged();
    void clipboardChanged();
    void mounted(const QString &path);
    void notMounted(const QString &device);
    void locked(const QString &device, const QString &why);
    void trouble(const QString &why);
    void said(const QString &what);
    void handlers(const QString &path, const QVariantList &apps);
    void weighed(qint64 bytes, int items, bool finished);
    void hashed(const QString &path, const QString &sum);

private:
    void run(const QString &program, const QStringList &args,
             const std::function<void(int, const QByteArray &, const QByteArray &)> &then);
    void start(const QString &program, const QStringList &args, const QString &in = {});
    void lookForDrives();
    bool isMac(const QString &device) const;
    void openMac(const QString &device, const QString &secret);
    void powerOff(const QString &device);

    QVariantList m_drives;
    QByteArray m_seen;
    QTimer m_poll;
    QThreadPool m_pool;
    std::shared_ptr<std::atomic<bool>> m_stop;
};
