#pragma once

#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <QVariantMap>
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

/* Where this computer is, when a satellite receiver is plugged into it: what
 * gpsd says on its port. Nothing is asked of any network. */
class Gps : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed)
    /** { lon, lat, error (m), speed (m/s), track, height }, or nothing when it does not know */
    Q_PROPERTY(QVariantMap at MEMBER m_at NOTIFY changed)
    /** What is missing, for people */
    Q_PROPERTY(QString word MEMBER m_word NOTIFY changed)

public:
    explicit Gps(QObject *parent = nullptr) : QObject(parent)
    {
        m_again.setSingleShot(true);
        m_again.setInterval(4000);
        connect(&m_again, &QTimer::timeout, this, &Gps::call);
    }
    ~Gps() override { hang(); }
    bool on() const { return m_on; }
    void setOn(bool on)
    {
        if (on == m_on) return;
        m_on = on;
        m_at.clear();
        if (on) { m_word = QStringLiteral("Looking for a receiver"); call(); } else { hang(); m_again.stop(); m_word.clear(); }
        emit changed();
    }

signals:
    void changed();

private:
    void hang() { delete m_hear; m_hear = nullptr; if (m_fd >= 0) ::close(m_fd); m_fd = -1; m_line.clear(); }
    void lost(const char *why) { hang(); m_at.clear(); m_word = QString::fromLatin1(why); emit changed(); if (m_on) m_again.start(); }
    void call()
    {
        hang();
        if (!m_on) return;
        m_fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(quint16(qEnvironmentVariableIntValue("SYMBIOTE_GPSD") ? qEnvironmentVariableIntValue("SYMBIOTE_GPSD") : 2947));
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        if (m_fd < 0 || ::connect(m_fd, reinterpret_cast<sockaddr *>(&to), sizeof to)) return lost("The service of receivers does not answer");
        ::fcntl(m_fd, F_SETFL, O_NONBLOCK);
        static const char ask[] = "?WATCH={\"enable\":true,\"json\":true};\n";
        if (::send(m_fd, ask, sizeof ask - 1, MSG_NOSIGNAL) < 0) return lost("The service of receivers does not answer");
        m_hear = new QSocketNotifier(m_fd, QSocketNotifier::Read);
        connect(m_hear, &QSocketNotifier::activated, this, &Gps::hear);
    }
    void hear()
    {
        char b[8192];
        const ssize_t n = ::read(m_fd, b, sizeof b);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n <= 0 || m_line.size() > 1 << 20) { m_hear->setEnabled(false); QTimer::singleShot(0, this, [this] { lost("The service of receivers went"); }); return; }
        m_line.append(b, n);
        for (qsizetype e; (e = m_line.indexOf('\n')) >= 0; m_line.remove(0, e + 1)) take(QJsonDocument::fromJson(m_line.left(e)).object());
    }
    void take(const QJsonObject &o)
    {
        const QString c = o.value(QStringLiteral("class")).toString();
        const auto v = [&](const char *k) { return o.value(QLatin1String(k)).toDouble(); };
        if (c == u"DEVICES") m_word = o.value(QStringLiteral("devices")).toArray().isEmpty() ? QStringLiteral("No receiver is plugged in") : QStringLiteral("Waiting for the satellites. It needs to see the sky");
        else if (c == u"DEVICE") m_word = v("activated") > 0 || o.value(QStringLiteral("activated")).isString() ? QStringLiteral("Waiting for the satellites. It needs to see the sky") : QStringLiteral("No receiver is plugged in");
        else if (c == u"TPV") {
            if (v("mode") < 2 || !o.contains(QStringLiteral("lat")) || !o.contains(QStringLiteral("lon"))) { m_at.clear(); m_word = QStringLiteral("Waiting for the satellites. It needs to see the sky"); }
            else {
                m_word.clear();
                m_at = {{QStringLiteral("lon"), v("lon")}, {QStringLiteral("lat"), v("lat")}, {QStringLiteral("error"), o.contains(QStringLiteral("eph")) ? v("eph") : std::max(v("epx"), v("epy"))},
                        {QStringLiteral("speed"), v("speed")}, {QStringLiteral("track"), v("track")}, {QStringLiteral("height"), o.contains(QStringLiteral("altMSL")) ? v("altMSL") : v("alt")}};
            }
        } else return;
        emit changed();
    }

    bool m_on = false;
    int m_fd = -1;
    QSocketNotifier *m_hear = nullptr;
    QByteArray m_line;
    QVariantMap m_at;
    QString m_word;
    QTimer m_again;
};
