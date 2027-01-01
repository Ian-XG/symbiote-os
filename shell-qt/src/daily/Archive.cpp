#include "Archive.h"

#include "../apps/FileJob.h"
#include "../apps/Folder.h"

#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryFile>

#define s(x) QStringLiteral(x)

Archive::Archive(QObject *parent) : QObject(parent) {}
Archive::~Archive() { stop(); }

QString Archive::stem(const QString &name)
{
    static const QRegularExpression end(s("(\\.tar)?\\.[A-Za-z0-9]{1,6}$"));
    const QString out = QString(name).remove(end);
    return out.isEmpty() ? name : out;
}

QString Archive::nameFor(const QStringList &p)
{
    if (p.isEmpty()) return s("Archive");
    if (p.size() == 1) return QFileInfo(p[0]).isDir() ? p[0].section(u'/', -1) : stem(p[0].section(u'/', -1));
    const QString in = QFileInfo(p[0]).dir().dirName();
    return in.isEmpty() ? s("Archive") : in;
}

bool Archive::isTar(const QString &path)
{
    static const QRegularExpression ends(s("\\.(tar(\\.[a-z0-9]+)?|tgz|tbz2?|txz|tlz|tzst|taz)$"), QRegularExpression::CaseInsensitiveOption);
    return ends.match(path).hasMatch() || QMimeDatabase().mimeTypeForFile(path).name().endsWith(s("tar"));
}

bool Archive::mayChange() const
{
    if (m_state != s("open") || m_tar || !QFileInfo(m_path).isWritable() || !QFileInfo(QFileInfo(m_path).path()).isWritable()) return false;
    const QMimeType t = QMimeDatabase().mimeTypeForFile(m_path);
    return t.inherits(s("application/zip")) || t.inherits(s("application/x-7z-compressed"));
}

/** As it is shown and looked for: without what would lead out of it. */
static QString tidy(const QString &raw)
{
    QStringList out;
    for (const QString &p : raw.split(u'/', Qt::SkipEmptyParts)) if (p != s(".") && p != s("..")) out << p;
    return out.join(u'/');
}

QList<Archive::Entry> Archive::fromTar(const QByteArray &list)
{
    const auto plain = [](const QByteArray &q) {
        QByteArray b;
        for (int i = 0; i < q.size(); ++i) {
            if (q[i] != '\\' || i + 1 >= q.size()) { b += q[i]; continue; }
            const char c = q[++i];
            if (c >= '0' && c <= '3' && i + 2 < q.size()) { b += char(q.mid(i, 3).toInt(nullptr, 8)); i += 2; }
            else { const char *const k = "abfnrtv", *const v = "\a\b\f\n\r\t\v"; const char *at = strchr(k, c); b += at && *at ? v[at - k] : c; }
        }
        return QString::fromUtf8(b);
    };
    QList<Entry> out;
    for (const QByteArray &l : list.split('\n')) {
        // mode owner size date time name
        int at = 0;
        QList<QByteArray> f;
        for (int k = 0; k < 5; ++k) {
            while (at < l.size() && l[at] == ' ') ++at;
            const int to = l.indexOf(' ', at);
            if (to < 0) break;
            f << l.mid(at, to - at);
            at = to;
        }
        if (f.size() < 5 || at + 1 >= l.size()) continue;
        QByteArray name = l.mid(at + 1);
        Entry e;
        const char kind = f[0][0];
        const int arrow = kind == 'l' ? name.indexOf(" -> ") : kind == 'h' ? name.indexOf(" link to ") : -1;
        if (arrow >= 0) { e.link = plain(name.mid(arrow + (kind == 'l' ? 4 : 9))); name.truncate(arrow); }
        e.raw = plain(name);
        e.path = tidy(e.raw);
        e.dir = kind == 'd';
        e.size = e.dir ? 0 : f[2].toLongLong();
        e.when = QDateTime::fromString(QString::fromLatin1(f[3] + 'T' + f[4].left(8)), Qt::ISODate).toMSecsSinceEpoch();
        if (!e.path.isEmpty()) out << e;
    }
    return out;
}

QList<Archive::Entry> Archive::from7z(const QByteArray &list, const QString &ofWhat)
{
    QList<Entry> out;
    Entry e;
    bool any = false;
    const auto put = [&] {
        if (!any) return;
        any = false;
        if (e.raw.isEmpty()) e.raw = stem(ofWhat);      // a file that was only squeezed says no name
        e.path = tidy(e.raw);
        if (!e.path.isEmpty()) out << e;
    };
    for (const QByteArray &l : list.split('\n')) {
        const int at = l.indexOf(" = ");
        if (at < 0 && !l.endsWith(" =")) { if (l.trimmed().isEmpty()) put(); continue; }
        const QByteArray key = at < 0 ? l.chopped(2) : l.left(at), v = at < 0 ? QByteArray() : l.mid(at + 3);
        if (key == "Path") { put(); e = {}; any = true; e.raw = QString::fromUtf8(v); }
        else if (key == "Size") { if (!any) { e = {}; any = true; } e.size = v.toLongLong(); }
        else if (key == "Folder") e.dir |= v == "+";
        else if (key == "Attributes") e.dir |= v.startsWith('D') || v.startsWith("d");
        else if (key == "Encrypted") e.locked = v == "+";
        else if (key == "Symbolic Link") e.link = QString::fromUtf8(v);
        else if (key == "Modified") e.when = QDateTime::fromString(QString::fromLatin1(v.left(19)).replace(u' ', u'T'), Qt::ISODate).toMSecsSinceEpoch();
    }
    put();
    return out;
}

// ── the two that do the work ───────────────────────────────────────────────

void Archive::run(const QString &doing, const QString &program, const QStringList &args, const QByteArray &in, const Then &then, const QString &folder)
{
    stop();
    m_stopped = false;
    m_doing = doing;
    m_portion = -1;
    emit moved();
    m_work = std::make_unique<QProcess>();
    QProcess *p = m_work.get();
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(s("LC_ALL"), s("C.UTF-8"));
    p->setProcessEnvironment(env);
    if (!folder.isEmpty()) p->setWorkingDirectory(folder);
    struct Said { QByteArray out, err; };
    const auto said = std::make_shared<Said>();
    const auto far = [this](double d) { if (d >= 0 && std::abs(d - m_portion) >= 0.004) { m_portion = qMin(d, 1.0); emit moved(); } };
    connect(p, &QProcess::readyReadStandardOutput, this, [p, said, far] {
        const QByteArray b = p->readAllStandardOutput();
        said->out += b;
        const int at = b.lastIndexOf('%');
        int from = at;
        while (from > 0 && isdigit(uchar(b[from - 1]))) --from;
        if (at > from) far(b.mid(from, at - from).toInt() / 100.0);
    });
    connect(p, &QProcess::readyReadStandardError, this, [this, p, said, far] {
        for (const QByteArray &l : p->readAllStandardError().split('\n')) {
            // tar counts in tens of kilobytes
            if (l.startsWith("tar: @")) { if (m_weight > 0) far(l.mid(6).toLongLong() * 10240.0 / m_weight); }
            else if (!l.isEmpty() && said->err.size() < 200000) said->err += l + '\n';
        }
    });
    const auto over = [this, p, said, then](int code) {
        if (m_work.get() != p) return;
        m_work.release()->deleteLater();
        m_doing.clear();
        m_portion = -1;
        emit moved();
        then(code, said->out, said->err);
    };
    connect(p, &QProcess::finished, this, [over](int code, QProcess::ExitStatus how) { over(how == QProcess::NormalExit ? code : 255); });
    connect(p, &QProcess::errorOccurred, this, [over, said](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) { said->err += "not installed"; over(127); } });
    p->start(program, args);
    p->write(in);
    p->closeWriteChannel();
}

void Archive::stop()
{
    if (!m_work) return;
    m_stopped = true;
    const auto p = std::move(m_work);
    p->disconnect();
    p->terminate();
    if (!p->waitForFinished(1500)) { p->kill(); p->waitForFinished(1500); }
    // What came out so far is in a folder that nobody is going to look at.
    const QString stage = p->property("stage").toString();
    if (!stage.isEmpty()) QDir(stage).removeRecursively();
    const QString half = p->property("half").toString();
    if (!half.isEmpty()) QFile::remove(half);
    m_doing.clear();
    m_portion = -1;
    emit moved();
}

QString Archive::reason(const QByteArray &out, const QByteArray &err, bool *password, bool *damaged)
{
    const QByteArray all = out.right(20000) + err;
    const auto has = [&](const char *t) { return all.contains(t); };
    if (damaged) *damaged = false;
    *password = false;
    if (has("Wrong password") || has("Break signaled") || has("Can not open encrypted archive")) { *password = true; return s("That is not its password"); }
    if (has("not installed")) return s("What opens this kind is not installed");
    if (has("No space left") || has("not enough space")) return s("There is no room for it");
    if (has("Unsupported Method") || has("Unsupported method")) return s("It was made in a way that cannot be undone here");
    if (has("Missing volume")) return s("The other parts of it are missing");
    if (has("CRC Failed") || has("Data Error") || has("Unexpected end") || has("Unexpected EOF") || has("unexpected end") || has("Headers Error") || has("corrupt") || has("crc error")) {
        if (damaged) *damaged = true;
        return s("It is damaged, or not all of it is here");
    }
    // 7z does not make a link that leads out of the archive, which is as well.
    if (has("Dangerous") || has("dangerous")) { if (damaged) *damaged = true; return s("It has links that lead out of it, and those were left behind"); }
    if (has("Permission denied")) return s("It may not be read or written there");
    if (has("Cannot open the file as") || has("Can not open the file as") || has("does not look like a tar") || has("not in gzip format") || has("format not recognized")) return s("This is not an archive, or not one that can be read");
    return s("It could not be done");
}

// ── reading ────────────────────────────────────────────────────────────────

void Archive::fail(const QString &why) { m_state = s("failed"); m_why = why; emit changed(); }

void Archive::read(const QString &path, const QString &password)
{
    if (path != m_path) { m_folder.clear(); m_search.clear(); m_password.clear(); m_hidden = false; }
    m_path = path;
    m_all.clear();
    m_count = 0;
    m_total = m_weight = 0;
    m_locked = false;
    m_why.clear();
    if (!QFileInfo(path).isFile()) return fail(s("It is not there any more"));
    if (!QFileInfo(path).isReadable()) return fail(s("It may not be read"));
    m_tar = isTar(path);
    m_state = s("reading");
    emit changed();
    if (m_tar) {
        run(s("Reading"), s("tar"), {s("--list"), s("--verbose"), s("--quoting-style=escape"), s("--full-time"), s("--numeric-owner"), s("--file"), path}, {},
            [this](int code, const QByteArray &out, const QByteArray &err) {
                const auto all = fromTar(out);
                bool pw;
                if (code && all.isEmpty()) return fail(reason({}, err, &pw));
                listed(all);
                if (code) emit failed(reason({}, err, &pw), false);
            });
        return;
    }
    run(s("Reading"), s("7z"), {s("l"), s("-slt"), s("-ba"), s("-scsUTF-8"), s("-sccUTF-8"), s("--"), path}, password.toUtf8() + '\n',
        [this, password](int code, const QByteArray &out, const QByteArray &err) {
            const bool asked = out.contains("Enter password");
            bool pw;
            if (code) {
                const QString why = reason(out, err, &pw);
                if (!pw && !(asked && password.isEmpty())) { const auto some = from7z(out, name()); if (some.isEmpty()) return fail(why); listed(some); emit failed(why, false); return; }
                m_state = s("password");
                m_why = password.isEmpty() ? QString() : why;
                emit changed();
                return;
            }
            m_hidden = asked;       // its names are locked as well
            if (asked) m_password = password;
            const auto all = from7z(out, name());
            // A tar with another ending, squeezed.
            if (all.size() == 1 && all[0].path.endsWith(s(".tar"))) {
                m_tar = true;
                run(s("Reading"), s("tar"), {s("--list"), s("--verbose"), s("--quoting-style=escape"), s("--full-time"), s("--numeric-owner"), s("--file"), m_path}, {},
                    [this, all](int c, const QByteArray &o, const QByteArray &) { m_tar = c == 0; listed(m_tar ? fromTar(o) : all); });
                return;
            }
            listed(all);
        });
}

void Archive::listed(const QList<Entry> &all)
{
    m_all = all;
    for (const Entry &e : all) { if (!e.dir) ++m_count; m_total += e.size; m_locked |= e.locked; }
    m_weight = m_total + 512 * all.size();
    m_state = s("open");
    bool still = m_folder.isEmpty();
    for (const Entry &e : all) still = still || e.path.startsWith(m_folder + u'/') || e.path == m_folder;
    if (!still) m_folder.clear();
    emit changed();
}

void Archive::go(const QString &folder) { m_folder = folder; m_search.clear(); emit changed(); }
void Archive::setSearch(const QString &t) { if (t == m_search) return; m_search = t; emit changed(); }

QVariantList Archive::entries() const
{
    struct Row { QString name, path, note, link; qint64 size = 0, when = 0; int within = 0; bool dir = false, locked = false; };
    QHash<QString, Row> rows;
    const QString in = m_folder.isEmpty() ? QString() : m_folder + u'/';
    const QString want = m_search.trimmed();
    for (const Entry &e : m_all) {
        if (!want.isEmpty()) {
            const QString n = e.path.section(u'/', -1);
            if (n.contains(want, Qt::CaseInsensitive) && rows.size() < 2000)
                rows[e.path] = {n, e.path, e.path.section(u'/', 0, -2), e.link, e.size, e.when, 0, e.dir, e.locked};
            continue;
        }
        if (!e.path.startsWith(in)) continue;
        const QString rest = e.path.mid(in.size());
        if (rest.isEmpty()) continue;
        const QString top = rest.section(u'/', 0, 0);
        Row &r = rows[top];
        r.name = top;
        r.path = in + top;
        if (rest == top) { r.dir |= e.dir; r.link = e.link; r.when = qMax(r.when, e.when); r.size += e.size; }
        else { r.dir = true; r.size += e.size; if (!e.dir) ++r.within; r.when = qMax(r.when, e.when); }
        r.locked |= e.locked;
    }
    QList<Row> l = rows.values();
    QCollator by;
    by.setNumericMode(true);
    by.setCaseSensitivity(Qt::CaseInsensitive);
    std::sort(l.begin(), l.end(), [&](const Row &a, const Row &b) { return a.dir != b.dir ? a.dir : by.compare(a.name, b.name) < 0; });
    const QMimeDatabase db;
    QVariantList out;
    for (const Row &r : l)
        out << QVariantMap{{"name", r.name}, {"path", r.path}, {"note", r.note}, {"link", r.link}, {"size", r.size}, {"when", r.when}, {"within", r.within}, {"dir", r.dir}, {"locked", r.locked},
                           {"glyph", r.dir ? s("files") : Folder::glyphFor(db.mimeTypeForFile(r.name, QMimeDatabase::MatchExtension).name(), r.name)}};
    return out;
}

// ── taking out ─────────────────────────────────────────────────────────────

void Archive::take(const QStringList &names, const QString &stage, const QString &password, const QString &doing, const Then &then)
{
    // Which of them, in the words of the archive, one in each line.
    const auto list = std::make_shared<QTemporaryFile>();
    if (!names.isEmpty()) {
        if (!list->open()) return then(255, {}, "No space left");
        for (const Entry &e : std::as_const(m_all))
            for (const QString &n : names)
                if (e.path == n || e.path.startsWith(n + u'/')) { list->write(e.raw.toUtf8() + (m_tar ? '\0' : '\n')); break; }
        list->flush();
    }
    const auto after = [list, then](int code, const QByteArray &out, const QByteArray &err) { then(code, out, err); };
    if (m_tar) {
        QStringList a{s("--extract"), s("--no-same-owner"), s("--checkpoint=100"), s("--checkpoint-action=echo=@%u"), s("--directory"), stage, s("--file"), m_path};
        if (!names.isEmpty()) a << s("--null") << s("--no-recursion") << s("--no-wildcards") << s("--verbatim-files-from") << s("--files-from") << list->fileName();
        run(doing, s("tar"), a, {}, after);
    } else {
        QStringList a{s("x"), s("-y"), s("-bsp1"), s("-bso0"), s("-bse2"), s("-spd"), s("-scsUTF-8"), s("-sccUTF-8"), s("-o") + stage, m_path};
        if (!names.isEmpty()) a << u'@' + list->fileName();
        run(doing, s("7z"), a, password.toUtf8() + '\n', after);
    }
    if (m_work) m_work->setProperty("stage", stage);
}

static QString folderIn(const QString &into)
{
    QTemporaryDir d(into + s("/.symbiote-XXXXXX"));
    d.setAutoRemove(false);
    return d.isValid() ? d.path() : QString();
}

void Archive::extract(const QStringList &names, const QString &into, const QString &password)
{
    if (m_state != s("open") || m_work) return;
    const QString pw = password.isEmpty() ? m_password : password;
    bool closed = false;
    qint64 need = 0;
    for (const Entry &e : std::as_const(m_all)) {
        bool on = names.isEmpty();
        for (const QString &n : names) on = on || e.path == n || e.path.startsWith(n + u'/');
        if (on) { closed |= e.locked; need += e.size; }
    }
    if (closed && pw.isEmpty()) { emit failed({}, true); return; }
    const QStorageInfo disk(into);
    if (disk.isValid() && disk.bytesAvailable() < need) { emit failed(s("There is no room for it there"), false); return; }
    const QString stage = folderIn(into);
    if (stage.isEmpty()) { emit failed(s("You may not write in that folder"), false); return; }
    m_weight = m_total + 512 * m_all.size();
    take(names, stage, pw, s("Taking it out"), [=, this](int code, const QByteArray &out, const QByteArray &err) {
        bool wrong = false, damaged = false;
        const QString why = code ? reason(out, err, &wrong, &damaged) : QString();
        QDir d(stage);
        const auto all = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;
        // Of a damaged one, what did come out is better than nothing.
        if ((code && !damaged) || d.entryList(all).isEmpty()) {
            d.removeRecursively();
            emit failed(code ? why : s("There was nothing in it"), wrong);
            return;
        }
        if (closed) m_password = pw;
        QStringList from;
        if (names.isEmpty()) for (const QString &n : d.entryList(all)) from << stage + u'/' + n;
        else for (const QString &n : names) from << stage + u'/' + n;
        QString where;
        if (names.isEmpty() && from.size() > 1) {
            where = FileJob::freeName(into + u'/' + stem(name()));
            QFile::setPermissions(stage, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner | QFile::ReadGroup | QFile::ExeGroup | QFile::ReadOther | QFile::ExeOther);
            if (FileJob::renameKeeping(stage, where)) { d.removeRecursively(); emit failed(s("It could not be put there"), false); return; }
        } else {
            int lost = 0;
            for (const QString &f : std::as_const(from)) {
                if (!FileJob::there(f)) { ++lost; continue; }
                const QString to = FileJob::freeName(into + u'/' + f.section(u'/', -1));
                if (FileJob::renameKeeping(f, to)) ++lost; else if (where.isEmpty()) where = to;
            }
            d.removeRecursively();
            if (where.isEmpty() || (lost && !code)) { emit failed(s("Not all of it could be put there"), false); if (where.isEmpty()) return; }
        }
        if (code) emit failed(why + s(". The rest of it is there"), false);
        emit done(s("Extracted"), where);
    });
}

void Archive::look(const QString &name, const QString &password)
{
    if (m_state != s("open") || m_work) return;
    const QString pw = password.isEmpty() ? m_password : password;
    bool closed = false;
    for (const Entry &e : std::as_const(m_all)) if (e.path == name) closed = e.locked;
    if (closed && pw.isEmpty()) { emit failed({}, true); return; }
    if (!m_looked) m_looked = std::make_unique<QTemporaryDir>(QDir::tempPath() + s("/symbiote-archive-XXXXXX"));
    const QString stage = m_looked->isValid() ? folderIn(m_looked->path()) : QString();
    if (stage.isEmpty()) { emit failed(s("There is no room to look at it"), false); return; }
    take({name}, stage, pw, s("Opening"), [=, this](int code, const QByteArray &out, const QByteArray &err) {
        const QString f = stage + u'/' + name;
        bool wrong = false;
        // A link is not followed: it could lead to anything.
        if (code || !QFileInfo(f).isFile() || QFileInfo(f).isSymLink()) { const QString why = code ? reason(out, err, &wrong) : s("There is nothing to look at"); emit failed(why, wrong); return; }
        if (closed) m_password = pw;
        // What is changed in here would be lost, so it cannot be.
        QFile::setPermissions(f, QFile::ReadOwner);
        emit ready(f);
    });
}

// ── putting in ─────────────────────────────────────────────────────────────

void Archive::pack(const QStringList &paths, const QString &target, const QString &kind, const QString &password)
{
    if (m_work || paths.isEmpty()) return;
    const QString into = QFileInfo(target).path();
    if (!QFileInfo(into).isWritable()) { emit failed(s("You may not write in that folder"), false); return; }
    for (const QString &p : paths) if (!FileJob::there(p)) { emit failed(s("“%1” is not there any more").arg(p.section(u'/', -1)), false); return; }
    if (kind == s("zip")) for (const QChar c : password) if (c.unicode() < 32 || c.unicode() > 126) { emit failed(s("The password of a zip has only plain letters, numbers and signs. A 7z takes any"), false); return; }
    const QString half = into + s("/.") + target.section(u'/', -1) + s(".") + QString::number(QCoreApplication::applicationPid()) + s(".") + kind;
    const auto after = [this, half, target](int code, const QByteArray &out, const QByteArray &err) {
        bool wrong = false;
        // 1 is that something could not be read or changed meanwhile
        if (code > 1 || !QFile::exists(half)) { QFile::remove(half); emit failed(reason(out, err, &wrong), false); return; }
        if (::rename(QFile::encodeName(half).constData(), QFile::encodeName(target).constData())) { QFile::remove(half); emit failed(s("It could not be put there"), false); return; }
        if (code == 1) emit failed(s("Some files could not be read, and are not in it"), false);
        emit done(s("Made"), target);
    };
    if (kind.startsWith(s("tar"))) {
        m_weight = 0;
        for (const QString &p : paths) {
            m_weight += QFileInfo(p).isDir() ? 0 : QFileInfo(p).size();
            for (QDirIterator i(p, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories); i.hasNext();) { i.next(); m_weight += i.fileInfo().size() + 512; }
        }
        QStringList a{s("--create"), s("--checkpoint=100"), s("--checkpoint-action=echo=@%u"), s("--file"), half};
        if (kind == s("tar.gz")) a << s("--gzip"); else if (kind == s("tar.xz")) a << s("--use-compress-program=xz -T0"); else if (kind == s("tar.zst")) a << s("--use-compress-program=zstd -T0");
        for (const QString &p : paths) a << s("--directory") << QFileInfo(p).path() << s("--add-file=") + p.section(u'/', -1);
        run(s("Packing"), s("tar"), a, {}, after);
    } else {
        QStringList a{s("a"), kind == s("7z") ? s("-t7z") : s("-tzip"), s("-snl"), s("-bsp1"), s("-bso0"), s("-bse2"), s("-spd"), s("-sccUTF-8")};
        if (!password.isEmpty()) a << s("-p") << (kind == s("7z") ? s("-mhe=on") : s("-mem=AES256"));
        a << s("--") << half << paths;
        run(s("Packing"), s("7z"), a, password.isEmpty() ? QByteArray() : password.toUtf8() + '\n' + password.toUtf8() + '\n', after);
    }
    if (m_work) m_work->setProperty("half", half);
}

void Archive::add(const QStringList &paths)
{
    if (!mayChange() || m_work || paths.isEmpty()) return;
    if (m_locked && m_password.isEmpty()) { emit failed({}, true); return; }
    QStringList a{s("a"), s("-snl"), s("-bsp1"), s("-bso0"), s("-bse2"), s("-spd")};
    if (m_locked) { a << s("-p"); if (m_hidden) a << s("-mhe=on"); else if (!m_path.endsWith(s(".7z"), Qt::CaseInsensitive)) a << s("-mem=AES256"); }
    a << s("--") << m_path << paths;
    const QByteArray pw = m_password.toUtf8() + '\n';
    run(s("Putting it in"), s("7z"), a, m_locked ? pw + pw : QByteArray(), [this](int code, const QByteArray &out, const QByteArray &err) {
        bool wrong = false;
        const QString why = reason(out, err, &wrong);
        m_folder.clear();
        read(m_path, m_password);
        if (code) emit failed(why, wrong); else emit done(s("Added"), {});
    });
}

void Archive::remove(const QStringList &names)
{
    if (!mayChange() || m_work || names.isEmpty()) return;
    const auto list = std::make_shared<QTemporaryFile>();
    if (!list->open()) { emit failed(s("There is no room for it"), false); return; }
    for (const Entry &e : std::as_const(m_all))
        for (const QString &n : names)
            if (e.path == n || e.path.startsWith(n + u'/')) { list->write(e.raw.toUtf8() + '\n'); break; }
    list->flush();
    run(s("Taking it away"), s("7z"), {s("d"), s("-bsp1"), s("-bso0"), s("-bse2"), s("-spd"), s("-scsUTF-8"), m_path, u'@' + list->fileName()}, m_password.toUtf8() + '\n',
        [this, list](int code, const QByteArray &out, const QByteArray &err) {
            bool wrong = false;
            const QString why = reason(out, err, &wrong);
            read(m_path, m_password);
            if (code) emit failed(why, wrong); else emit done(s("Taken out of it"), {});
        });
}
