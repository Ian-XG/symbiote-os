#include "Shop.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMap>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QThread>
#include <QXmlStreamReader>

#include <algorithm>
#include <csignal>
#include <unistd.h>

static const QString REMOTE = QStringLiteral("flathub");

/* What somebody who comes from another system calls it. The list itself knows
 * nothing of these words. */
static const struct { const char *id, *words; } KNOWN_AS[] = {
    {"org.gimp.GIMP", "photoshop photo edit retouch"},
    {"org.kde.krita", "photoshop paint draw procreate"},
    {"org.inkscape.Inkscape", "illustrator vector logo svg"},
    {"org.kde.kdenlive", "premiere video edit movie maker"},
    {"org.shotcut.Shotcut", "premiere video edit movie maker capcut"},
    {"com.obsproject.Studio", "record screen stream camtasia"},
    {"org.audacityteam.Audacity", "record sound audio edit audition"},
    {"org.blender.Blender", "3d model maya cinema"},
    {"org.freecad.FreeCAD", "autocad solidworks cad 3d"},
    {"org.libreoffice.LibreOffice", "office word excel powerpoint microsoft"},
    {"org.onlyoffice.desktopeditors", "office word excel powerpoint microsoft"},
    {"org.mozilla.thunderbird", "outlook mail email calendar"},
    {"com.rtosta.zapzap", "whatsapp"},
    {"com.github.IsmaelMartinez.teams_for_linux", "microsoft teams"},
    {"com.usebottles.bottles", "windows exe wine programs"},
    {"net.lutris.Lutris", "windows games wine epic gog battle.net"},
    {"com.heroicgameslauncher.hgl", "epic games gog amazon"},
    {"com.valvesoftware.Steam", "games valve"},
    {"org.gnome.Snapshot", "camera webcam photo"},
    {"org.gnome.clocks", "alarm timer stopwatch clock"},
    {"org.gnome.SoundRecorder", "voice recorder microphone"},
    {"com.github.maoschanz.drawing", "paint draw"},
    {"org.gnome.Notes", "sticky notes notepad"},
    {"com.github.johnfactotum.Foliate", "kindle books epub reader"},
    {"com.stremio.Stremio", "netflix films series"},
    {"org.qbittorrent.qBittorrent", "utorrent bittorrent"},
    {"org.prismlauncher.PrismLauncher", "minecraft"},
    {"com.visualstudio.code", "vscode visual studio editor code"},
    {"com.bitwarden.desktop", "password manager lastpass 1password"},
    {"org.keepassxc.KeePassXC", "password manager keepass"},
    {"org.remmina.Remmina", "remote desktop rdp vnc teamviewer"},
    {"com.github.tchx84.Flatseal", "permissions"},
    {"org.videolan.VLC", "media player video"},
    {"org.kde.okular", "adobe acrobat reader pdf"},
    {"com.github.jeromerobert.pdfarranger", "pdf merge split pages acrobat"},
    {"org.virt_manager.virt-manager", "virtual machine virtualbox vmware"},
};

/* What to take for a kind of file, where the list has many that say they open it
 * and somebody new to them would not know which. */
static const struct { const char *kinds, *ids; } GOOD_AT[] = {
    {"application/msword application/rtf application/vnd.oasis.opendocument application/vnd.ms-excel application/vnd.ms-powerpoint "
     "application/vnd.openxmlformats application/vnd.ms-word application/vnd.ms-publisher application/vnd.visio application/x-abiword "
     "application/vnd.wordperfect application/vnd.ms-works application/x-mspublisher application/vnd.apple.pages application/vnd.apple.numbers application/vnd.apple.keynote",
     "org.libreoffice.LibreOffice org.onlyoffice.desktopeditors"},
    {"application/epub application/x-mobipocket application/vnd.amazon application/x-fictionbook", "com.github.johnfactotum.Foliate com.calibre_ebook.calibre"},
    {"application/vnd.comicbook application/x-cbr application/x-cbz", "org.gnome.Papers com.github.johnfactotum.Foliate"},
    {"application/x-bittorrent", "org.qbittorrent.qBittorrent com.transmissionbt.Transmission"},
    {"image/vnd.adobe.photoshop image/x-xcf image/x-compressed-xcf", "org.gimp.GIMP org.kde.krita"},
    {"application/x-krita", "org.kde.krita"},
    {"application/illustrator", "org.inkscape.Inkscape"},
    {"image/x-dcraw image/x-canon image/x-nikon image/x-sony image/x-adobe-dng image/x-fuji image/x-olympus image/x-panasonic", "org.darktable.Darktable com.rawtherapee.RawTherapee"},
    {"image/vnd.dwg image/vnd.dxf model/step model/iges application/x-extension-fcstd", "org.freecad.FreeCAD"},
    {"model/stl model/obj model/3mf model/gltf application/x-blender", "org.blender.Blender org.freecad.FreeCAD"},
    {"message/rfc822 application/vnd.ms-outlook application/mbox", "org.mozilla.thunderbird"},
    {"text/calendar", "org.gnome.Calendar org.mozilla.thunderbird"},
    {"text/vcard", "org.gnome.Contacts org.mozilla.thunderbird"},
    {"application/x-keepass2", "org.keepassxc.KeePassXC"},
    {"application/vnd.ms-access application/x-msaccess application/vnd.oasis.opendocument.database", "org.libreoffice.LibreOffice"},
    {"application/x-subrip text/x-ssa text/vtt", "org.videolan.VLC"},
    {"audio/midi", "org.videolan.VLC"},
    {"video/ audio/", "org.videolan.VLC"},
};

static QString also(const QString &id)
{
    for (const auto &k : KNOWN_AS)
        if (id == QLatin1String(k.id))
            return QString::fromLatin1(k.words);
    return {};
}

Shop::Shop(QObject *parent) : QObject(parent)
{
    if (here())
        look();
}

Shop::~Shop()
{
    if (m_run) {
        // What has come down so far is used the next time.
        m_run->disconnect(this);
        ::kill(pid_t(m_run->processId()), SIGTERM);
        if (!m_run->waitForFinished(3000)) {
            m_run->kill();
            m_run->waitForFinished(500);
        }
    }
}

bool Shop::here() const { return !QStandardPaths::findExecutable(QStringLiteral("flatpak")).isEmpty(); }

bool Shop::forgets()
{
    QFile mounts(QStringLiteral("/proc/self/mounts"));
    return QFileInfo::exists(QStringLiteral("/run/live/medium")) && mounts.open(QIODevice::ReadOnly)
        && !mounts.readAll().contains("/run/live/persistence");
}

QString Shop::root()
{
    const QString own = qEnvironmentVariable("FLATPAK_USER_DIR");
    return own.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/flatpak") : own;
}

QString Shop::lists() { return root() + QStringLiteral("/appstream/") + REMOTE + QStringLiteral("/x86_64"); }

static QProcessEnvironment plain()
{
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    e.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    e.insert(QStringLiteral("TERM"), QStringLiteral("xterm"));
    return e;
}

void Shop::flatpak(const QStringList &args, const Then &then)
{
    auto *p = new QProcess(this);
    p->setProcessEnvironment(plain());
    p->setStandardInputFile(QProcess::nullDevice());
    const auto over = [p, then](int code) {
        p->disconnect();
        p->deleteLater();
        then(code, QString::fromUtf8(p->readAllStandardOutput()), QString::fromUtf8(p->readAllStandardError()));
    };
    connect(p, &QProcess::finished, this, [over](int code, QProcess::ExitStatus s) { over(s == QProcess::NormalExit ? code : 1); });
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(127); });
    p->start(QStringLiteral("flatpak"), args);
}

// ── the list ──────────────────────────────────────────────────

void Shop::open(bool fresh)
{
    if (!here() || m_state == QLatin1String("fetching") || m_state == QLatin1String("reading"))
        return;
    const QFileInfo mark(lists() + QStringLiteral("/.timestamp"));
    const bool have = QFile::exists(lists() + QStringLiteral("/active/appstream.xml"));
    if (have && m_items.isEmpty())
        load();
    // A day old: read what there is, and ask for the new one behind it.
    if (!fresh && have && mark.exists() && mark.lastModified().secsTo(QDateTime::currentDateTime()) < 24 * 3600)
        return;
    if (!have && !fresh)
        return;     // nobody has asked for it yet: the window does

    m_error.clear();
    if (!have)
        m_state = QStringLiteral("fetching");
    emit changed();
    const auto trouble = [this, have](const QString &said) {
        // With a list from before there is something to show all the same.
        m_error = inWords(said);
        if (!have)
            m_state = QStringLiteral("none");
        emit changed();
    };
    const QString from = qEnvironmentVariable("SYMBIOTE_STORE", QStringLiteral("https://dl.flathub.org/repo/flathub.flatpakrepo"));
    QStringList meet{QStringLiteral("remote-add"), QStringLiteral("--user"), QStringLiteral("--if-not-exists")};
    if (qEnvironmentVariableIsSet("SYMBIOTE_STORE_UNSIGNED"))
        meet << QStringLiteral("--no-gpg-verify");
    flatpak(meet << REMOTE << from, [this, trouble](int code, const QString &, const QString &err) {
        if (code != 0)
            return trouble(err);
        // Set for the programs of the system; in a box it would hide from them
        // whether the desktop is dark.
        flatpak({QStringLiteral("override"), QStringLiteral("--user"), QStringLiteral("--unset-env=ADW_DISABLE_PORTAL")},
                [](int, const QString &, const QString &) {});
        flatpak({QStringLiteral("update"), QStringLiteral("--user"), QStringLiteral("--appstream"), REMOTE},
                [this, trouble](int code, const QString &, const QString &err) {
                    if (code != 0)
                        return trouble(err);
                    load();
                    look();
                });
    });
}

void Shop::load()
{
    const QString folder = lists() + QStringLiteral("/active");
    if (m_items.isEmpty())
        m_state = QStringLiteral("reading");
    emit changed();
    const int turn = ++m_reading;
    auto *got = new QVector<Item>;
    // Some forty megabytes: not while somebody waits for the window to move.
    QThread *t = QThread::create([folder, got] { *got = read(folder); });
    connect(t, &QThread::finished, this, [this, t, got, turn] {
        t->deleteLater();
        if (turn == m_reading) {
            m_items = std::move(*got);
            m_at.clear();
            for (int i = 0; i < m_items.size(); ++i)
                m_at.insert(m_items[i].id, i);
            m_state = m_items.isEmpty() ? QStringLiteral("none") : QStringLiteral("ready");
            if (m_items.isEmpty())
                m_error = QStringLiteral("The list could not be read");
            emit changed();
            if (m_file.isEmpty()) search(m_words); else forFile(m_file);
            look();
        }
        delete got;
    });
    t->start();
}

static bool foreign(const QXmlStreamReader &x)
{
    const auto l = x.attributes().value(QLatin1String("xml:lang"));
    return !l.isEmpty() && l != QLatin1String("en") && l != QLatin1String("C");
}

static QString flat(QXmlStreamReader &x)
{
    return x.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
}

QVector<Shop::Item> Shop::read(const QString &folder)
{
    QVector<Item> out;
    QFile f(folder + QStringLiteral("/appstream.xml"));
    if (!f.open(QIODevice::ReadOnly))
        return out;
    QXmlStreamReader x(&f);
    QSet<QString> seen;
    if (!x.readNextStartElement())
        return out;
    while (x.readNextStartElement()) {
        const auto type = x.attributes().value(QLatin1String("type"));
        if (x.name() != QLatin1String("component")
            || (type != QLatin1String("desktop") && type != QLatin1String("desktop-application"))) {
            x.skipCurrentElement();
            continue;
        }
        Item it;
        while (x.readNextStartElement()) {
            const auto n = x.name();
            if (foreign(x)) {
                x.skipCurrentElement();
            } else if (n == QLatin1String("name")) {
                it.name = flat(x);
            } else if (n == QLatin1String("summary")) {
                it.summary = flat(x);
            } else if (n == QLatin1String("project_license")) {
                it.licence = flat(x);
            } else if (n == QLatin1String("developer_name")) {
                if (it.maker.isEmpty()) it.maker = flat(x); else x.skipCurrentElement();
            } else if (n == QLatin1String("developer")) {
                while (x.readNextStartElement())
                    if (x.name() == QLatin1String("name") && !foreign(x)) it.maker = flat(x);
                    else x.skipCurrentElement();
            } else if (n == QLatin1String("bundle")) {
                it.runtime = x.attributes().value(QLatin1String("runtime")).toString();
                it.ref = flat(x);
            } else if (n == QLatin1String("icon")) {
                const auto a = x.attributes();
                const bool cached = a.value(QLatin1String("type")) == QLatin1String("cached");
                const int w = a.value(QLatin1String("width")).toInt();
                const QString file = flat(x);
                if (cached && !file.contains(u'/') && (it.icon.isEmpty() || w > 64))
                    it.icon = folder + QStringLiteral("/icons/%1x%1/").arg(w > 64 ? 128 : 64) + file;
            } else if (n == QLatin1String("description")) {
                QStringList parts;
                while (x.readNextStartElement()) {
                    if (foreign(x)) {
                        x.skipCurrentElement();
                    } else if (x.name() == QLatin1String("ul") || x.name() == QLatin1String("ol")) {
                        QStringList rows;
                        while (x.readNextStartElement())
                            if (foreign(x)) x.skipCurrentElement(); else rows << QStringLiteral("•  ") + flat(x);
                        parts << rows.join(u'\n');
                    } else {
                        parts << flat(x);
                    }
                }
                it.about = parts.join(QStringLiteral("\n\n"));
            } else if (n == QLatin1String("provides") || n == QLatin1String("mimetypes")) {
                while (x.readNextStartElement())
                    if (x.name() == QLatin1String("mediatype") || x.name() == QLatin1String("mimetype")) it.opens << flat(x);
                    else x.skipCurrentElement();
            } else if (n == QLatin1String("releases")) {
                while (x.readNextStartElement()) {
                    if (it.version.isEmpty())
                        it.version = x.attributes().value(QLatin1String("version")).toString();
                    x.skipCurrentElement();
                }
            } else if (n == QLatin1String("screenshots")) {
                while (x.readNextStartElement()) {
                    QString best;
                    int wide = 0;
                    while (x.readNextStartElement()) {
                        const int w = x.attributes().value(QLatin1String("width")).toInt();
                        const bool picture = x.name() == QLatin1String("image") && !foreign(x);
                        const QString at = flat(x);
                        if (picture && at.startsWith(QLatin1String("https://")) && (best.isEmpty() || (w <= 800 && (w > wide || wide > 800))))
                            best = at, wide = w;
                    }
                    if (!best.isEmpty() && it.shots.size() < 5)
                        it.shots << best;
                }
            } else if (n == QLatin1String("custom") || n == QLatin1String("metadata")) {
                while (x.readNextStartElement()) {
                    const bool mark = x.attributes().value(QLatin1String("key")) == QLatin1String("flathub::verification::verified");
                    const QString v = flat(x);
                    if (mark)
                        it.verified = v == QLatin1String("true");
                }
            } else {
                x.skipCurrentElement();
            }
        }
        // "app/org.gimp.GIMP/x86_64/stable". What is not ready for everybody is left out.
        static const QRegularExpression shape(QStringLiteral("^app/([A-Za-z0-9_.-]+)/x86_64/stable$"));
        const auto m = shape.match(it.ref);
        if (!m.hasMatch() || it.name.isEmpty() || seen.contains(m.captured(1)))
            continue;
        it.id = m.captured(1);
        it.also = also(it.id);
        seen.insert(it.id);
        out << it;
    }
    return out;
}

void Shop::search(const QString &words)
{
    m_words = words;
    m_file.clear();
    QVector<int> which;
    const QString whole = words.simplified().toLower();
    const QStringList parts = whole.split(u' ', Qt::SkipEmptyParts);
    if (!parts.isEmpty()) {
        QVector<QPair<int, int>> hits;      // worth, which
        for (int i = 0; i < m_items.size(); ++i) {
            const Item &it = m_items[i];
            const QString name = it.name.toLower();
            int worth = 0;
            bool all = true;
            for (const QString &p : parts) {
                int w = 0;
                if (name == p) w = 60;
                else if (name.startsWith(p)) w = 40;
                else if (name.contains(u' ' + p)) w = 30;
                else if (name.contains(p)) w = 18;
                // Somebody who types "photoshop" means this one before all
                // those that only mention it.
                if ((u' ' + it.also).contains(u' ' + p)) w = qMax(w, 35);
                if (!w && it.id.contains(p, Qt::CaseInsensitive)) w = 12;
                if (!w && (u' ' + it.summary).contains(u' ' + p, Qt::CaseInsensitive)) w = 10;
                if (!w && p.size() > 3 && it.about.contains(p, Qt::CaseInsensitive)) w = 1;
                if (!w) { all = false; break; }
                worth += w;
            }
            if (!all)
                continue;
            if (name == whole) worth += 60;
            if (it.verified) worth += 3;
            hits << qMakePair(-worth, i);
        }
        std::sort(hits.begin(), hits.end());
        for (int k = 0; k < qMin(60, int(hits.size())); ++k)
            which << hits[k].second;
    }
    show(which);
}

void Shop::show(const QVector<int> &which)
{
    m_found.clear();
    for (const int i : which) {
        const Item &it = m_items[i];
        m_found << QVariantMap{{"id", it.id}, {"name", it.name}, {"summary", it.summary}, {"icon", it.icon}};
    }
    emit foundChanged();
}

QString Shop::kindOf(const QString &file)
{
    const QMimeType t = QMimeDatabase().mimeTypeForFile(file);
    return t.isDefault() ? QString() : t.comment();
}

void Shop::forFile(const QString &file)
{
    m_file = file;
    const QMimeType type = QMimeDatabase().mimeTypeForFile(file);
    const QStringList names = QStringList{type.name()} + type.aliases();
    QVector<int> which;
    for (const auto &g : GOOD_AT) {
        const QStringList kinds = QString::fromLatin1(g.kinds).split(u' ');
        if (!std::any_of(kinds.begin(), kinds.end(), [&](const QString &k) { return type.name().startsWith(k) || type.aliases().contains(k); }))
            continue;
        for (const QString &id : QString::fromLatin1(g.ids).split(u' '))
            if (const int i = m_at.value(id, -1); i >= 0 && !which.contains(i))
                which << i;
    }
    // Then whatever else says so itself, those of their own makers first.
    for (const bool own : {true, false})
        for (int i = 0; i < m_items.size() && which.size() < 24 && !type.isDefault(); ++i)
            if (m_items[i].verified == own && !which.contains(i)
                && std::any_of(names.begin(), names.end(), [&](const QString &n) { return m_items[i].opens.contains(n); }))
                which << i;
    show(which);
}

QVariantMap Shop::item(const QString &id) const
{
    const int i = m_at.value(id, -1);
    if (i < 0)
        return {};
    const Item &it = m_items[i];
    return {{"id", it.id}, {"name", it.name}, {"summary", it.summary}, {"about", it.about}, {"maker", it.maker},
            {"licence", it.licence}, {"version", it.version}, {"icon", it.icon}, {"shots", it.shots}, {"verified", it.verified}};
}

QString Shop::nameOf(const QString &id) const
{
    const int i = m_at.value(id, -1);
    if (i >= 0)
        return m_items[i].name;
    for (const QVariant &v : m_mine)
        if (v.toMap().value("id") == id)
            return v.toMap().value("name").toString();
    return id.section(u'.', -1);
}

// ── what one of them is and needs ─────────────────────────────

static qint64 bytes(const QString &text)
{
    static const QRegularExpression re(QStringLiteral("([0-9]+(?:[.,][0-9]+)?)\\s*(bytes|[kKMGT]?B)"), QRegularExpression::UseUnicodePropertiesOption);
    const auto m = re.match(text);
    if (!m.hasMatch())
        return 0;
    double n = m.captured(1).replace(u',', u'.').toDouble();
    switch (m.captured(2).at(0).toLower().toLatin1()) {
    case 't': n *= 1000; Q_FALLTHROUGH();
    case 'g': n *= 1000; Q_FALLTHROUGH();
    case 'm': n *= 1000; Q_FALLTHROUGH();
    case 'k': n *= 1000; break;
    default: break;
    }
    return qint64(n);
}

static qint64 field(const QString &out, const char *name)
{
    for (const QString &l : out.split(u'\n'))
        if (l.trimmed().startsWith(QLatin1String(name)))
            return bytes(l.section(u':', 1));
    return 0;
}

QStringList Shop::may(const QString &metadata)
{
    QMap<QString, QStringList> context;
    bool in = false;
    bool system = false;
    for (const QString &raw : metadata.split(u'\n')) {
        const QString l = raw.trimmed();
        if (l.startsWith(u'['))
            in = l == QLatin1String("[Context]");
        else if (in)
            context[l.section(u'=', 0, 0)] = l.section(u'=', 1).split(u';', Qt::SkipEmptyParts);
        else if (l.startsWith(QLatin1String("org.freedesktop.Flatpak=talk")))
            system = true;
    }
    const auto has = [&](const char *what, const char *which) { return context.value(QLatin1String(what)).contains(QLatin1String(which)); };
    QStringList out;
    if (system)
        out << QStringLiteral("Start programs outside its box");
    if (has("shared", "network"))
        out << QStringLiteral("Use the network");
    bool host = false, home = false;
    QStringList places;
    static const QMap<QString, QString> names{
        {"xdg-documents", "Documents"}, {"xdg-download", "Downloads"}, {"xdg-pictures", "Pictures"}, {"xdg-music", "Music"},
        {"xdg-videos", "Videos"}, {"xdg-desktop", "Desktop"}, {"/media", "other drives"}, {"/run/media", "other drives"}, {"/mnt", "other drives"}};
    for (QString p : context.value(QStringLiteral("filesystems"))) {
        if (p.startsWith(u'!'))
            continue;
        const bool only = p.endsWith(QLatin1String(":ro"));
        p = p.section(u':', 0, 0);
        if (p == QLatin1String("host")) host = true;
        else if (p == QLatin1String("home") || p == QLatin1String("~")) home = true;
        else if (names.contains(p)) { const QString n = names.value(p) + (only ? QStringLiteral(" (to read)") : QString()); if (!places.contains(n)) places << n; }
    }
    if (host)
        out << QStringLiteral("Open all your files");
    else if (home)
        out << QStringLiteral("Open everything in your home");
    else if (!places.isEmpty())
        out << QStringLiteral("Open ") + places.join(QStringLiteral(", "));
    if (has("devices", "all"))
        out << QStringLiteral("Use the camera and what is plugged in");
    if (has("sockets", "pulseaudio"))
        out << QStringLiteral("Play sound and use the microphone");
    if (has("sockets", "x11") && !has("sockets", "fallback-x11") && !has("sockets", "wayland"))
        out << QStringLiteral("See other old-style windows");
    return out;
}

void Shop::weigh(const QString &id)
{
    m_weight = {{"id", id}, {"known", false}};
    emit weightChanged();
    const int i = m_at.value(id, -1);
    if (i < 0)
        return;
    const QString ref = m_items[i].ref;
    const QString runtime = m_items[i].runtime;
    flatpak({QStringLiteral("remote-info"), QStringLiteral("--user"), REMOTE, ref},
            [this, id, ref, runtime](int code, const QString &out, const QString &err) {
        if (m_weight.value("id") != id)
            return;
        if (code != 0) {
            m_weight["why"] = inWords(err);
            emit weightChanged();
            return;
        }
        m_weight["download"] = field(out, "Download");
        m_weight["disk"] = field(out, "Installed");
        m_weight["shared"] = 0;
        flatpak({QStringLiteral("remote-info"), QStringLiteral("--user"), QStringLiteral("--show-metadata"), REMOTE, ref},
                [this, id, runtime](int, const QString &meta, const QString &) {
            if (m_weight.value("id") != id)
                return;
            m_weight["may"] = may(meta);
            const auto told = [this] {
                QString at = root();
                while (!QFileInfo::exists(at) && at.size() > 1)
                    at = at.section(u'/', 0, -2);
                m_weight["room"] = QStorageInfo(at.isEmpty() ? QStringLiteral("/") : at).bytesAvailable();
                m_weight["known"] = true;
                emit weightChanged();
            };
            static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9_.-]+/x86_64/[A-Za-z0-9_.-]+$"));
            if (!shape.match(runtime).hasMatch() || QFile::exists(root() + QStringLiteral("/runtime/") + runtime + QStringLiteral("/active")))
                return told();
            flatpak({QStringLiteral("remote-info"), QStringLiteral("--user"), REMOTE, QStringLiteral("runtime/") + runtime},
                    [this, id, told](int, const QString &out, const QString &) {
                if (m_weight.value("id") != id)
                    return;
                m_weight["shared"] = field(out, "Download");
                m_weight["disk"] = m_weight.value("disk").toLongLong() + field(out, "Installed");
                told();
            });
        });
    });
}

// ── what is here ──────────────────────────────────────────────

int Shop::newer() const
{
    return int(std::count_if(m_mine.begin(), m_mine.end(), [](const QVariant &v) { return v.toMap().value("newer").toBool(); }));
}

void Shop::look()
{
    // Before the first use there is nothing, and asking would make the folder
    // at the same moment as the one that fetches the list: one of the two fails.
    if (!QFile::exists(root() + QStringLiteral("/repo/config")))
        return;
    flatpak({QStringLiteral("list"), QStringLiteral("--user"), QStringLiteral("--app"),
             QStringLiteral("--columns=application,name,version,size")},
            [this](int code, const QString &out, const QString &) {
        if (code != 0)
            return;
        QSet<QString> behind;
        for (const QVariant &v : std::as_const(m_mine))
            if (v.toMap().value("newer").toBool())
                behind << v.toMap().value("id").toString();
        m_mine.clear();
        m_have.clear();
        for (const QString &l : out.split(u'\n', Qt::SkipEmptyParts)) {
            const QStringList w = l.split(u'\t');
            if (w.size() < 4)
                continue;
            const Item *it = m_at.contains(w[0]) ? &m_items[m_at.value(w[0])] : nullptr;
            m_have.insert(w[0], w[2]);
            QString icon = it ? it->icon : QString();
            if (icon.isEmpty())
                icon = root() + QStringLiteral("/exports/share/icons/hicolor/128x128/apps/%1.png").arg(w[0]);
            m_mine << QVariantMap{{"id", w[0]}, {"name", w[1]}, {"version", w[2]}, {"size", bytes(w[3])}, {"icon", icon},
                                  {"summary", it ? it->summary : QString()}, {"newer", behind.contains(w[0])}};
        }
        std::sort(m_mine.begin(), m_mine.end(), [](const QVariant &a, const QVariant &b) {
            return a.toMap().value("name").toString().compare(b.toMap().value("name").toString(), Qt::CaseInsensitive) < 0; });
        emit mineChanged();
        if (m_mine.isEmpty() || m_items.isEmpty())
            return;
        flatpak({QStringLiteral("remote-ls"), QStringLiteral("--user"), QStringLiteral("--app"), QStringLiteral("--updates"),
                 QStringLiteral("--columns=application"), REMOTE}, [this](int code, const QString &out, const QString &) {
            if (code != 0)
                return;
            const QStringList ids = out.split(u'\n', Qt::SkipEmptyParts);
            for (QVariant &v : m_mine) {
                QVariantMap m = v.toMap();
                m["newer"] = ids.contains(m.value("id").toString());
                v = m;
            }
            emit mineChanged();
        });
    });
}

bool Shop::listed(const QString &id) const
{
    return QFile::exists(root() + QStringLiteral("/exports/share/applications/") + id + QStringLiteral(".desktop"));
}

void Shop::system(const QString &file)
{
    if (QFileInfo(file).isFile())
        QProcess::startDetached(QStringLiteral("foot"), {QStringLiteral("-T"), QStringLiteral("Install"), QStringLiteral("sh"), QStringLiteral("-c"),
            QStringLiteral("sudo apt-get install -- \"$1\"; printf '\\nEnter closes this. '; read -r _"), QStringLiteral("sh"), QFileInfo(file).absoluteFilePath()});
}

void Shop::run(const QString &id, const QString &file)
{
    static const QRegularExpression shape(QStringLiteral("^[A-Za-z0-9_.-]+$"));
    if (!shape.match(id).hasMatch())
        return;
    QStringList args{QStringLiteral("run")};
    if (!file.isEmpty())
        args << QStringLiteral("--file-forwarding");
    args << id;
    if (!file.isEmpty())
        args << QStringLiteral("@@") << QFileInfo(file).absoluteFilePath() << QStringLiteral("@@");
    QProcess p;
    p.setProgram(QStringLiteral("flatpak"));
    p.setArguments(args);
    QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
    e.insert(QStringLiteral("XDG_CURRENT_DESKTOP"), QStringLiteral("Symbiote:GNOME"));    // see AppLauncher::start
    p.setProcessEnvironment(e);
    p.startDetached();
}

// ── one thing after another ───────────────────────────────────

QVariantMap Shop::jobs() const
{
    QVariantMap out;
    const auto put = [&out](const Job &j, bool waits) {
        out[j.id] = QVariantMap{{"what", j.what}, {"portion", j.portion}, {"waits", waits},
                                {"words", waits ? QStringLiteral("Waiting") : j.words}};
    };
    if (!m_now.id.isEmpty())
        put(m_now, false);
    for (const Job &j : m_queue)
        put(j, true);
    return out;
}

void Shop::add(const Job &job)
{
    static const QRegularExpression shape(QStringLiteral("^([A-Za-z0-9_.-]+|\\*)$"));
    if (!shape.match(job.id).hasMatch() || jobs().contains(job.id))
        return;
    m_queue.enqueue(job);
    emit jobsChanged();
    next();
}

void Shop::install(const QString &id) { if (m_at.contains(id)) add({id, QStringLiteral("install")}); }
void Shop::remove(const QString &id, bool withData) { add({id, QStringLiteral("remove"), withData}); }
void Shop::update(const QString &id) { add({id, QStringLiteral("update")}); }
void Shop::updateAll() { add({QStringLiteral("*"), QStringLiteral("update")}); }

void Shop::stop(const QString &id)
{
    for (int i = 0; i < m_queue.size(); ++i)
        if (m_queue[i].id == id) {
            m_queue.removeAt(i);
            emit jobsChanged();
            return;
        }
    if (m_now.id != id || !m_run)
        return;
    m_stopped = true;
    m_now.words = QStringLiteral("Stopping");
    emit jobsChanged();
    ::kill(pid_t(m_run->processId()), SIGTERM);
}

void Shop::stopAll()
{
    m_queue.clear();
    if (m_now.id.isEmpty())
        emit jobsChanged();
    else
        stop(m_now.id);
}

// Colours and movements of the cursor, which have digits of their own.
static QString unpainted(QString s)
{
    static const QRegularExpression paint(QStringLiteral("\\x1b\\[[0-9;?]*[A-Za-z]"));
    return s.remove(paint);
}

double Shop::portion(const QString &drawn, QString *speed)
{
    static const QRegularExpression part(QStringLiteral("(?:(\\d+)/(\\d+))?[^\\d%/\\r\\n]*?(\\d{1,3})%(?:\\s+([0-9.,]+\\s*[kMG]?B/s))?"), QRegularExpression::UseUnicodePropertiesOption);
    double out = -1;
    auto it = part.globalMatch(unpainted(drawn));
    while (it.hasNext()) {
        const auto m = it.next();
        const double p = qMin(100, m.captured(3).toInt()) / 100.0;
        const int of = m.captured(2).toInt();
        out = of > 0 ? qBound(0.0, (m.captured(1).toInt() - 1 + p) / of, 1.0) : p;
        if (speed)
            *speed = m.captured(4).simplified();    // with a space that does not break
    }
    return out;
}

void Shop::next()
{
    if (!m_now.id.isEmpty() || m_queue.isEmpty())
        return;
    m_now = m_queue.dequeue();
    m_stopped = false;
    m_last.clear();
    m_now.words = m_now.what == QLatin1String("remove") ? QStringLiteral("Removing") : QStringLiteral("Getting ready");
    emit jobsChanged();

    QString say = QStringLiteral("exec flatpak ");
    if (m_now.what == QLatin1String("install"))
        say += QStringLiteral("install --user -y --or-update ") + REMOTE + u' ' + m_items[m_at.value(m_now.id)].ref;
    else if (m_now.what == QLatin1String("remove"))
        say += QStringLiteral("uninstall --user -y ") + (m_now.data ? QStringLiteral("--delete-data ") : QString()) + m_now.id;
    else
        say += QStringLiteral("update --user -y") + (m_now.id == QLatin1String("*") ? QString() : u' ' + m_now.id);

    /* It only tells how far it is to a terminal, so it is given one. The ids and
       refs that go into this line were held against a pattern: letters, digits,
       dots, dashes and slashes. */
    m_run = new QProcess(this);
    QProcessEnvironment e = plain();
    e.insert(QStringLiteral("SHELL"), QStringLiteral("/bin/sh"));
    m_run->setProcessEnvironment(e);
    m_run->setProcessChannelMode(QProcess::MergedChannels);
    m_run->setStandardInputFile(QProcess::nullDevice());
    connect(m_run, &QProcess::readyRead, this, [this] {
        const QString drawn = QString::fromUtf8(m_run->readAll());
        m_last = (m_last + drawn).right(6000);
        QString speed;
        // With a little of what came before: it is cut anywhere.
        const double p = portion(m_last.right(drawn.size() + 120), &speed);
        if (p < 0 || m_stopped || m_now.what == QLatin1String("remove"))
            return;
        m_now.portion = qMax(m_now.portion, p);
        m_now.words = speed.isEmpty() || speed.startsWith(QLatin1String("0 ")) ? QStringLiteral("%1%").arg(qRound(m_now.portion * 100))
                                      : QStringLiteral("%1%, %2").arg(qRound(m_now.portion * 100)).arg(speed);
        emit jobsChanged();
    });
    connect(m_run, &QProcess::finished, this, [this](int code, QProcess::ExitStatus s) { ended(s == QProcess::NormalExit ? code : 1); });
    connect(m_run, &QProcess::errorOccurred, this, [this](QProcess::ProcessError why) { if (why == QProcess::FailedToStart) ended(127); });
    m_run->start(QStringLiteral("script"), {QStringLiteral("-qefc"), QStringLiteral("stty cols 120; ") + say, QStringLiteral("/dev/null")});
}

void Shop::ended(int code)
{
    m_last += QString::fromUtf8(m_run->readAll());
    m_run->disconnect(this);
    m_run->deleteLater();
    m_run = nullptr;
    const Job was = m_now;
    const QString name = was.id == QLatin1String("*") ? QString() : nameOf(was.id);
    m_now = {};
    emit jobsChanged();
    if (code == 0) {
        emit done(was.id, name, was.what);
    } else if (!m_stopped) {
        QString said;
        for (const QString &l : unpainted(m_last).split(QRegularExpression(QStringLiteral("[\\r\\n]")))) {
            if (l.trimmed().startsWith(QLatin1String("error:"), Qt::CaseInsensitive))
                said = l.trimmed();
        }
        emit failed(was.id, name, inWords(said));
    }
    // What the others shared and nobody uses any more.
    if (code == 0 && was.what != QLatin1String("install") && m_queue.isEmpty()) {
        flatpak({QStringLiteral("uninstall"), QStringLiteral("--user"), QStringLiteral("-y"), QStringLiteral("--noninteractive"), QStringLiteral("--unused")},
                [this](int, const QString &, const QString &) { next(); });
    }
    look();
    emit altered();
    if (!(code == 0 && was.what != QLatin1String("install") && m_queue.isEmpty()))
        next();
}

QString Shop::inWords(const QString &said)
{
    const auto has = [&](const char *s) { return said.contains(QLatin1String(s), Qt::CaseInsensitive); };
    if (has("resolve host") || has("could not connect") || has("couldn't connect") || has("failed to connect") || has("network is unreachable")
        || has("timed out") || has("timeout") || has("connection refused") || has("resolving"))
        return QStringLiteral("There is no way to Flathub. Is the network up?");
    if (has("no space left") || has("not enough disk space") || has("min-free-space") || has("not enough free space"))
        return QStringLiteral("There is not enough room on the disk");
    if (has("gpg") || has("signature"))
        return QStringLiteral("It is not signed the way it should be, and was not installed");
    if (has("already installed"))
        return QStringLiteral("It is installed already");
    if (has("is not installed") || has("no installed refs"))
        return QStringLiteral("It is not installed any more");
    if (has("no such ref") || has("nothing matches") || has("not found in remote"))
        return QStringLiteral("Flathub does not have it any more");
    if (has("permission denied") || has("read-only"))
        return QStringLiteral("Your own folder cannot be written to");
    QString line = said.section(u'\n', 0, 0).trimmed();
    line.remove(QRegularExpression(QStringLiteral("^error:\\s*"), QRegularExpression::CaseInsensitiveOption));
    return line.isEmpty() ? QStringLiteral("It stopped without saying why") : line;
}

QString Shop::meant(const QString &file)
{
    QString n = file.section(u'/', -1);
    n.remove(QRegularExpression(QStringLiteral("\\.(exe|msi|deb|rpm|dmg|appimage|flatpakref|msix|appx)$"), QRegularExpression::CaseInsensitiveOption));
    // "VSCodeUserSetup-x64-1.9" in words, before the ones that say nothing go.
    n.replace(QRegularExpression(QStringLiteral("([a-z])([A-Z])")), QStringLiteral("\\1 \\2"));
    n.replace(QRegularExpression(QStringLiteral("[_+.()\\[\\]-]|%20")), QStringLiteral(" "));
    static const QSet<QString> noise{
        "setup", "install", "installer", "installation", "user", "system", "x64", "x86", "amd64", "win", "win32", "win64", "windows", "arm64",
        "x86 64", "64bit", "32bit", "64", "32", "bit", "latest", "stable", "full", "offline", "online", "web", "release", "final", "current",
        "linux", "mac", "universal", "portable", "en", "us", "es", "the", "bin", "enterprise", "standalone", "downloader", "copy"};
    QStringList out;
    for (const QString &w : n.split(u' ', Qt::SkipEmptyParts)) {
        if (noise.contains(w.toLower()) || QRegularExpression(QStringLiteral("^v?\\d+[a-z]?\\d*$")).match(w.toLower()).hasMatch())
            continue;
        out << w;
    }
    static const QMap<QString, QString> nicks{{"vscode", "visual studio code"}, {"vs code", "visual studio code"}, {"code", "visual studio code"}, {"chrome", "google chrome"}, {"edge", "microsoft edge"}};
    const QString said = out.mid(0, 3).join(u' ');
    return nicks.value(said.toLower(), said);
}
