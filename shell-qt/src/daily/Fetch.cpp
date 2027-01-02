#include "Fetch.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUrl>

static QString s(const char *t) { return QString::fromLatin1(t); }

Fetch::Fetch(QObject *parent) : QObject(parent)
{
    m_curl.setStandardOutputFile(QProcess::nullDevice());
    connect(&m_curl, &QProcess::finished, this, [this](int code, QProcess::ExitStatus how) { finished(how == QProcess::NormalExit ? code : -1); });
    connect(&m_curl, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) end(s("curl is not here")); });
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        const qint64 had = QFileInfo(part(m_now.to)).size(), came = had - m_from;
        const double secs = m_since.elapsed() / 1000.0;
        const qint64 speed = secs > 1 ? qint64(came / secs) : 0;
        tell(m_at, {{s("state"), s("coming")}, {s("had"), had}, {s("size"), m_now.size}, {s("speed"), speed},
                    {s("left"), speed > 0 && m_now.size > had ? (m_now.size - had) / speed : 0}});
        // How fast it goes now, not how fast it went an hour ago.
        if (secs > 20) { m_from = had; m_since.restart(); }
    });
}

Fetch::~Fetch()
{
    m_curl.disconnect(this);
    m_check.disconnect(this);
    for (QProcess *p : {&m_curl, &m_check})
        if (p->state() != QProcess::NotRunning) { p->terminate(); if (!p->waitForFinished(1500)) { p->kill(); p->waitForFinished(500); } }
}

qint64 Fetch::room(const QString &to)
{
    QDir d(QFileInfo(to).path());
    while (!d.exists() && d.path() != s("/") && !d.path().isEmpty()) d.setPath(QFileInfo(d.path()).path());
    return QStorageInfo(d.path()).bytesAvailable();
}

QString Fetch::add(const Job &job)
{
    const QUrl u(job.url);
    if (u.scheme() != s("https") && !(u.scheme() == s("http") && u.host() == s("127.0.0.1"))) return s("That is not a safe address");
    if (job.id == m_at) return {};
    for (const Job &j : std::as_const(m_queue)) if (j.id == job.id) return {};
    const qint64 had = QFileInfo(part(job.to)).size();
    if (job.size > 0 && job.size - had + (200 << 20) > room(job.to)) return s("There is not enough room on the disk");
    if (!QDir().mkpath(QFileInfo(job.to).path())) return s("The folder for it could not be made");
    m_queue << job;
    tell(job.id, {{s("state"), s("waiting")}, {s("had"), had}, {s("size"), job.size}});
    if (m_at.isEmpty()) next();
    return {};
}

void Fetch::tell(const QString &id, const QVariantMap &what)
{
    if (what.isEmpty()) m_told.remove(id); else m_told[id] = what;
    emit changed();
}

void Fetch::next()
{
    if (m_queue.isEmpty()) { m_at.clear(); emit changed(); return; }
    m_now = m_queue.takeFirst();
    m_at = m_now.id;
    m_again = 0;
    m_stopped = m_forget = false;
    start();
}

void Fetch::start()
{
    const QString p = part(m_now.to);
    m_from = QFileInfo(p).size();
    if (m_now.size > 0 && m_from >= m_now.size) { if (m_from > m_now.size) QFile::remove(p); else return check(); }
    m_since.start();
    m_tick.start();
    // A server that has lost its place sends nothing for a minute: try again.
    m_curl.start(s("curl"), {s("-fsSL"), s("--proto"), s("=https,http"), s("--proto-redir"), s("=https,http"), s("--connect-timeout"), s("20"), s("--speed-limit"), s("200"), s("--speed-time"), s("60"),
                             s("-A"), s("Symbiote-OS"), s("-C"), s("-"), s("-o"), p, s("--"), m_now.url});
    tell(m_at, {{s("state"), s("coming")}, {s("had"), m_from}, {s("size"), m_now.size}});
}

void Fetch::finished(int code)
{
    m_tick.stop();
    if (m_at.isEmpty()) return;
    if (m_stopped) return end({});
    const qint64 had = QFileInfo(part(m_now.to)).size();
    // 33 and 36: there is nothing after what is here, or the server cannot begin in the middle.
    if (code == 0 || ((code == 22 || code == 33) && m_now.size > 0 && had == m_now.size)) return check();
    if (code == 33 || code == 36) { QFile::remove(part(m_now.to)); if (++m_again < 3) return start(); }
    if (code == 23) return end(Fetch::room(m_now.to) < (50 << 20) ? s("The disk is full") : s("It could not be written"));
    if (had > m_from) m_again = 0;
    const bool gone = code == 5 || code == 6 || code == 7 || code == 18 || code == 28 || code == 35 || code == 52 || code == 55 || code == 56 || code == 92;
    if (gone && ++m_again <= 6) {
        tell(m_at, {{s("state"), s("coming")}, {s("had"), had}, {s("size"), m_now.size}, {s("error"), s("No answer. Trying again")}});
        QTimer::singleShot(qEnvironmentVariableIsSet("SYMBIOTE_TESTING") ? 50 : 3000 * m_again, this, [this, id = m_at] {
            if (m_at != id || m_curl.state() != QProcess::NotRunning) return;
            if (m_stopped) end({}); else start();
        });
        return;
    }
    end(code == 22 ? s("It is not there any more") : code == 60 ? s("The server is not who it says it is") : s("There is no connection. What came is kept"));
}

void Fetch::check()
{
    m_tick.stop();
    tell(m_at, {{s("state"), s("checking")}, {s("had"), QFileInfo(part(m_now.to)).size()}, {s("size"), m_now.size}});
    if (m_now.sha.isEmpty()) return compare({});
    static const QRegularExpression sum(s("^[0-9a-f]{64}"));
    if (!m_now.sha.contains(u'/')) return compare(m_now.sha.toLower());
    m_check.disconnect(this);
    connect(&m_check, &QProcess::finished, this, [this](int code) {
        const QString t = sum.match(QString::fromLatin1(m_check.readAllStandardOutput().left(400)).trimmed().toLower()).captured();
        if (m_stopped) end({});
        else if (code || t.isEmpty()) end(s("It could not be checked. Try again with a connection"));
        else compare(t);
    });
    m_check.start(s("curl"), {s("-fsSL"), s("--proto-redir"), s("=https"), s("--max-time"), s("60"), s("--"), m_now.sha});
}

void Fetch::compare(const QString &sha)
{
    const auto whole = [this] {
        QFile::remove(m_now.to);
        if (!QFile::rename(part(m_now.to), m_now.to)) return end(s("It could not be put in its place"));
        const Job j = m_now;
        tell(j.id, {});
        m_at.clear();
        emit done(j.id, j.to);
        if (m_at.isEmpty()) next();
    };
    if (sha.isEmpty()) return whole();
    m_check.disconnect(this);
    connect(&m_check, &QProcess::finished, this, [this, sha, whole](int code, QProcess::ExitStatus how) {
        if (m_stopped) return end({});
        if (code || how != QProcess::NormalExit) return end(s("It could not be read back"));
        if (QString::fromLatin1(m_check.readAllStandardOutput().left(64)) == sha) return whole();
        QFile::remove(part(m_now.to));
        end(s("It came broken, and was thrown away. Try again"));
    });
    m_check.start(s("sha256sum"), {s("--"), part(m_now.to)});
}

void Fetch::end(const QString &error)
{
    m_tick.stop();
    if (m_at.isEmpty()) return;
    const QString id = m_at;
    const qint64 had = QFileInfo(part(m_now.to)).size();
    m_at.clear();
    if (m_forget) { QFile::remove(part(m_now.to)); tell(id, {}); }
    else tell(id, {{s("state"), error.isEmpty() ? s("stopped") : s("failed")}, {s("had"), had}, {s("size"), m_now.size}, {s("error"), error}});
    next();
}

void Fetch::stop(const QString &id, bool forget)
{
    for (qsizetype i = 0; i < m_queue.size(); ++i)
        if (m_queue[i].id == id) {
            const QString p = part(m_queue.takeAt(i).to);
            if (forget) QFile::remove(p);
            return tell(id, {});
        }
    if (id != m_at) return tell(id, {});
    m_stopped = true;
    m_forget = forget;
    if (m_curl.state() != QProcess::NotRunning) m_curl.terminate();
    else if (m_check.state() != QProcess::NotRunning) m_check.kill();
    else end({});
}
