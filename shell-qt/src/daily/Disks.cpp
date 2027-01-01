#include "Disks.h"

#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QProcess>
#include <QStorageInfo>
#include <QThread>
#include <QTimer>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

#define s(x) QStringLiteral(x)

static const QString U = s("org.freedesktop.UDisks2");
using Raw = QMap<QDBusObjectPath, QMap<QString, QVariantMap>>;
Q_DECLARE_METATYPE(Raw)

static QString size(qint64 b) { return QLocale(QLocale::English).formattedDataSize(b, b < 10000000000 && b >= 1000000000 ? 1 : 0, QLocale::DataSizeSIFormat); }

/** Paths and names come as bytes with a nought at the end. */
static QString text(QByteArray b) { while (b.endsWith('\0')) b.chop(1); return QFile::decodeName(b); }

static QVariant plain(const QVariant &v)
{
    if (v.metaType() == QMetaType::fromType<QDBusObjectPath>()) return v.value<QDBusObjectPath>().path();
    if (v.metaType() == QMetaType::fromType<QByteArray>()) return text(v.toByteArray());
    if (v.metaType() == QMetaType::fromType<QDBusArgument>()) {
        const auto a = v.value<QDBusArgument>();
        if (a.currentSignature() == QLatin1String("aay")) { QStringList out; for (const QByteArray &b : qdbus_cast<QByteArrayList>(a)) out << text(b); return out; }
        if (a.currentSignature() == QLatin1String("ao")) { QStringList out; for (const QDBusObjectPath &p : qdbus_cast<QList<QDBusObjectPath>>(a)) out << p.path(); return out; }
        return {};
    }
    return v;
}

Disks::Disks(QObject *parent) : QObject(parent)
{
    qDBusRegisterMetaType<QMap<QString, QVariantMap>>();
    qDBusRegisterMetaType<Raw>();
    QDBusConnection bus = QDBusConnection::systemBus();
    const QString om = s("org.freedesktop.DBus.ObjectManager");
    bus.connect(U, s("/org/freedesktop/UDisks2"), om, s("InterfacesAdded"), this, SLOT(soon()));
    bus.connect(U, s("/org/freedesktop/UDisks2"), om, s("InterfacesRemoved"), this, SLOT(soon()));
    bus.connect(U, {}, s("org.freedesktop.DBus.Properties"), s("PropertiesChanged"), this, SLOT(soon()));
}

Disks::~Disks()
{
    m_stop = true;
    if (m_writer) m_writer->wait();
}

/** Plugging one in says a dozen things in a row. */
void Disks::soon()
{
    if (m_asked) { m_again = true; return; }
    m_asked = true;
    QTimer::singleShot(250, this, [this] { m_asked = false; m_again = false; read(); });
}

void Disks::call(const QString &path, const QString &face, const QString &method, const QVariantList &args, Then then)
{
    QDBusMessage m = QDBusMessage::createMethodCall(U, path, face, method);
    m.setArguments(args);
    m.setInteractiveAuthorizationAllowed(true);
    // Somebody may be looking for the password, and a big drive takes its time.
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 24 * 3600 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [w, then] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (w->isError()) then(reason(w->error().name(), w->error().message()), {});
        else then({}, r.arguments().value(0));
    });
}

QString Disks::reason(const QString &name, const QString &message)
{
    if (name.contains(s("NotAuthorizedDismissed"))) return s("It was not allowed: no password was given");
    if (name.contains(s("NotAuthorized"))) return s("You are not allowed to");
    if (name.contains(s("DeviceBusy")) || message.contains(s("busy"), Qt::CaseInsensitive)) return s("Something is still using it. Close what has files open on it and try again");
    if (name.contains(s("ServiceUnknown")) || name.contains(s("Spawn"))) return s("The service that looks after drives is not running");
    if (message.contains(s("No space left"))) return s("There is no room");
    if (message.contains(s("Read-only"), Qt::CaseInsensitive)) return s("It cannot be written. Some drives and cards have a switch for that");
    if (message.contains(s("Input/output error"), Qt::CaseInsensitive)) return s("The drive does not answer as it should. It may be failing");
    const QString w = message.section(s(": "), -1).section(u'\n', 0, 0).trimmed();
    return w.isEmpty() ? s("It did not work") : w;
}

// ── what there is ──────────────────────────────────────────────

/** Is what is opened at this place a part of what is running? */
static bool runs(const QString &at)
{
    static const QStringList whole = {s("/"), s("/usr"), s("/var"), s("/home"), s("/opt"), s("/srv")}, under = {s("/boot"), s("/efi"), s("/run/live"), s("/usr/lib/live"), s("/lib/live"), s("/var/"), s("/usr/")};
    return whole.contains(at) || std::any_of(under.begin(), under.end(), [&](const QString &u) { return at.startsWith(u); });
}

QSet<QString> Disks::systemDevices()
{
    QSet<QString> out;
    const std::function<void(const QString &)> add = [&](const QString &name) {
        if (name.isEmpty() || out.contains(name)) return;
        const QString at = QFileInfo(s("/sys/class/block/") + name).canonicalFilePath();
        if (at.isEmpty()) return;
        out << name;
        for (const QString &under : QDir(at + s("/slaves")).entryList(QDir::AllEntries | QDir::NoDotAndDotDot)) add(under);
        if (QFile::exists(at + s("/partition"))) add(QFileInfo(at).dir().dirName());
        QFile back(at + s("/loop/backing_file"));
        if (back.open(QIODevice::ReadOnly)) {
            const QString f = QFile::decodeName(back.readAll().trimmed());
            add(QFileInfo(QString::fromUtf8(QStorageInfo(f).device())).canonicalFilePath().section(u'/', -1));
        }
    };
    QFile m(s("/proc/self/mountinfo"));
    if (m.open(QIODevice::ReadOnly)) for (const QByteArray &l : m.readAll().split('\n')) {
        const QList<QByteArray> f = l.split(' ');
        const int dash = int(f.indexOf("-"));
        if (dash < 5 || dash + 2 >= f.size()) continue;
        const QString at = QString::fromUtf8(f[4]), from = QString::fromUtf8(f[dash + 2]);
        if (from.startsWith(s("/dev/")) && runs(at))
            add(QFileInfo(from).canonicalFilePath().section(u'/', -1));
    }
    QFile w(s("/proc/swaps"));
    if (w.open(QIODevice::ReadOnly)) for (const QByteArray &l : w.readAll().split('\n')) if (l.startsWith("/dev/") && !l.startsWith("/dev/zram")) add(QFileInfo(QString::fromUtf8(l.split(' ')[0].split('\t')[0])).canonicalFilePath().section(u'/', -1));
    return out;
}

QString Disks::fsName(const QString &fs)
{
    static const QMap<QString, QString> n = {{s("vfat"), s("FAT32")}, {s("exfat"), s("exFAT")}, {s("ntfs"), s("NTFS")}, {s("crypto_LUKS"), s("Encrypted")}, {s("BitLocker"), s("BitLocker")}, {s("swap"), s("Swap")},
        {s("iso9660"), s("Disc image")}, {s("udf"), s("Disc")}, {s("apfs"), s("APFS")}, {s("hfsplus"), s("HFS+")}, {s("btrfs"), s("Btrfs")}, {s("xfs"), s("XFS")}, {s("LVM2_member"), s("LVM")}, {s("linux_raid_member"), s("RAID")}, {s("squashfs"), s("System image")}};
    return n.value(fs, fs);
}

static QString purpose(const QString &type)
{
    const QString t = type.toLower();
    if (t == s("c12a7328-f81f-11d2-ba4b-00a0c93ec93b") || t == s("0xef")) return s("Start-up");
    if (t == s("e3c9e316-0b5c-4db8-817d-f92df00215ae")) return s("Reserved by Windows");
    if (t == s("de94bba4-06d1-4d40-a16a-bfd50179d6ac") || t == s("0x27")) return s("Windows recovery");
    if (t == s("21686148-6449-6e6f-744e-656564454649")) return s("Start-up");
    return {};
}

QVariantList Disks::parse(const Objects &all, const QSet<QString> &system)
{
    QMap<QString, QString> inside;          // what is locked, and what it opens into
    QMap<QString, QStringList> of;          // drive, and its parts
    for (auto i = all.begin(); i != all.end(); ++i) {
        const QString under = i.value().value(U + s(".Block")).value(s("CryptoBackingDevice")).toString();
        if (under.size() > 1) inside[under] = i.key();
        const QString table = i.value().value(U + s(".Partition")).value(s("Table")).toString();
        if (!table.isEmpty()) of[table] << i.key();
    }
    const auto device = [&](const QString &path) { return all[path][U + s(".Block")].value(s("Device")).toString(); };
    const auto part = [&](const QString &path) {
        const Faces f = all[path];
        const QVariantMap b = f[U + s(".Block")], p = f.value(U + s(".Partition"));
        const QString open = inside.value(path);
        const Faces in = open.isEmpty() ? f : all[open];
        const QVariantMap ib = in[U + s(".Block")];
        const QString fs = ib.value(s("IdType")).toString();
        const QStringList at = in.value(U + s(".Filesystem")).value(s("MountPoints")).toStringList();
        const bool box = f.contains(U + s(".Encrypted")) || b.value(s("IdType")) == s("BitLocker");
        bool ours = system.contains(device(path).section(u'/', -1)) || (!open.isEmpty() && system.contains(device(open).section(u'/', -1)));
        ours |= in.value(U + s(".Swapspace")).value(s("Active")).toBool();
        for (const QString &m : at) ours |= runs(m);
        const QString label = ib.value(s("IdLabel")).toString(), role = purpose(p.value(s("Type")).toString());
        const qint64 size = b.value(s("Size")).toLongLong();
        return QVariantMap{{"key", path}, {"inner", open}, {"device", device(path)}, {"fs", fs}, {"label", label}, {"role", role},
            {"what", !label.isEmpty() ? label : !role.isEmpty() ? role : fs == s("swap") ? s("Swap") : ours && at.contains(s("/")) ? s("Symbiote OS") : fs.isEmpty() && !box ? s("Empty, or not known") : ::size(size)},
            {"kind", fs.isEmpty() && box ? fsName(b.value(s("IdType")).toString()) : fsName(fs) + (box && !open.isEmpty() ? s(", encrypted") : QString())},
            {"size", double(size)}, {"offset", double(p.value(s("Offset")).toLongLong())}, {"at", at.value(0)}, {"mounts", at}, {"locked", box && open.isEmpty()}, {"box", box},
            {"ours", ours}, {"free", false}, {"system", b.value(s("HintSystem")).toBool()}, {"opens", in.contains(U + s(".Filesystem"))}, {"number", p.value(s("Number")).toInt()}};
    };
    QVariantList out;
    for (auto i = all.begin(); i != all.end(); ++i) {
        const QVariantMap b = i.value().value(U + s(".Block"));
        if (b.isEmpty() || i.value().contains(U + s(".Partition")) || b.value(s("HintIgnore")).toBool()) continue;
        if (b.value(s("CryptoBackingDevice")).toString().size() > 1) continue;
        const qint64 size = b.value(s("Size")).toLongLong();
        const QString drive = b.value(s("Drive")).toString(), file = i.value().value(U + s(".Loop")).value(s("BackingFile")).toString();
        const QString name = device(i.key()).section(u'/', -1);
        if (size <= 0 || (drive.size() < 2 && (file.isEmpty() || system.contains(name) || b.value(s("IdType")) == s("squashfs")))) continue;
        const QVariantMap d = all.value(drive).value(U + s(".Drive"));
        const QString bus = d.value(s("ConnectionBus")).toString();
        const bool optical = d.value(s("Optical")).toBool() || name.startsWith(s("sr"));
        const bool loose = d.value(s("Removable")).toBool() || bus == s("usb") || bus == s("sdio");
        const bool card = name.startsWith(s("mmcblk")) && loose;
        const int spin = d.value(s("RotationRate"), -1).toInt();
        const QString kind = !file.isEmpty() ? s("Disc image") : optical ? s("Disc") : card || d.value(s("MediaCompatibility")).toStringList().join(u' ').contains(s("flash")) ? s("Card") : name.startsWith(s("nvme")) ? s("NVMe drive")
            : spin > 0 ? (bus == s("usb") ? s("USB hard disk") : s("Hard disk")) : bus == s("usb") ? s("USB drive") : spin == 0 ? s("Solid state drive") : s("Disk");
        QStringList words = (d.value(s("Vendor")).toString() + u' ' + d.value(s("Model")).toString()).simplified().split(u' ', Qt::SkipEmptyParts);
        if (words.size() > 1 && words[1].startsWith(words[0], Qt::CaseInsensitive)) words.removeFirst();
        QVariantList parts;
        QStringList keys = of.value(i.key());
        const bool table = i.value().contains(U + s(".PartitionTable")) && !(keys.isEmpty() && !b.value(s("IdUsage")).toString().isEmpty());
        qint64 end = 1 << 20;
        const qint64 least = 16 << 20;
        const auto room = [&](qint64 from, qint64 to) { if (to - from >= least) parts << QVariantMap{{"key", i.key() + s("@%1+%2").arg(from).arg(to - from)}, {"what", s("Free space")}, {"kind", QString()}, {"label", QString()}, {"fs", QString()}, {"device", QString()}, {"size", double(to - from)}, {"offset", double(from)}, {"free", true}, {"ours", false}, {"locked", false}, {"box", false}, {"at", QString()}, {"role", QString()}, {"opens", false}}; };
        if (table) {
            std::sort(keys.begin(), keys.end(), [&](const QString &x, const QString &y) { return all[x][U + s(".Partition")].value(s("Offset")).toLongLong() < all[y][U + s(".Partition")].value(s("Offset")).toLongLong(); });
            for (const QString &k : std::as_const(keys)) {
                const QVariantMap p = all[k][U + s(".Partition")];
                if (p.value(s("IsContainer")).toBool()) continue;
                const qint64 from = p.value(s("Offset")).toLongLong();
                room(end, from);
                parts << part(k);
                end = qMax(end, from + p.value(s("Size")).toLongLong());
            }
            room(end, size - (1 << 20));
        } else parts << part(i.key());
        bool ours = system.contains(name);
        for (const QVariant &p : std::as_const(parts)) ours |= p.toMap()["ours"].toBool();
        out << QVariantMap{{"key", i.key()}, {"drive", drive}, {"device", device(i.key())}, {"size", double(size)}, {"kind", kind}, {"removable", loose || optical}, {"optical", optical}, {"image", !file.isEmpty()},
            {"name", !file.isEmpty() ? file.section(u'/', -1) : words.isEmpty() ? kind : words.join(u' ')}, {"serial", d.value(s("Serial")).toString()}, {"ours", ours}, {"fixed", b.value(s("ReadOnly")).toBool()},
            {"table", table}, {"style", i.value().value(U + s(".PartitionTable")).value(s("Type")).toString()}, {"parts", parts}, {"off", d.value(s("CanPowerOff")).toBool()},
            {"smart", all.value(drive).contains(U + s(".NVMe.Controller")) || all.value(drive).value(U + s(".Drive.Ata")).value(s("SmartSupported")).toBool()}};
    }
    // What the system runs from first, and then as they are called.
    std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap x = a.toMap(), y = b.toMap();
        const auto rank = [](const QVariantMap &m) { return m["ours"].toBool() ? 0 : m["image"].toBool() ? 3 : m["removable"].toBool() ? 2 : 1; };
        return rank(x) != rank(y) ? rank(x) < rank(y) : x["device"].toString() < y["device"].toString();
    });
    return out;
}

void Disks::read()
{
    QDBusMessage m = QDBusMessage::createMethodCall(U, s("/org/freedesktop/UDisks2"), s("org.freedesktop.DBus.ObjectManager"), s("GetManagedObjects"));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        const QDBusPendingReply<Raw> r = *w;
        if (r.isError()) { m_known = true; m_drives.clear(); emit changed(); emit failed(reason(r.error().name(), r.error().message())); return; }
        m_all.clear();
        const Raw raw = r.value();
        for (auto i = raw.begin(); i != raw.end(); ++i) for (auto f = i.value().begin(); f != i.value().end(); ++f) {
            QVariantMap &to = m_all[i.key().path()][f.key()];
            for (auto p = f.value().begin(); p != f.value().end(); ++p) to[p.key()] = plain(p.value());
        }
        QVariantList now = parse(m_all, systemDevices());
        for (QVariant &d : now) {
            QVariantMap dm = d.toMap();
            QVariantList ps = dm["parts"].toList();
            for (QVariant &p : ps) {
                QVariantMap pm = p.toMap();
                const QString at = pm["at"].toString();
                const QStorageInfo i(at);
                pm["used"] = at.isEmpty() || !i.isValid() ? -1.0 : double(i.bytesTotal() - i.bytesFree());
                p = pm;
            }
            dm["parts"] = ps;
            d = dm;
        }
        m_known = true;
        if (now != m_drives || now.isEmpty()) { m_drives = now; emit changed(); }
    });
}

QVariantMap Disks::find(const QString &key) const
{
    for (const QVariant &d : m_drives) {
        const QVariantMap m = d.toMap();
        // A drive with no parts has the name of the one thing on it.
        for (const QVariant &p : m["parts"].toList()) if (p.toMap()["key"] == key) { QVariantMap o = p.toMap(); o["of"] = m; return o; }
    }
    return {};
}
static QVariantMap whole(const QVariantList &drives, const QString &key)
{
    for (const QVariant &d : drives) if (d.toMap()["key"] == key) return d.toMap();
    return {};
}

// ── doing something ────────────────────────────────────────────

void Disks::begin(const QString &what) { m_doing = what; m_progress = -1; emit doingChanged(); }
void Disks::end(const QString &why, const QString &ok)
{
    m_doing.clear();
    m_progress = -1;
    emit doingChanged();
    if (!why.isEmpty()) emit failed(why); else if (!ok.isEmpty()) emit said(ok);
    read();
}

void Disks::open(const QString &key)
{
    const QVariantMap p = find(key);
    if (p.isEmpty() || !m_doing.isEmpty()) return;
    if (!p["at"].toString().isEmpty()) { emit opened(p["at"].toString()); return; }
    begin(s("Opening it"));
    call(p["inner"].toString().isEmpty() ? key : p["inner"].toString(), U + s(".Filesystem"), s("Mount"), {QVariantMap{}}, [this](const QString &why, const QVariant &at) {
        end(why, {});
        if (why.isEmpty()) emit opened(at.toString());
    });
}

void Disks::shut(QVariantList parts, std::function<void(const QString &)> then)
{
    while (!parts.isEmpty() && parts[0].toMap()["mounts"].toStringList().isEmpty() && parts[0].toMap()["inner"].toString().isEmpty()) parts.removeFirst();
    if (parts.isEmpty()) return then({});
    QVariantMap p = parts[0].toMap();
    QStringList at = p["mounts"].toStringList();
    const QString inner = p["inner"].toString(), key = p["key"].toString();
    if (!at.isEmpty()) {
        at.removeFirst();
        call(inner.isEmpty() ? key : inner, U + s(".Filesystem"), s("Unmount"), {QVariantMap{}}, [=, this](const QString &why, const QVariant &) mutable {
            if (!why.isEmpty()) return then(why);
            p["mounts"] = at;
            parts[0] = p;
            shut(parts, then);
        });
        return;
    }
    call(key, U + s(".Encrypted"), s("Lock"), {QVariantMap{}}, [=, this](const QString &why, const QVariant &) mutable {
        if (!why.isEmpty()) return then(why);
        parts.removeFirst();
        shut(parts, then);
    });
}

void Disks::close(const QString &key)
{
    const QVariantMap p = find(key);
    if (p.isEmpty() || p["ours"].toBool() || !m_doing.isEmpty()) return;
    begin(s("Closing it"));
    shut({p}, [this](const QString &why) { end(why, s("Everything on it is written and it is closed")); });
}

void Disks::unlock(const QString &key, const QString &password)
{
    const QVariantMap p = find(key);
    if (!p["locked"].toBool() || !m_doing.isEmpty()) return;
    begin(s("Unlocking it"));
    call(key, U + s(".Encrypted"), s("Unlock"), {password, QVariantMap{}}, [this, key](const QString &why, const QVariant &out) {
        if (!why.isEmpty()) {
            const bool wrong = why.contains(s("passphrase"), Qt::CaseInsensitive) || why.contains(s("Operation not permitted"));
            end(wrong ? QString() : why, {});
            if (wrong) emit refused(key);
            return;
        }
        call(out.value<QDBusObjectPath>().path(), U + s(".Filesystem"), s("Mount"), {QVariantMap{}}, [this](const QString &no, const QVariant &at) {
            end(no, {});
            if (no.isEmpty()) emit opened(at.toString());
        });
    });
}

QString Disks::badLabel(const QString &fs, const QString &label)
{
    const int most = fs == s("vfat") || fs == s("exfat") ? 11 : fs == s("ext4") ? 16 : 32;
    if ((fs == s("ext4") ? label.toUtf8().size() : label.size()) > most) return s("The name can have %1 letters").arg(most);
    static const QString never = s("*?/\\|.,;:+=<>[]\"");
    for (const QChar c : label) {
        if (c < u' ') return s("The name has a letter that cannot be in it");
        if (fs == s("vfat") && (never.contains(c) || c > u'~')) return s("The name cannot have “%1” with FAT32").arg(c);
    }
    return {};
}

void Disks::rename(const QString &key, const QString &label)
{
    const QVariantMap p = find(key);
    if (p.isEmpty() || p["ours"].toBool() || !m_doing.isEmpty()) return;
    const QString no = badLabel(p["fs"].toString(), label);
    if (!no.isEmpty()) { emit failed(no); return; }
    begin(s("Renaming it"));
    const QString on = p["inner"].toString().isEmpty() ? key : p["inner"].toString();
    const auto set = [this, on, label] { call(on, U + s(".Filesystem"), s("SetLabel"), {label, QVariantMap{}}, [this](const QString &why, const QVariant &) { end(why, s("Renamed")); }); };
    // Only ext4 takes a name while it is open.
    if (p["fs"] == s("ext4") || p["mounts"].toStringList().isEmpty()) return set();
    call(on, U + s(".Filesystem"), s("Unmount"), {QVariantMap{}}, [this, set](const QString &why, const QVariant &) { if (why.isEmpty()) set(); else end(why, {}); });
}

QVariantMap Disks::dressing(const QString &fs, const QString &label, const QString &password)
{
    QVariantMap o{{"update-partition-type", true}, {"tear-down", true}};
    if (!label.isEmpty()) o["label"] = fs == s("vfat") ? label.toUpper() : label;
    if (fs == s("ext4")) o["take-ownership"] = true;
    if (!password.isEmpty()) { o["encrypt.passphrase"] = password; o["encrypt.type"] = s("luks2"); }
    return o;
}

static bool makes(const QString &fs) { return fs == s("exfat") || fs == s("vfat") || fs == s("ntfs") || fs == s("ext4"); }

void Disks::format(const QString &key, const QString &fs, const QString &label, const QString &password)
{
    const QVariantMap p = find(key);
    if (p.isEmpty() || p["ours"].toBool() || p["free"].toBool() || !makes(fs) || !m_doing.isEmpty()) return;
    const QString no = badLabel(fs, label);
    if (!no.isEmpty()) { emit failed(no); return; }
    begin(s("Erasing it"));
    shut({p}, [=, this](const QString &why) {
        if (!why.isEmpty()) return end(why, {});
        call(key, U + s(".Block"), s("Format"), {fs, dressing(fs, label, password)}, [this](const QString &bad, const QVariant &) { end(bad, s("It is empty and ready")); });
    });
}

static QString typeFor(const QString &fs, bool gpt)
{
    if (gpt) return fs == s("ext4") ? s("0fc63daf-8483-4772-8e79-3d69d8477de4") : s("ebd0a0a2-b9e5-4433-87c0-68b6b72699c7");
    return fs == s("ext4") ? s("0x83") : fs == s("vfat") ? s("0x0c") : s("0x07");
}

void Disks::erase(const QString &key, const QString &fs, const QString &label, const QString &password)
{
    const QVariantMap d = whole(m_drives, key);
    if (d.isEmpty() || d["ours"].toBool() || d["fixed"].toBool() || d["image"].toBool() || d["optical"].toBool() || !makes(fs) || !m_doing.isEmpty()) return;
    const QString no = badLabel(fs, label);
    if (!no.isEmpty()) { emit failed(no); return; }
    begin(s("Erasing it"));
    // Cars, cameras and televisions read a stick only with the older table, which ends at 2 TB.
    const bool gpt = !d["removable"].toBool() || d["size"].toDouble() > 2e12 || fs == s("ext4");
    shut(d["parts"].toList(), [=, this](const QString &why) {
        if (!why.isEmpty()) return end(why, {});
        call(key, U + s(".Block"), s("Format"), {gpt ? s("gpt") : s("dos"), QVariantMap{{"tear-down", true}}}, [=, this](const QString &bad, const QVariant &) {
            if (!bad.isEmpty()) return end(bad, {});
            call(key, U + s(".PartitionTable"), s("CreatePartitionAndFormat"), {qulonglong(1 << 20), qulonglong(0), typeFor(fs, gpt), QString(), QVariantMap{}, fs, dressing(fs, label, password)},
                 [this](const QString &worse, const QVariant &) { end(worse, s("It is empty and ready")); });
        });
    });
}

void Disks::make(const QString &space, const QString &fs, const QString &label, const QString &password)
{
    const QVariantMap p = find(space);
    if (!p["free"].toBool() || !makes(fs) || !m_doing.isEmpty()) return;
    const QString no = badLabel(fs, label);
    if (!no.isEmpty()) { emit failed(no); return; }
    begin(s("Making it"));
    const QVariantMap d = p["of"].toMap();
    call(d["key"].toString(), U + s(".PartitionTable"), s("CreatePartitionAndFormat"), {qulonglong(p["offset"].toDouble()), qulonglong(p["size"].toDouble()), typeFor(fs, d["style"] != s("dos")), QString(), QVariantMap{}, fs, dressing(fs, label, password)},
         [this](const QString &why, const QVariant &) { end(why, s("It is ready")); });
}

void Disks::remove(const QString &key)
{
    const QVariantMap p = find(key);
    if (p.isEmpty() || p["free"].toBool() || !p["of"].toMap()["table"].toBool() || p["of"].toMap()["ours"].toBool() || !m_doing.isEmpty()) return;
    begin(s("Removing it"));
    shut({p}, [=, this](const QString &why) {
        if (!why.isEmpty()) return end(why, {});
        call(key, U + s(".Partition"), s("Delete"), {QVariantMap{{"tear-down", true}}}, [this](const QString &bad, const QVariant &) { end(bad, s("Removed. Its space is free")); });
    });
}

void Disks::check(const QString &key)
{
    const QVariantMap p = find(key);
    if (p.isEmpty() || p["ours"].toBool() || !m_doing.isEmpty()) return;
    begin(s("Checking it"));
    const QString on = p["inner"].toString().isEmpty() ? key : p["inner"].toString();
    const bool was = !p["mounts"].toStringList().isEmpty();
    const auto look = [=, this] {
        call(on, U + s(".Filesystem"), s("Check"), {QVariantMap{}}, [=, this](const QString &why, const QVariant &ok) {
            if (!why.isEmpty()) return end(why, {});
            if (ok.toBool()) return end({}, s("Nothing is wrong with it"));
            m_doing = s("Repairing it");
            emit doingChanged();
            call(on, U + s(".Filesystem"), s("Repair"), {QVariantMap{}}, [this](const QString &bad, const QVariant &done) { end(!bad.isEmpty() ? bad : done.toBool() ? QString() : s("It could not be repaired. Copy what you can from it, and then erase it"), s("It had faults, and they are repaired")); });
        });
    };
    if (!was) return look();
    call(on, U + s(".Filesystem"), s("Unmount"), {QVariantMap{}}, [this, look](const QString &why, const QVariant &) { if (why.isEmpty()) look(); else end(why, {}); });
}

void Disks::eject(const QString &key)
{
    const QVariantMap d = whole(m_drives, key);
    if (d.isEmpty() || d["ours"].toBool() || !m_doing.isEmpty()) return;
    begin(s("Ejecting it"));
    shut(d["parts"].toList(), [=, this](const QString &why) {
        if (!why.isEmpty()) return end(why, {});
        if (d["image"].toBool()) return call(key, U + s(".Loop"), s("Delete"), {QVariantMap{}}, [this](const QString &bad, const QVariant &) { end(bad, s("The disc image is closed")); });
        const bool off = d["off"].toBool();
        call(d["drive"].toString(), U + s(".Drive"), off ? s("PowerOff") : s("Eject"), {QVariantMap{}}, [this](const QString &, const QVariant &) { end({}, s("You can take it out now")); });
    });
}

// ── how it is doing ────────────────────────────────────────────

QVariantMap Disks::judge(const Faces &drive, const QVariantMap &nvme)
{
    const QVariantMap a = drive.value(U + s(".Drive.Ata")), n = drive.value(U + s(".NVMe.Controller"));
    QVariantList rows;
    QString state, words;
    const auto row = [&](const QString &what, const QString &how) { rows << QVariant(QVariantList{what, how}); };
    const auto warmth = [&](double kelvin) { if (kelvin > 200) row(s("Temperature"), s("%1 °C").arg(qRound(kelvin - 273.15))); };
    const auto hours = [&](double h) { if (h > 0) row(s("Has been on"), h < 48 ? s("%1 hours").arg(qRound(h)) : h < 24 * 365 ? s("%1 days").arg(qRound(h / 24)) : s("%1 years").arg(h / 24 / 365, 0, 'f', 1)); };
    if (!n.isEmpty() && n.value(s("SmartUpdated")).toULongLong() > 0) {
        const QStringList bad = n.value(s("SmartCriticalWarning")).toStringList();
        const int spent = nvme.value(s("percent_used"), -1).toInt(), spare = nvme.value(s("avail_spare"), -1).toInt();
        const qlonglong wrong = nvme.value(s("media_errors"), 0).toLongLong();
        state = bad.isEmpty() && wrong == 0 && spent < 100 ? s("ok") : s("bad");
        words = !bad.isEmpty() ? s("It says that it is failing. Copy what matters from it") : wrong > 0 ? s("It has lost some of what was on it. Copy what matters from it") : spent >= 100 ? s("It has been written as much as it was made for") : s("It is doing well");
        if (spent >= 0) row(s("Life left"), s("%1 %").arg(qMax(0, 100 - spent)));
        if (spare >= 0) row(s("Spare"), s("%1 %").arg(spare));
        row(s("Errors"), QString::number(wrong));
        warmth(n.value(s("SmartTemperature")).toDouble());
        hours(n.value(s("SmartPowerOnHours")).toDouble());
    } else if (a.value(s("SmartEnabled")).toBool() && a.value(s("SmartUpdated")).toULongLong() > 0) {
        const qlonglong gone = a.value(s("SmartNumBadSectors"), 0).toLongLong();
        const int below = a.value(s("SmartNumAttributesFailing"), 0).toInt();
        const bool failing = a.value(s("SmartFailing")).toBool() || below > 0;
        state = failing || gone > 0 ? s("bad") : s("ok");
        words = failing ? s("It says that it is failing. Copy what matters from it") : gone > 0 ? s("Parts of it no longer work. Copy what matters from it") : s("It is doing well");
        row(s("Bad sectors"), gone < 0 ? s("It does not say") : QString::number(gone));
        warmth(a.value(s("SmartTemperature")).toDouble());
        hours(a.value(s("SmartPowerOnSeconds")).toDouble() / 3600);
    }
    return {{"state", state}, {"words", words}, {"rows", rows}};
}

void Disks::health(const QString &key)
{
    const QString drive = whole(m_drives, key)["drive"].toString();
    const Faces f = m_all.value(drive);
    if (!f.contains(U + s(".NVMe.Controller"))) { emit healthIs(key, judge(f, {})); return; }
    call(drive, U + s(".NVMe.Controller"), s("SmartGetAttributes"), {QVariantMap{}}, [=, this](const QString &, const QVariant &out) {
        emit healthIs(key, judge(f, out.canConvert<QDBusArgument>() ? qdbus_cast<QVariantMap>(out.value<QDBusArgument>()) : out.toMap()));
    });
}

// ── an image, onto a stick ─────────────────────────────────────

static QStringList opener(const QString &file)
{
    if (file.endsWith(s(".xz"), Qt::CaseInsensitive)) return {s("xz"), s("-dc")};
    if (file.endsWith(s(".zst"), Qt::CaseInsensitive)) return {s("zstd"), s("-dcq")};
    if (file.endsWith(s(".gz"), Qt::CaseInsensitive)) return {s("gzip"), s("-dc")};
    if (file.endsWith(s(".bz2"), Qt::CaseInsensitive)) return {s("bzip2"), s("-dc")};
    return {};
}

QString Disks::badImage(const QString &file, double room)
{
    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) return s("It cannot be read");
    if (f.size() < 1 << 20) return s("It is too small to be a disc image");
    if (!opener(file).isEmpty()) return {};
    if (f.size() > room) return s("It has %1 and the drive %2").arg(size(f.size()), size(qint64(room)));
    // Something that a computer can start from or open: a table of parts, or a disc.
    const QByteArray head = f.read(0x8006);
    const bool table = head.size() > 511 && quint8(head[510]) == 0x55 && quint8(head[511]) == 0xaa;
    if (!table && head.mid(0x8001, 5) != "CD001" && !file.endsWith(s(".img"), Qt::CaseInsensitive)) return s("It does not look like a disc image");
    return {};
}

QString Disks::copy(const QString &file, int to, qint64 room, std::atomic<double> &part, std::atomic<int> &step, std::atomic<bool> &stop)
{
    QFile in(file);
    if (!in.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) return s("The image cannot be read");
    const double all = double(qMax<qint64>(1, in.size()));
    const QStringList with = opener(file);
    QProcess p;
    if (!with.isEmpty()) {
        // It reads from the same place in the file as we look at: that is how far it is.
        const int from = in.handle();
        p.setChildProcessModifier([from] { ::dup2(from, 0); });
        p.setProcessChannelMode(QProcess::SeparateChannels);
        p.setStandardErrorFile(QProcess::nullDevice());
        p.setReadChannel(QProcess::StandardOutput);
        p.start(with[0], with.mid(1), QIODevice::ReadOnly);
        if (!p.waitForStarted()) return s("There is nothing here to unpack it with");
    }
    constexpr qint64 PIECE = 4 << 20;
    void *raw = nullptr;
    if (posix_memalign(&raw, 4096, PIECE)) return s("There is not enough memory");
    const std::unique_ptr<void, decltype(&std::free)> keep(raw, &std::free);
    char *b = static_cast<char *>(raw);
    QCryptographicHash sent(QCryptographicHash::Sha256), came(QCryptographicHash::Sha256);
    qint64 done = 0;
    const auto fill = [&]() -> qint64 {
        qint64 n = 0;
        while (n < PIECE && !stop) {
            const qint64 r = with.isEmpty() ? in.read(b + n, PIECE - n) : p.read(b + n, PIECE - n);
            if (r > 0) { n += r; continue; }
            if (r < 0 && with.isEmpty()) return -1;
            if (with.isEmpty() || (p.state() == QProcess::NotRunning && !p.bytesAvailable())) break;
            p.waitForReadyRead(200);
        }
        return n;
    };
    step = 1;
    for (;;) {
        const qint64 n = fill();
        if (stop) { p.kill(); p.waitForFinished(2000); return s("It was stopped. What was on the drive is gone, and what is on it now is of no use"); }
        if (n < 0) return s("The image could not be read to the end");
        if (n == 0) break;
        if (done + n > room) { p.kill(); p.waitForFinished(2000); return s("The image is bigger than the drive"); }
        for (qint64 w = 0; w < n;) {
            const ssize_t r = ::pwrite(to, b + w, size_t(n - w), done + w);
            if (r < 0 && errno == EINTR) continue;
            if (r <= 0) return s("The drive stopped taking it. It may be broken, or not as big as it says");
            w += r;
        }
        sent.addData(QByteArrayView(b, n));
        done += n;
        // What is only in memory is not written, whatever the bar says.
        if (done % (16 * PIECE) < PIECE && ::fdatasync(to) != 0) return s("The drive stopped taking it. It may be broken, or not as big as it says");
        part = qMin(1.0, double(with.isEmpty() ? done : ::lseek(in.handle(), 0, SEEK_CUR)) / all);
    }
    if (!with.isEmpty() && p.state() != QProcess::NotRunning) p.waitForFinished(10000);
    if (!with.isEmpty() && (p.state() != QProcess::NotRunning || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0)) return s("The image is damaged: it did not unpack to the end");
    if (done == 0) return s("There is nothing in the image");
    if (::fsync(to) != 0) return s("The drive stopped taking it. It may be broken, or not as big as it says");
    step = 2;
    part = 0;
    ::posix_fadvise(to, 0, 0, POSIX_FADV_DONTNEED);
    for (qint64 at = 0; at < done;) {
        if (stop) return s("It is written, and was not read back");
        const ssize_t r = ::pread(to, b, size_t(qMin(PIECE, done - at)), at);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return s("It was written, but the drive does not give it back. Use another one");
        came.addData(QByteArrayView(b, r));
        at += r;
        part = double(at) / double(done);
    }
    return sent.result() == came.result() ? QString() : s("What is on the drive is not what was written. Use another one");
}

void Disks::tick()
{
    if (!m_writer) return;
    const QString now = m_step == 2 ? s("Reading it back") : s("Writing the image");
    if (now != m_doing || qAbs(m_part - m_progress) > 0.002) { m_doing = now; m_progress = m_part; emit doingChanged(); }
    QTimer::singleShot(200, this, &Disks::tick);
}

void Disks::write(const QString &key, const QString &file)
{
    const QVariantMap d = whole(m_drives, key);
    if (d.isEmpty() || d["ours"].toBool() || d["fixed"].toBool() || d["image"].toBool() || d["optical"].toBool() || !m_doing.isEmpty()) return;
    const qint64 room = qint64(d["size"].toDouble());
    const QString no = badImage(file, double(room));
    if (!no.isEmpty()) { emit failed(no); return; }
    // An image that is on the drive it goes to would be written over while it is read.
    for (const QVariant &p : d["parts"].toList()) for (const QString &at : p.toMap()["mounts"].toStringList()) if (QFileInfo(file).canonicalFilePath().startsWith(at + u'/')) { emit failed(s("The image is on that same drive")); return; }
    begin(s("Getting it ready"));
    shut(d["parts"].toList(), [=, this](const QString &why) {
        if (!why.isEmpty()) return end(why, {});
        call(key, U + s(".Block"), s("OpenDevice"), {s("rw"), QVariantMap{{"flags", int(O_EXCL | O_CLOEXEC)}}}, [=, this](const QString &bad, const QVariant &out) {
            const auto fd = out.value<QDBusUnixFileDescriptor>();
            if (!bad.isEmpty() || !fd.isValid()) return end(bad.isEmpty() ? s("It could not be opened") : bad, {});
            m_stop = false; m_part = 0; m_step = 1;
            auto how = std::make_shared<QString>();
            m_writer = QThread::create([=, this] { *how = copy(file, fd.fileDescriptor(), room, m_part, m_step, m_stop); });
            connect(m_writer, &QThread::finished, this, [=, this] {
                m_writer->deleteLater();
                m_writer = nullptr;
                call(key, U + s(".Block"), s("Rescan"), {QVariantMap{}}, [=, this](const QString &, const QVariant &) { end(*how, s("Written, and read back to be sure. You can start a computer from it")); });
            });
            m_writer->start();
            tick();
        });
    });
}
