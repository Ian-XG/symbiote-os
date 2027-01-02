#include "MoveIn.h"
#include "Plist.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>

#define s QStringLiteral

// ── whose ──────────────────────────────────────────────────────

bool MoveIn::isMac(const QString &folder)
{
    return QFileInfo(folder + s("/Library")).isDir() && !QFileInfo(folder + s("/AppData")).isDir();
}

static bool person(const QString &folder)
{
    return MoveIn::isMac(folder) || QFileInfo(folder + s("/AppData")).isDir() || QFileInfo(folder + s("/NTUSER.DAT")).exists();
}

QStringList MoveIn::peopleIn(const QString &place)
{
    if (person(place))
        return {place};
    QStringList out, tops{place + s("/Users")};
    // A Mac has its system on one volume and its people on another, side by side.
    for (const QFileInfo &f : QDir(place).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
        if (place.contains(s("/symbiote-mac/"))) tops << f.filePath() + s("/Users");
    for (const QString &top : std::as_const(tops))
    for (const QFileInfo &f : QDir(top).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks | QDir::Hidden)) {
        const QString n = f.fileName().toLower();
        if (n == s("public") || n == s("default") || n == s("default user") || n == s("all users") || n.startsWith(s("defaultuser")) || n == s("wdagutilityaccount")
            || n == s("shared") || n == s("guest") || n == s("deleted users"))
            continue;
        if (person(f.filePath()))
            out << f.filePath();
    }
    return out;
}

// ── what is theirs ─────────────────────────────────────────────

namespace {
struct Kind { const char *id, *title, *glyph; QStandardPaths::StandardLocation to; const char *names; };
/* On the disk Windows calls them by their English names whatever it speaks;
   in OneDrive they have the ones of its language. */
const Kind KINDS[] = {
    {"desktop", "Desktop", "display", QStandardPaths::DesktopLocation, "desktop|escritorio|bureau|área de trabalho|ambiente de trabalho|scrivania|bureaublad"},
    {"documents", "Documents", "doc", QStandardPaths::DocumentsLocation, "documents|documentos|dokumente|documenti|documenten"},
    {"pictures", "Pictures", "picture", QStandardPaths::PicturesLocation, "pictures|imágenes|images|bilder|imagens|immagini|afbeeldingen"},
    {"music", "Music", "music", QStandardPaths::MusicLocation, "music|música|musique|musik|musica|muziek"},
    {"videos", "Videos", "film", QStandardPaths::MoviesLocation, "videos|movies|vídeos|vidéos|video|video's"},
    {"downloads", "Downloads", "download", QStandardPaths::DownloadLocation, "downloads|descargas|téléchargements|transferências|download"},
};
const char *const THEIRS = "library|applications|public|appdata|application data|contacts|cookies|favorites|links|local settings|searches|3d objects|nethood|printhood|recent|sendto|start menu|templates|microsoftedgebackups|intelgraphicsprofiles|my documents|onedrivetemp";

/** Without the links: Windows keeps the old names of its folders as some. */
QFileInfoList inside(const QString &folder, QDir::Filters what, bool links = false)
{
    QFileInfoList out;
    for (const QFileInfo &f : QDir(folder).entryInfoList(what | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name))
        if ((links || !f.isSymLink()) && !FileJob::residue(f.fileName()))
            out << f;
    return out;
}
bool among(const char *names, const QString &n) { return QString::fromUtf8(names).split(QLatin1Char('|')).contains(n.toLower()); }
}

QList<MoveIn::Part> MoveIn::partsOf(const QString &folder)
{
    const QString home = QDir::homePath();
    QList<Part> out;
    for (const Kind &k : KINDS) {
        QString to = QStandardPaths::writableLocation(k.to);
        if (to.isEmpty() || QDir::cleanPath(to) == home)
            to = home + QLatin1Char('/') + QLatin1String(k.title);
        out << Part{QLatin1String(k.id), QLatin1String(k.title), QLatin1String(k.glyph), to, {}, true};
    }
    const auto take = [](Part &p, const QString &from) { for (const QFileInfo &f : inside(from, QDir::AllEntries | QDir::System, true)) p.from << f.filePath(); };

    QList<Part> others;
    const bool mac = isMac(folder);
    /** All of a cloud's folder: what it has of the known ones goes to them. */
    const auto cloud = [&](const QString &from, Part &rest) {
        for (const QFileInfo &g : inside(from, QDir::AllEntries | QDir::System, true)) {
            const auto k = std::find_if(std::begin(KINDS), std::end(KINDS), [&](const Kind &k) { return g.isDir() && among(k.names, g.fileName()); });
            if (k == std::end(KINDS)) rest.from << g.filePath();
            else if (!g.isSymLink()) take(out[k - std::begin(KINDS)], g.filePath());
        }
    };
    if (mac) {
        const QString clouds = folder + s("/Library/Mobile Documents/");
        Part rest{s("icloud drive"), s("iCloud Drive"), s("globe"), home + s("/iCloud Drive"), {}, true};
        cloud(clouds + s("com~apple~CloudDocs"), rest);
        others << rest;
        for (const char *app : {"Pages", "Numbers", "Keynote", "Preview", "TextEdit"}) {
            const QString n = QLatin1String(app);
            Part p{s("icloud ") + n.toLower(), n + s(", in iCloud"), s("globe"), home + s("/iCloud Drive/") + n, {}, true};
            take(p, clouds + s("com~apple~") + n + s("/Documents"));
            others << p;
        }
    }
    for (const QFileInfo &f : inside(folder, QDir::Dirs)) {
        const QString n = f.fileName();
        if (n.startsWith(QLatin1Char('.')) || among(THEIRS, n))
            continue;
        const auto known = std::find_if(std::begin(KINDS), std::end(KINDS), [&](const Kind &k) { return n.compare(QLatin1String(k.title), Qt::CaseInsensitive) == 0 || (mac && n == s("Movies") && k.to == QStandardPaths::MoviesLocation); });
        if (known != std::end(KINDS)) {
            take(out[known - std::begin(KINDS)], f.filePath());
            continue;
        }
        if (n == s("OneDrive") || n.startsWith(s("OneDrive - "))) {
            Part rest{n.toLower(), n, s("globe"), home + QLatin1Char('/') + n, {}, true};
            cloud(f.filePath(), rest);
            others << rest;
            continue;
        }
        // What programs put there is there too: shown, and only brought when asked.
        Part p{n.toLower(), n, s("files"), home + QLatin1Char('/') + n, {}, n == s("Saved Games")};
        take(p, f.filePath());
        others << p;
    }
    if (mac) {
        // The library of Photos is a folder with the pictures as they were taken,
        // and with many smaller ones of each. Only the first are worth bringing.
        Part photos{s("photos"), s("Photos library"), s("picture"), out[2].to + s("/Photos library"), {}, true};
        out[2].from.removeIf([&](const QString &p) {
            if (!p.endsWith(s(".photoslibrary")) || !QFileInfo(p).isDir()) return false;
            for (const char *in : {"/originals", "/Masters"}) take(photos, p + QLatin1String(in));
            return true;
        });
        others.prepend(photos);
    }
    out += others;
    out.removeIf([](const Part &p) { return p.from.isEmpty(); });
    return out;
}

// ── bookmarks ──────────────────────────────────────────────────

QList<MoveIn::Mark> MoveIn::safari(const QByteArray &file)
{
    const std::function<QList<Mark>(const QVariantList &, int)> walk = [&](const QVariantList &in, int deep) {
        QList<Mark> out;
        for (const QVariant &v : in) {
            if (deep > 100) break;
            const QVariantMap o = v.toMap();
            const QString kind = o[s("WebBookmarkType")].toString(), url = o[s("URLString")].toString();
            if (kind == s("WebBookmarkTypeLeaf") && !url.isEmpty()) {
                out << Mark{o[s("URIDictionary")].toMap()[s("title")].toString(), url, 0, {}};
            } else if (kind == s("WebBookmarkTypeList")) {
                const QString t = o[s("Title")].toString();
                const Mark m{t == s("BookmarksBar") ? s("Bookmarks bar") : t == s("BookmarksMenu") ? s("Bookmarks menu") : t == s("com.apple.ReadingList") ? s("Reading list") : t, {}, 0,
                             walk(o[s("Children")].toList(), deep + 1)};
                if (!m.inside.isEmpty()) out << m;
            }
        }
        return out;
    };
    return walk(readPlist(file).toMap()[s("Children")].toList(), 0);
}

/** Chrome and all that are made from it. */
MoveIn::Mark MoveIn::chromium(const QJsonObject &o)
{
    Mark m{o[s("name")].toString(), {}, 0, {}};
    // Millionths of a second since 1601.
    const qint64 t = o[s("date_added")].toString().toLongLong() / 1000000 - 11644473600LL;
    m.added = t > 0 ? t : 0;
    if (o[s("type")].toString() == s("url")) m.url = o[s("url")].toString();
    for (const QJsonValue &v : o[s("children")].toArray()) {
        const Mark c = chromium(v.toObject());
        if (!c.url.isEmpty() || !c.inside.isEmpty()) m.inside << c;
    }
    return m;
}

QList<MoveIn::Mark> MoveIn::firefox(const QString &file)
{
    // Beside it may be what was not put into it yet, and there nothing can be written.
    QTemporaryDir tmp;
    const QString mine = tmp.filePath(s("places.sqlite"));
    if (!tmp.isValid() || !QFile::copy(file, mine)) return {};
    QFile::copy(file + s("-wal"), mine + s("-wal"));
    QFile::setPermissions(mine, QFile::ReadOwner | QFile::WriteOwner);
    QFile::setPermissions(mine + s("-wal"), QFile::ReadOwner | QFile::WriteOwner);
    QProcess p;
    p.start(s("sqlite3"), {s("-batch"), s("-json"), mine,
        s("SELECT b.id AS id, b.parent AS parent, b.type AS type, b.title AS title, p.url AS url, b.dateAdded/1000000 AS added, b.guid AS guid "
          "FROM moz_bookmarks b LEFT JOIN moz_places p ON b.fk=p.id ORDER BY b.parent, b.position;")});
    p.closeWriteChannel();
    if (!p.waitForFinished(30000) || p.exitCode() != 0) return {};
    QHash<qint64, QList<QJsonObject>> in;
    for (const QJsonValue &v : QJsonDocument::fromJson(p.readAllStandardOutput()).array())
        in[v[s("parent")].toInteger()] << v.toObject();
    const std::function<QList<Mark>(qint64, int)> walk = [&](qint64 id, int deep) {
        QList<Mark> out;
        if (deep > 100) return out;
        for (const QJsonObject &o : in.value(id)) {
            const int type = o[s("type")].toInt();
            const QString url = o[s("url")].toString(), guid = o[s("guid")].toString();
            if (type == 1 && !url.startsWith(s("place:")))
                out << Mark{o[s("title")].toString(), url, o[s("added")].toInteger(), {}};
            else if (type == 2 && guid != s("tags________")) {
                const QString t = guid == s("menu________") ? s("Bookmarks menu") : guid == s("toolbar_____") ? s("Bookmarks bar")
                                : guid == s("unfiled_____") ? s("Other bookmarks") : guid == s("mobile______") ? s("Phone") : o[s("title")].toString();
                const Mark m{t, {}, o[s("added")].toInteger(), walk(o[s("id")].toInteger(), deep + 1)};
                if (!m.inside.isEmpty()) out << m;
            }
        }
        return out;
    };
    return walk(1, 0);      // 1 is what holds all of them
}

QList<MoveIn::Mark> MoveIn::marksOf(const QString &folder, QStringList *names)
{
    QList<Mark> out;
    const auto add = [&](const QString &name, const QList<Mark> &in) {
        if (count(in) == 0) return;
        if (!names->contains(name)) *names << name;
        out << Mark{name, {}, 0, in};
    };
    const std::pair<const char *, const char *> made[] = {
        {"Chrome", "Local/Google/Chrome/User Data"}, {"Edge", "Local/Microsoft/Edge/User Data"}, {"Brave", "Local/BraveSoftware/Brave-Browser/User Data"},
        {"Vivaldi", "Local/Vivaldi/User Data"}, {"Chromium", "Local/Chromium/User Data"}, {"Opera", "Roaming/Opera Software"}};
    const std::pair<const char *, const char *> macs[] = {
        {"Chrome", "Google/Chrome"}, {"Edge", "Microsoft Edge"}, {"Brave", "BraveSoftware/Brave-Browser"}, {"Vivaldi", "Vivaldi"}, {"Chromium", "Chromium"},
        {"Arc", "Arc/User Data"}, {"Opera", "com.operasoftware.Opera"}};
    const bool mac = isMac(folder);
    if (QFile f(folder + s("/Library/Safari/Bookmarks.plist")); mac && f.size() < (64 << 20) && f.open(QIODevice::ReadOnly)) add(s("Safari"), safari(f.readAll()));
    QList<std::pair<const char *, const char *>> browsers;
    if (mac) browsers.append({std::begin(macs), std::end(macs)}); else browsers.append({std::begin(made), std::end(made)});
    const QString data = folder + (mac ? s("/Library/Application Support/") : s("/AppData/"));
    for (const auto &[name, where] : std::as_const(browsers)) {
        const QString top = data + QLatin1String(where);
        for (const QString &profile : QDir(top).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            QFile f(top + QLatin1Char('/') + profile + s("/Bookmarks"));
            if (f.size() > (64 << 20) || !f.open(QIODevice::ReadOnly)) continue;
            const QJsonObject roots = QJsonDocument::fromJson(f.readAll()).object()[s("roots")].toObject();
            QList<Mark> in;
            for (const auto &[key, title] : {std::pair(s("bookmark_bar"), s("Bookmarks bar")), std::pair(s("other"), s("Other bookmarks")), std::pair(s("synced"), s("Phone"))}) {
                Mark m = chromium(roots[key].toObject());
                m.title = title;
                if (!m.inside.isEmpty()) in << m;
            }
            add(QLatin1String(name), in);
        }
    }
    const QString top = data + (mac ? s("Firefox/Profiles") : s("Roaming/Mozilla/Firefox/Profiles"));
    for (const QString &profile : QDir(top).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
        if (const QString f = top + QLatin1Char('/') + profile + s("/places.sqlite"); QFile::exists(f))
            add(s("Firefox"), firefox(f));
    return out;
}

int MoveIn::count(const QList<Mark> &marks)
{
    int n = 0;
    for (const Mark &m : marks) n += m.url.isEmpty() ? count(m.inside) : 1;
    return n;
}

/** The one form all browsers read and write. */
QByteArray MoveIn::page(const QList<Mark> &marks)
{
    QString out = s("<!DOCTYPE NETSCAPE-Bookmark-file-1>\n<META HTTP-EQUIV=\"Content-Type\" CONTENT=\"text/html; charset=UTF-8\">\n<TITLE>Bookmarks</TITLE>\n<H1>Bookmarks</H1>\n<DL><p>\n");
    const std::function<void(const QList<Mark> &, int)> put = [&](const QList<Mark> &in, int deep) {
        const QString pad(deep * 4, QLatin1Char(' '));
        for (const Mark &m : in) {
            const QString when = m.added > 0 ? s(" ADD_DATE=\"%1\"").arg(m.added) : QString();
            const QString t = m.title.simplified().toHtmlEscaped();
            if (!m.url.isEmpty()) {
                out += pad + s("<DT><A HREF=\"") + m.url.toHtmlEscaped() + QLatin1Char('"') + when + QLatin1Char('>') + (t.isEmpty() ? m.url.toHtmlEscaped() : t) + s("</A>\n");
            } else {
                out += pad + s("<DT><H3") + when + QLatin1Char('>') + t + s("</H3>\n") + pad + s("<DL><p>\n");
                put(m.inside, deep + 1);
                out += pad + s("</DL><p>\n");
            }
        }
    };
    put(marks, 1);
    return (out + s("</DL><p>\n")).toUtf8();
}

// ── here ───────────────────────────────────────────────────────

MoveIn::MoveIn(QObject *parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);
    m_tick.setInterval(200);
    connect(&m_tick, &QTimer::timeout, this, [this] {
        QMutexLocker l(&m_going->lock);
        if (!m_going->job) return;
        m_doing = QFileInfo(m_going->job->current()).fileName();
        m_portion = m_going->total > 0 ? qMin(1.0, qreal(m_going->before + m_going->job->done) / m_going->total) : 0;
        l.unlock();
        emit changed();
    });
}

MoveIn::~MoveIn()
{
    stop();
    m_pool.waitForDone();
}

bool MoveIn::passing()
{
    QFile f(s("/proc/cmdline"));
    const QList<QByteArray> words = f.open(QIODevice::ReadOnly) ? f.readAll().simplified().split(' ') : QList<QByteArray>();
    return words.contains("boot=live") && !words.contains("persistence");
}

/** Back in the window's own thread, if it is still there. */
void MoveIn::later(const std::function<void()> &what)
{
    QMetaObject::invokeMethod(this, what, Qt::QueuedConnection);
}

void MoveIn::look(const QStringList &places)
{
    if (m_busy) return;
    *m_stop = true;                         // whoever is counting for the last time it was asked
    m_stop = std::make_shared<std::atomic<bool>>(false);
    const int round = ++m_round;
    const auto off = m_stop;
    ++m_looking;
    emit changed();
    m_pool.start([this, places, round, off] {
        QVariantList people;
        QList<std::pair<int, QList<Part>>> all;
        QList<bool> macs;
        for (const QString &place : places)
            for (const QString &p : peopleIn(place)) {
                if (*off) break;
                QStringList names;
                const int marks = count(marksOf(p, &names));
                const QList<Part> parts = partsOf(p);
                QVariantList rows;
                for (const Part &a : parts)
                    rows << QVariantMap{{s("id"), a.id}, {s("t"), a.title}, {s("glyph"), a.glyph}, {s("to"), a.to}, {s("files"), -1}, {s("bytes"), 0}, {s("on"), a.on}};
                all << std::pair(int(people.size()), parts);
                macs << isMac(p);
                people << QVariantMap{{s("name"), QFileInfo(p).fileName()}, {s("path"), p}, {s("place"), place}, {s("mac"), isMac(p)}, {s("parts"), rows}, {s("marks"), marks}, {s("browsers"), names.join(s(", "))}};
            }
        later([this, round, people] { if (round == m_round) { m_people = people; emit changed(); } });
        // How much there is takes longer: a folder after the other, as they are known.
        for (const auto &[who, parts] : all)
            for (int i = 0; i < parts.size() && !*off; ++i) {
                FileJob j(FileJob::Copy, parts[i].from, parts[i].to, FileJob::Gather);
                j.mac = macs.value(who);
                j.weighing = off.get();
                j.weigh();
                if (*off) break;
                later([this, round, who = who, i, files = int(j.files), bytes = qint64(j.total)] {
                    if (round != m_round || who >= m_people.size()) return;
                    QVariantMap p = m_people[who].toMap();
                    QVariantList rows = p[s("parts")].toList();
                    QVariantMap row = rows[i].toMap();
                    row[s("files")] = files;
                    row[s("bytes")] = bytes;
                    rows[i] = row;
                    p[s("parts")] = rows;
                    m_people[who] = p;
                    emit changed();
                });
            }
        later([this] { --m_looking; emit changed(); });
    });
}

void MoveIn::stop()
{
    *m_stop = true;
    QMutexLocker l(&m_going->lock);
    if (m_going->job) m_going->job->stop = true;
}

void MoveIn::begin(const QString &folder, const QStringList &ids)
{
    if (m_busy) return;
    *m_stop = true;
    m_stop = std::make_shared<std::atomic<bool>>(false);
    ++m_round;
    m_busy = true;
    m_portion = 0;
    m_doing.clear();
    m_result.clear();
    m_tick.start();
    emit changed();
    m_pool.start([this, folder, ids, off = m_stop, going = m_going] {
        QList<std::shared_ptr<FileJob>> jobs;
        const bool mac = isMac(folder);
        QList<Part> parts = partsOf(folder);
        parts.removeIf([&](const Part &p) { return !ids.contains(p.id); });
        {
            QMutexLocker l(&going->lock);
            going->before = going->total = 0;
        }
        for (const Part &p : parts) {
            if (*off) break;
            auto j = std::make_shared<FileJob>(FileJob::Copy, p.from, p.to, FileJob::Gather);
            j->mac = mac;
            { QMutexLocker l(&going->lock); going->job = j; }
            if (*off) j->stop = true;
            j->weigh();
            QMutexLocker l(&going->lock);
            going->total += j->total;
            jobs << j;
        }
        QStringList errors;
        int files = 0, same = 0, renamed = 0, online = 0, failed = 0;
        qint64 bytes = 0;
        for (int i = 0; i < jobs.size() && !*off; ++i) {
            const auto &j = jobs[i];
            { QMutexLocker l(&going->lock); going->job = j; }
            if (*off) j->stop = true;
            QDir().mkpath(parts[i].to);
            j->run();
            files += j->wrote, same += j->same, renamed += j->renamed, online += j->online, failed += j->failed;
            bytes += j->done;
            errors += j->errors;
            QMutexLocker l(&going->lock);
            going->before += j->done;
        }
        { QMutexLocker l(&going->lock); going->job.reset(); }

        const QString docs = [] { const QString d = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
                                  return d.isEmpty() || QDir::cleanPath(d) == QDir::homePath() ? QDir::homePath() + s("/Documents") : d; }();
        QDir().mkpath(docs);
        const auto put = [&](const QString &name, const QByteArray &what) {
            const QString usual = docs + QLatin1Char('/') + name;
            QFile was(usual);
            if (was.open(QIODevice::ReadOnly) && was.readAll() == what) return usual;
            const QString to = FileJob::freeName(usual);
            QSaveFile f(to);
            return f.open(QIODevice::WriteOnly) && f.write(what) == what.size() && f.commit() ? to : QString();
        };
        QString marks, list;
        if (ids.contains(s("bookmarks")) && !*off) {
            QStringList names;
            if (const QList<Mark> m = marksOf(folder, &names); count(m)) {
                marks = put(mac ? s("Bookmarks from the Mac.html") : s("Bookmarks from Windows.html"), page(m));
                if (marks.isEmpty()) { ++failed; errors << s("The bookmarks could not be written down"); }
            }
        }
        if (failed)
            list = put(s("What did not come.txt"), (s("These stayed where they were:\n\n") + errors.join(QLatin1Char('\n'))
                       + (failed > errors.size() ? s("\n\nand %1 more.").arg(failed - errors.size()) : QString()) + QLatin1Char('\n')).toUtf8());
        const QVariantMap result{{s("files"), files}, {s("bytes"), bytes}, {s("same"), same}, {s("renamed"), renamed}, {s("online"), online}, {s("mac"), mac},
                                 {s("failed"), failed}, {s("marks"), marks}, {s("list"), list}, {s("stopped"), bool(*off)}};
        later([this, result] {
            m_busy = false;
            m_tick.stop();
            m_result = result;
            emit changed();
            emit finished();
        });
    });
}
