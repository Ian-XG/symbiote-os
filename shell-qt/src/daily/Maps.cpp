#include "Maps.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUuid>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cstring>

using namespace Tiles;
static QString s(const char *t) { return QString::fromLatin1(t); }
static QString hub() { return qEnvironmentVariable("SYMBIOTE_MAPS", s("https://build.protomaps.com")); }
static QString list() { return qEnvironmentVariable("SYMBIOTE_MAPS_LIST", s("https://build-metadata.protomaps.dev/builds.json")); }
static QString data() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + s("/symbiote"); }

QString Maps::folder() { return data() + s("/maps"); }
QString Maps::pinsFile() { return data() + s("/pins.json"); }
double Maps::room() const { QDir d(folder()); while (!d.exists() && d.path() != u"/") d = QDir(QFileInfo(d.path()).path()); return double(QStorageInfo(d).bytesAvailable()); }

static QString indexOf(const QString &map) { return map.chopped(8) + s(".names"); }

Maps::Maps(QObject *parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(2);
    m_pool.setThreadPriority(QThread::LowPriority);
    m_tick.setInterval(500);
    connect(&m_tick, &QTimer::timeout, this, [this] { tell(s("coming")); });
    connect(&m_curl, &QProcess::finished, this, [this](int code, QProcess::ExitStatus how) { ended(how == QProcess::NormalExit ? code : -1); });
    connect(&m_curl, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) ended(-1); });
    refresh();
    QFile f(pinsFile());
    if (f.open(QIODevice::ReadOnly)) m_pins = QJsonDocument::fromJson(f.readAll()).array().toVariantList();
    QFile n(note());
    if (n.open(QIODevice::ReadOnly) && QFile::exists(part())) {
        const QJsonObject o = QJsonDocument::fromJson(n.readAll()).object();
        m_title = o.value(s("title")).toString();
        m_from = o.value(s("url")).toString();
        m_start = qint64(o.value(s("start")).toDouble());
        const QJsonArray all = o.value(s("pieces")).toArray();
        for (qsizetype i = 0; i + 1 < all.size(); i += 2) m_pieces << Span{quint64(all[i].toDouble()), quint64(all[i + 1].toDouble())};
        m_size = m_start;
        for (const Span &p : std::as_const(m_pieces)) m_size += qint64(p.second - p.first);
        if (!m_pieces.isEmpty()) tell(s("stopped"));
    }
}

Maps::~Maps()
{
    m_quit = true;
    for (QProcess *p : findChildren<QProcess *>()) { p->disconnect(this); if (p->state() != QProcess::NotRunning) { p->kill(); p->waitForFinished(500); } }
    m_curl.disconnect(this);
    if (m_curl.state() != QProcess::NotRunning) { m_curl.terminate(); if (!m_curl.waitForFinished(1000)) { m_curl.kill(); m_curl.waitForFinished(500); } }
    m_pool.waitForDone();
}

void Maps::refresh()
{
    m_mine.clear();
    m_files.clear();
    const QFileInfoList l = QDir(folder()).entryInfoList({s("*.pmtiles")}, QDir::Files, QDir::Name);
    for (const QFileInfo &i : l) {
        File f(i.filePath());
        if (!f.good()) continue;
        const QJsonObject o = QJsonDocument::fromJson(f.meta()).object();
        QFile t(i.filePath().chopped(8) + s(".title"));
        const QString title = t.open(QIODevice::ReadOnly) ? QString::fromUtf8(t.read(200)).trimmed() : QString();
        const Header &h = f.header();
        m_files << i.filePath();
        m_mine << QVariantMap{{s("file"), i.filePath()}, {s("title"), title.isEmpty() ? i.completeBaseName() : title}, {s("size"), double(i.size())}, {s("to"), h.to}, {s("date"), o.value(s("symbiote:date")).toString()},
                              {s("west"), h.west}, {s("south"), h.south}, {s("east"), h.east}, {s("north"), h.north}};
    }
    emit changed();
}

// ── asking for pieces ──────────────────────────────────────────
QByteArray Maps::config(const QString &url, const QList<Span> &l, const QStringList &files)
{
    QByteArray c;
    for (qsizetype i = 0; i < l.size(); ++i) {
        if (i) c += "next\n";
        c += "url = \"" + url.toUtf8() + "\"\nrange = \"" + QByteArray::number(l[i].first) + '-' + QByteArray::number(l[i].second - 1)
            // A server that does not know of ranges would send the whole world.
            + "\"\nmax-filesize = " + QByteArray::number(l[i].second - l[i].first) + "\nfail\nuser-agent = \"Symbiote-OS\"\nconnect-timeout = 20\nspeed-limit = 300\nspeed-time = 40\n";
        if (url.startsWith(s("https:"))) c += "proto = \"=https\"\n";
        if (!files.isEmpty()) c += "output = \"" + files[i].toUtf8() + "\"\n";
    }
    return c;
}

QProcess *Maps::bring(const QList<Span> &l, Then then)
{
    auto *p = new QProcess(this);
    qint64 size = 0;
    for (const Span &x : l) size += qint64(x.second - x.first);
    connect(p, &QProcess::finished, this, [p, then, size](int code, QProcess::ExitStatus how) {
        p->deleteLater();
        const QByteArray d = p->readAllStandardOutput();
        then(!code && how == QProcess::NormalExit && d.size() == size, d);
    });
    connect(p, &QProcess::errorOccurred, this, [p, then](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { p->deleteLater(); then(false, {}); } });
    p->start(s("curl"), {s("-s"), s("--fail-early"), s("-K"), s("-")});
    p->write(config(m_url, l));
    p->closeWriteChannel();
    return p;
}

void Maps::planet(Ready then)
{
    if (!m_root.isEmpty()) return then({});
    m_waiting << then;
    if (m_opening) return;
    m_opening = true;
    const auto over = [this](const QString &error) {
        m_opening = false;
        const QList<Ready> l = std::exchange(m_waiting, {});
        for (const Ready &r : l) r(error);
    };
    auto *p = new QProcess(this);
    connect(p, &QProcess::errorOccurred, this, [p, over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { p->deleteLater(); over(s("curl is not here")); } });
    connect(p, &QProcess::finished, this, [this, p, over](int code, QProcess::ExitStatus) {
        p->deleteLater();
        static const QRegularExpression ok(s("^\\d{8}\\.pmtiles$"));
        m_build.clear();
        const QJsonArray all = QJsonDocument::fromJson(p->readAllStandardOutput()).array();
        for (const QJsonValue &v : all) {
            const QString key = v.toObject().value(s("key")).toString();
            // What the tiles hold is the fourth of their plans: another would not be understood.
            if (ok.match(key).hasMatch() && v.toObject().value(s("version")).toString().startsWith(s("4."))) m_build = std::max(m_build, key);
        }
        if (code || m_build.isEmpty()) return over(code ? s("There is no connection to the maps") : s("The list of maps is not as it was: this needs an update"));
        m_url = hub() + u'/' + m_build;
        bring({{0, 16384}}, [this, over](bool good, const QByteArray &d) {
            if (!good) return over(s("There is no connection to the maps"));
            if (!m_head.read(d) || m_head.root + m_head.rootLength > 16384 || !directory(d.mid(qsizetype(m_head.root), qsizetype(m_head.rootLength)), m_head.inner, m_root))
                return over(s("The map of the world is not as it was: this needs an update"));
            over({});
        });
    });
    p->start(s("curl"), {s("-sfL"), s("--proto-redir"), s("=https"), s("-A"), s("Symbiote-OS"), s("--max-time"), s("30"), list()});
}

QList<Span> Maps::pieces(const QList<Entry> &e, quint64 gap)
{
    QList<Span> l, out;
    l.reserve(e.size());
    for (const Entry &x : e) l << Span{x.offset, x.offset + x.length};
    std::sort(l.begin(), l.end());
    for (const Span &x : std::as_const(l))
        if (!out.isEmpty() && x.first <= out.last().second + gap) out.last().second = std::max(out.last().second, x.second);
        else out << x;
    return out;
}

void Maps::leaves(const QList<Entry> &which, std::function<void(bool)> then)
{
    QList<Entry> need;
    for (const Entry &e : which) if (!m_leaves.contains(e.offset)) need << e;
    if (need.isEmpty()) return then(true);
    const QList<Span> l = pieces(need, 65536);
    QList<Span> there;
    for (const Span &x : l) there << Span{x.first + m_head.leaves, x.second + m_head.leaves};
    bring(there, [this, need, l, then](bool good, const QByteArray &d) {
        if (good) {
            if (m_leaves.size() > 400) m_leaves.clear();
            for (const Entry &e : need) {
                qsizetype at = 0;
                for (const Span &x : l) { if (e.offset >= x.first && e.offset < x.second) { at += qsizetype(e.offset - x.first); break; } at += qsizetype(x.second - x.first); }
                QList<Entry> dir;
                if (!directory(d.mid(at, e.length), m_head.inner, dir)) { good = false; break; }
                m_leaves[e.offset] = dir;
            }
        }
        then(good);
    });
}

/** The directories of the root that have any of those. */
static QList<Entry> touching(const QList<Entry> &root, const QList<Span> &l)
{
    QList<Entry> out;
    qsizetype k = 0;
    for (qsizetype i = 0; i < root.size(); ++i) {
        const quint64 from = root[i].id, to = root[i].run ? from + root[i].run : i + 1 < root.size() ? root[i + 1].id : ~quint64(0);
        while (k < l.size() && l[k].second <= from) ++k;
        if (k < l.size() && l[k].first < to) out << root[i];
    }
    return out;
}

/** Of those, only what is asked for. */
static void cut(const QList<Entry> &dir, const QList<Span> &l, QList<Entry> &out)
{
    if (dir.isEmpty()) return;
    qsizetype k = std::lower_bound(l.cbegin(), l.cend(), dir.first().id, [](const Span &a, quint64 v) { return a.second <= v; }) - l.cbegin();
    for (const Entry &e : dir) {
        const quint64 end = e.id + e.run;
        while (k < l.size() && l[k].second <= e.id) ++k;
        for (qsizetype j = k; j < l.size() && l[j].first < end; ++j) {
            const quint64 a = std::max(e.id, l[j].first), b = std::min(end, l[j].second);
            if (a < b) out << Entry{a, quint32(b - a), e.length, e.offset};
        }
    }
}

// ── how much an area takes ─────────────────────────────────────
void Maps::forgetPlan() { ++m_turn; m_tiles.clear(); m_told.clear(); emit planChanged(); }

void Maps::ask(double west, double south, double east, double north)
{
    forgetPlan();
    west = std::max(west, -180.0); east = std::min(east, 180.0); south = std::max(south, -85.0); north = std::min(north, 85.0);
    if (!(west < east && south < north)) return;
    m_area = QRectF(QPointF(west, south), QPointF(east, north));
    m_told = {{s("asking"), true}};
    emit planChanged();
    const int turn = m_turn;
    planet([this, turn](const QString &error) {
        if (turn != m_turn) return;
        if (!error.isEmpty()) { m_told = {{s("error"), error}}; emit planChanged(); return; }
        askArea();
    });
}

void Maps::askArea()
{
    // As far in as its directories allow: those of the whole world are 355 MB.
    QList<Span> spans;
    QList<Entry> need;
    int to = -1;
    for (int z = m_head.from; z <= m_head.to; ++z) {
        const QList<Span> more = joined(spans + inside(m_area, z));
        const QList<Entry> dirs = touching(m_root, more);
        quint64 size = 0;
        for (const Entry &e : dirs) if (!e.run) size += e.length;
        if (size > (20u << 20)) break;
        spans = more;
        need = dirs;
        to = z;
    }
    const int turn = m_turn;
    QList<Entry> down;
    for (const Entry &e : std::as_const(need)) if (!e.run) down << e;
    leaves(down, [this, turn, spans, need, to](bool good) {
        if (turn != m_turn) return;
        if (!good) { m_told = {{s("error"), s("There is no connection to the maps")}}; emit planChanged(); return; }
        m_tiles.clear();
        for (const Entry &e : need) cut(e.run ? QList<Entry>{e} : m_leaves.value(e.offset), spans, m_tiles);
        // The same piece may be many tiles: it is counted where it is first.
        struct Piece { quint64 offset; quint32 length; int z; };
        std::vector<Piece> all;
        all.reserve(size_t(m_tiles.size()));
        quint64 last = 0;
        int z = 0;
        for (const Entry &e : std::as_const(m_tiles)) { while (e.id >= last) { last = ((quint64(1) << (2 * (z + 1))) - 1) / 3; ++z; } all.push_back({e.offset, e.length, z - 1}); }
        std::sort(all.begin(), all.end(), [](const Piece &a, const Piece &b) { return a.offset != b.offset ? a.offset < b.offset : a.z < b.z; });
        QList<double> by(size_t(m_head.to) + 1, 0.0);
        for (size_t i = 0; i < all.size(); ++i) if (!i || all[i].offset != all[i - 1].offset) by[all[i].z] += all[i].length;
        QVariantList sizes;
        double sum = 0;
        for (int i = 0; i <= to; ++i) { sum += by[i]; if (i >= 6) sizes << QVariantMap{{s("to"), i}, {s("size"), sum}}; }
        m_told = {{s("date"), m_build.left(4) + u'-' + m_build.mid(4, 2) + u'-' + m_build.mid(6, 2)}, {s("sizes"), sizes}, {s("most"), to}};
        emit planChanged();
    });
}

// ── bringing one ───────────────────────────────────────────────
void Maps::tell(const QString &state, const QString &error)
{
    const qint64 had = std::min(m_size, QFileInfo(part()).size());
    const double secs = double(m_since.isValid() ? m_since.elapsed() : 0) / 1000, speed = state == u"coming" && secs > 1 ? double(had - m_first) / secs : 0;
    m_job = {{s("state"), state}, {s("title"), m_title}, {s("had"), state == u"checking" ? double(m_part) : double(had)}, {s("size"), state == u"checking" ? 1000.0 : double(m_size)},
             {s("speed"), speed}, {s("left"), speed > 1 ? double(m_size - had) / speed : 0}, {s("error"), error}};
    emit jobChanged();
}

QString Maps::get(const QString &title, int to)
{
    if (m_tiles.isEmpty()) return s("There is nothing there to bring");
    if (const QString st = m_job.value(s("state")).toString(); st == u"coming" || st == u"checking") return s("One at a time: another is coming");
    quint64 end = ((quint64(1) << (2 * (to + 1))) - 1) / 3;
    QList<Entry> tiles;
    for (const Entry &e : std::as_const(m_tiles)) if (e.id < end) tiles << e;
    if (tiles.isEmpty()) return s("There is nothing there to bring");

    // Where each is in what comes: one piece after another.
    m_pieces = pieces(tiles, 32768);
    QList<quint64> at;
    quint64 sum = 0;
    for (const Span &p : std::as_const(m_pieces)) { at << sum; sum += p.second - p.first; }
    quint64 tilesIn = 0;
    QSet<quint64> different;
    for (Entry &e : tiles) {
        const qsizetype i = std::upper_bound(m_pieces.cbegin(), m_pieces.cend(), e.offset, [](quint64 v, const Span &p) { return v < p.first; }) - m_pieces.cbegin() - 1;
        e.offset = at[i] + e.offset - m_pieces[i].first;
        different << e.offset;
        tilesIn += e.run;
    }
    for (Span &p : m_pieces) { p.first += m_head.data; p.second += m_head.data; }

    Header h;
    QByteArray root, leaves;
    directories(tiles, root, leaves);
    const QString name = title.simplified().left(80).isEmpty() ? s("Map") : title.simplified().left(80);
    QJsonArray layers;
    for (const char *l : {"earth", "landcover", "landuse", "water", "buildings", "roads", "boundaries", "places", "pois"}) layers << QJsonObject{{s("id"), s(l)}, {s("fields"), QJsonObject()}};
    const QByteArray meta = Tiles::close(QJsonDocument(QJsonObject{{s("name"), name}, {s("type"), s("baselayer")}, {s("format"), s("pbf")}, {s("vector_layers"), layers},
        {s("attribution"), QString::fromUtf8("<a href=\"https://www.openstreetmap.org/copyright\" target=\"_blank\">&copy; OpenStreetMap contributors</a>")},
        {s("symbiote:date"), m_told.value(s("date")).toString()}}).toJson(QJsonDocument::Compact));
    h.rootLength = quint64(root.size()); h.meta = h.root + h.rootLength; h.metaLength = quint64(meta.size()); h.leaves = h.meta + h.metaLength; h.leavesLength = quint64(leaves.size());
    h.data = h.leaves + h.leavesLength; h.dataLength = sum; h.addressed = tilesIn; h.entries = quint64(tiles.size()); h.contents = quint64(different.size());
    h.outer = m_head.outer; h.from = 0; h.to = to;
    h.west = m_area.left(); h.south = m_area.top(); h.east = m_area.right(); h.north = m_area.bottom();
    m_start = qint64(h.data);
    m_size = m_start + qint64(sum);
    // The list of its places takes up to a third more.
    if (double(m_size) * 1.3 + 300e6 > room()) return s("It does not fit on the disk");

    QDir().mkpath(folder());
    QFile f(part());
    if (!f.open(QIODevice::WriteOnly) || f.write(h.write() + root + meta + leaves) != m_start || !f.flush()) return s("It could not be written: ") + f.errorString();
    f.close();
    m_from = m_url;
    m_title = name;
    QJsonArray all;
    for (const Span &p : std::as_const(m_pieces)) all << double(p.first) << double(p.second);
    QSaveFile n(note());
    if (!n.open(QIODevice::WriteOnly) || n.write(QJsonDocument(QJsonObject{{s("title"), name}, {s("url"), m_from}, {s("start"), double(m_start)}, {s("pieces"), all}}).toJson(QJsonDocument::Compact)) < 0 || !n.commit())
        return s("It could not be written: ") + n.errorString();
    m_again = 0;
    begin();
    return {};
}

void Maps::begin()
{
    m_stopped = false;
    const qint64 size = QFileInfo(part()).size();
    if (size < m_start || size > m_size) return failed(s("What came is broken. Throw it away and start again"));
    // What is here already is left out, and only so many are asked for in one go.
    qint64 had = size - m_start;
    QList<Span> l;
    for (const Span &p : std::as_const(m_pieces)) {
        const qint64 len = qint64(p.second - p.first);
        if (had >= len) { had -= len; continue; }
        l << Span{p.first + quint64(had), p.second};
        had = 0;
        if (l.size() == 300) break;
    }
    if (l.isEmpty()) return check();
    m_first = size;
    m_since.start();
    m_curl.setStandardOutputFile(part(), QIODevice::Append);
    m_curl.start(s("curl"), {s("-s"), s("--fail-early"), s("-K"), s("-")});
    m_curl.write(config(m_from, l));
    m_curl.closeWriteChannel();
    m_tick.start();
    tell(s("coming"));
}

void Maps::ended(int code)
{
    m_tick.stop();
    if (m_stopped) return tell(s("stopped"));
    const qint64 size = QFileInfo(part()).size();
    if (!code) { m_again = 0; return begin(); }
    if (code == 23 || room() < 1e6) return failed(s("The disk is full"));
    if (code == 22) return failed(s("That map is not there any more, as they make a new one each day. Throw it away and start again"));
    if (code == 63) return failed(s("The server does not send pieces. Try again another day"));
    // It went on for a while, so it is worth trying again, more and more slowly.
    if (size > m_first) m_again = 0;
    if (++m_again > 5) return failed(s("There is no connection. What came is kept"));
    tell(s("coming"), s("The connection went. Trying again"));
    QTimer::singleShot(1000 * m_again * m_again, this, [this] { if (!m_stopped && m_curl.state() == QProcess::NotRunning) begin(); });
}

void Maps::failed(const QString &why) { m_again = 0; tell(s("failed"), why); }

void Maps::stop()
{
    if (m_job.value(s("state")).toString() != u"coming") return;
    m_stopped = true;
    if (m_curl.state() != QProcess::NotRunning) m_curl.terminate(); else tell(s("stopped"));
}

void Maps::goOn() { if (const QString st = m_job.value(s("state")).toString(); st == u"stopped" || st == u"failed") { m_again = 0; begin(); } }

void Maps::throwAway()
{
    if (const QString st = m_job.value(s("state")).toString(); st != u"stopped" && st != u"failed") return;
    QFile::remove(part());
    QFile::remove(note());
    QFile::remove(indexOf(part()));
    m_job.clear();
    emit jobChanged();
}

void Maps::check()
{
    m_part = 0;
    tell(s("checking"));
    auto *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, [this] { tell(s("checking")); });
    t->start(400);
    const QString from = part();
    m_pool.start([this, from, t] {
        File f(from);
        const bool good = f.good() && index(f, indexOf(from), m_quit, m_part);
        if (m_quit) return;
        QMetaObject::invokeMethod(this, [this, good, from, t] {
            t->deleteLater();
            if (!good) return failed(s("It did not come whole. Throw it away and start again"));
            QString base = m_title.toLower();
            base.replace(QRegularExpression(s("[^\\p{L}\\p{N}]+"), QRegularExpression::UseUnicodePropertiesOption), s("-"));
            if (base.isEmpty() || base == u"-") base = s("map");
            QString to = folder() + u'/' + base;
            for (int i = 2; QFile::exists(to + s(".pmtiles")); ++i) to = folder() + u'/' + base + u'-' + QString::number(i);
            QFile::rename(indexOf(from), to + s(".names"));
            if (!QFile::rename(from, to + s(".pmtiles"))) return failed(s("It could not be given its name"));
            QFile::remove(note());
            rename(to + s(".pmtiles"), m_title);
            m_job.clear();
            emit jobChanged();
            emit added(to + s(".pmtiles"));
            emit said(m_title + s(" is here"));
        });
    });
}

QString Maps::rename(const QString &file, const QString &title)
{
    QSaveFile f(file.chopped(8) + s(".title"));
    const bool good = m_files.contains(file) || QFile::exists(file);
    if (!good || !f.open(QIODevice::WriteOnly) || f.write(title.simplified().left(80).toUtf8()) < 0 || !f.commit()) return s("It could not be renamed");
    refresh();
    return {};
}

QString Maps::remove(const QString &file)
{
    if (!m_files.contains(file)) return s("It is not one of the maps");
    if (!QFile::remove(file)) return s("It could not be deleted");
    QFile::remove(indexOf(file));
    QFile::remove(file.chopped(8) + s(".title"));
    refresh();
    return {};
}

QString Maps::take(const QString &file)
{
    auto f = std::make_shared<File>(file);
    if (!f->good()) return s("That is not a map that can be read here. They are files that end in .pmtiles, with streets and not pictures");
    const QFileInfo i(file);
    if (double(i.size()) * 1.3 + 300e6 > room()) return s("It does not fit on the disk");
    if (const QString st = m_job.value(s("state")).toString(); st == u"coming" || st == u"checking") return s("One at a time: another is coming");
    if (!m_job.isEmpty()) return s("There is another that did not end. Go on with it or throw it away first");
    QDir().mkpath(folder());
    m_title = i.completeBaseName();
    m_size = i.size();
    m_since.invalidate();
    m_part = 0;
    m_job = {{s("state"), s("checking")}, {s("title"), m_title}, {s("had"), 0}, {s("size"), 1000}};
    emit jobChanged();
    m_pool.start([this, file] {
        QFile::remove(part());
        const bool good = QFile::copy(file, part());
        QFile::setPermissions(part(), QFile::ReadOwner | QFile::WriteOwner);
        QMetaObject::invokeMethod(this, [this, good] { if (good) check(); else { QFile::remove(part()); m_job.clear(); emit jobChanged(); emit said(s("It could not be copied")); } });
    });
    return {};
}

// ── looking without having it ──────────────────────────────────
static QString cache() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + s("/symbiote/maps"); }
QString Maps::live() const { return m_live && !m_build.isEmpty() && !m_root.isEmpty() ? cache() + u'/' + m_build.left(8) : QString(); }

void Maps::look(bool on)
{
    m_live = on;
    m_liveError.clear();
    emit liveChanged();
    if (!on) { QDir(cache()).removeRecursively(); return; }
    planet([this](const QString &error) {
        m_liveError = error;
        if (error.isEmpty() && m_live) {
            // Only of the last map, and not without end.
            const QFileInfoList old = QDir(cache()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QFileInfo &o : old) if (o.filePath() != live()) QDir(o.filePath()).removeRecursively();
            QDir().mkpath(live());
            QFileInfoList l = QDir(live()).entryInfoList(QDir::Files, QDir::Time);
            qint64 sum = 0;
            for (const QFileInfo &f : std::as_const(l)) if ((sum += std::max<qint64>(f.size(), 4096)) > (300 << 20)) QFile::remove(f.filePath());
        }
        emit liveChanged();
    });
}

void Maps::want(const QVariantList &tiles)
{
    if (live().isEmpty()) return;
    m_want = tiles;
    if (!m_serving) serve();
}

void Maps::serve()
{
    const QString dir = live();
    struct One { quint64 id; QString file; };
    QList<One> l;
    QList<Span> spans;
    const QVariantList wanted = std::exchange(m_want, {});
    for (const QVariant &v : wanted) {
        const QVariantMap t = v.toMap();
        const int z = t.value(s("z")).toInt();
        const quint32 x = t.value(s("x")).toUInt(), y = t.value(s("y")).toUInt();
        if (z < 0 || z > m_head.to || x >= (1u << z) || y >= (1u << z)) continue;
        const QString f = dir + Atlas::liveName(z, x, y);
        if (QFile::exists(f) || l.size() >= 24) continue;
        l << One{idOf(z, x, y), f};
        spans << Span{l.last().id, l.last().id + 1};
    }
    m_serving = !l.isEmpty() && !dir.isEmpty();
    if (!m_serving) return;
    const QList<Entry> need = touching(m_root, joined(spans));
    QList<Entry> down;
    for (const Entry &e : need) if (!e.run) down << e;
    leaves(down, [this, l, need](bool good) {
        const auto over = [this](const QString &error, bool some) {
            m_serving = false;
            if (error != m_liveError) { m_liveError = error; emit liveChanged(); }
            if (some) emit came();
            if (!m_want.isEmpty() && error.isEmpty()) serve();
        };
        if (!good) return over(s("There is no connection to the maps"), false);
        QList<Span> from;
        QStringList files;
        bool some = false;
        for (const One &o : l) {
            const Entry *e = Tiles::find(need, o.id);
            const QList<Entry> dir = e && !e->run ? m_leaves.value(e->offset) : QList<Entry>();
            if (e && !e->run) e = Tiles::find(dir, o.id);
            if (e && e->length) { from << Span{m_head.data + e->offset, m_head.data + e->offset + e->length}; files << o.file; }
            else { QFile f(o.file); some = f.open(QIODevice::WriteOnly) || some; }       // there is nothing there, and that is known now
        }
        if (from.isEmpty()) return over({}, some);
        QStringList parts;
        for (const QString &f : std::as_const(files)) parts << f + s(".part");
        auto *p = new QProcess(this);
        const auto done = [this, p, from, files, over, some] {
            p->deleteLater();
            bool any = some;
            for (qsizetype i = 0; i < files.size(); ++i) {
                const QString part = files[i] + s(".part");
                if (QFileInfo(part).size() == qint64(from[i].second - from[i].first) && QFile::rename(part, files[i])) any = true;
                else QFile::remove(part);
            }
            over(any ? QString() : s("There is no connection to the maps"), any);
        };
        connect(p, &QProcess::finished, this, done);
        connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) done(); });
        p->start(s("curl"), {s("-sZ"), s("--parallel-max"), s("6"), s("-K"), s("-")});
        p->write(config(m_url, from, parts));
        p->closeWriteChannel();
    });
}

// ── finding places ─────────────────────────────────────────────
QString Maps::fold(const QString &t)
{
    QString o;
    const QString d = t.normalized(QString::NormalizationForm_KD).toLower();
    o.reserve(d.size());
    for (const QChar c : d) {
        if (c.category() == QChar::Mark_NonSpacing) continue;
        if (c.isLetterOrNumber()) o += c;
        else if (!o.isEmpty() && o.back() != u' ' && c != u'\'' && c.unicode() != 0x2019) o += u' ';
    }
    while (o.endsWith(u' ')) o.chop(1);
    return o;
}

/* A line for each: what is looked for, the name, the kind, where, and how
 * much it counts. They are read from one end to the other, which for a whole
 * country takes less than it takes to write the next letter. */
bool Maps::index(File &f, const QString &to, const std::atomic<bool> &stop, std::atomic<int> &part)
{
    QFile o(to);
    if (!o.open(QIODevice::WriteOnly)) return false;
    o.write("\n");
    const Header h = f.header();
    const double all = std::max(1.0, double(h.dataLength));
    double read = 0;
    bool whole = true;
    QSet<size_t> had;
    QSet<quint64> seen;
    const bool good = f.walk([&](const Entry &e) {
        if (stop) return false;
        if (e.run > 1 || seen.contains(e.offset)) { if (seen.contains(e.offset)) return true; seen << e.offset; }
        const QByteArray raw = f.at(e);
        read += double(raw.size());
        part = int(std::min(999.0, read / all * 1000));
        // Each has its own sum inside: one that opens is as it was made.
        const QByteArray d = Tiles::open(raw, h.outer);
        if (raw.size() != qsizetype(e.length) || d.isEmpty()) { whole = false; return false; }
        int z = 0;
        quint32 x = 0, y = 0;
        ofId(e.id, z, x, y);
        if (z != h.to) return true;
        Tile t;
        if (!decode(d, t, true)) { whole = false; return false; }
        const double n = double(quint64(1) << z);
        QByteArray lines;
        for (const Feature &q : std::as_const(t.all)) {
            const QPointF p = q.type == 1 ? q.points.first() : q.points[q.points.size() / 2];
            if (p.x() < 0 || p.x() >= 1 || p.y() < 0 || p.y() >= 1) { if (q.type == 1) continue; }
            const QPointF w((x + p.x()) / n, (y + p.y()) / n), g = fromWorld(w);
            // A street is in many tiles: once every few kilometres is enough.
            if (q.type != 1) {
                const size_t key = qHashMulti(0, q.name, int(w.x() * 4096), int(w.y() * 4096));
                if (had.contains(key)) continue;
                had << key;
            }
            const int counts = q.layer == Places ? 100 + q.width : q.layer == Pois ? (q.kind.endsWith("_stop") || q.kind == "platform" ? 12 : wanted(q.kind) ? 42 : 36) : q.layer == Water ? 30 : 34;
            const QString name = q.name.simplified();
            QByteArray line = fold(name).toUtf8();
            if (const QString e2 = fold(q.english); !e2.isEmpty() && e2 != QString::fromUtf8(line)) line += ' ' + e2.toUtf8();
            line += '\t' + name.toUtf8() + '\t' + (q.layer == Roads ? QByteArray("street") : q.layer == Places && !q.detail.isEmpty() ? q.detail : q.kind).left(40).replace('\n', ' ').replace('\t', ' ')
                + '\t' + QByteArray::number(g.x(), 'f', 5) + '\t' + QByteArray::number(g.y(), 'f', 5) + '\t' + QByteArray::number(counts) + '\n';
            lines += line;
        }
        return lines.isEmpty() || o.write(lines) == lines.size();
    });
    return good && whole && o.flush();
}

QVariantList Maps::search(const QStringList &indexes, const QString &words, const QSet<QByteArray> &kinds, double lon, double lat)
{
    struct Hit { double score; QString name; QByteArray kind; double lon, lat, away; };
    std::vector<Hit> hits;
    const QByteArray w = fold(words).toUtf8();
    if (w.isEmpty() && kinds.isEmpty()) return {};
    QList<QByteArray> what;
    if (kinds.isEmpty()) what << w;
    else for (const QByteArray &k : kinds) what << '\t' + k + '\t';
    for (const QString &i : indexes) {
        QFile f(i);
        if (!f.open(QIODevice::ReadOnly) || f.size() < 2) continue;
        const char *d = reinterpret_cast<const char *>(f.map(0, f.size()));
        if (!d) continue;
        const char *end = d + f.size();
        for (const QByteArray &n : std::as_const(what))
            for (const char *p = d + 1; (p = static_cast<const char *>(memmem(p, size_t(end - p), n.constData(), size_t(n.size()))));) {
                const char *line = static_cast<const char *>(memrchr(d, '\n', size_t(p - d)));
                line = line ? line + 1 : d;
                const char *stop = static_cast<const char *>(memchr(p, '\n', size_t(end - p)));
                if (!stop) break;
                const char *tab = static_cast<const char *>(memchr(line, '\t', size_t(stop - line)));
                const bool right = kinds.isEmpty() ? tab && p < tab && (p == line || p[-1] == ' ') : true;
                if (right) {
                    const QList<QByteArray> c = QByteArray(line, stop - line).split('\t');
                    if (c.size() == 6) {
                        const double a = c[3].toDouble(), b = c[4].toDouble(), away = Tiles::metres(lon, lat, a, b);
                        // Large places first, then what begins so, and what is near.
                        const double score = !kinds.isEmpty() ? -away : c[5].toDouble() + (p == line ? 12 : 0) + (c[0] == w ? 25 : 0) - 9 * std::log10(1 + away / 1000);
                        hits.push_back({score, QString::fromUtf8(c[1]), c[2], a, b, away});
                        if (hits.size() > 60000) break;
                    }
                    p = stop;
                } else ++p;
            }
    }
    const size_t most = std::min<size_t>(hits.size(), 400);
    std::partial_sort(hits.begin(), hits.begin() + long(most), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
    QVariantList out;
    std::vector<Hit> kept;
    for (size_t i = 0; i < most && out.size() < 40; ++i) {
        const Hit &h = hits[i];
        // The same one, from two maps or in two pieces
        if (std::any_of(kept.cbegin(), kept.cend(), [&](const Hit &k) { return k.name == h.name && k.kind == h.kind && Tiles::metres(k.lon, k.lat, h.lon, h.lat) < (h.kind == "street" ? 4000 : 150); })) continue;
        kept.push_back(h);
        out << QVariantMap{{s("name"), h.name}, {s("kind"), QString::fromUtf8(h.kind).replace(u'_', u' ')}, {s("lon"), h.lon}, {s("lat"), h.lat}, {s("away"), h.away}};
    }
    return out;
}

static QStringList indexesOf(const QStringList &maps) { QStringList l; for (const QString &m : maps) l << indexOf(m); return l; }

void Maps::find(const QString &words, double lon, double lat)
{
    const int turn = ++m_search;
    if (const QVariantMap c = coordinates(words); !c.isEmpty()) {
        m_looking = false;
        m_found = {QVariantMap{{s("name"), words.simplified()}, {s("kind"), s("coordinates")}, {s("lon"), c.value(s("lon"))}, {s("lat"), c.value(s("lat"))}, {s("away"), Tiles::metres(lon, lat, c.value(s("lon")).toDouble(), c.value(s("lat")).toDouble())}}};
        emit foundChanged();
        return;
    }
    if (fold(words).size() < 2) { m_found.clear(); m_looking = false; emit foundChanged(); return; }
    m_looking = true;
    emit foundChanged();
    m_pool.start([this, turn, words, lon, lat, l = indexesOf(m_files)] {
        const QVariantList r = search(l, words, {}, lon, lat);
        QMetaObject::invokeMethod(this, [this, turn, r] { if (turn != m_search) return; m_found = r; m_looking = false; emit foundChanged(); });
    });
}

void Maps::near(const QString &what, double lon, double lat)
{
    static const QHash<QString, QSet<QByteArray>> kinds = {
        {s("hospital"), {"hospital", "clinic", "doctors", "ambulance_station"}}, {s("pharmacy"), {"pharmacy"}}, {s("water"), {"drinking_water", "water_point", "spring"}},
        {s("fuel"), {"fuel"}}, {s("police"), {"police"}}, {s("fire"), {"fire_station"}}, {s("shelter"), {"shelter", "assembly_point"}}, {s("food"), {"supermarket", "convenience", "marketplace"}}};
    const int turn = ++m_search;
    m_looking = true;
    emit foundChanged();
    m_pool.start([this, turn, k = kinds.value(what), lon, lat, l = indexesOf(m_files)] {
        const QVariantList r = k.isEmpty() ? QVariantList() : search(l, {}, k, lon, lat);
        QMetaObject::invokeMethod(this, [this, turn, r] { if (turn != m_search) return; m_found = r; m_looking = false; emit foundChanged(); });
    });
}

QVariantMap Maps::coordinates(const QString &t)
{
    static const QRegularExpression one(s("^\\s*([NS])?\\s*([+-]?\\d{1,3}(?:\\.\\d+)?)\\s*°?\\s*(?:(\\d{1,2}(?:\\.\\d+)?)\\s*['′]\\s*(?:(\\d{1,2}(?:\\.\\d+)?)\\s*(?:\"|″|''))?)?\\s*([NS])?\\s*[,; ]\\s*([EW])?\\s*([+-]?\\d{1,3}(?:\\.\\d+)?)\\s*°?\\s*(?:(\\d{1,2}(?:\\.\\d+)?)\\s*['′]\\s*(?:(\\d{1,2}(?:\\.\\d+)?)\\s*(?:\"|″|''))?)?\\s*([EWO])?\\s*$"), QRegularExpression::CaseInsensitiveOption);
    const auto m = QRegularExpression(QString::fromUtf8(one.pattern().toLatin1()), one.patternOptions()).match(t);
    if (!m.hasMatch()) return {};
    // Two whole numbers are more likely a street than a place at sea.
    if (!t.contains(u'.') && !t.contains(u'°') && m.captured(1).isEmpty() && m.captured(5).isEmpty()) return {};
    const auto part = [&](int at, const QString &side) {
        const double d = m.captured(at).toDouble(), v = std::abs(d) + m.captured(at + 1).toDouble() / 60 + m.captured(at + 2).toDouble() / 3600;
        const bool minus = m.captured(at).startsWith(u'-') || side.contains(u's', Qt::CaseInsensitive) || side.contains(u'w', Qt::CaseInsensitive) || side.contains(u'o', Qt::CaseInsensitive);
        return minus ? -v : v;
    };
    const double lat = part(2, m.captured(1) + m.captured(5)), lon = part(7, m.captured(6) + m.captured(10));
    if (std::abs(lat) > 90 || std::abs(lon) > 180) return {};
    return {{s("lon"), lon}, {s("lat"), lat}};
}

// ── pins ───────────────────────────────────────────────────────
void Maps::savePins()
{
    QDir().mkpath(data());
    QSaveFile f(pinsFile());
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(QJsonArray::fromVariantList(m_pins)).toJson(QJsonDocument::Compact)) < 0 || !f.commit()) emit said(s("The pins could not be saved"));
    emit pinsChanged();
}

void Maps::pin(const QString &name, double lon, double lat)
{
    m_pins << QVariantMap{{s("id"), QUuid::createUuid().toString(QUuid::WithoutBraces)}, {s("name"), name.simplified().left(120)}, {s("lon"), lon}, {s("lat"), lat}};
    savePins();
}

void Maps::namePin(const QString &id, const QString &name)
{
    for (QVariant &p : m_pins) if (QVariantMap m = p.toMap(); m.value(s("id")) == id) { m[s("name")] = name.simplified().left(120); p = m; }
    savePins();
}

void Maps::unpin(const QString &id) { m_pins.removeIf([&](const QVariant &p) { return p.toMap().value(s("id")) == id; }); savePins(); }

QString Maps::writeGpx(const QString &file) const
{
    QSaveFile f(file);
    if (!f.open(QIODevice::WriteOnly)) return s("It could not be written: ") + f.errorString();
    QXmlStreamWriter x(&f);
    x.setAutoFormatting(true);
    x.writeStartDocument();
    x.writeStartElement(s("gpx"));
    x.writeDefaultNamespace(s("http://www.topografix.com/GPX/1/1"));
    x.writeAttribute(s("version"), s("1.1"));
    x.writeAttribute(s("creator"), s("Symbiote OS"));
    for (const QVariant &v : m_pins) {
        const QVariantMap p = v.toMap();
        x.writeStartElement(s("wpt"));
        x.writeAttribute(s("lat"), QString::number(p.value(s("lat")).toDouble(), 'f', 7));
        x.writeAttribute(s("lon"), QString::number(p.value(s("lon")).toDouble(), 'f', 7));
        x.writeTextElement(s("name"), p.value(s("name")).toString());
        x.writeEndElement();
    }
    x.writeEndDocument();
    return f.commit() ? QString() : s("It could not be written: ") + f.errorString();
}

QString Maps::readGpx(const QString &file)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly) || f.size() > (64 << 20)) return s("It could not be read");
    QXmlStreamReader x(&f);
    QVariantList more;
    QVariantMap now;
    while (!x.atEnd() && more.size() < 5000) {
        x.readNext();
        if (x.isStartElement() && x.name() == u"wpt") {
            bool a = false, b = false;
            const double lat = x.attributes().value(s("lat")).toDouble(&a), lon = x.attributes().value(s("lon")).toDouble(&b);
            now.clear();
            if (a && b && std::abs(lat) <= 90 && std::abs(lon) <= 180) now = {{s("id"), QUuid::createUuid().toString(QUuid::WithoutBraces)}, {s("name"), QString()}, {s("lon"), lon}, {s("lat"), lat}};
        } else if (x.isStartElement() && x.name() == u"name" && !now.isEmpty()) now[s("name")] = x.readElementText(QXmlStreamReader::IncludeChildElements).simplified().left(120);
        else if (x.isEndElement() && x.name() == u"wpt" && !now.isEmpty()) { more << now; now.clear(); }
    }
    if (more.isEmpty()) return s("There are no places in that file");
    m_pins += more;
    savePins();
    return {};
}
