#include "Desk.h"

#include "../Starter.h"
#include "FileJob.h"
#include "Folder.h"

#include <QClipboard>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMimeData>
#include <QMimeDatabase>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QUrl>

#include <grp.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static const QString GNOME = QStringLiteral("x-special/gnome-copied-files");
static const QString KDE_CUT = QStringLiteral("application/x-kde-cutselection");

Desk::Desk(QObject *parent) : QObject(parent)
{
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &Desk::clipboardChanged);
    connect(&m_poll, &QTimer::timeout, this, &Desk::lookForDrives);
}

Desk::~Desk()
{
    stopWork();
    m_pool.waitForDone();
}

QString Desk::home() const { return QDir::homePath(); }

QVariantList Desk::places() const
{
    QVariantList out;
    const auto add = [&](const QString &t, const QString &p, const char *g) {
        out.append(QVariantMap{{"t", t}, {"path", p}, {"glyph", QString::fromLatin1(g)}});
    };
    add(QStringLiteral("Home"), home(), "home");
    for (const auto &[where, name, glyph] :
         std::initializer_list<std::tuple<QStandardPaths::StandardLocation, const char *, const char *>>{
             {QStandardPaths::DocumentsLocation, "Documents", "doc"},
             {QStandardPaths::DownloadLocation, "Downloads", "download"},
             {QStandardPaths::PicturesLocation, "Pictures", "picture"},
             {QStandardPaths::MusicLocation, "Music", "music"},
             {QStandardPaths::MoviesLocation, "Videos", "film"}}) {
        const QString p = QStandardPaths::writableLocation(where);
        if (!p.isEmpty() && QDir::cleanPath(p) != home() && QFileInfo(p).isDir())
            add(QString::fromLatin1(name), p, glyph);
    }
    add(QStringLiteral("Trash"), QStringLiteral("trash:"), "trash");
    return out;
}

// ── running things ─────────────────────────────────────────────

void Desk::run(const QString &program, const QStringList &args,
               const std::function<void(int, const QByteArray &, const QByteArray &)> &then)
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [p, then](int code, QProcess::ExitStatus how) {
        then(how == QProcess::NormalExit ? code : -1, p->readAllStandardOutput(), p->readAllStandardError());
        p->deleteLater();
    });
    connect(p, &QProcess::errorOccurred, this, [p, then, program](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        then(-1, {}, program.toLocal8Bit() + " is not installed");
        p->deleteLater();
    });
    p->setStandardInputFile(QProcess::nullDevice());
    p->start(program, args);
}

void Desk::start(const QString &program, const QStringList &args, const QString &in)
{
    if (QStandardPaths::findExecutable(program).isEmpty()) {
        emit trouble(program + QStringLiteral(" is not installed"));
        return;
    }
    // On its own: it goes on when this window is closed, and says nothing to it.
    QProcess p;
    p.setProgram(program);
    p.setArguments(args);
    p.setWorkingDirectory(in.isEmpty() ? home() : in);
    p.setStandardInputFile(QProcess::nullDevice());
    p.setStandardOutputFile(QProcess::nullDevice());
    p.setStandardErrorFile(QProcess::nullDevice());
    if (!p.startDetached())
        emit trouble(program + QStringLiteral(" did not start: ") + p.errorString());
}

// ── drives ─────────────────────────────────────────────────────

void Desk::watchDrives()
{
    lookForDrives();
    m_poll.start(2000);
}

/* The disk of a Mac is opened by a program of ours, which puts each of its
   volumes in a folder there. See symbiote-mac. */
static QString macFolder(const QString &device)
{
    const QString base = qEnvironmentVariable("XDG_RUNTIME_DIR") + QStringLiteral("/symbiote-mac/") + QFileInfo(device).fileName();
    const QStringList in = QDir(base).entryList(QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot);
    return in.isEmpty() ? QString() : in.size() == 1 ? base + QLatin1Char('/') + in.first() : base;
}

bool Desk::isMac(const QString &device) const
{
    return std::any_of(m_drives.cbegin(), m_drives.cend(), [&](const QVariant &v) {
        const QVariantMap d = v.toMap();
        return d.value(QStringLiteral("device")) == device && d.value(QStringLiteral("fs")) == QLatin1String("apfs");
    });
}

void Desk::openMac(const QString &device, const QString &secret)
{
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p, device](int code, QProcess::ExitStatus how) {
        p->deleteLater();
        const QString at = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        if (how == QProcess::NormalExit && (code == 3 || code == 4)) {
            emit locked(device, code == 4 ? QStringLiteral("That is not its password.") : QString());
            return;
        }
        if (code != 0 || at.isEmpty()) {
            emit trouble(QStringLiteral("Could not open the drive. ") + QString::fromUtf8(p->readAllStandardError()).trimmed().section(QLatin1Char('\n'), 0, 0));
            emit notMounted(device);
            return;
        }
        emit mounted(at);
        lookForDrives();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p, device](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        emit trouble(QStringLiteral("Could not open the drive. What reads the disks of a Mac is not installed"));
        emit notMounted(device);
    });
    p->start(QStringLiteral("symbiote-mac"), QStringList{QStringLiteral("open"), device} + (secret.isEmpty() ? QStringList() : QStringList{QStringLiteral("secret")}));
    // Not among its arguments, where whoever looks at what is running could read it.
    if (!secret.isEmpty()) p->write(secret.toUtf8() + '\n');
    p->closeWriteChannel();
}

/* Two cheap looks at what the kernel says, and lsblk only when it says
   something else than last time. */
void Desk::lookForDrives()
{
    QByteArray now = QDir(QStringLiteral("/sys/class/block")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot)
                         .join(QLatin1Char(' ')).toUtf8();
    QFile m(QStringLiteral("/proc/self/mounts"));
    if (m.open(QIODevice::ReadOnly))
        now += m.readAll();
    if (now == m_seen)
        return;
    m_seen = now;
    // Without NAME among them lsblk forgets what is inside what.
    run(QStringLiteral("lsblk"),
        {QStringLiteral("-J"), QStringLiteral("-b"), QStringLiteral("-o"),
         QStringLiteral("NAME,PATH,LABEL,SIZE,FSTYPE,MOUNTPOINTS,RM,HOTPLUG,TYPE,MODEL")},
        [this](int code, const QByteArray &out, const QByteArray &) {
            if (code != 0)
                return;
            QVariantList list;
            list.append(QVariantMap{{"t", "Computer"}, {"path", "/"}, {"glyph", "drive"}, {"device", ""},
                                    {"removable", false}, {"note", ""}});
            const std::function<void(const QJsonArray &, bool, const QString &)> walk =
                [&](const QJsonArray &in, bool plugged, const QString &model) {
                    for (const QJsonValue &v : in) {
                        const QJsonObject o = v.toObject();
                        const bool out_ = plugged || o["hotplug"].toBool() || o["rm"].toBool();
                        const QString name = o["model"].toString(model).trimmed();
                        const QJsonArray inside = o["children"].toArray();
                        walk(inside, out_, name);
                        const QString fs = o["fstype"].toString(), type = o["type"].toString();
                        // Open already: what it holds is in the list, not the box.
                        if ((fs == "crypto_LUKS" || fs == "BitLocker") && !inside.isEmpty())
                            continue;
                        if (fs.isEmpty() || fs == "swap" || fs == "squashfs" || fs == "LVM2_member"
                            || fs == "linux_raid_member")
                            continue;
                        QString at;
                        bool ours = false;
                        for (const QJsonValue &p : o["mountpoints"].toArray()) {
                            const QString mp = p.toString();
                            // The system's own are all under Computer.
                            ours = ours || mp == "/" || mp.startsWith("/boot") || mp.startsWith("/usr/lib/live")
                                   || mp.startsWith("/run/live") || mp == "[SWAP]";
                            if (at.isEmpty() && mp.startsWith('/'))
                                at = mp;
                        }
                        if (fs == "apfs")
                            at = macFolder(o["path"].toString());
                        // A disc image somebody opened is in the list for as long as it is open.
                        if (ours || (type == "loop" && !at.startsWith("/media/") && !at.startsWith("/run/media/")))
                            continue;
                        const qint64 bytes = qint64(o["size"].toDouble());
                        const QString label = o["label"].toString();
                        list.append(QVariantMap{
                            {"t", !label.isEmpty() ? label : size(bytes) + (out_ ? " drive" : " disk")},
                            {"path", at}, {"device", o["path"].toString()}, {"removable", out_},
                            {"locked", fs == "crypto_LUKS" || fs == "BitLocker"},
                            {"glyph", out_ ? "usb" : "drive"}, {"fs", fs}, {"bytes", bytes},
                            {"note", QStringLiteral("%1 %2 %3").arg(name, size(bytes), fs).trimmed()}});
                    }
                };
            walk(QJsonDocument::fromJson(out)["blockdevices"].toArray(), false, {});
            if (list != m_drives) {
                m_drives = list;
                emit drivesChanged();
            }
        });
}

/** udisksctl says "Error mounting /dev/x: GDBus.Error:org...: the reason". */
static QString reason(const QByteArray &err, const QString &otherwise)
{
    QString s = QString::fromLocal8Bit(err).trimmed();
    if (s.contains(QLatin1String("NotAuthorized")))
        return QStringLiteral("You are not allowed to");
    if (s.contains(QLatin1String("DeviceBusy")) || s.contains(QLatin1String("busy")))
        return QStringLiteral("Something is still using it. Close what has files open on it and try again");
    s = s.section(QLatin1String(": "), -1).section(QLatin1Char('\n'), 0, 0);
    return s.isEmpty() ? otherwise : s;
}

void Desk::unmount(const QString &device)
{
    if (isMac(device)) {
        run(QStringLiteral("symbiote-mac"), {QStringLiteral("close"), device}, [this](int, const QByteArray &, const QByteArray &) { lookForDrives(); });
        return;
    }
    run(QStringLiteral("udisksctl"), {QStringLiteral("unmount"), QStringLiteral("-b"), device, QStringLiteral("--no-user-interaction")},
        [this](int, const QByteArray &, const QByteArray &) { lookForDrives(); });
}

void Desk::letGo(const QString &device)
{
    if (isMac(device)) {
        start(QStringLiteral("symbiote-mac"), {QStringLiteral("close"), device}, QStringLiteral("/"));
        return;
    }
    start(QStringLiteral("udisksctl"), {QStringLiteral("unmount"), QStringLiteral("-b"), device, QStringLiteral("--no-user-interaction")}, QStringLiteral("/"));
}

void Desk::mount(const QString &device, bool look)
{
    if (isMac(device)) {
        openMac(device, {});
        return;
    }
    QStringList args{QStringLiteral("mount"), QStringLiteral("-b"), device, QStringLiteral("--no-user-interaction")};
    if (look)
        args << QStringLiteral("-o") << QStringLiteral("ro");
    run(QStringLiteral("udisksctl"), args,
        [this, device](int code, const QByteArray &out, const QByteArray &err) {
            if (code != 0) {
                emit trouble(QStringLiteral("Could not open the drive. ") + reason(err, {}));
                emit notMounted(device);
                return;
            }
            QString at = QString::fromUtf8(out).section(QLatin1String(" at "), 1).trimmed();
            if (at.endsWith(QLatin1Char('.')) && !QFileInfo::exists(at))
                at.chop(1);
            emit mounted(at);
            lookForDrives();
        });
}

/** /dev/mapper/anything is a link to what the kernel calls dm-3. */
static QString kernelName(const QString &device)
{
    const QString real = QFileInfo(device).canonicalFilePath();
    return QFileInfo(real.isEmpty() ? device : real).fileName();
}

/* Asked over the bus and not with udisksctl, which reads the passphrase from a
 * terminal or a file: this way it is never written down anywhere. */
void Desk::unlock(const QString &device, const QString &passphrase, bool look)
{
    if (isMac(device)) {
        openMac(device, passphrase);
        return;
    }
    const QString service = QStringLiteral("org.freedesktop.UDisks2");
    QDBusMessage m = QDBusMessage::createMethodCall(
        service, QStringLiteral("/org/freedesktop/UDisks2/block_devices/") + kernelName(device),
        service + QStringLiteral(".Encrypted"), QStringLiteral("Unlock"));
    m << passphrase << (look ? QVariantMap{{QStringLiteral("read-only"), true}} : QVariantMap{});
    // Working the key out takes seconds on purpose, and more on a slow machine.
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 120000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, device, look, w] {
        w->deleteLater();
        const QDBusPendingReply<QDBusObjectPath> r = *w;
        if (r.isError()) {
            const QString s = r.error().message();
            const bool wrong = s.contains(QLatin1String("passphrase"), Qt::CaseInsensitive)
                               || s.contains(QLatin1String("Operation not permitted"));
            emit locked(device, wrong ? QStringLiteral("That is not its password.") : reason(s.toUtf8(), QStringLiteral("It could not be opened.")));
            return;
        }
        // The kernel's name for what appeared: .../block_devices/dm_2d3 is dm-3.
        QString name = r.value().path().section(QLatin1Char('/'), -1);
        static const QRegularExpression coded(QStringLiteral("_([0-9a-f]{2})"));
        for (QRegularExpressionMatch c = coded.match(name); c.hasMatch(); c = coded.match(name, c.capturedStart() + 1))
            name.replace(c.capturedStart(), 3, QChar(c.captured(1).toInt(nullptr, 16)));
        lookForDrives();
        mount(QStringLiteral("/dev/") + name, look);
    });
}

void Desk::eject(const QString &device)
{
    if (isMac(device)) {
        run(QStringLiteral("symbiote-mac"), {QStringLiteral("close"), device}, [this, device](int code, const QByteArray &, const QByteArray &err) {
            if (code != 0) {
                emit trouble(QStringLiteral("Not ejected. ") + reason(err, {}));
                return;
            }
            lookForDrives();
            powerOff(device);
        });
        return;
    }
    // Out of an encrypted one: it is locked again, and the drive is what is under it.
    const QString under = QDir(QStringLiteral("/sys/class/block/") + kernelName(device)
                               + QStringLiteral("/slaves")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot).value(0);
    run(QStringLiteral("udisksctl"), {QStringLiteral("unmount"), QStringLiteral("-b"), device,
                                      QStringLiteral("--no-user-interaction")},
        [this, device, under](int code, const QByteArray &, const QByteArray &err) {
            if (code != 0) {
                emit trouble(QStringLiteral("Not ejected. ") + reason(err, {}));
                return;
            }
            lookForDrives();
            if (!under.isEmpty()) {
                run(QStringLiteral("udisksctl"), {QStringLiteral("lock"), QStringLiteral("-b"), QStringLiteral("/dev/") + under,
                                                  QStringLiteral("--no-user-interaction")},
                    [this, under](int shut, const QByteArray &, const QByteArray &e) {
                        if (shut != 0)
                            emit trouble(QStringLiteral("It is closed, but not locked. ") + reason(e, {}));
                        else
                            powerOff(QStringLiteral("/dev/") + under);
                    });
                return;
            }
            powerOff(device);
        });
}

void Desk::powerOff(const QString &device)
{
    // A disc image: what it was opened through goes, and the file stays.
    if (device.startsWith(QLatin1String("/dev/loop"))) {
        run(QStringLiteral("udisksctl"), {QStringLiteral("loop-delete"), QStringLiteral("-b"), device, QStringLiteral("--no-user-interaction")},
            [this](int, const QByteArray &, const QByteArray &) {
                emit said(QStringLiteral("The disc image is closed"));
                lookForDrives();
            });
        return;
    }
    /* Powering a stick off needs every part of it unmounted. If another is still
       in use that fails, and this part is safe all the same. */
    run(QStringLiteral("udisksctl"), {QStringLiteral("power-off"), QStringLiteral("-b"), device,
                                      QStringLiteral("--no-user-interaction")},
        [this](int off, const QByteArray &, const QByteArray &) {
            emit said(off == 0 ? QStringLiteral("You can unplug it now")
                               : QStringLiteral("Everything on it is written and it is closed"));
            lookForDrives();
        });
}

// ── the clipboard ──────────────────────────────────────────────

static QList<QUrl> urlsOf(const QStringList &paths)
{
    QList<QUrl> out;
    for (const QString &p : paths)
        out.append(QUrl::fromLocalFile(p));
    return out;
}

void Desk::putFiles(const QStringList &paths, bool cut)
{
    auto *d = new QMimeData;
    const QList<QUrl> urls = urlsOf(paths);
    d->setUrls(urls);
    d->setText(paths.join(QLatin1Char('\n')));
    // What the other file managers look for, to know cut from copied.
    QByteArray gnome = cut ? "cut" : "copy";
    for (const QUrl &u : urls)
        gnome += '\n' + u.toEncoded();
    d->setData(GNOME, gnome);
    d->setData(KDE_CUT, cut ? "1" : "0");
    QGuiApplication::clipboard()->setMimeData(d);
}

void Desk::putText(const QString &text) { QGuiApplication::clipboard()->setText(text); }
void Desk::clearClip() { QGuiApplication::clipboard()->clear(); }

bool Desk::canPaste() const
{
    const QMimeData *d = QGuiApplication::clipboard()->mimeData();
    return d && (d->hasUrls() || d->hasFormat(GNOME));
}

QVariantMap Desk::clipFiles() const
{
    const QMimeData *d = QGuiApplication::clipboard()->mimeData();
    if (!d)
        return {};
    QStringList paths;
    bool cut = d->data(KDE_CUT).startsWith('1');
    if (d->hasFormat(GNOME)) {
        const QList<QByteArray> lines = d->data(GNOME).split('\n');
        cut = lines.value(0).trimmed() == "cut";
        for (qsizetype i = 1; i < lines.size(); ++i) {
            const QUrl u = QUrl::fromEncoded(lines[i].trimmed());
            if (u.isLocalFile())
                paths.append(u.toLocalFile());
        }
    }
    if (paths.isEmpty())
        paths = toPaths(d->urls());
    return {{"paths", paths}, {"cut", cut}};
}

QStringList Desk::cut() const
{
    const QVariantMap c = clipFiles();
    return c.value("cut").toBool() ? c.value("paths").toStringList() : QStringList();
}

QStringList Desk::toPaths(const QList<QUrl> &urls) const
{
    QStringList out;
    for (const QUrl &u : urls)
        if (u.isLocalFile())
            out.append(QDir::cleanPath(u.toLocalFile()));
    return out;
}

// ── opening ────────────────────────────────────────────────────

bool Desk::program(const QString &mime)
{
    return mime.contains(QLatin1String("executable")) || mime.contains(QLatin1String("sharedlib"))
        || mime == QLatin1String("application/x-desktop") || mime.contains(QLatin1String("java-archive")) || mime.contains(QLatin1String("dosexec"))
        || mime.contains(QLatin1String("msdownload")) || mime.contains(QLatin1String("appimage"));
}

QString Desk::bundle(const QString &path)
{
    static const QHash<QString, QString> apps{{QStringLiteral("pages"), QStringLiteral("writer")}, {QStringLiteral("numbers"), QStringLiteral("sheet")}, {QStringLiteral("key"), QStringLiteral("slides")}};
    const QFileInfo f(path);
    const QString app = apps.value(f.suffix().toLower());
    if (app.isEmpty() || !f.isDir()) return {};
    for (const char *part : {"/Index.zip", "/index.xml", "/index.xml.gz", "/index.apxl", "/index.apxl.gz"})
        if (QFileInfo::exists(path + QLatin1String(part))) return app;
    return {};
}

void Desk::open(const QString &path)
{
    const QFileInfo f(path);
    if (!f.exists()) {
        emit trouble(f.isSymLink() ? QStringLiteral("This is a link to something that is not there")
                                   : QStringLiteral("It is not there any more"));
        return;
    }
    if (!f.isReadable()) {
        emit trouble(QStringLiteral("You are not allowed to open this"));
        return;
    }
    if (!f.isFile() && !f.isDir()) {
        emit trouble(QStringLiteral("This is a device, not a document"));
        return;
    }
    if (Starter::held()) {
        if (!Starter::ask("Open", {path})) emit trouble(QStringLiteral("The desktop did not open it. Open it from Files"));
        return;
    }
    // An installer, of another system or of this one: the Store knows what to say.
    static const QStringList installers = {"exe", "msi", "deb", "rpm", "dmg", "flatpakref"};
    if (f.isFile() && installers.contains(f.suffix().toLower()))
        return app(QStringLiteral("store"), {path});
    if (const QString own = bundle(path); !own.isEmpty())
        return app(own, {path});
    QString mime = QMimeDatabase().mimeTypeForFile(f).name();
    // A .key is a presentation, and far more often what a server keeps secret.
    if (f.isFile() && mime == QLatin1String("application/vnd.apple.keynote"))
        if (QFile k(path); k.open(QIODevice::ReadOnly) && !k.read(2).startsWith("PK")) {
            k.seek(0);
            mime = QMimeDatabase().mimeTypeForData(k.read(4096)).name();
            if (mime.startsWith(QLatin1String("text/")) || mime.contains(QLatin1String("pem")) || mime.contains(QLatin1String("pgp")))
                return app(QStringLiteral("editor"), {path});
        }
    // A disc in a file is opened like a disc.
    if (f.isFile() && (mime.contains(QLatin1String("cd-image")) || mime.contains(QLatin1String("iso9660")) || mime == QLatin1String("application/x-raw-disk-image")))
        return openDisc(path);
    /* Double-clicking does not run anything. A download that is a program looks
       like any other file, and one press should not be all it takes. */
    if (program(mime)) {
        emit trouble(QStringLiteral("This is a program, and is not run from here. Open a terminal to run it"));
        return;
    }
    run(QStringLiteral("gio"), {QStringLiteral("open"), path},
        [this, path, mime](int code, const QByteArray &, const QByteArray &err) {
            if (code == 0)
                return;
            if (mime.startsWith(QLatin1String("text/")) || QFileInfo(path).size() == 0)
                return app(QStringLiteral("editor"), {path});
            if (err.contains("not installed"))
                emit trouble(QString::fromLocal8Bit(err));
            else if (mime == QLatin1String("application/octet-stream"))
                emit trouble(QStringLiteral("Nobody knows what kind of file this is. Try Open with"));
            else
                app(QStringLiteral("store"), {path});   // which knows what does
        });
}

void Desk::openDisc(const QString &path)
{
    // "Mapped file /x.iso as /dev/loop0." and "Mounted /dev/loop0 at /media/me/NAME"
    run(QStringLiteral("sh"), {QStringLiteral("-c"), QStringLiteral(
            "set -e; export LC_ALL=C.UTF-8; d=$(udisksctl loop-setup --no-user-interaction -r -f \"$1\" | sed -n 's/.* as \\(\\/dev\\/loop[0-9]*\\).*/\\1/p'); [ -n \"$d\" ]; udevadm settle -t 3 || true; "
            "for p in \"$d\" \"$d\"p*; do [ -b \"$p\" ] || continue; at=$(udisksctl mount --no-user-interaction -b \"$p\" 2>/dev/null | sed 's/^Mounted .* at //;s/\\.$//') && [ -n \"$at\" ] && { echo \"$at\"; exit 0; }; done; "
            "udisksctl loop-delete --no-user-interaction -b \"$d\" >/dev/null 2>&1; exit 1"), QStringLiteral("-"), path},
        [this, path](int code, const QByteArray &out, const QByteArray &) {
            const QString at = QString::fromUtf8(out).section(QLatin1Char('\n'), 0, 0);
            if (code == 0 && QFileInfo(at).isDir())
                return app(QStringLiteral("files"), {at});
            // Not one that can be looked into that way: then as an archive.
            app(QStringLiteral("archive"), {path});
        });
}

void Desk::askHandlers(const QString &path)
{
    const QString mime = QMimeDatabase().mimeTypeForFile(path).name();
    run(QStringLiteral("gio"), {QStringLiteral("mime"), mime},
        [this, path, mime](int, const QByteArray &out, const QByteArray &) {
            QStringList ids;
            for (const QString &line : QString::fromUtf8(out).split(QLatin1Char('\n'))) {
                const QString id = line.section(QLatin1Char(':'), -1).trimmed();
                if (id.endsWith(QLatin1String(".desktop")) && !ids.contains(id))
                    ids.append(id);
            }
            // Anything at all can be looked at in these two.
            for (const char *id : {"symbiote.editor.desktop", "org.wireshark.Wireshark.desktop"})
                if (!ids.contains(QLatin1String(id))
                    && (mime.contains(QLatin1String("pcap")) || QByteArray(id).startsWith("symbiote")))
                    ids.append(QLatin1String(id));
            QVariantList apps;
            for (const QString &id : std::as_const(ids)) {
                const QString file = QStandardPaths::locate(QStandardPaths::ApplicationsLocation, id);
                QFile f(file);
                if (file.isEmpty() || !f.open(QIODevice::ReadOnly))
                    continue;
                QString name = id;
                for (const QByteArray &l : f.read(65536).split('\n'))
                    if (l.startsWith("Name=")) {
                        name = QString::fromUtf8(l.mid(5)).trimmed();
                        break;
                    }
                apps.append(QVariantMap{{"name", name}, {"file", file}});
            }
            emit handlers(path, apps);
        });
}

void Desk::openWith(const QString &file, const QStringList &paths)
{
    if (Starter::held()) {
        if (!Starter::ask("With", {file, paths})) emit trouble(QStringLiteral("That is not opened from here. Open it from Files"));
        return;
    }
    start(QStringLiteral("gio"), QStringList{QStringLiteral("launch"), file} + paths);
}

void Desk::app(const QString &name, const QStringList &args)
{
    if (Starter::held()) {
        if (!Starter::ask("App", {name, args})) emit trouble(QStringLiteral("The desktop did not open it"));
        return;
    }
    start(QStringLiteral("symbiote-app"), QStringList{name} + args);
}
void Desk::terminal(const QString &folder) { start(QStringLiteral("foot"), {}, folder); }
void Desk::sendWithDrop(const QStringList &p)
{
    if (!Starter::held()) return start(QStringLiteral("symbiote-drop"), p);
    if (!Starter::ask("Send", {p})) emit trouble(QStringLiteral("The desktop did not open it"));
}
void Desk::archive(const QStringList &p) { app(QStringLiteral("archive"), QStringList{QStringLiteral("--add")} + p); }
void Desk::extract(const QStringList &p) { app(QStringLiteral("archive"), QStringList{QStringLiteral("--extract-here")} + p); }

// ── about files ────────────────────────────────────────────────

bool Desk::isFolder(const QString &p) const { return QFileInfo(p).isDir(); }
bool Desk::exists(const QString &p) const { return FileJob::there(p); }
bool Desk::writable(const QString &p) const { return ::access(QFile::encodeName(p).constData(), W_OK) == 0; }
QString Desk::parentOf(const QString &p) const { return p == QLatin1String("/") ? p : QFileInfo(p).path(); }
QString Desk::nameOf(const QString &p) const { return p.section(QLatin1Char('/'), -1); }
QString Desk::toUrl(const QString &p) const { return QString::fromLatin1(QUrl::fromLocalFile(p).toEncoded()); }

bool Desk::sameDrive(const QString &a, const QString &b) const
{
    // The folder a file is in is asked, not the file: in a session started from a
    // stick files say they are on another disk than the folder they are in.
    struct stat x, y;
    if (FileJob::away(a) != FileJob::away(b))
        return false;
    const QFileInfo f(a);
    const QString at = f.isDir() && !f.isSymLink() ? a : f.path();
    return ::lstat(QFile::encodeName(at).constData(), &x) == 0
           && ::stat(QFile::encodeName(b).constData(), &y) == 0 && x.st_dev == y.st_dev;
}

QString Desk::toPath(const QString &typed) const
{
    QString p = typed.trimmed();
    if (p.startsWith(QLatin1String("trash:")))
        return QStringLiteral("trash:");
    if (p.startsWith(QLatin1String("file:")))
        p = QUrl(p).toLocalFile();
    if (p == QLatin1String("~") || p.startsWith(QLatin1String("~/")))
        p = home() + p.mid(1);
    return p.isEmpty() ? p : QDir::cleanPath(QDir(home()).absoluteFilePath(p));
}

bool Desk::away(const QString &path) const { return !FileJob::away(path).isEmpty(); }

qint64 Desk::freeSpace(const QString &path) const
{
    if (away(path)) {
        // Each says its own, and a server may say nothing at all.
        struct statvfs s;
        return ::statvfs(QFile::encodeName(path).constData(), &s) == 0 && s.f_blocks && s.f_bavail <= s.f_blocks ? qint64(s.f_bavail) * qint64(s.f_frsize) : -1;
    }
    return QStorageInfo(path == QLatin1String("trash:") ? home() : path).bytesAvailable();
}

QVariantList Desk::facts(const QString &path) const
{
    QVariantList out;
    const auto add = [&](const char *t, const QString &v) {
        if (!v.isEmpty())
            out.append(QVariantMap{{"t", QString::fromLatin1(t)}, {"v", v}});
    };
    const QFileInfo f(path);
    struct stat st;
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0)
        return out;
    const bool link = S_ISLNK(st.st_mode);
    add("Kind", f.isDir() ? QStringLiteral("Folder") : f.exists() ? QMimeDatabase().mimeTypeForFile(f).comment()
                                                                  : QStringLiteral("Link to nothing"));
    if (f.isFile())
        add("Type", QMimeDatabase().mimeTypeForFile(f).name());
    add("In", parentOf(path));
    if (link)
        add("Points to", QFile::symLinkTarget(path));
    add("Changed", QLocale::c().toString(f.lastModified(), QStringLiteral("d MMM yyyy, HH:mm:ss")));
    if (f.birthTime().isValid())
        add("Made", QLocale::c().toString(f.birthTime(), QStringLiteral("d MMM yyyy, HH:mm:ss")));
    const mode_t m = st.st_mode;
    QString rwx;
    for (int i = 8; i >= 0; --i)
        rwx += m >> i & 1 ? QLatin1Char("xwr"[i % 3]) : QLatin1Char('-');
    QString extra;
    if (m & S_ISUID) extra += QStringLiteral(", runs as its owner");
    if (m & S_ISGID) extra += QStringLiteral(", runs as its group");
    if (m & S_ISVTX) extra += QStringLiteral(", sticky");
    // Of the link itself, which QFileInfo does not say when it leads nowhere.
    const passwd *who = ::getpwuid(st.st_uid);
    const ::group *all = ::getgrgid(st.st_gid);
    const QString owner = who ? QString::fromLocal8Bit(who->pw_name) : QString::number(st.st_uid);
    const QString group = all ? QString::fromLocal8Bit(all->gr_name) : QString::number(st.st_gid);
    add("Owner", owner + QStringLiteral(" : ") + group);
    add("Rights", QStringLiteral("%1  %2%3").arg(rwx, QString::number(m & 07777, 8), extra));
    return out;
}

void Desk::stopWork()
{
    if (m_stop)
        *m_stop = true;
}

void Desk::weigh(const QStringList &paths)
{
    stopWork();
    auto stop = m_stop = std::make_shared<std::atomic<bool>>(false);
    m_pool.start([this, stop, paths] {
        qint64 bytes = 0;
        int items = 0;
        QElapsedTimer told;
        told.start();
        const auto tell = [&](bool finished) {
            QMetaObject::invokeMethod(this, [this, stop, bytes, items, finished] {
                if (stop == m_stop)
                    emit weighed(bytes, items, finished);
            }, Qt::QueuedConnection);
        };
        for (const QString &p : paths) {
            struct stat st;
            if (::lstat(QFile::encodeName(p).constData(), &st) != 0)
                continue;
            if (S_ISREG(st.st_mode))
                bytes += st.st_size;
            if (!S_ISDIR(st.st_mode))
                continue;
            QDirIterator it(p, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                            QDirIterator::Subdirectories);
            while (it.hasNext() && !*stop) {
                it.next();
                if (::lstat(QFile::encodeName(it.filePath()).constData(), &st) != 0)
                    continue;
                ++items;
                if (S_ISREG(st.st_mode))
                    bytes += st.st_size;
                if (told.elapsed() > 200) {
                    told.restart();
                    tell(false);
                }
            }
        }
        tell(true);
    });
}

void Desk::hash(const QString &path)
{
    stopWork();
    auto stop = m_stop = std::make_shared<std::atomic<bool>>(false);
    m_pool.start([this, stop, path] {
        QCryptographicHash h(QCryptographicHash::Sha256);
        QFile f(path);
        bool ok = QFileInfo(path).isFile() && f.open(QIODevice::ReadOnly);
        QByteArray part(1 << 20, '\0');
        while (ok && !*stop) {
            const qint64 n = f.read(part.data(), part.size());
            if (n < 0)
                ok = false;
            if (n <= 0)
                break;
            h.addData(QByteArray::fromRawData(part.constData(), n));
        }
        if (*stop)
            return;
        const QString sum = ok ? QString::fromLatin1(h.result().toHex()) : QStringLiteral("Could not be read");
        QMetaObject::invokeMethod(this, [this, path, sum] { emit hashed(path, sum); }, Qt::QueuedConnection);
    });
}

QString Desk::peek(const QString &path) const
{
    QFile f(path);
    if (!QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray b = f.read(6000);
    if (b.contains('\0'))
        return {};
    const QString t = QString::fromUtf8(b);
    // The last letter may have been cut in two; more than that is not text.
    return t.count(QChar::ReplacementCharacter) > 1 ? QString() : t;
}

static QString notes()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation) + QStringLiteral("/apps.conf");
}
void Desk::remember(const QString &key, const QVariant &v) { QSettings(notes(), QSettings::IniFormat).setValue(key, v); }
QVariant Desk::recall(const QString &key, const QVariant &otherwise) const
{
    QVariant v = QSettings(notes(), QSettings::IniFormat).value(key, otherwise);
    return v.metaType() != otherwise.metaType() && !v.convert(otherwise.metaType()) ? otherwise : v;
}

QString Desk::size(qint64 b) const
{
    if (b < 1000)
        return QStringLiteral("%1 B").arg(b);
    static const char *const unit[] = {"kB", "MB", "GB", "TB", "PB"};
    double v = double(b);
    int u = -1;
    while (v >= 999.5 && u < 4) {
        v /= 1000;
        ++u;
    }
    return QStringLiteral("%1 %2").arg(QString::number(v, 'f', v < 9.95 ? 1 : 0), QString::fromLatin1(unit[u]));
}

QString Desk::when(qint64 ms) const
{
    if (ms <= 0)
        return {};
    const QDateTime t = QDateTime::fromMSecsSinceEpoch(ms), now = QDateTime::currentDateTime();
    const qint64 days = t.date().daysTo(now.date());
    const QString clock = t.toString(QStringLiteral("HH:mm"));
    if (days == 0)
        return QStringLiteral("Today ") + clock;
    if (days == 1)
        return QStringLiteral("Yesterday ") + clock;
    return QLocale::c().toString(t, t.date().year() == now.date().year() ? QStringLiteral("d MMM HH:mm")
                                                                         : QStringLiteral("d MMM yyyy"));
}
