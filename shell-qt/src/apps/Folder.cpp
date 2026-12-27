#include "Folder.h"
#include "FileJob.h"

#include <QCollator>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>

static constexpr int MOST_FOUND = 3000;

Folder::Folder(QObject *parent) : QAbstractListModel(parent)
{
    m_pool.setMaxThreadCount(2);
    m_soon.setSingleShot(true);
    m_soon.setInterval(250);
    connect(&m_soon, &QTimer::timeout, this, [this] { load(false); });
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!m_soon.isActive())
            m_soon.start();
    });
}

Folder::~Folder()
{
    if (m_read)
        m_read->stop = true;
    m_pool.waitForDone();
}

QHash<int, QByteArray> Folder::roleNames() const
{
    return {{Name, "name"}, {Path, "path"}, {Kind, "kind"}, {Glyph, "glyph"}, {Note, "note"},
            {Size, "size"}, {When, "when"}, {Dir, "dir"}, {Link, "link"}, {Hidden, "concealed"},
            {Broken, "broken"}, {Selected, "chosen"}};
}

QVariant Folder::data(const QModelIndex &i, int role) const
{
    if (i.row() < 0 || i.row() >= m_items.size())
        return {};
    const Item &it = m_items[i.row()];
    switch (role) {
    case Name: return it.name;
    case Path: return it.path;
    case Kind: return it.kind;
    case Glyph: return it.glyph;
    case Note: return it.note;
    case Size: return it.size;
    case When: return it.when;
    case Dir: return it.dir;
    case Link: return it.link;
    case Hidden: return it.hidden;
    case Broken: return it.broken;
    case Selected: return m_selected.contains(it.path);
    }
    return {};
}

QVariantMap Folder::at(int row) const
{
    if (row < 0 || row >= m_items.size())
        return {};
    const Item &it = m_items[row];
    return {{"name", it.name}, {"path", it.path}, {"kind", it.kind}, {"glyph", it.glyph},
            {"note", it.note}, {"size", it.size}, {"when", it.when}, {"dir", it.dir},
            {"link", it.link}, {"broken", it.broken}};
}

// ── what a thing is ────────────────────────────────────────────

QString Folder::glyphFor(const QString &mime, const QString &name)
{
    const auto is = [&](const char *s) { return mime.startsWith(QLatin1String(s)); };
    const auto has = [&](const char *s) { return mime.contains(QLatin1String(s)); };
    if (is("image/")) return QStringLiteral("picture");
    if (is("video/")) return QStringLiteral("film");
    if (is("audio/")) return QStringLiteral("music");
    if (has("tcpdump") || has("pcap")) return QStringLiteral("pulse");
    if (has("iso9660") || has("raw-disk") || has("cd-image") || has("qemu")) return QStringLiteral("drive");
    if (has("zip") || has("compressed") || has("-tar") || has("rar") || has("7z") || has("xz") || has("zstd")
        || has("debian.binary") || has("x-deb") || has("java-archive"))
        return QStringLiteral("archive");
    if (has("x-executable") || has("sharedlib") || has("x-pie") || has("msdownload") || has("dosexec")
        || has("portable-executable"))
        return QStringLiteral("app");
    if (has("shellscript") || has("python") || has("csrc") || has("c++") || has("chdr") || has("javascript")
        || has("json") || has("xml") || has("yaml") || has("toml") || has("perl") || has("ruby") || has("x-sql")
        || has("html") || has("css") || has("x-go") || has("rust") || has("x-java") || has("php") || has("lua"))
        return QStringLiteral("code");
    if (has("pgp") || has("x509") || has("pkcs") || name.endsWith(QLatin1String(".pem"))
        || name.endsWith(QLatin1String(".key")))
        return QStringLiteral("key");
    return QStringLiteral("doc");
}

Folder::Item Folder::describe(const QString &path)
{
    static thread_local QMimeDatabase mimes;
    Item it;
    it.path = path;
    it.name = path.section(QLatin1Char('/'), -1);
    it.hidden = it.name.startsWith(QLatin1Char('.'));
    struct stat st;
    const QByteArray raw = QFile::encodeName(path);
    if (::lstat(raw.constData(), &st) != 0) {
        it.broken = true;
        it.glyph = QStringLiteral("doc");
        it.kind = QStringLiteral("Unreadable");
        return it;
    }
    it.link = S_ISLNK(st.st_mode);
    if (it.link) {
        struct stat to;
        if (::stat(raw.constData(), &to) == 0)
            st = to;
        else
            it.broken = true;
    }
    it.when = qint64(st.st_mtim.tv_sec) * 1000 + st.st_mtim.tv_nsec / 1000000;
    it.dir = S_ISDIR(st.st_mode);
    if (it.dir) {
        it.kind = QStringLiteral("Folder");
        it.glyph = QStringLiteral("files");
        return it;
    }
    if (it.broken) {
        it.kind = QStringLiteral("Link to nothing");
        it.glyph = QStringLiteral("doc");
        return it;
    }
    if (!S_ISREG(st.st_mode)) {
        it.kind = S_ISBLK(st.st_mode) ? QStringLiteral("Drive") : S_ISCHR(st.st_mode) ? QStringLiteral("Device")
                : S_ISFIFO(st.st_mode) ? QStringLiteral("Pipe") : QStringLiteral("Socket");
        it.glyph = S_ISBLK(st.st_mode) ? QStringLiteral("drive") : QStringLiteral("app");
        return it;
    }
    it.size = st.st_size;
    // By its name. Reading the start of every file is for opening one.
    const QMimeType m = mimes.mimeTypeForFile(it.name, QMimeDatabase::MatchExtension);
    if (m.isDefault()) {
        const bool runs = st.st_mode & 0111;
        it.kind = runs ? QStringLiteral("Program") : QStringLiteral("File");
        it.glyph = runs ? QStringLiteral("app") : QStringLiteral("doc");
    } else {
        it.kind = m.comment().isEmpty() ? m.name() : m.comment();
        it.kind[0] = it.kind[0].toUpper();
        it.glyph = glyphFor(m.name(), it.name);
    }
    return it;
}

// ── reading ────────────────────────────────────────────────────

void Folder::readFolder(Read *r, const QString &path)
{
    DIR *d = ::opendir(QFile::encodeName(path).constData());
    if (!d) {
        r->error = errno == EACCES ? QStringLiteral("You are not allowed to look in here")
                 : errno == ENOENT ? QStringLiteral("This folder is not there any more")
                 : errno == ENOTDIR ? QStringLiteral("This is not a folder")
                                   : QString::fromLocal8Bit(std::strerror(errno));
        return;
    }
    const QString base = path == QLatin1String("/") ? path : path + QLatin1Char('/');
    while (const dirent *e = ::readdir(d)) {
        if (r->stop)
            break;
        // Half a copy is nobody's business but the copier's.
        if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, "..")
            || !std::strncmp(e->d_name, ".symbiote-", 10))
            continue;
        r->items.append(describe(base + QFile::decodeName(e->d_name)));
    }
    ::closedir(d);
}

void Folder::readTrash(Read *r)
{
    for (const QString &t : FileJob::trashes()) {
        Read one;
        readFolder(&one, t + QStringLiteral("/files"));
        for (Item it : std::as_const(one.items)) {
            const QString from = FileJob::origin(it.path, &it.when);
            if (!from.isEmpty()) {
                it.name = from.section(QLatin1Char('/'), -1);
                it.note = from.section(QLatin1Char('/'), 0, -2);
            }
            it.hidden = false;
            r->items.append(it);
            if (r->stop)
                return;
        }
    }
}

void Folder::readSearch(Read *r, const QString &path, const QString &what, bool hidden)
{
    // Breadth first: what is near is found before what is far.
    QStringList todo{path};
    struct stat top;
    if (::stat(QFile::encodeName(path).constData(), &top) != 0)
        return;
    const QStringList words = what.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (qsizetype i = 0; i < todo.size() && !r->stop && r->items.size() < MOST_FOUND; ++i) {
        const QString dir = todo[i];
        DIR *d = ::opendir(QFile::encodeName(dir).constData());
        if (!d)
            continue;
        const QString base = dir == QLatin1String("/") ? dir : dir + QLatin1Char('/');
        while (const dirent *e = ::readdir(d)) {
            if (r->stop || r->items.size() >= MOST_FOUND)
                break;
            if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, "..")
                || (!hidden && e->d_name[0] == '.'))
                continue;
            const QString name = QFile::decodeName(e->d_name);
            if (std::all_of(words.cbegin(), words.cend(),
                            [&](const QString &w) { return name.contains(w, Qt::CaseInsensitive); })) {
                Item it = describe(base + name);
                it.note = dir;
                r->items.append(it);
            }
            // Not through links, which may lead round in a circle, nor into /proc.
            struct stat st;
            if ((e->d_type == DT_DIR || e->d_type == DT_UNKNOWN)
                && ::lstat(QFile::encodeName(base + name).constData(), &st) == 0 && S_ISDIR(st.st_mode)
                && st.st_dev == top.st_dev)
                todo.append(base + name);
        }
        ::closedir(d);
        todo[i].clear();
    }
    if (r->items.size() >= MOST_FOUND)
        r->error = QStringLiteral("There are more. Say more of the name");
}

void Folder::load(bool another)
{
    if (m_read)
        m_read->stop = true;
    auto r = std::make_shared<Read>();
    m_read = r;
    m_another = m_another || another;
    m_loading = true;
    emit stateChanged();
    m_pool.start([this, r, path = m_path, what = m_search, hidden = m_hidden] {
        if (!what.trimmed().isEmpty() && path != QLatin1String("trash:"))
            readSearch(r.get(), path, what, hidden);
        else if (path == QLatin1String("trash:"))
            readTrash(r.get());
        else
            readFolder(r.get(), path);
        // The destructor waits for this, so there is somebody to tell.
        QMetaObject::invokeMethod(this, [this, r] {
            if (r != m_read)
                return;
            m_read.reset();
            m_loading = false;
            m_error = r->error;
            m_all = r->items;
            show(m_all, std::exchange(m_another, false));
        }, Qt::QueuedConnection);
    });
}

// ── order ──────────────────────────────────────────────────────

void Folder::order(QList<Item> *items) const
{
    QCollator by;
    /* capture-2 before capture-10. The collator can do that itself, but not in
       every locale, so the numbers are made equally long instead. */
    const auto padded = [](const QString &name) {
        QString out;
        out.reserve(name.size() + 16);
        for (qsizetype i = 0; i < name.size();) {
            qsizetype end = i;
            while (end < name.size() && name[end].isDigit())
                ++end;
            if (end == i) {
                out += name[i++];
                continue;
            }
            if (end - i < 12)
                out += QString(12 - (end - i), u'0');
            out += QStringView(name).mid(i, end - i);
            i = end;
        }
        return out;
    };
    by.setCaseSensitivity(Qt::CaseInsensitive);
    std::vector<std::pair<QCollatorSortKey, int>> keys;
    keys.reserve(size_t(items->size()));
    for (int i = 0; i < items->size(); ++i)
        keys.emplace_back(by.sortKey(padded((*items)[i].name)), i);
    const auto &in = *items;
    std::sort(keys.begin(), keys.end(), [&](const auto &x, const auto &y) {
        const Item &a = in[x.second], &b = in[y.second];
        if (a.dir != b.dir)
            return a.dir;
        int c = 0;
        if (m_sort == QLatin1String("size"))
            c = a.size < b.size ? -1 : a.size > b.size;
        else if (m_sort == QLatin1String("when"))
            c = a.when < b.when ? -1 : a.when > b.when;
        else if (m_sort == QLatin1String("kind"))
            c = a.kind.compare(b.kind, Qt::CaseInsensitive);
        if (c == 0) {
            c = x.first.compare(y.first);
            if (m_sort != QLatin1String("name"))
                return c ? c < 0 : a.path < b.path;
        }
        if (c == 0)
            return a.path < b.path;
        return m_down ? c > 0 : c < 0;
    });
    QList<Item> out;
    out.reserve(items->size());
    for (const auto &k : keys)
        out.append(in[k.second]);
    *items = out;
}

void Folder::show(QList<Item> items, bool another)
{
    items.removeIf([this](const Item &i) {
        if (i.hidden && !m_hidden)
            return true;
        if (m_only.isEmpty() || i.dir)
            return false;
        return !m_only.contains(i.name.section(QLatin1Char('.'), -1).toLower());
    });
    order(&items);

    /* The same things in the same order only changed: nothing on the screen is
       thrown away for a file that is growing. */
    bool same = items.size() == m_items.size() && !another;
    for (qsizetype i = 0; same && i < items.size(); ++i)
        same = items[i].path == m_items[i].path;
    if (same) {
        m_items = items;
        if (!m_items.isEmpty())
            emit dataChanged(index(0), index(int(m_items.size()) - 1));
    } else {
        emit aboutToFill();
        beginResetModel();
        m_items = items;
        endResetModel();
        QSet<QString> here;
        for (const Item &i : std::as_const(m_items))
            if (m_selected.contains(i.path))
                here.insert(i.path);
        m_selected = here;
        emit filled(another);
    }
    emit stateChanged();
    emit selectionChanged();
}

void Folder::setPath(const QString &p)
{
    const QString to = p == QLatin1String("trash:") ? p : QDir::cleanPath(p);
    if (to == m_path && m_search.isEmpty())
        return refresh();
    m_path = to;
    m_search.clear();
    m_selected.clear();
    m_anchor.clear();
    if (!m_watch.directories().isEmpty())
        m_watch.removePaths(m_watch.directories());
    if (m_path == QLatin1String("trash:")) {
        for (const QString &t : FileJob::trashes())
            m_watch.addPath(t + QStringLiteral("/files"));
    } else {
        m_watch.addPath(m_path);
    }
    emit pathChanged();
    emit selectionChanged();
    load(true);
}

void Folder::setSearch(const QString &s)
{
    if (s == m_search)
        return;
    m_search = s;
    emit pathChanged();
    load(true);
}

void Folder::setHidden(bool on)
{
    if (on == m_hidden)
        return;
    m_hidden = on;
    emit orderChanged();
    if (m_search.isEmpty())
        show(m_all, false);
    else
        load(false);
}

void Folder::setOnly(const QStringList &only)
{
    m_only = only;
    emit orderChanged();
    show(m_all, false);
}

void Folder::sortBy(const QString &what, bool down)
{
    m_sort = what;
    m_down = down;
    emit orderChanged();
    show(m_all, false);
}

void Folder::refresh() { load(false); }

int Folder::rowOf(const QString &path) const
{
    for (int i = 0; i < m_items.size(); ++i)
        if (m_items[i].path == path)
            return i;
    return -1;
}

int Folder::startingWith(const QString &text, int from) const
{
    const int n = int(m_items.size());
    for (int i = 0; i < n; ++i) {
        const int at = (qMax(0, from) + i) % n;
        if (m_items[at].name.startsWith(text, Qt::CaseInsensitive))
            return at;
    }
    return -1;
}

// ── selecting ──────────────────────────────────────────────────

void Folder::touched()
{
    if (!m_items.isEmpty())
        emit dataChanged(index(0), index(int(m_items.size()) - 1), {Selected});
    emit selectionChanged();
}

void Folder::select(int row, bool add, bool range)
{
    if (row < 0 || row >= m_items.size())
        return;
    const QString path = m_items[row].path;
    const int from = range ? rowOf(m_anchor) : -1;
    if (range && from >= 0) {
        if (!add)
            m_selected.clear();
        for (int i = qMin(from, row); i <= qMax(from, row); ++i)
            m_selected.insert(m_items[i].path);
    } else {
        if (!add)
            m_selected.clear();
        if (add && m_selected.contains(path))
            m_selected.remove(path);
        else
            m_selected.insert(path);
        m_anchor = path;
    }
    touched();
}

void Folder::selectRows(const QVariantList &rows, bool add)
{
    if (!add)
        m_selected.clear();
    for (const QVariant &r : rows)
        if (r.toInt() >= 0 && r.toInt() < m_items.size())
            m_selected.insert(m_items[r.toInt()].path);
    touched();
}

void Folder::selectPaths(const QStringList &paths)
{
    m_selected.clear();
    for (const Item &i : std::as_const(m_items))
        if (paths.contains(i.path)) {
            m_selected.insert(i.path);
            m_anchor = i.path;
        }
    touched();
}

void Folder::selectAll()
{
    for (const Item &i : std::as_const(m_items))
        m_selected.insert(i.path);
    touched();
}

void Folder::clearSelection()
{
    m_selected.clear();
    touched();
}

bool Folder::isSelected(int row) const
{
    return row >= 0 && row < m_items.size() && m_selected.contains(m_items[row].path);
}

QStringList Folder::selected() const
{
    QStringList out;
    for (const Item &i : m_items)
        if (m_selected.contains(i.path))
            out.append(i.path);
    return out;
}

qint64 Folder::selectedSize() const
{
    qint64 n = 0;
    for (const Item &i : m_items)
        if (m_selected.contains(i.path))
            n += i.size;
    return n;
}
