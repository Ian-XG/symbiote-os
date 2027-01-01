// Disks: what is made of what udisks says, what it is asked, and writing an
// image. The drives are made up: this program is its own udisks when it is
// called with "serve FILE", FILE being the drive that is written.
#include "../src/daily/Disks.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>
#include <fcntl.h>
#include <unistd.h>

using Faces = QMap<QString, QVariantMap>;
using Raw = QMap<QDBusObjectPath, Faces>;
Q_DECLARE_METATYPE(Raw)
static const QString U = "org.freedesktop.UDisks2", B = "/org/freedesktop/UDisks2/block_devices/", D = "/org/freedesktop/UDisks2/drives/";
static const qlonglong M = 1 << 20, G = 1000000000;

static QByteArray z(const QByteArray &b) { return b + '\0'; }
static QVariant op(const QString &p) { return QVariant::fromValue(QDBusObjectPath(p)); }
static QVariant list(const QByteArrayList &l) { QByteArrayList o; for (const QByteArray &b : l) o << z(b); return QVariant::fromValue(o); }

struct Fake : QDBusVirtualObject
{
    Raw all;
    QString file;
    QString introspect(const QString &) const override { return {}; }
    QVariantMap &face(const QString &path, const QString &f) { return all[QDBusObjectPath(path)][U + "." + f]; }
    void block(const QString &n, const QString &drive, qlonglong size, const QString &type = {}, const QString &label = {}, bool system = false)
    {
        face(B + n, "Block") = {{"Device", z("/dev/" + n.toUtf8())}, {"Drive", op(drive.isEmpty() ? "/" : D + drive)}, {"Size", qulonglong(size)}, {"IdType", type}, {"IdLabel", label}, {"IdUsage", type.isEmpty() ? "" : type.startsWith("crypto") ? "crypto" : "filesystem"},
            {"HintSystem", system}, {"HintIgnore", false}, {"ReadOnly", false}, {"CryptoBackingDevice", op("/")}};
        if (type == "crypto_LUKS") face(B + n, "Encrypted") = {{"CleartextDevice", op("/")}};
        else if (!type.isEmpty() && type != "swap") face(B + n, "Filesystem") = {{"MountPoints", list({})}};
    }
    void part(const QString &n, const QString &of, qlonglong from, qlonglong size, const QString &type) { face(B + n, "Partition") = {{"Table", op(B + of)}, {"Offset", qulonglong(from)}, {"Size", qulonglong(size)}, {"Type", type}, {"Number", 1u}, {"IsContainer", false}}; }
    void drive(const QString &n, const QString &vendor, const QString &model, const QString &bus, int spin, bool loose) { face(D + n, "Drive") = {{"Vendor", vendor}, {"Model", model}, {"ConnectionBus", bus}, {"RotationRate", spin}, {"Removable", loose}, {"Serial", "S1"}, {"CanPowerOff", bus == "usb"}, {"Optical", false}}; }
    Fake()
    {
        drive("ssd", "", "Samsung SSD 990 PRO 1TB", "", 0, false);
        block("nvme0n1", "ssd", 1000 * G, {}, {}, true); face(B + "nvme0n1", "PartitionTable") = {{"Type", "gpt"}};
        face(D + "ssd", "NVMe.Controller") = {{"SmartUpdated", qulonglong(5)}, {"SmartCriticalWarning", QStringList()}, {"SmartTemperature", QVariant::fromValue(ushort(314))}, {"SmartPowerOnHours", qulonglong(5000)}};
        block("nvme0n1p1", "ssd", 512 * M, "vfat", {}, true); part("nvme0n1p1", "nvme0n1", M, 512 * M, "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"); face(B + "nvme0n1p1", "Filesystem")["MountPoints"] = list({"/boot/efi"});
        block("nvme0n1p2", "ssd", 999 * G, "crypto_LUKS", {}, true); part("nvme0n1p2", "nvme0n1", 513 * M, 999 * G, "0fc63daf-8483-4772-8e79-3d69d8477de4");
        block("dm_2d0", "", 999 * G, "ext4", {}, true); face(B + "dm_2d0", "Block")["Device"] = z("/dev/dm-0"); face(B + "dm_2d0", "Block")["CryptoBackingDevice"] = op(B + "nvme0n1p2"); face(B + "dm_2d0", "Filesystem")["MountPoints"] = list({"/"});
        drive("hdd", "WDC", "WD20EZRZ", "", 5400, false);
        block("sda", "hdd", 2000 * G, {}, {}, true); face(B + "sda", "PartitionTable") = {{"Type", "gpt"}};
        face(D + "hdd", "Drive.Ata") = {{"SmartSupported", true}, {"SmartEnabled", true}, {"SmartUpdated", qulonglong(5)}, {"SmartFailing", false}, {"SmartNumBadSectors", qlonglong(12)}, {"SmartTemperature", 309.15}, {"SmartPowerOnSeconds", qulonglong(3600) * 20000}};
        block("sda1", "hdd", 16 * M, {}, {}, true); part("sda1", "sda", M, 16 * M, "e3c9e316-0b5c-4db8-817d-f92df00215ae");
        block("sda2", "hdd", 1200 * G, "ntfs", "Windows", true); part("sda2", "sda", 17 * M, 1200 * G, "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7");
        block("sda3", "hdd", 300 * G, "crypto_LUKS", {}, true); part("sda3", "sda", 1400 * G, 300 * G, "0fc63daf-8483-4772-8e79-3d69d8477de4");
        drive("stick", "Kingston", "DataTraveler 3.0", "usb", 0, true);
        block("sdb", "stick", 64 * M, "exfat", "PHOTOS"); face(B + "sdb", "Filesystem")["MountPoints"] = list({"/media/me/PHOTOS"});
        block("zram0", "", 8 * G, "swap"); block("loop0", "", 900 * M, "squashfs"); face(B + "loop0", "Loop") = {{"BackingFile", z("/run/live/medium/live/filesystem.squashfs")}};
        block("loop1", "", 700 * M, "iso9660", "Game"); face(B + "loop1", "Loop") = {{"BackingFile", z("/home/me/Downloads/Game.iso")}}; face(B + "loop1", "Block")["ReadOnly"] = true;
        drive("reader", "Generic", "Card Reader", "usb", -1, true); block("sdc", "reader", 0);
    }
    static QString text(const QVariant &v)
    {
        if (v.canConvert<QDBusArgument>()) { QVariantMap m = qdbus_cast<QVariantMap>(v.value<QDBusArgument>()); QStringList o; for (auto i = m.begin(); i != m.end(); ++i) o << i.key() + "=" + i.value().toString(); return "{" + o.join(",") + "}"; }
        return v.toString();
    }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &c) override
    {
        const QString p = m.path(), f = m.member(), n = p.section('/', -1);
        if (f == "GetManagedObjects") { c.send(m.createReply(QVariant::fromValue(all))); return true; }
        QStringList a; for (const QVariant &v : m.arguments()) a << text(v);
        { QFile o(file + ".log"); if (o.open(QIODevice::Append)) o.write((n + " " + f + " " + a.join(" ") + "\n").toUtf8()); }
        const QDBusObjectPath me(p);
        QVariantList out;
        const auto no = [&](const char *name, const char *why) { c.send(m.createErrorReply(name, why)); return true; };
        if (f == "Mount") { const QString at = "/media/me/" + n; face(p, "Filesystem")["MountPoints"] = list({at.toUtf8()}); out << at; }
        else if (f == "Unmount") { if (QFile::exists(file + ".busy")) return no("org.freedesktop.UDisks2.Error.DeviceBusy", "Error unmounting: target is busy"); face(p, "Filesystem")["MountPoints"] = list({}); }
        else if (f == "Unlock") { if (a[0] != "abc") return no("org.freedesktop.UDisks2.Error.Failed", "Error unlocking /dev/sda3: Failed to activate device: Incorrect passphrase"); block("dm_2d1", "", 300 * G, "ext4", "Vault", true); face(B + "dm_2d1", "Block")["CryptoBackingDevice"] = op(p); out << op(B + "dm_2d1"); }
        else if (f == "Lock") all.remove(QDBusObjectPath(B + "dm_2d1"));
        else if (f == "SetLabel") face(p, "Block")["IdLabel"] = a[0];
        else if (f == "Check") out << false;
        else if (f == "Repair") out << true;
        else if (f == "Delete") all.remove(me);
        else if (f == "Format") {
            const QString d = qvariant_cast<QDBusObjectPath>(face(p, "Block")["Drive"]).path().section('/', -1); const qlonglong s = face(p, "Block")["Size"].toLongLong(); const QVariantMap was = all[me].value(U + ".Partition");
            const QVariantMap o = qdbus_cast<QVariantMap>(m.arguments()[1].value<QDBusArgument>());
            if (a[0] == "gpt" || a[0] == "dos") { const auto keys = all.keys(); for (const QDBusObjectPath &k : keys) if (qvariant_cast<QDBusObjectPath>(all[k].value(U + ".Partition").value("Table")).path() == p) all.remove(k); all.remove(me); block(n, d, s); face(p, "PartitionTable") = {{"Type", a[0]}}; }
            else { all.remove(me); block(n, d, s, a[0], o["label"].toString()); if (!was.isEmpty()) face(p, "Partition") = was; }
        } else if (f == "CreatePartitionAndFormat") {
            const qlonglong s = face(p, "Block")["Size"].toLongLong(), from = a[0].toLongLong(), big = a[1].toLongLong(); const QVariantMap o = qdbus_cast<QVariantMap>(m.arguments()[6].value<QDBusArgument>());
            block(n + "9", qvariant_cast<QDBusObjectPath>(face(p, "Block")["Drive"]).path().section('/', -1), big ? big : s - 2 * M, a[5], o["label"].toString()); part(n + "9", n, from, big ? big : s - 2 * M, a[2]); out << op(B + n + "9");
        } else if (f == "OpenDevice") { const int fd = ::open(QFile::encodeName(file).constData(), O_RDWR); out << QVariant::fromValue(QDBusUnixFileDescriptor(fd)); ::close(fd); }
        else if (f == "SmartGetAttributes") out << QVariantMap{{"percent_used", 7}, {"avail_spare", 100}, {"media_errors", qulonglong(0)}};
        c.send(m.createReply(out));
        QDBusMessage s = QDBusMessage::createSignal("/org/freedesktop/UDisks2", "org.freedesktop.DBus.ObjectManager", "InterfacesAdded");
        c.send(s << op(p) << QVariant::fromValue(Faces{}));
        return true;
    }
};

static int bad = 0, count = 0;
static void is(const QString &got, const QString &want, const char *what)
{
    ++count;
    if (got == want) return;
    ++bad;
    printf("  %s: \"%s\", not \"%s\"\n", what, qPrintable(got), qPrintable(want));
}
static void yes(bool b, const char *what) { is(b ? "yes" : "no", "yes", what); }

static QString show(const QVariantList &drives)
{
    QStringList o;
    for (const QVariant &v : drives) {
        const QVariantMap d = v.toMap(); QStringList p;
        for (const QVariant &q : d["parts"].toList()) { const QVariantMap m = q.toMap(); p << m["what"].toString() + "/" + m["kind"].toString() + (m["locked"].toBool() ? "#" : "") + (m["at"].toString().isEmpty() ? "" : "@" + m["at"].toString()); }
        o << d["name"].toString() + " [" + d["kind"].toString() + (d["ours"].toBool() ? "*" : "") + "] " + p.join(" | ");
    }
    return o.join("\n");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<QByteArrayList>(); qDBusRegisterMetaType<Faces>(); qDBusRegisterMetaType<Raw>();
    QDBusConnection bus = QDBusConnection::systemBus();
    if (argc > 2 && !strcmp(argv[1], "serve")) {
        auto *f = new Fake; f->file = argv[2];
        bus.registerVirtualObject("/", f, QDBusConnection::SubPath);
        return bus.registerService(U) ? app.exec() : 1;
    }
    if (!bus.isConnected()) { printf("  no bus to try on\n"); return 1; }
    QTemporaryDir t;
    const QString drive = t.filePath("drive");
    { QFile f(drive); if (f.open(QIODevice::WriteOnly)) f.resize(64 * M); }
    QProcess service; service.setProcessChannelMode(QProcess::ForwardedChannels); service.start(argv[0], {"serve", drive});

    Disks k;
    QString said; const auto hear = [&](const char *m) { return [&said, m](const QString &s) { said = QString(m) + s; }; };
    QObject::connect(&k, &Disks::said, hear("+")); QObject::connect(&k, &Disks::failed, hear("-")); QObject::connect(&k, &Disks::opened, hear("@")); QObject::connect(&k, &Disks::refused, hear("?"));
    const auto till = [&](const std::function<bool()> &f, int ms = 8000) { QElapsedTimer e; e.start(); while (!f() && e.elapsed() < ms) app.processEvents(QEventLoop::AllEvents, 20); return f(); };
    const auto log = [&] { QFile f(drive + ".log"); const QString o = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString(); QFile::remove(drive + ".log"); return o; };
    const auto after = [&](const std::function<void()> &f) { said.clear(); f(); till([&] { return !said.isEmpty() && k.doing().isEmpty(); }); QElapsedTimer e; e.start(); while (e.elapsed() < 400) app.processEvents(QEventLoop::AllEvents, 20); return said; };
    const auto line = [&](const QString &name) { for (const QString &l : show(k.drives()).split('\n')) if (l.startsWith(name)) return l; return QString(); };

    for (int i = 0; i < 40 && k.drives().isEmpty(); ++i) { k.read(); till([&] { return !k.drives().isEmpty(); }, 150); }
    is(show(k.drives()), "Samsung SSD 990 PRO 1TB [NVMe drive*] Start-up/FAT32@/boot/efi | Symbiote OS/ext4, encrypted@/ | Free space/\n"
        "WDC WD20EZRZ [Hard disk] Reserved by Windows/ | Windows/NTFS | Free space/ | 300 GB/Encrypted# | Free space/\n"
        "Kingston DataTraveler 3.0 [USB drive] PHOTOS/exFAT@/media/me/PHOTOS\nGame.iso [Disc image] Game/Disc image", "what there is");
    log();

    is(after([&] { k.open(B + "sda2"); }), "@/media/me/sda2", "opened");
    is(after([&] { k.unlock(B + "sda3", "no"); }), "?" + B + "sda3", "a password that is not it");
    is(after([&] { k.unlock(B + "sda3", "abc"); }), "@/media/me/dm_2d1", "and the one that is");
    is(line("WDC"), "WDC WD20EZRZ [Hard disk] Reserved by Windows/ | Windows/NTFS@/media/me/sda2 | Free space/ | Vault/ext4, encrypted@/media/me/dm_2d1 | Free space/", "both are open");
    log();
    is(after([&] { k.close(B + "sda3"); }), "+Everything on it is written and it is closed", "closed"); is(log(), "dm_2d1 Unmount {}\nsda3 Lock {}", "and locked");
    k.close(B + "nvme0n1p2"); k.format(B + "nvme0n1p1", "ext4", "", ""); k.remove(B + "nvme0n1p1"); k.erase(B + "nvme0n1", "ext4", "", ""); k.write(B + "nvme0n1", argv[0]); k.eject(B + "nvme0n1"); k.erase(B + "loop1", "ext4", "", "");
    till([] { return false; }, 300); is(log(), "", "nothing touches what the system runs from");

    is(after([&] { k.rename(B + "sdb", "My photographs"); }), "-The name can have 11 letters", "a long name");
    is(after([&] { k.rename(B + "sdb", "TRIP"); }), "+Renamed", "a name"); is(log(), "sdb Unmount {}\nsdb SetLabel TRIP {}", "once it is closed");
    is(Disks::badLabel("vfat", "a:b"), "The name cannot have “:” with FAT32", "a letter that cannot be"); is(Disks::badLabel("ntfs", "Año 2026: fotos"), "", "and can elsewhere");
    is(after([&] { k.check(B + "sdb"); }), "+It had faults, and they are repaired", "checked"); log();
    is(after([&] { k.make(line("WDC").isEmpty() ? "" : k.drives()[1].toMap()["parts"].toList()[2].toMap()["key"].toString(), "ext4", "Games", ""); }), "+It is ready", "made in a free space");
    is(log(), "sda CreatePartitionAndFormat 1200017825792 199982174208 0fc63daf-8483-4772-8e79-3d69d8477de4  {} ext4 {label=Games,take-ownership=true,tear-down=true,update-partition-type=true}", "where it was");
    is(after([&] { k.remove(B + "sda9"); }), "+Removed. Its space is free", "and removed"); log();
    { QFile f(drive + ".busy"); if (f.open(QIODevice::WriteOnly)) f.write("x"); }
    after([&] { k.open(B + "sdb"); }); log();
    is(after([&] { k.erase(B + "sdb", "vfat", "car", ""); }), "-Something is still using it. Close what has files open on it and try again", "in use"); is(log(), "sdb Unmount {}", "and nothing is erased");
    QFile::remove(drive + ".busy");
    is(after([&] { k.erase(B + "sdb", "vfat", "car", ""); }), "+It is empty and ready", "erased");
    is(log(), "sdb Unmount {}\nsdb Format dos {tear-down=true}\nsdb CreatePartitionAndFormat 1048576 0 0x0c  {} vfat {label=CAR,tear-down=true,update-partition-type=true}", "as old devices want it");
    is(line("Kingston"), "Kingston DataTraveler 3.0 [USB drive] CAR/FAT32", "and there it is");
    is(after([&] { k.erase(B + "sdb", "ext4", "safe", "secret"); }), "+It is empty and ready", "with a password"); yes(log().contains("encrypt.passphrase=secret,encrypt.type=luks2"), "encrypted");

    QVariantMap how; QObject::connect(&k, &Disks::healthIs, [&](const QString &, const QVariantMap &m) { how = m; });
    k.health(B + "nvme0n1"); till([&] { return !how.isEmpty(); });
    const auto rows = [&] { QStringList o; for (const QVariant &r : how["rows"].toList()) o << r.toList()[0].toString() + "=" + r.toList()[1].toString(); return how["state"].toString() + " " + o.join(", "); };
    is(rows(), "ok Life left=93 %, Spare=100 %, Errors=0, Temperature=41 °C, Has been on=208 days", "a good one");
    how.clear(); k.health(B + "sda"); till([&] { return !how.isEmpty(); }); is(rows(), "bad Bad sectors=12, Temperature=36 °C, Has been on=2.3 years", "a bad one");

    // An image: as it is, packed, too big, cut short, and not one at all.
    QByteArray image(20 * M + 1234, 0); quint32 x = 7; for (char &c : image) { x = x * 1664525 + 1013904223; c = char(x >> 24); }
    image[510] = 0x55; image[511] = char(0xaa);
    const auto put = [&](const QString &n, const QByteArray &b) { QFile f(t.filePath(n)); if (f.open(QIODevice::WriteOnly)) f.write(b); return t.filePath(n); };
    const auto there = [&] { QFile f(drive); return f.open(QIODevice::ReadOnly) ? f.read(image.size()) : QByteArray(); };
    const QString iso = put("a.iso", image), ok = "+Written, and read back to be sure. You can start a computer from it";
    log(); is(after([&] { k.write(B + "sdb", iso); }), ok, "written"); yes(there() == image, "every byte"); is(log(), "sdb OpenDevice rw {flags=524416}\nsdb Rescan {}", "on its own");
    for (const char *w : {"xz -k -0", "zstd -q", "gzip -k -1"}) {
        QString made = iso + (w[0] == 'x' ? ".xz" : w[0] == 'z' ? ".zst" : ".gz");
        if (QProcess::execute("sh", {"-c", QString("%1 '%2'").arg(w, iso)})) { printf("  not tried: %s\n", w); continue; } { QFile f(drive); if (f.open(QIODevice::ReadWrite)) f.write(QByteArray(M, 0)); }
        is(after([&] { k.write(B + "sdb", made); }), ok, w); yes(there() == image, "every byte of it");
    }
    { QFile f(iso + ".xz"); if (f.open(QIODevice::ReadOnly)) put("cut.iso.xz", f.read(f.size() / 2)); } is(after([&] { k.write(B + "sdb", t.filePath("cut.iso.xz")); }), "-The image is damaged: it did not unpack to the end", "half of one");
    put("big.iso", image + image + image + image); is(after([&] { k.write(B + "sdb", t.filePath("big.iso")); }), "-It has 84 MB and the drive 67 MB", "too big");
    QProcess::execute("sh", {"-c", QString("gzip -1 '%1'").arg(t.filePath("big.iso"))}); is(after([&] { k.write(B + "sdb", t.filePath("big.iso.gz")); }), "-The image is bigger than the drive", "too big, packed");
    put("no.iso", QByteArray(2 * M, 'x')); is(after([&] { k.write(B + "sdb", t.filePath("no.iso")); }), "-It does not look like a disc image", "not an image");
    after([&] { k.write(B + "sdb", iso); k.stop(); }); // too early to matter
    { std::atomic<double> p{0}; std::atomic<int> s{0}; std::atomic<bool> stop{true}; const int fd = ::open(qPrintable(drive), O_RDWR); yes(Disks::copy(iso, fd, 64 * M, p, s, stop).startsWith("It was stopped"), "stopped"); ::close(fd);
      const int full = ::open("/dev/full", O_RDWR); stop = false; yes(Disks::copy(iso, full, 64 * M, p, s, stop).startsWith("The drive stopped"), "a drive that takes no more"); ::close(full); }
    log(); is(after([&] { k.eject(B + "sdb"); }), "+You can take it out now", "ejected"); is(log(), "stick PowerOff {}", "and off");
    is(Disks::reason("org.freedesktop.UDisks2.Error.NotAuthorizedDismissed", "x"), "It was not allowed: no password was given", "no password");
    is(Disks::reason("org.freedesktop.UDisks2.Error.Failed", "Error creating file system: Process reported exit code 1: mkfs: too small"), "too small", "the reason at the end");
    Disks::systemDevices();
    service.kill(); service.waitForFinished();
    printf("%d checks, %d failed\n", count, bad);
    return bad ? 1 : 0;
}
