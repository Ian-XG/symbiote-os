#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>

#include <map>

/*
 * What is not on a drive of this computer, for Files: phones and cameras that
 * are plugged in, and folders of other computers.
 *
 * GVfs does the talking, whatever it is spoken with (MTP, PTP, the protocol of
 * iPhones, Windows shares, SFTP, WebDAV, FTP), and shows each as a folder, so
 * that everything else here works on them as on any other. Names and passwords
 * go to it and nowhere else; to be kept they are put in the keyring.
 */
class Elsewhere : public QObject
{
    Q_OBJECT
    /** [{ id, t, glyph, path, kind: "phone" | "camera" | "server", open, busy, saved }] */
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)

public:
    explicit Elsewhere(QObject *parent = nullptr);
    ~Elsewhere() override;

    QVariantList list() const { return m_list; }

    /** Opens it, or says `opened` at once if it is open. */
    Q_INVOKABLE void open(const QString &id);
    /** \\nas\photos, nas/photos, me@host:/folder, smb://…, sftp://…, https://… */
    Q_INVOKABLE void connectTo(const QString &address);
    Q_INVOKABLE void close(const QString &id);
    /** Out of the list, for a server that is not open. */
    Q_INVOKABLE void forget(const QString &id);
    Q_INVOKABLE void answer(const QString &user, const QString &domain, const QString &password, bool keep);
    Q_INVOKABLE void choose(int which);
    Q_INVOKABLE void cancel();

    /** What was typed, as an address, or "" for what is not one. */
    Q_INVOKABLE bool fits(const QString &typed) const { return !tidy(typed).isEmpty(); }
    static QString tidy(const QString &typed);
    /** What an address is called in the list. */
    static QString nameOf(const QString &uri);

signals:
    void changed();
    void opened(const QString &path);
    void closed(const QString &path);
    void failed(const QString &why);
    /** what: { host, user, domain, needsUser, needsDomain, needsPassword, canKeep, again } */
    void asked(const QVariantMap &what);
    void questioned(const QString &text, const QStringList &choices);
    /** A server with no folder named: which there are, [{ t, uri }]. */
    void shares(const QString &server, const QVariantList &which);

private:
    struct Trip;
    void start();
    void look();
    void go(const QString &uri, const QString &id);
    void arrived(Trip *t, void *error);
    void listShares(const QString &uri);
    static void moreShares(void *enumerator, void *look);
    Trip *begin(const QString &uri, const QString &id);
    void end(Trip *t);
    static QString why(void *error, const QString &uri);

    void *m_monitor = nullptr;      // GVolumeMonitor
    std::map<QString, void *> m_volumes, m_mounts;     // by id
    QVariantList m_list;
    QStringList m_saved;
    Trip *m_trip = nullptr;         // one at a time
    /* Who one said one was to see which folders there are, so that it is not
       asked again to open one. Tried once, and forgotten in two minutes. */
    struct { QString host, user, domain, password; bool keep = false; } m_said;
    QTimer m_forget;
    QTimer m_soon, m_turn;
};
