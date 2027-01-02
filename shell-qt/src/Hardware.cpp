#include "Hardware.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSysInfo>

static QString line(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.read(400)).section(u'\n', 0, 0).trimmed() : QString();
}

/* The marketing name is in the last square brackets of what the list of chips
   says, if it has any: "TigerLake-LP GT2 [Iris Xe Graphics]". */
static QString plain(QString s)
{
    s.remove(QRegularExpression(QStringLiteral("\\s*\\[[0-9a-f]{4}\\]$")));
    static const QRegularExpression brand(QStringLiteral("\\[([^\\]]{3,})\\]$"));
    const auto m = brand.match(s);
    return (m.hasMatch() ? m.captured(1) : s).trimmed();
}

static QString maker(const QString &vendor)
{
    QString v = plain(vendor);
    static const QRegularExpression tail(QStringLiteral(",? (Corporation|Corp\\.?|Inc\\.?|Co\\.|Ltd\\.?|LLC|Limited|Semiconductor|Technology Group).*$"));
    return v.remove(tail).trimmed();
}

QVariantList Hardware::pci(const QString &said, const QString &kernel)
{
    QVariantList out;
    for (const QString &record : said.split(QStringLiteral("\n\n"), Qt::SkipEmptyParts)) {
        QHash<QString, QString> f;
        for (const QString &l : record.split(u'\n', Qt::SkipEmptyParts))
            f.insert(l.section(u':', 0, 0), l.section(u':', 1).trimmed());
        static const QRegularExpression code(QStringLiteral("\\[([0-9a-f]{4})\\]$"));
        const QString c = code.match(f.value(QStringLiteral("Class"))).captured(1);
        QString kind, glyph;
        if (c.startsWith(QLatin1String("03"))) { kind = QStringLiteral("Graphics"); glyph = QStringLiteral("display"); }
        else if (c == QLatin1String("0280")) { kind = QStringLiteral("Wi-Fi"); glyph = QStringLiteral("wifi"); }
        else if (c.startsWith(QLatin1String("02"))) { kind = QStringLiteral("Network"); glyph = QStringLiteral("wired"); }
        else if (c == QLatin1String("0401") || c == QLatin1String("0403") || (c == QLatin1String("0480") && !f.value(QStringLiteral("Device")).contains(QLatin1String("Cam"), Qt::CaseInsensitive) && !f.value(QStringLiteral("Device")).contains(QLatin1String("FaceTime"), Qt::CaseInsensitive) && !f.value(QStringLiteral("Device")).contains(QLatin1String("IPU")))) { kind = QStringLiteral("Sound"); glyph = QStringLiteral("volume"); }
        else if (c.startsWith(QLatin1String("04"))) { kind = QStringLiteral("Camera"); glyph = QStringLiteral("camera"); }
        else if (c.startsWith(QLatin1String("01"))) { kind = QStringLiteral("Storage"); glyph = QStringLiteral("drive"); }
        else if (c == QLatin1String("0805") || (c.startsWith(QLatin1String("ff")) && f.value(QStringLiteral("Device")).contains(QLatin1String("Card Reader"), Qt::CaseInsensitive))) { kind = QStringLiteral("Card reader"); glyph = QStringLiteral("save"); }
        else continue;                          // bridges and timers: nobody has ever missed one

        const QString slot = f.value(QStringLiteral("Slot")), driver = f.value(QStringLiteral("Driver"));
        QVariantMap it{{"kind", kind}, {"glyph", glyph}, {"driver", driver},
                       {"title", (maker(f.value(QStringLiteral("Vendor"))) + u' ' + plain(f.value(QStringLiteral("Device")))).trimmed()},
                       {"state", driver.isEmpty() ? QStringLiteral("none") : QStringLiteral("ok")}, {"note", QString()}};
        /* Said by the kernel with the place of the part before it. One file of
           several is often missing and not missed, so only the last word counts:
           a part that came up in the end says no more about it. */
        static const QRegularExpression missed(QStringLiteral("(?:firmware|ucode).*(?:failed|not found|could not|error -2)"), QRegularExpression::CaseInsensitiveOption);
        QString want;
        for (const QString &l : kernel.split(u'\n'))
            if (l.contains(slot) && !slot.isEmpty()) {
                if (missed.match(l).hasMatch())
                    want = l.section(slot, 1).remove(0, 1).trimmed();
                else if (l.contains(QLatin1String("loaded firmware")) || l.contains(QLatin1String("Firmware loaded")) || l.contains(QLatin1String("Booted firmware")))
                    want.clear();
            }
        if (!want.isEmpty()) {
            it.insert(QStringLiteral("state"), QStringLiteral("firmware"));
            it.insert(QStringLiteral("note"), want.left(160));
        }
        out.append(it);
    }
    return out;
}

/* The list of the readers that libfprint can use comes with the system, for
 * their power, and the ones it cannot are at its end. */
bool Hardware::readsFingers(const QString &id, const QString &list)
{
    QFile f(list);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray all = f.readAll();
    const QString want = QStringLiteral("usb:v%1p%2").arg(id.section(u':', 0, 0).toUpper(), id.section(u':', 1).toUpper());
    const qsizetype at = all.indexOf('\n' + want.toLatin1()), end = all.indexOf("# Known unsupported");
    return at >= 0 && (end < 0 || at < end);
}

QVariantList Hardware::usb(const QString &root)
{
    QVariantList out;
    for (const QFileInfo &d : QDir(root).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString at = d.filePath() + u'/', name = d.fileName();
        if (name.contains(u':') || name.startsWith(QLatin1String("usb")))
            continue;                           // a part of one, or the socket itself
        QString kind, glyph, driver;
        bool all = true;
        const QString vendor = line(at + QStringLiteral("idVendor"));
        for (const QFileInfo &i : QDir(at).entryInfoList({name + QStringLiteral(":*")}, QDir::Dirs)) {
            const QString c = line(i.filePath() + QStringLiteral("/bInterfaceClass"));
            const QString by = QFileInfo(QFileInfo(i.filePath() + QStringLiteral("/driver")).symLinkTarget()).fileName();
            QString k, g;
            if (c == QLatin1String("0e")) { k = QStringLiteral("Camera"); g = QStringLiteral("camera"); }
            else if (c == QLatin1String("01")) { k = QStringLiteral("Sound"); g = QStringLiteral("volume"); }
            else if (c == QLatin1String("e0")) { k = QStringLiteral("Bluetooth"); g = QStringLiteral("bluetooth"); }
            else if (c == QLatin1String("08")) { k = QStringLiteral("Storage"); g = QStringLiteral("usb"); }
            else if (c == QLatin1String("03")) { k = QStringLiteral("Input"); g = QStringLiteral("keyboard"); }
            else if (c == QLatin1String("ff") && QStringList{"06cb", "138a", "27c6", "04f3", "1c7a", "2808", "10a5"}.contains(vendor)) { k = QStringLiteral("Fingerprint"); g = QStringLiteral("key"); }
            else if (c == QLatin1String("ff") && !by.isEmpty()) { k = QStringLiteral("Other"); g = QStringLiteral("usb"); }
            else continue;
            if (kind.isEmpty() || kind == QLatin1String("Input") || k == QLatin1String("Camera")) { kind = k; glyph = g; driver = by; }
            all = all && !by.isEmpty();
        }
        if (kind.isEmpty())
            continue;
        const QString made = line(at + QStringLiteral("manufacturer")), what = line(at + QStringLiteral("product"));
        QString title = what.startsWith(made, Qt::CaseInsensitive) ? what : made + u' ' + what;
        if (title.trimmed().isEmpty())
            title = vendor + u':' + line(at + QStringLiteral("idProduct"));
        const bool finger = kind == QLatin1String("Fingerprint"), reads = finger && readsFingers(vendor + u':' + line(at + QStringLiteral("idProduct")));
        out.append(QVariantMap{{"kind", kind}, {"glyph", glyph}, {"title", title.simplified()}, {"driver", driver},
                               {"state", (finger && !reads) || (!finger && driver.isEmpty() && !all) ? QStringLiteral("none") : QStringLiteral("ok")},
                               {"note", reads ? QStringLiteral("Settings → Account teaches it a finger") : finger ? QStringLiteral("There is no driver for this one yet") : QString()}});
    }
    return out;
}

void Hardware::look()
{
    if (m_looking)
        return;
    m_looking = true;
    emit changed();
    const QString dmi = QStringLiteral("/sys/class/dmi/id/");
    const QString name = line(dmi + QStringLiteral("product_name")), by = line(dmi + QStringLiteral("sys_vendor"));
    m_computer = name.isEmpty() ? by : by.isEmpty() ? name : name + QStringLiteral(" · ") + by;

    auto *left = new int(2);
    const auto ask = [this, left](const QString &tool, const QStringList &args, QString *to) {
        auto *p = new QProcess(this);
        const auto done = [this, left, p, to] {
            *to = QString::fromUtf8(p->readAllStandardOutput());
            p->deleteLater();
            if (--*left == 0) { delete left; judge(); }
        };
        connect(p, &QProcess::finished, this, done);
        connect(p, &QProcess::errorOccurred, this, [done](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) done(); });
        p->start(tool, args);
    };
    ask(QStringLiteral("lspci"), {QStringLiteral("-Dvmmnnk")}, &m_pci);
    ask(QStringLiteral("journalctl"), {QStringLiteral("-k"), QStringLiteral("-b"), QStringLiteral("-o"), QStringLiteral("cat"), QStringLiteral("--no-pager")}, &m_kernel);
}

void Hardware::judge()
{
    m_parts = pci(m_pci, m_kernel) + usb();
    /* Apple's laptops of 2016 and 2017 have a chip that the driver takes, and
       amplifiers behind it that it does not know how to wake. Everything says
       it is playing and nothing is heard. */
    const bool apple = m_computer.contains(QLatin1String("Apple"));
    for (const QFileInfo &card : QDir(QStringLiteral("/proc/asound")).entryInfoList({QStringLiteral("card[0-9]*")}, QDir::Dirs))
        for (const QFileInfo &codec : QDir(card.filePath()).entryInfoList({QStringLiteral("codec#*")}, QDir::Files)) {
            const QString chip = line(codec.filePath()).section(u':', 1).trimmed();
            if (chip.isEmpty() || chip.contains(QLatin1String("HDMI")))
                continue;
            const bool mute = apple && chip.contains(QLatin1String("CS8409"));
            m_parts.append(QVariantMap{{"kind", "Speakers"}, {"glyph", "volume"}, {"title", chip}, {"driver", "snd_hda_intel"},
                {"state", mute ? "silent" : "ok"},
                {"note", mute ? "This chip is found, and its speakers and microphone stay silent: the system has no driver for them yet. Sound over USB or Bluetooth is not affected." : ""}});
        }
    static const QStringList order{"Speakers", "Sound", "Camera", "Wi-Fi", "Bluetooth", "Network", "Graphics", "Fingerprint", "Card reader", "Storage", "Input", "Other"};
    std::stable_sort(m_parts.begin(), m_parts.end(), [](const QVariant &a, const QVariant &b) {
        const auto rank = [](const QVariant &v) {
            const QVariantMap m = v.toMap();
            return order.indexOf(m.value(QStringLiteral("kind")).toString()) + (m.value(QStringLiteral("state")) == QLatin1String("ok") ? 100 : 0);
        };
        return rank(a) < rank(b);
    });
    m_troubles = 0;
    for (const QVariant &v : std::as_const(m_parts))
        m_troubles += v.toMap().value(QStringLiteral("state")).toString() != QLatin1String("ok");
    m_looking = false;
    emit changed();
}

QString Hardware::report()
{
    QString t = QStringLiteral("Symbiote OS hardware report\n\nComputer: %1\nBoard: %2\nKernel: %3\n\n")
                    .arg(m_computer, line(QStringLiteral("/sys/class/dmi/id/board_name")), QSysInfo::kernelVersion());
    for (const QVariant &v : std::as_const(m_parts)) {
        const QVariantMap p = v.toMap();
        t += QStringLiteral("%1: %2\n    driver: %3, state: %4 %5\n").arg(p.value(QStringLiteral("kind")).toString(), p.value(QStringLiteral("title")).toString(),
             p.value(QStringLiteral("driver")).toString().isEmpty() ? QStringLiteral("none") : p.value(QStringLiteral("driver")).toString(),
             p.value(QStringLiteral("state")).toString(), p.value(QStringLiteral("note")).toString());
    }
    const auto ask = [](const QString &tool, const QStringList &args) {
        QProcess p;
        p.start(tool, args);
        return p.waitForFinished(3000) ? QString::fromUtf8(p.readAllStandardOutput()) : QString();
    };
    QFile cards(QStringLiteral("/proc/asound/cards"));
    t += QStringLiteral("\nSound cards:\n") + (cards.open(QIODevice::ReadOnly) ? QString::fromUtf8(cards.readAll()) : QString());
    t += QStringLiteral("\nSound system:\n") + ask(QStringLiteral("wpctl"), {QStringLiteral("status")});
    t += QStringLiteral("\nEverything on the board:\n") + m_pci;
    // Lines about sound, firmware and what failed. Not the whole log: it has names and addresses.
    static const QRegularExpression about(QStringLiteral("snd|sof|hda|audio|firmware|ucode|uvcvideo|camera|failed|error"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression address(QStringLiteral("\\b(?:[0-9a-f]{2}:){5}[0-9a-f]{2}\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression serial(QStringLiteral("serial\\w*[:= ]+\\S+"), QRegularExpression::CaseInsensitiveOption);
    t += QStringLiteral("\nWhat the kernel said about it:\n");
    int lines = 0;
    for (QString l : m_kernel.split(u'\n'))
        if (about.match(l).hasMatch() && ++lines < 400)
            t += l.replace(address, QStringLiteral("xx:xx")).replace(serial, QStringLiteral("serial removed")) + u'\n';

    const QString to = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Hardware report.txt");
    QDir().mkpath(QFileInfo(to).path());
    QSaveFile f(to);
    const QByteArray b = t.toUtf8();
    return f.open(QIODevice::WriteOnly) && f.write(b) == b.size() && f.commit() ? to : QString();
}
