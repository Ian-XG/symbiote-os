#pragma once

#include <QByteArray>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QVariantMap>

/*
 * Drop: files to and from the devices nearby.
 *
 * The work is done by symbiote-drop, which this starts the first time Drop is
 * opened and which ends with the shell. It writes its whole state as one line
 * of JSON whenever something changes, and takes one line per request.
 *
 * Files are handed over on the session bus (org.symbiote.Shell /drop Offer):
 * that is how "Send with Drop" in the file manager reaches the panel.
 */
class DropService : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.symbiote.Drop")
    /** on, name, address, code, peers, offer, asks, moves; see symbiote-drop. */
    Q_PROPERTY(QVariantMap state READ state NOTIFY changed)

public:
    explicit DropService(QObject *parent = nullptr);
    ~DropService() override;

    QVariantMap state() const { return m_state; }

    Q_INVOKABLE void show();
    Q_INVOKABLE void hide();
    Q_INVOKABLE void withdraw();
    Q_INVOKABLE void send(const QString &peer);
    Q_INVOKABLE void answer(const QString &ask, bool yes);
    Q_INVOKABLE void stop(const QString &move);
    /** file:// addresses, as a drag from the file manager brings them. */
    Q_INVOKABLE void offerUrls(const QVariantList &urls);
    Q_INVOKABLE void openDownloads();

public slots:
    Q_SCRIPTABLE void Offer(const QStringList &paths);

signals:
    void changed();
    /** Somebody wants to send something, or there is something to send. */
    void wanted();
    void failed(const QString &message);

private:
    void say(const QVariantMap &words);
    void read();

    QProcess m_helper;
    QByteArray m_rest;
    QVariantMap m_state;
};
