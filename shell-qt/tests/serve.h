#pragma once
// A server of one file, which can be told to hang up half way: curl asks it as it would another.
#include <QByteArray>
#include <QList>
#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <thread>
#include <unistd.h>

class Serve
{
public:
    /** What is asked for, its headers and all, and what to answer: head and body. */
    using Answer = std::function<QByteArray(const QByteArray &asked)>;
    explicit Serve(Answer a) : m_answer(std::move(a))
    {
        m_fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof at;
        if (bind(m_fd, reinterpret_cast<sockaddr *>(&at), n) || listen(m_fd, 16)) return;
        getsockname(m_fd, reinterpret_cast<sockaddr *>(&at), &n);
        port = ntohs(at.sin_port);
        m_run = std::thread([this] {
            for (;;) {
                const int c = accept4(m_fd, nullptr, nullptr, SOCK_CLOEXEC);
                // A program of ours that ended interrupts this, and is no reason to close.
                if (c < 0 && (errno == EINTR || errno == ECONNABORTED)) continue;
                if (c < 0 && !m_over) std::fprintf(stderr, "Serve: no longer answers, %s\n", std::strerror(errno));
                if (c < 0) return;
                // Nor may one who says nothing keep the others waiting.
                const timeval most{5, 0};
                setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &most, sizeof most);
                QByteArray q;
                char b[4096];
                qsizetype body = -1;
                while (body < 0 || q.size() < body) {
                    const ssize_t r = read(c, b, sizeof b);
                    if (r < 0 && errno == EINTR) continue;
                    if (r <= 0) break;
                    q.append(b, r);
                    const qsizetype e = q.indexOf("\r\n\r\n");
                    if (e >= 0 && body < 0) { const qsizetype l = q.toLower().indexOf("\r\ncontent-length:"); body = e + 4 + (l < 0 || l > e ? 0 : q.mid(l + 17, q.indexOf("\r\n", l + 2) - l - 17).trimmed().toLongLong()); }
                }
                { std::lock_guard<std::mutex> g(m_lock); m_asked << q; }
                const QByteArray out = m_answer(q);
                for (qsizetype i = 0; i < out.size();) { const ssize_t w = send(c, out.constData() + i, size_t(out.size() - i), MSG_NOSIGNAL); if (w < 0 && errno == EINTR) continue; if (w <= 0) break; i += w; }
                shutdown(c, SHUT_WR);
                close(c);
            }
        });
    }
    ~Serve() { m_over = true; shutdown(m_fd, SHUT_RDWR); close(m_fd); if (m_run.joinable()) m_run.join(); }
    QList<QByteArray> asked() { std::lock_guard<std::mutex> g(m_lock); return m_asked; }
    static QByteArray ok(const QByteArray &body) { return "HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body; }
    /** The part that was asked for; `most` bytes of it before it hangs up. */
    static QByteArray part(const QByteArray &asked, const QByteArray &all, qsizetype most = -1)
    {
        const qsizetype r = asked.toLower().indexOf("\r\nrange: bytes=");
        if (r < 0) { QByteArray o = ok(all); if (most >= 0) o.chop(all.size() - most); return o; }
        const QList<QByteArray> l = asked.mid(r + 15, asked.indexOf("\r\n", r + 2) - r - 15).split('-');
        const qsizetype from = l.value(0).toLongLong(), to = l.value(1).isEmpty() ? all.size() - 1 : l[1].toLongLong();
        if (from >= all.size()) return "HTTP/1.1 416 No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
        const QByteArray b = all.mid(from, to - from + 1);
        return "HTTP/1.1 206 Part\r\nContent-Length: " + QByteArray::number(b.size()) + "\r\nContent-Range: bytes " + QByteArray::number(from) + '-'
            + QByteArray::number(from + b.size() - 1) + '/' + QByteArray::number(all.size()) + "\r\nConnection: close\r\n\r\n" + (most < 0 ? b : b.left(most));
    }
    int port = 0;

private:
    Answer m_answer;
    std::mutex m_lock;
    QList<QByteArray> m_asked;
    std::thread m_run;
    std::atomic<bool> m_over{false};
    int m_fd = -1;
};
