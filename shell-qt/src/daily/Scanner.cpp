#include "Scanner.h"

#include "../Printers.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPainter>
#include <QBuffer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QTcpSocket>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QTransform>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <csignal>
#include <zlib.h>

namespace {

QString s(const char *t) { return QString::fromUtf8(t); }
constexpr int ROOM = 1100;      // MB for one picture: A4 in colour at 1200 is 430

/* mm, and who is asked first depends on where one lives. */
const struct { const char *id, *name; double w, h; } PAPERS[] = {
    {"a4", "A4", 210, 297}, {"letter", "Letter", 215.9, 279.4}, {"legal", "Legal", 215.9, 355.6}, {"a3", "A3", 297, 420},
    {"a5", "A5", 148, 210}, {"10x15", "Photo 10 × 15", 101.6, 152.4}, {"13x18", "Photo 13 × 18", 127, 178}, {"card", "Card", 90, 58},
};

QString clean(const QString &t)
{
    QString o;
    for (const QChar c : t) if (c.isPrint() && c != u'"' && c != u'=' && c != u'#' && c != u'|' && c != u'\\') o += c;
    return o.simplified().left(60);
}

} // namespace

// ── what it can do ─────────────────────────────────────────────

ScannerCan ScannerCan::read(const QString &said)
{
    ScannerCan c;
    static const QRegularExpression row(s("^\\s+(--?[A-Za-z][A-Za-z0-9-]*)(\\[=\\(yes\\|no\\)\\])?\\s*(.*?)\\s*\\[([^\\[\\]]*)\\]\\s*$"));
    static const QRegularExpression range(s("^([-0-9.]+)\\.\\.([-0-9.]+)"));
    const auto has = [](const QString &v, std::initializer_list<const char *> words) {
        for (const char *w : words) if (v.contains(QLatin1String(w), Qt::CaseInsensitive)) return true;
        return false;
    };
    double left = 0, top = 0;
    for (const QString &line : said.split(u'\n')) {
        const auto m = row.match(line);
        if (!m.hasMatch() || m.captured(4) == QLatin1String("inactive") || line.size() > 4000) continue;
        const QString name = m.captured(1), values = m.captured(3);
        const QStringList all = values.split(u'|', Qt::SkipEmptyParts);
        if (name == QLatin1String("--mode")) {
            c.modeOption = name;
            for (const QString &v : all) {
                if (c.colour.isEmpty() && has(v, {"color", "colour", "24bit", "24-bit", "rgb"})) c.colour = v;
                else if (c.grey.isEmpty() && has(v, {"gray", "grey"}) && !has(v, {"error", "diffusion"})) c.grey = v;
            }
        } else if (name == QLatin1String("--source") || name == QLatin1String("--scan-source") || name == QLatin1String("--doc-source")) {
            c.sourceOption = name;
            for (const QString &v : all) {
                const bool feeds = has(v, {"adf", "feeder"});
                if (feeds && has(v, {"duplex", "both"})) { if (c.both.isEmpty()) c.both = v; }
                else if (feeds && !has(v, {"back", "rear"})) { if (c.feeder.isEmpty()) c.feeder = v; }
                else if (!feeds && c.glass.isEmpty() && has(v, {"flatbed", "flat", "platen", "normal", "document table", "glass"})) c.glass = v;
            }
        } else if (name == QLatin1String("--duplex") || name == QLatin1String("--adf-mode") || name == QLatin1String("--adf-duplex")) {
            c.twoOption = name;
            if (!m.captured(2).isEmpty()) c.twoOn = s("yes"), c.twoOff = s("no");
            else for (const QString &v : all) (has(v, {"duplex", "both"}) ? c.twoOn : c.twoOff) = v;
            if (c.twoOn.isEmpty() || c.twoOff.isEmpty()) c.twoOption.clear();
        } else if (name == QLatin1String("--resolution")) {
            if (const auto r = range.match(values); r.hasMatch()) {
                for (const int want : {75, 100, 150, 200, 300, 400, 600, 1200}) if (want >= r.captured(1).toDouble() && want <= r.captured(2).toDouble()) c.fine << want;
            } else for (QString v : all) { const int n = int(v.remove(s("dpi")).toDouble()); if (n >= 50 && n <= 1200 && !c.fine.contains(n)) c.fine << n; }
            std::sort(c.fine.begin(), c.fine.end());
        } else if (name == QLatin1String("-x") || name == QLatin1String("-y") || name == QLatin1String("-l") || name == QLatin1String("-t")) {
            const auto r = range.match(values);
            if (!r.hasMatch() || !values.contains(QLatin1String("mm"))) continue;
            const double most = qBound(0., r.captured(2).toDouble(), 2000.);
            (name == QLatin1String("-x") ? c.wide : name == QLatin1String("-y") ? c.high : name == QLatin1String("-l") ? left : top) = most;
        }
    }
    return c;
}

QString Scanner::plainly(const QString &e, bool feeder)
{
    const auto has = [&](const char *t) { return e.contains(QLatin1String(t), Qt::CaseInsensitive); };
    if (has("out of documents")) return feeder ? s("There is no paper in the feeder") : s("It says that there is no paper");
    if (has("jammed")) return s("The paper is stuck in the feeder");
    if (has("cover is open")) return s("The cover of the scanner is open");
    if (has("busy")) return s("Something else is using the scanner");
    if (has("access to resource has been denied") || has("permission denied")) return s("The scanner does not let this account use it");
    if (has("out of memory")) return s("There is no memory for a picture that large. Scan with less detail");
    if (has("no space left")) return s("There is no room on the disk");
    if (has("invalid argument") || has("device i/o") || has("open of device")) return s("The scanner does not answer. See that it is on and awake");
    const QString last = e.trimmed().section(u'\n', -1).section(s("scanimage: "), -1).trimmed().left(160);
    return last.isEmpty() ? s("The scanner stopped without saying why") : s("The scanner stopped: ") + last;
}

// ── which there are ────────────────────────────────────────────

Scanner::Scanner(QObject *parent) : QObject(parent)
{
    m_hands.setMaxThreadCount(1);
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + s("/symbiote/scans");
    // Two windows do not write over each other: each has a folder, and what was
    // left in one is there for the next that takes it.
    for (int i = 1; i < 50; ++i) {
        m_folder = base + u'/' + QString::number(i);
        QDir().mkpath(m_folder);
        QFile::setPermissions(m_folder, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        m_lock = std::make_unique<QLockFile>(m_folder + s("/lock"));
        m_lock->setStaleLockTime(0);
        if (m_lock->tryLock(0)) break;
    }
    SheetProvider::folder = m_folder;
    QFile f(m_folder + s("/list.json"));
    QStringList mine;
    if (f.open(QIODevice::ReadOnly))
        for (const QJsonValue v : QJsonDocument::fromJson(f.readAll()).array()) {
            const Sheet p = SheetProvider::sheet(v[s("key")].toString());
            if (p.file.isEmpty() || !QFileInfo::exists(m_folder + u'/' + p.file)) continue;
            m_pages << p;
            mine << p.file;
            m_next = qMax(m_next, p.file.section(u'.', 0, 0).toInt() + 1);
        }
    // What was only there to go back to, and what a scan that broke off left.
    for (const QFileInfo &i : QDir(m_folder).entryInfoList(QDir::Files))
        if (!mine.contains(i.fileName()) && i.fileName() != QLatin1String("lock") && i.fileName() != QLatin1String("list.json")) QFile::remove(i.filePath());

    m_places = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + s("/symbiote/sane-") + QString::number(QCoreApplication::applicationPid());
    QSettings c(s("symbiote"), s("scanner"));
    for (const QVariant &v : c.value(s("far")).toList()) {
        const QVariantMap m = v.toMap();
        m_far << FarScanner{m.value(s("name")).toString(), m.value(s("url")).toString()};
    }
    m_device = c.value(s("device")).toString();
    m_how = c.value(s("how")).toMap();
    writePlaces();
}

Scanner::~Scanner()
{
    for (QProcess *p : findChildren<QProcess *>()) {
        p->disconnect(this);
        p->terminate();
        if (!p->waitForFinished(1500)) p->kill(), p->waitForFinished(500);
    }
    if (m_seeking) m_seeking->wait();
    m_hands.waitForDone();
    QDir(m_places).removeRecursively();
}

/* The ones on the network are told to the driver, which then need not look for
 * them itself: that takes a service that is always listening. */
void Scanner::writePlaces()
{
    QDir().mkpath(m_places);
    QSaveFile f(m_places + s("/airscan.conf"));
    if (!f.open(QIODevice::WriteOnly)) return;
    QByteArray t = "[devices]\n";
    for (const FarScanner &p : std::as_const(m_far)) t += '"' + clean(p.name).toUtf8() + "\" = " + p.url.toUtf8() + ", eSCL\n";
    t += "[options]\ndiscovery = disable\n";
    f.write(t);
    f.commit();
    QVariantList l;
    for (const FarScanner &p : std::as_const(m_far)) l << QVariantMap{{s("name"), p.name}, {s("url"), p.url}};
    QSettings(s("symbiote"), s("scanner")).setValue(s("far"), l);
}

bool Scanner::know(const FarScanner &f)
{
    static const QRegularExpression good(s("^https?://[A-Za-z0-9.-]+(:[0-9]{1,5})?/[A-Za-z0-9/_.-]*$"));
    if (!good.match(f.url).hasMatch() || clean(f.name).isEmpty()) return false;
    for (FarScanner &p : m_far) {
        if (p.url == f.url) return false;
        // The same one with another address, which the network gave it since.
        if (p.name == f.name) { p.url = f.url; return true; }
    }
    if (m_far.size() >= 40) return false;
    m_far << f;
    return true;
}

QProcess *Scanner::run(const QStringList &args)
{
    auto *p = new QProcess(this);
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    e.insert(s("LC_ALL"), s("C.UTF-8"));
    // Ours first, and after the colon the ones of the system.
    e.insert(s("SANE_CONFIG_DIR"), m_places + u':' + qEnvironmentVariable("SYMBIOTE_SANE"));
    p->setProcessEnvironment(e);
    p->setStandardInputFile(QProcess::nullDevice());
    p->start(qEnvironmentVariable("SYMBIOTE_SCANIMAGE", s("scanimage")), args, QIODevice::ReadOnly);
    return p;
}

void Scanner::look()
{
    if (m_looking) return;
    // The one of the last time is asked at once, before knowing of the others.
    if (m_list.isEmpty() && m_can.isEmpty() && m_device.startsWith(QLatin1String("airscan:")))
        for (const FarScanner &f : std::as_const(m_far))
            if (m_device.endsWith(u':' + clean(f.name))) { m_list = {QVariantMap{{s("v"), m_device}, {s("t"), f.name}, {s("far"), true}}}; ask(); break; }
    list(false);
    // A hole in the firewall for as long as it takes to hear them.
    if (!qEnvironmentVariableIsSet("SYMBIOTE_TESTING"))
        QProcess::startDetached(s("systemctl"), {s("--no-ask-password"), s("--no-block"), s("start"), s("symbiote-seek.service")});
    ++m_looking;
    auto found = std::make_shared<QVector<FarScanner>>();
    auto closed = std::make_shared<QString>();
    m_seeking = QThread::create([found, closed] {
        const QVector<FarScanner> near = onCable(qEnvironmentVariableIntValue("SYMBIOTE_CABLE") ?: 60000);
        if (near.isEmpty()) *closed = speaksAsPrinter(qEnvironmentVariable("SYMBIOTE_SYS", s("/sys")));
        *found = near + seek(qEnvironmentVariableIntValue("SYMBIOTE_SEEK") ?: 4000);
    });
    m_seeking->setParent(this);
    connect(m_seeking, &QThread::finished, this, [this, found, closed] {
        m_closed = *closed;
        m_seeking->deleteLater();
        m_seeking = nullptr;
        bool more = false;
        for (const FarScanner &f : std::as_const(*found)) more |= know(f);
        if (more) writePlaces(), list(true);
        --m_looking;
        emit scannersChanged();
    });
    m_seeking->start();
    emit scannersChanged();
}

void Scanner::list(bool last)
{
    ++m_looking;
    QProcess *p = run({s("--formatted-device-list=%d\x1f%v\x1f%m\x1f%t%n")});
    const auto done = [this, p, last] {
        p->deleteLater();
        QVariantList l;
        for (const QString &row : QString::fromUtf8(p->readAllStandardOutput()).split(u'\n')) {
            const QStringList f = row.split(QChar(0x1f));
            // Webcams call themselves scanners too.
            if (f.size() < 4 || f[0].isEmpty() || f[0].startsWith(QLatin1String("v4l:"))) continue;
            if (f[0].startsWith(QLatin1String("test:")) && !qEnvironmentVariableIsSet("SYMBIOTE_TESTING")) continue;
            const bool far = f[0].startsWith(QLatin1String("airscan:"));
            QString name = far ? f[2] : f[1] == QLatin1String("Noname") || f[2].startsWith(f[1], Qt::CaseInsensitive) ? f[2] : f[1] + u' ' + f[2];
            l << QVariantMap{{s("v"), f[0]}, {s("t"), name.replace(u'_', u' ').simplified()}, {s("far"), far}};
        }
        const bool changed = l != m_list;
        m_list = l;
        --m_looking;
        bool here = false;
        for (const QVariant &v : std::as_const(l)) {
            const QString id = v.toMap().value(s("v")).toString();
            // The one that was just added is the one that is wanted.
            if (!m_hope.isEmpty() && id.startsWith(QLatin1String("airscan:")) && id.endsWith(u':' + m_hope)) { m_hope.clear(); if (!m_open && id != m_device) m_device = id, m_can.clear(); }
        }
        for (const QVariant &v : std::as_const(l)) here |= v.toMap().value(s("v")) == m_device;
        // The one of the last time may be one of those still being looked for.
        if (!here && !l.isEmpty() && (m_device.isEmpty() || last || !m_looking)) { m_device = l[0].toMap().value(s("v")).toString(); here = true; m_can.clear(); }
        if (here && m_can.isEmpty()) ask();
        if (changed || !m_looking) emit scannersChanged();
    };
    connect(p, &QProcess::finished, this, done);
    connect(p, &QProcess::errorOccurred, this, [this, done](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        m_why = s("What speaks with scanners is not installed");
        emit canChanged();
        done();
    });
}

void Scanner::setDevice(const QString &d)
{
    if (d == m_device || m_open) return;
    m_device = d;
    QSettings(s("symbiote"), s("scanner")).setValue(s("device"), d);
    m_can.clear();
    emit scannersChanged();
    ask();
}

void Scanner::ask()
{
    const int turn = ++m_asked;
    m_why.clear();
    emit canChanged();
    QProcess *p = run({s("-d"), m_device, s("-A"), s("--format=pnm")});
    connect(p, &QProcess::finished, this, [this, p, turn](int code) {
        p->deleteLater();
        if (turn != m_asked) return;
        if (code) m_why = plainly(QString::fromUtf8(p->readAllStandardError()), false);
        else m_is = ScannerCan::read(QString::fromUtf8(p->readAllStandardOutput())), settle();
        emit canChanged();
    });
    // One that is asleep or gone is not waited for all day.
    QTimer::singleShot(40000, p, [p] { p->kill(); });
}

void Scanner::settle()
{
    QVariantList inks, fines, from, papers;
    const auto put = [](QVariantList &l, const QString &v, const QString &t) { l << QVariantMap{{s("v"), v}, {s("t"), t}}; };
    if (!m_is.colour.isEmpty()) put(inks, s("colour"), s("In colour"));
    if (!m_is.grey.isEmpty() || m_is.colour.isEmpty()) put(inks, s("grey"), s("In grey"));
    put(inks, s("black"), s("Black and white"));
    for (const int f : std::as_const(m_is.fine))
        if (f >= 100 || m_is.fine.size() < 3) put(fines, QString::number(f), QString::number(f) + (f == 300 ? s(" dpi, for papers") : f == 600 ? s(" dpi, for photos") : f <= 150 ? s(" dpi, quick") : s(" dpi")));
    const bool feeds = !m_is.feeder.isEmpty() || !m_is.both.isEmpty();
    if (!m_is.glass.isEmpty() || !feeds) put(from, s("glass"), s("Glass"));
    if (!m_is.feeder.isEmpty()) put(from, s("feeder"), s("Feeder"));
    if (!m_is.both.isEmpty() || (!m_is.feeder.isEmpty() && !m_is.twoOption.isEmpty())) put(from, s("both"), s("Both sides"));
    if (m_is.wide > 0 && m_is.high > 0) {
        for (const auto &p : PAPERS) if (p.w <= m_is.wide + 1.5 && p.h <= m_is.high + 1.5) put(papers, s(p.id), s(p.name));
        put(papers, s("all"), s("All it can see"));
    }
    m_can = {{s("inks"), inks}, {s("fines"), fines}, {s("from"), from}, {s("papers"), papers}};
    const auto pick = [&](const char *what, const QVariantList &l, const QString &usual) {
        QStringList v;
        for (const QVariant &x : l) v << x.toMap().value(s("v")).toString();
        if (!v.contains(m_how.value(s(what)).toString())) m_how[s(what)] = v.contains(usual) ? usual : v.value(0);
    };
    pick("ink", inks, s("colour"));
    pick("fine", fines, s("300"));
    pick("from", from, s("glass"));
    pick("paper", papers, QLocale::system().measurementSystem() == QLocale::MetricSystem ? s("a4") : s("letter"));
}

void Scanner::set(const QString &what, const QString &v)
{
    m_how[what] = v;
    QSettings(s("symbiote"), s("scanner")).setValue(s("how"), m_how);
    emit canChanged();
}

static QString modelOf(const QString &said)
{
    static const QRegularExpression model(s("<(?:\\w+:)?MakeAndModel>([^<]{1,100})<"));
    return clean(model.match(said).captured(1));
}

void Scanner::add(const QString &address)
{
    QString host = address.trimmed();
    host.remove(QRegularExpression(s("^[a-z]+://"))).remove(QRegularExpression(s("/.*$")));
    static const QRegularExpression good(s("^[A-Za-z0-9][A-Za-z0-9.-]{0,250}(:[0-9]{1,5})?$"));
    if (!good.match(host).hasMatch()) { emit failed(s("An address looks like 192.168.1.20")); return; }
    QStringList tries;
    if (host.contains(u':')) tries << s("http://") + host + s("/eSCL/") << s("https://") + host + s("/eSCL/");
    else tries << s("http://") + host + s("/eSCL/") << s("http://") + host + s(":8080/eSCL/") << s("https://") + host + s("/eSCL/");
    ++m_looking;
    emit scannersChanged();
    auto next = std::make_shared<std::function<void()>>();
    *next = [this, tries, host, next, i = 0]() mutable {
        if (i >= tries.size()) {
            --m_looking;
            emit scannersChanged();
            emit failed(s("No scanner answers at ") + host);
            QTimer::singleShot(0, this, [next] { *next = {}; });
            return;
        }
        const QString url = tries[i++];
        auto *p = new QProcess(this);
        // Scanners make their own certificates, which nobody else knows.
        p->start(s("curl"), {s("-sfkm"), s("6"), s("--max-filesize"), s("1000000"), s("--"), url + s("ScannerCapabilities")}, QIODevice::ReadOnly);
        connect(p, &QProcess::finished, this, [this, p, url, host, next](int code) {
            p->deleteLater();
            const QString said = QString::fromUtf8(p->readAllStandardOutput());
            if (code || !said.contains(QLatin1String("ScannerCapabilities"))) return (*next)();
            QString name = modelOf(said);
            if (name.isEmpty()) name = s("Scanner at ") + host;
            know({name, url});
            writePlaces();
            m_hope = name;
            --m_looking;
            list(true);
            QTimer::singleShot(0, this, [next] { *next = {}; });
        });
    };
    (*next)();
}

void Scanner::forget(const QString &device)
{
    for (int i = 0; i < m_far.size(); ++i)
        if (device.endsWith(u':' + clean(m_far[i].name))) { m_far.removeAt(i); break; }
    writePlaces();
    if (device == m_device) m_device.clear(), m_can.clear(), emit canChanged();
    list(true);
}

// ── the network ────────────────────────────────────────────────

QVector<FarScanner> Scanner::heard(const QByteArray &b, const QString &from)
{
    const auto *d = reinterpret_cast<const uchar *>(b.constData());
    const int n = int(b.size());
    const auto two = [&](int i) { return i + 1 < n ? d[i] << 8 | d[i + 1] : 0; };
    const auto name = [&](int *i) {
        QByteArray out;
        int at = *i, jumps = 0;
        bool gone = false;
        while (at < n) {
            const int l = d[at];
            if (l >= 0xc0) {
                if (at + 1 >= n || ++jumps > 20) return QByteArray();
                if (!gone) *i = at + 2, gone = true;
                at = (l & 0x3f) << 8 | d[at + 1];
                continue;
            }
            ++at;
            if (!l) { if (!gone) *i = at; return out; }
            if (l > 63 || at + l > n || out.size() > 255) return QByteArray();
            out += b.mid(at, l) + '.';
            at += l;
        }
        *i = n + 1;
        return QByteArray();
    };
    if (n < 12 || !(d[2] & 0x80)) return {};
    int i = 12;
    for (int q = two(4); q > 0 && i < n; --q) name(&i), i += 4;
    struct Found { int port = 0; QString path, title; bool tls = false, is = false; };
    QMap<QByteArray, Found> all;
    const QByteArray open = "._uscan._tcp.local.", shut = "._uscans._tcp.local.";
    for (int k = qMin(two(6) + two(8) + two(10), 400); k > 0 && i < n; --k) {
        const QByteArray who = name(&i);
        if (i + 10 > n) break;
        const int type = two(i), length = two(i + 8);
        i += 10;
        if (i + length > n) break;
        const bool tls = who.endsWith(shut);
        if (tls || who.endsWith(open)) {
            Found &f = all[who];
            f.tls = tls;
            if (type == 33 && length > 6) f.port = two(i + 4);
            else if (type == 16) {
                for (int t = i; t < i + length;) {
                    const int l = d[t++];
                    const QByteArray one = b.mid(t, qMin(l, i + length - t));
                    t += l;
                    const int eq = int(one.indexOf('='));
                    const QByteArray key = one.left(eq).toLower();
                    if (key == "rs") f.path = QString::fromUtf8(one.mid(eq + 1));
                    else if (key == "ty") f.title = QString::fromUtf8(one.mid(eq + 1));
                }
                f.is = true;
            }
        }
        i += length;
    }
    QVector<FarScanner> out;
    static const QRegularExpression slashes(s("^/+|/+$"));
    for (const bool tls : {false, true})
        for (auto f = all.cbegin(); f != all.cend(); ++f) {
            if (f->tls != tls || !f->port) continue;
            QString t = clean(f->title);
            if (t.isEmpty()) t = clean(QString::fromUtf8(f.key().left(f.key().indexOf("._uscan"))));
            QString path = f->is ? QString(f->path).remove(slashes) : s("eSCL");
            if (path.isEmpty()) path = s("eSCL");
            bool same = false;
            for (const FarScanner &o : std::as_const(out)) same |= o.name == t;
            if (!same && !t.isEmpty()) out << FarScanner{t, (tls ? s("https://") : s("http://")) + from + u':' + QString::number(f->port) + u'/' + path + u'/'};
        }
    return out;
}

/* The newest ones have one language for the cable and for the network, and a
 * service that comes with printing puts those of the cable on ports of this
 * computer, one after another. */
QVector<FarScanner> Scanner::onCable(int port)
{
    QVector<FarScanner> out;
    for (int i = port; i < port + 8; ++i) {
        QTcpSocket t;
        t.setProxy(QNetworkProxy::NoProxy);
        t.connectToHost(QHostAddress(QHostAddress::LocalHost), quint16(i));
        if (!t.waitForConnected(300)) continue;
        t.write("GET /eSCL/ScannerCapabilities HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");
        QByteArray b;
        QElapsedTimer since;
        since.start();
        while (since.elapsed() < 4000 && b.size() < 1000000 && !b.contains("ScannerCapabilities>") && t.waitForReadyRead(int(4000 - since.elapsed()))) b += t.readAll();
        b += t.readAll();
        const QString said = QString::fromUtf8(b);
        if (!said.contains(QLatin1String("ScannerCapabilities "))) continue;
        const QString name = modelOf(said);
        out << FarScanner{name.isEmpty() ? s("Scanner on the cable") : name, s("http://127.0.0.1:%1/eSCL/").arg(i)};
    }
    return out;
}

QString Scanner::speaksAsPrinter(const QString &sys)
{
    const auto read = [](const QString &p) { QFile f(p); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(200)).trimmed() : QString(); };
    const QString all = sys + s("/bus/usb/devices/");
    for (const QString &i : QDir(all).entryList({s("*:*")}, QDir::AllEntries | QDir::System | QDir::NoDotAndDotDot)) {
        // Class 7 is printing, and its language 4 is the one of the network.
        if (read(all + i + s("/bInterfaceClass")) != QLatin1String("07") || read(all + i + s("/bInterfaceProtocol")) != QLatin1String("04")) continue;
        const QString it = all + i.section(u':', 0, 0), maker = read(it + s("/manufacturer")), name = read(it + s("/product"));
        const QString full = clean(name.startsWith(maker, Qt::CaseInsensitive) ? name : maker + u' ' + name);
        return full.isEmpty() ? s("What is on the cable") : full;
    }
    return {};
}

QVector<FarScanner> Scanner::seek(int ms)
{
    QVector<FarScanner> out;
    const int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return out;
    const int one = 1, far = 255;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
    setsockopt(fd, IPPROTO_IP, IP_MULTICAST_TTL, &far, sizeof far);
    sockaddr_in me{};
    me.sin_family = AF_INET;
    me.sin_port = htons(5353);
    me.sin_addr.s_addr = INADDR_ANY;
    sockaddr_in all = me;
    inet_pton(AF_INET, "224.0.0.251", &all.sin_addr);
    if (bind(fd, reinterpret_cast<sockaddr *>(&me), sizeof me)) { close(fd); return out; }
    QVector<in_addr> mine;
    if (ifaddrs *list = nullptr; !getifaddrs(&list)) {
        for (ifaddrs *i = list; i; i = i->ifa_next)
            if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_UP) && (i->ifa_flags & IFF_MULTICAST) && !(i->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT)))
                mine << reinterpret_cast<sockaddr_in *>(i->ifa_addr)->sin_addr;
        freeifaddrs(list);
    }
    for (const in_addr &a : std::as_const(mine)) {
        ip_mreq r{all.sin_addr, a};
        setsockopt(fd, IPPROTO_IP, IP_ADD_MEMBERSHIP, &r, sizeof r);
    }
    // "Who is a scanner?", plain and with a lock on it.
    QByteArray q = QByteArray::fromHex("000000000002000000000000");
    for (const char *kind : {"\x06_uscan", "\x07_uscans"}) q += QByteArray(kind) + "\x04_tcp\x05local" + QByteArray(1, '\0') + QByteArray::fromHex("000c0001");
    const auto started = std::chrono::steady_clock::now();
    const auto gone = [&] { return int(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count()); };
    int asked = 0;
    while (gone() < ms && !QThread::currentThread()->isInterruptionRequested()) {
        // The firewall opens a moment later than one asks for it.
        if (const int at[] = {250, 1000, 2200}; asked < 3 && gone() >= at[asked]) {
            ++asked;
            for (const in_addr &a : std::as_const(mine)) {
                setsockopt(fd, IPPROTO_IP, IP_MULTICAST_IF, &a, sizeof a);
                sendto(fd, q.constData(), size_t(q.size()), 0, reinterpret_cast<sockaddr *>(&all), sizeof all);
            }
        }
        pollfd p{fd, POLLIN, 0};
        if (poll(&p, 1, 100) <= 0) continue;
        char buffer[9000];
        sockaddr_in who{};
        socklen_t size = sizeof who;
        const ssize_t got = recvfrom(fd, buffer, sizeof buffer, 0, reinterpret_cast<sockaddr *>(&who), &size);
        char text[INET_ADDRSTRLEN] = "";
        // Only who is on this network, never one further away.
        const quint32 a = ntohl(who.sin_addr.s_addr);
        const bool near = a >> 24 == 10 || a >> 20 == 0xac1 || a >> 16 == 0xc0a8 || a >> 16 == 0xa9fe;
        if (got <= 0 || !near || !inet_ntop(AF_INET, &who.sin_addr, text, sizeof text)) continue;
        for (const FarScanner &f : heard(QByteArray(buffer, got), QString::fromLatin1(text))) {
            bool same = false;
            for (const FarScanner &o : std::as_const(out)) same |= o.name == f.name;
            if (!same && out.size() < 40) out << f;
        }
    }
    close(fd);
    return out;
}

// ── scanning ───────────────────────────────────────────────────

void Scanner::scan()
{
    if (m_open || m_can.isEmpty()) return;
    const QString from = m_how.value(s("from")).toString(), ink = m_how.value(s("ink")).toString();
    const bool feeds = from != QLatin1String("glass");
    m_in = s("in-") + QString::number(m_next);
    QStringList a{s("-d"), m_device, s("--format=pnm"), s("--progress"), s("--batch-print"), s("--batch=") + m_folder + u'/' + m_in + s("-%d.pnm")};
    if (!feeds) a << s("--batch-count=1");
    if (!m_is.sourceOption.isEmpty()) {
        const QString v = from == QLatin1String("glass") ? m_is.glass : from == QLatin1String("both") && !m_is.both.isEmpty() ? m_is.both : m_is.feeder;
        if (!v.isEmpty()) a << m_is.sourceOption + u'=' + v;
    }
    if (feeds && !m_is.twoOption.isEmpty() && m_is.both.isEmpty()) a << m_is.twoOption + u'=' + (from == QLatin1String("both") ? m_is.twoOn : m_is.twoOff);
    if (const QString v = ink == QLatin1String("colour") || m_is.grey.isEmpty() ? m_is.colour : m_is.grey; !v.isEmpty()) a << m_is.modeOption + u'=' + v;
    if (const QString v = m_how.value(s("fine")).toString(); !v.isEmpty()) a << s("--resolution=") + v;
    for (const auto &p : PAPERS)
        if (m_how.value(s("paper")).toString() == QLatin1String(p.id) && m_is.wide > 0)
            a << s("-x") << QString::number(qMin(p.w, m_is.wide)) << s("-y") << QString::number(qMin(p.h, m_is.high));
    m_said.clear();
    m_part = 0, m_came = 0, m_stopped = false, m_open = true;
    m_scan = run(a);
    connect(m_scan, &QProcess::readyReadStandardError, this, &Scanner::listen);
    connect(m_scan, &QProcess::readyReadStandardOutput, this, &Scanner::listen);
    connect(m_scan, &QProcess::finished, this, [this, feeds](int code, QProcess::ExitStatus how) {
        listen();
        QProcess *p = m_scan;
        m_scan = nullptr;
        p->deleteLater();
        // After the last sheet is put away.
        m_hands.start([this, feeds, code, how, said = m_said, in = m_in] {
            for (const QString &left : QDir(m_folder).entryList({in + s("-*")})) QFile::remove(m_folder + u'/' + left);
            QMetaObject::invokeMethod(this, [this, feeds, code, how, said] {
                m_open = false;
                emit busyChanged();
                const bool empty = said.contains(QLatin1String("out of documents"));
                if (!m_stopped && (how != QProcess::NormalExit || code) && !(empty && m_came)) emit failed(plainly(said, feeds));
                emit ended(m_came);
            }, Qt::QueuedConnection);
        });
    });
    emit busyChanged();
}

void Scanner::listen()
{
    if (!m_scan) return;
    m_said += QString::fromUtf8(m_scan->readAllStandardError()).replace(u'\r', u'\n');
    static const QRegularExpression far(s("^Progress: ([0-9.]+)%"));
    const QStringList lines = m_said.split(u'\n');
    m_said = lines.last();
    QStringList kept;
    for (qsizetype i = 0; i + 1 < lines.size(); ++i) {
        if (const auto m = far.match(lines[i]); m.hasMatch()) m_part = qBound(0., m.captured(1).toDouble() / 100, 1.);
        else if (!lines[i].isEmpty()) kept << lines[i];
    }
    // What is not about how far it is stays, to say what went wrong.
    if (!kept.isEmpty()) m_said = kept.mid(qMax<qsizetype>(0, kept.size() - 12)).join(u'\n') + u'\n' + m_said;
    // Its name is said once it is whole; that it was scanned, a little before.
    while (m_scan && m_scan->canReadLine()) take(QFileInfo(QString::fromUtf8(m_scan->readLine()).trimmed()).fileName()), m_part = 0;
    emit busyChanged();
}

/* A sheet of 300 dots is 26 MB as it comes, and one of 1200 is 430: not for the
 * hands that draw the window. */
void Scanner::take(const QString &name)
{
    Sheet p;
    p.dpi = qBound(50, m_how.value(s("fine")).toInt(), 1200);
    p.look = m_how.value(s("ink")) == s("black") ? s("black") : s("as");
    p.file = QString::number(m_next++) + s(".jpg");
    m_hands.start([this, p, path = m_folder + u'/' + name, to = m_folder + u'/' + p.file] {
        QImage im;
        {
            QImageReader r(path, "ppm");
            QImageReader::setAllocationLimit(ROOM);
            im = r.read();
        }
        QFile::remove(path);
        QString why;
        if (im.isNull()) why = s("A sheet came broken, and is not here");
        else {
            if (im.isGrayscale()) im = std::move(im).convertToFormat(QImage::Format_Grayscale8);
            im.setDotsPerMeterX(qRound(p.dpi / 0.0254));
            im.setDotsPerMeterY(qRound(p.dpi / 0.0254));
            if (!im.save(to, "JPG", 95)) why = s("There is no room on the disk");
        }
        QMetaObject::invokeMethod(this, [this, p, why] {
            if (why.isEmpty()) return got(p);
            emit failed(why);
            stop();
        }, Qt::QueuedConnection);
    });
}

void Scanner::got(const Sheet &p)
{
    ++m_came;
    change([&] { m_pages << p; });
    emit came(int(m_pages.size()) - 1);
}

void Scanner::stop()
{
    if (!m_scan) return;
    m_stopped = true;
    // It takes the head back to its place before it goes.
    if (m_scan->processId() > 0) ::kill(pid_t(m_scan->processId()), SIGINT);
    QTimer::singleShot(10000, m_scan, [p = m_scan] { if (p) p->kill(); });
}

// ── the sheets ─────────────────────────────────────────────────

QVariantList Scanner::pages() const
{
    QVariantList l;
    for (const Sheet &p : m_pages) {
        const QSize size = QImageReader(m_folder + u'/' + p.file).size();
        const double w = size.width() * p.cut.width(), h = size.height() * p.cut.height();
        l << QVariantMap{{s("key"), SheetProvider::key(p)}, {s("look"), p.look}, {s("cut"), p.cut != QRectF(0, 0, 1, 1)}, {s("tilt"), p.tilt},
                         {s("shape"), w > 0 && h > 0 ? (p.turn & 1 ? h / w : w / h) : 0.7},
                         {s("mm"), QStringLiteral("%1 × %2 mm").arg(qRound((p.turn & 1 ? h : w) / p.dpi * 25.4)).arg(qRound((p.turn & 1 ? w : h) / p.dpi * 25.4))}};
    }
    return l;
}

void Scanner::change(const std::function<void()> &f)
{
    const QVector<Sheet> was = m_pages;
    f();
    if (m_pages == was) return;
    m_undo << was;
    if (m_undo.size() > 60) m_undo.removeFirst();
    m_redo.clear();
    keep();
}

/* What is here is on the disk at every moment. */
void Scanner::keep()
{
    QJsonArray a;
    for (const Sheet &p : std::as_const(m_pages)) a << QJsonObject{{s("key"), SheetProvider::key(p)}};
    QSaveFile f(m_folder + s("/list.json"));
    if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(a).toJson(QJsonDocument::Compact)), f.commit();
    emit pagesChanged();
}

void Scanner::undo() { if (m_undo.isEmpty()) return; m_redo << m_pages; m_pages = m_undo.takeLast(); keep(); }
void Scanner::redo() { if (m_redo.isEmpty()) return; m_undo << m_pages; m_pages = m_redo.takeLast(); keep(); }
void Scanner::turn(int i, int q) { if (i >= 0 && i < m_pages.size()) change([&] { m_pages[i].turn = ((m_pages[i].turn + q) % 4 + 4) % 4; }); }
void Scanner::uncut(int i) { if (i >= 0 && i < m_pages.size()) change([&] { m_pages[i].cut = {0, 0, 1, 1}; m_pages[i].tilt = 0; }); }
void Scanner::move(int a, int b) { if (a >= 0 && b >= 0 && a < m_pages.size() && b < m_pages.size()) change([&] { m_pages.move(a, b); }); }
void Scanner::remove(int i) { if (i >= 0 && i < m_pages.size()) change([&] { m_pages.removeAt(i); }); }

void Scanner::wear(int i, const QString &look)
{
    change([&] { for (int k = 0; k < m_pages.size(); ++k) if (i < 0 || k == i) m_pages[k].look = look; });
}

void Scanner::clear()
{
    m_pages.clear(), m_undo.clear(), m_redo.clear(), m_saved.clear();
    for (const QString &f : QDir(m_folder).entryList({s("*.jpg")})) QFile::remove(m_folder + u'/' + f);
    keep();
}

void Scanner::cut(int i, double x, double y, double w, double h)
{
    if (i < 0 || i >= m_pages.size()) return;
    const Sheet p = m_pages[i];
    QRectF r = QRectF(x, y, w, h).intersected({0, 0, 1, 1});
    if (r.width() < 0.02 || r.height() < 0.02) return;
    // What is seen was turned: back to how it came.
    for (int k = p.turn; k > 0; --k) r = QRectF(r.y(), 1 - r.x() - r.width(), r.height(), r.width());
    const QRectF c = p.cut;
    change([&] { m_pages[i].cut = {c.x() + r.x() * c.width(), c.y() + r.y() * c.height(), r.width() * c.width(), r.height() * c.height()}; });
}

void Scanner::straighten(int i)
{
    if (i < 0 || i >= m_pages.size()) return;
    Sheet p = m_pages[i];
    p.tilt = 0, p.look = s("as");
    const double a = leaning(render(p, m_folder, {1100, 1100}));
    if (std::abs(a) < 0.1) { emit failed(m_pages[i].tilt ? s("It was straight as it came") : s("It is straight already, or there are no lines to tell")); if (!m_pages[i].tilt) return; }
    change([&] { m_pages[i].tilt = -a; });
}

int Scanner::bring(const QStringList &files)
{
    int n = 0;
    for (const QString &f : files) {
        QImageReader r(f);
        QImageReader::setAllocationLimit(ROOM);
        r.setAutoTransform(true);
        r.setDecideFormatFromContent(true);
        QImage im = r.read();
        if (im.isNull()) continue;
        if (im.hasAlphaChannel()) { QImage w(im.size(), QImage::Format_RGB32); w.fill(Qt::white); w.setDotsPerMeterX(im.dotsPerMeterX()); QPainter(&w).drawImage(0, 0, im); im = w; }
        Sheet p;
        // A photo of a paper says nothing of its size: a sheet, then.
        const int said = qRound(im.dotsPerMeterX() * 0.0254);
        p.dpi = said >= 140 && said <= 1200 ? said : qBound(50, qRound(qMax(im.width(), im.height()) / 11.7), 1200);
        p.file = QString::number(m_next++) + s(".jpg");
        if (!im.save(m_folder + u'/' + p.file, "JPG", 95)) break;
        change([&] { m_pages << p; });
        ++n;
    }
    return n;
}

// ── what is done to them ───────────────────────────────────────

double Scanner::leaning(const QImage &from)
{
    if (from.isNull()) return 0;
    const QImage im = from.convertToFormat(QImage::Format_Grayscale8);
    const int w = im.width(), h = im.height();
    if (w < 60 || h < 60) return 0;
    // Where dark begins or ends from one row to the next: lines of writing, and edges.
    struct Dot { short x, y; };
    std::vector<Dot> dots;
    for (int y = h / 40; y < h - h / 40 - 1; ++y) {
        const uchar *a = im.constScanLine(y), *b = im.constScanLine(y + 1);
        for (int x = w / 40; x < w - w / 40; ++x) if (int(a[x]) - b[x] > 40) dots.push_back({short(x - w / 2), short(y)});
    }
    if (dots.size() < 300) return 0;
    const auto score = [&](double deg) {
        const double t = std::tan(deg * M_PI / 180);
        std::vector<int> rows(size_t(h * 2), 0);
        for (const Dot &d : dots) { const int r = int(std::lround(d.y - d.x * t)) + h / 2; if (r >= 0 && r < h * 2) ++rows[size_t(r)]; }
        double sum = 0;
        for (const int r : rows) sum += double(r) * r;
        return sum;
    };
    double best = 0, most = score(0), flat = 0;
    int n = 0;
    for (double a = -8; a <= 8; a += 0.25) { const double v = score(a); flat += v; ++n; if (v > most) most = v, best = a; }
    for (double a = best - 0.2, e = best + 0.21; a <= e; a += 0.05) if (const double v = score(a); v > most) most = v, best = a;
    return most > 1.25 * flat / n ? best : 0;
}

/* The paper made white wherever it is, and the writing left as dark as it was
 * beside it: shadows of a fold or of a phone over it go. */
QImage Scanner::cleaned(const QImage &from, bool black)
{
    const QImage im = from.convertToFormat(QImage::Format_RGB32);
    const int w = im.width(), h = im.height(), side = qMax(8, qMax(w, h) / 90);
    const int cols = (w + side - 1) / side, rows = (h + side - 1) / side;
    if (w < 2 || h < 2) return im;
    const auto light = [](QRgb p) { return (qRed(p) * 54 + qGreen(p) * 183 + qBlue(p) * 19) >> 8; };
    std::vector<int> paper(size_t(cols) * rows);
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            int count[256] = {}, all = 0;
            for (int y = r * side; y < qMin(h, (r + 1) * side); y += qMax(1, side / 12)) {
                const auto *l = reinterpret_cast<const QRgb *>(im.constScanLine(y));
                for (int x = c * side; x < qMin(w, (c + 1) * side); x += qMax(1, side / 12)) ++count[light(l[x])], ++all;
            }
            int v = 255;
            for (int left = all / 8; v > 0 && (left -= count[v]) >= 0; --v) {}
            paper[size_t(r) * cols + c] = v;
        }
    // A dark drawing is not paper: it takes the light of what is around it.
    std::vector<int> sorted = paper;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() * 3 / 4, sorted.end());
    const int usual = qMax(60, sorted[sorted.size() * 3 / 4]);
    std::vector<double> ground(paper.size());
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            double sum = 0, n = 0;
            for (int y = qMax(0, r - 2); y <= qMin(rows - 1, r + 2); ++y)
                for (int x = qMax(0, c - 2); x <= qMin(cols - 1, c + 2); ++x)
                    if (const int v = paper[size_t(y) * cols + x]; v > usual * 0.55) sum += v, ++n;
            ground[size_t(r) * cols + c] = n ? sum / n : usual;
        }
    QImage out(w, h, black ? QImage::Format_Grayscale8 : QImage::Format_RGB32);
    out.setDotsPerMeterX(from.dotsPerMeterX());
    out.setDotsPerMeterY(from.dotsPerMeterY());
    for (int y = 0; y < h; ++y) {
        const auto *l = reinterpret_cast<const QRgb *>(im.constScanLine(y));
        uchar *to = out.scanLine(y);
        const double fy = qBound(0., (y + 0.5) / side - 0.5, rows - 1.);
        const int r = int(fy), r2 = qMin(rows - 1, r + 1);
        for (int x = 0; x < w; ++x) {
            const double fx = qBound(0., (x + 0.5) / side - 0.5, cols - 1.);
            const int c = int(fx), c2 = qMin(cols - 1, c + 1);
            const double a = fx - c, b = fy - r;
            const double g = (ground[size_t(r) * cols + c] * (1 - a) + ground[size_t(r) * cols + c2] * a) * (1 - b) + (ground[size_t(r2) * cols + c] * (1 - a) + ground[size_t(r2) * cols + c2] * a) * b;
            if (black) { to[x] = light(l[x]) < g * 0.72 ? 0 : 255; continue; }
            // A little short of the paper is white already, and dark is darker.
            const auto one = [&](int v) { const double q = v / g; return qBound(0, int((q - 0.1) / (0.93 - 0.1) * 255), 255); };
            reinterpret_cast<QRgb *>(to)[x] = qRgb(one(qRed(l[x])), one(qGreen(l[x])), one(qBlue(l[x])));
        }
    }
    return out;
}

QImage Scanner::render(const Sheet &p, const QString &folder, const QSize &into)
{
    QImageReader r(folder + u'/' + p.file, "jpg");
    QImageReader::setAllocationLimit(ROOM);
    const QSize whole = r.size();
    if (!whole.isValid()) return {};
    // For a screen there is no need of all of it: what the cut leaves, and half as much again.
    if (into.width() > 0 || into.height() > 0) {
        const double w = whole.width() * p.cut.width(), h = whole.height() * p.cut.height();
        const QSizeF room = p.turn & 1 ? QSizeF(into.height(), into.width()) : QSizeF(into);
        const double k = qMax(room.width() > 0 ? room.width() / w : 0, room.height() > 0 ? room.height() / h : 0);
        if (k < 0.7) r.setScaledSize((QSizeF(whole) * k).toSize().expandedTo({1, 1}));
    }
    QImage im = r.read();
    if (im.isNull()) return {};
    if (p.tilt) {
        QImage flat(im.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter g(&flat);
        g.setRenderHint(QPainter::SmoothPixmapTransform);
        g.translate(im.width() / 2., im.height() / 2.);
        g.rotate(p.tilt);
        g.translate(-im.width() / 2., -im.height() / 2.);
        g.drawImage(0, 0, im);
        g.end();
        im = flat;
    }
    if (p.cut != QRectF(0, 0, 1, 1)) im = im.copy(QRectF(p.cut.x() * im.width(), p.cut.y() * im.height(), p.cut.width() * im.width(), p.cut.height() * im.height()).toRect());
    if (p.turn) im = im.transformed(QTransform().rotate(90 * p.turn));
    if (p.look != QLatin1String("as")) im = cleaned(im, p.look == QLatin1String("black"));
    im.setDotsPerMeterX(qRound(p.dpi / 0.0254));
    im.setDotsPerMeterY(qRound(p.dpi / 0.0254));
    return im;
}

// ── keeping them ───────────────────────────────────────────────

/* A page is its picture and nothing else, so it is written as it is: JPEG goes
 * in as it stands, and black on white in one bit a dot. */
QByteArray Scanner::pdf(const QVector<Sheet> &pages, const QString &folder, bool small, QString *why)
{
    QByteArray out = "%PDF-1.5\n%\xe2\xe3\xcf\xd3\n";
    QVector<qsizetype> at;
    const auto object = [&](const QByteArray &b) { at << out.size(); out += QByteArray::number(at.size()) + " 0 obj\n" + b + "\nendobj\n"; };
    const int n = int(pages.size());
    QByteArray kids;
    for (int i = 0; i < n; ++i) kids += QByteArray::number(3 + i * 3) + " 0 R ";
    object("<</Type/Catalog/Pages 2 0 R>>");
    object("<</Type/Pages/Count " + QByteArray::number(n) + "/Kids[" + kids + "]>>");
    for (int i = 0; i < n; ++i) {
        QImage im = render(pages[i], folder);
        if (im.isNull()) { *why = QStringLiteral("Sheet %1 could not be read").arg(i + 1); return {}; }
        const QByteArray w = QByteArray::number(im.width() * 72. / pages[i].dpi, 'f', 2), h = QByteArray::number(im.height() * 72. / pages[i].dpi, 'f', 2);
        const int most = pages[i].look == QLatin1String("black") ? 300 : 150;
        if (small && pages[i].dpi > most) im = im.scaled(im.size() * (double(most) / pages[i].dpi), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QByteArray data, filter, space = "/DeviceGray";
        int bits = 8;
        if (pages[i].look == QLatin1String("black")) {
            const int line = (im.width() + 7) / 8;
            QByteArray raw(qsizetype(line) * im.height(), '\0');
            im = im.convertToFormat(QImage::Format_Grayscale8);
            for (int y = 0; y < im.height(); ++y) {
                const uchar *l = im.constScanLine(y);
                char *to = raw.data() + qsizetype(y) * line;
                for (int x = 0; x < im.width(); ++x) if (l[x] > 127) to[x >> 3] = char(to[x >> 3] | (0x80 >> (x & 7)));
            }
            uLongf size = compressBound(uLong(raw.size()));
            data.resize(qsizetype(size));
            compress2(reinterpret_cast<Bytef *>(data.data()), &size, reinterpret_cast<const Bytef *>(raw.constData()), uLong(raw.size()), 9);
            data.truncate(qsizetype(size));
            filter = "/FlateDecode", bits = 1;
        } else {
            const bool grey = im.isGrayscale();
            im = im.convertToFormat(grey ? QImage::Format_Grayscale8 : QImage::Format_RGB888);
            QBuffer b(&data);
            b.open(QIODevice::WriteOnly);
            QImageWriter wr(&b, "jpg");
            wr.setQuality(small ? 60 : 88);
            if (!wr.write(im)) { *why = s("There is no memory for it"); return {}; }
            filter = "/DCTDecode";
            if (!grey) space = "/DeviceRGB";
        }
        const QByteArray draw = "q " + w + " 0 0 " + h + " 0 0 cm /I Do Q", self = QByteArray::number(4 + i * 3), ink = QByteArray::number(5 + i * 3);
        object("<</Type/Page/Parent 2 0 R/MediaBox[0 0 " + w + " " + h + "]/Resources<</XObject<</I " + self + " 0 R>>>>/Contents " + ink + " 0 R>>");
        object("<</Type/XObject/Subtype/Image/Width " + QByteArray::number(im.width()) + "/Height " + QByteArray::number(im.height()) + "/ColorSpace" + space + "/BitsPerComponent " + QByteArray::number(bits)
               + "/Filter" + filter + "/Length " + QByteArray::number(data.size()) + ">>\nstream\n" + data + "\nendstream");
        object("<</Length " + QByteArray::number(draw.size()) + ">>\nstream\n" + draw + "\nendstream");
    }
    const qsizetype table = out.size();
    out += "xref\n0 " + QByteArray::number(at.size() + 1) + "\n0000000000 65535 f \n";
    for (const qsizetype a : std::as_const(at)) out += QByteArray::number(a).rightJustified(10, '0') + " 00000 n \n";
    out += "trailer\n<</Size " + QByteArray::number(at.size() + 1) + "/Root 1 0 R>>\nstartxref\n" + QByteArray::number(table) + "\n%%EOF\n";
    return out;
}

void Scanner::save(const QString &path, bool small)
{
    m_hands.start([this, pages = m_pages, folder = m_folder, path, small] {
        const QString why = write(pages, folder, path, small);
        QMetaObject::invokeMethod(this, [this, pages, path, why] {
            if (why.isEmpty()) m_saved = pages, emit pagesChanged();
            emit saved(path, why);
        }, Qt::QueuedConnection);
    });
}

QString Scanner::write(const QVector<Sheet> &pages, const QString &folder, const QString &path, bool small)
{
    if (pages.isEmpty()) return s("There is nothing to save yet");
    const QFileInfo f(path);
    const QString end = f.suffix().toLower();
    const auto put = [](const QString &to, const QByteArray &b) {
        QSaveFile o(to);
        if (!o.open(QIODevice::WriteOnly) || o.write(b) != b.size() || !o.commit()) return s("It could not be written: ") + o.errorString();
        return QString();
    };
    QString why;
    if (end == QLatin1String("pdf")) {
        const QByteArray b = pdf(pages, folder, small, &why);
        if (why.isEmpty()) why = put(path, b);
    } else if (end == QLatin1String("jpg") || end == QLatin1String("jpeg") || end == QLatin1String("png")) {
        for (int i = 0; i < pages.size() && why.isEmpty(); ++i) {
            QString to = path;
            // The first one was asked about; the rest take a name that is free.
            if (i) for (int k = i + 1; ; ++k) { to = f.path() + u'/' + f.completeBaseName() + u' ' + QString::number(k) + u'.' + f.suffix(); if (!QFileInfo::exists(to)) break; }
            QImage im = render(pages[i], folder);
            QByteArray b;
            QBuffer o(&b);
            o.open(QIODevice::WriteOnly);
            if (im.isNull() || !im.save(&o, end == QLatin1String("png") ? "PNG" : "JPG", end == QLatin1String("png") ? -1 : small ? 70 : 92)) return QStringLiteral("Sheet %1 could not be read").arg(i + 1);
            why = put(to, b);
        }
    } else return s("It can be a .pdf, a .jpg or a .png");
    return why;
}

QString Scanner::print(const QVariantMap &how)
{
    if (QStandardPaths::findExecutable(s("lp")).isEmpty()) return s("Printing is off. Settings → Printers turns it on");
    m_hands.start([this, pages = m_pages, folder = m_folder, how] {
        QString why;
        const QByteArray b = pdf(pages, folder, false, &why);
        QTemporaryFile f;
        if (why.isEmpty() && (!f.open() || f.write(b) != b.size() || !f.flush())) why = s("There is no room to prepare it");
        if (why.isEmpty()) why = Printers::send(f.fileName(), s("Scanned papers"), how);
        if (!why.isEmpty()) QMetaObject::invokeMethod(this, [this, why] { emit failed(why); }, Qt::QueuedConnection);
    });
    return {};
}

// ── for the screen ─────────────────────────────────────────────

QString SheetProvider::folder;

QString SheetProvider::key(const Sheet &p)
{
    const auto n = [](double v) { return QString::number(v, 'f', 5); };
    return QStringList{p.file, QString::number(p.dpi), QString::number(p.turn), n(p.tilt), n(p.cut.x()), n(p.cut.y()), n(p.cut.width()), n(p.cut.height()), p.look}.join(u'_');
}

Sheet SheetProvider::sheet(const QString &key)
{
    const QStringList f = key.split(u'_');
    static const QRegularExpression name(s("^[0-9]{1,9}\\.jpg$"));
    Sheet p;
    if (f.size() != 9 || !name.match(f[0]).hasMatch()) return p;
    p.file = f[0], p.dpi = qBound(50, f[1].toInt(), 1200), p.turn = f[2].toInt() & 3, p.tilt = qBound(-45., f[3].toDouble(), 45.);
    const QRectF c(f[4].toDouble(), f[5].toDouble(), f[6].toDouble(), f[7].toDouble());
    if (QRectF(-0.001, -0.001, 1.002, 1.002).contains(c) && c.width() > 0 && c.height() > 0) p.cut = c;
    if (f[8] == QLatin1String("clean") || f[8] == QLatin1String("black")) p.look = f[8];
    return p;
}

QImage SheetProvider::requestImage(const QString &id, QSize *size, const QSize &wanted)
{
    const Sheet p = sheet(id);
    QImage im = p.file.isEmpty() ? QImage() : Scanner::render(p, folder, wanted);
    if (size) *size = im.size();
    if (!im.isNull() && (wanted.width() > 0 || wanted.height() > 0)) {
        const QSize to = im.size().scaled(wanted.width() > 0 ? wanted.width() : im.width(), wanted.height() > 0 ? wanted.height() : im.height(), Qt::KeepAspectRatio);
        if (to.width() < im.width()) im = im.scaled(to, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return im;
}
