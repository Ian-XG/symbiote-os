#include "AppLauncher.h"
#include <QDateTime>

#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QTimer>
#include <QSet>
#include <QUrl>

#include <csignal>
#include <utility>
#include <fcntl.h>
#include <unistd.h>

/* How long an application may take to put something on screen before the shell
   stops claiming it is still starting. Generous on purpose: reporting
   "started" while the user still sees nothing is the failure this exists to
   prevent, and an indicator that lingers is cheaper than one that lies. */
static constexpr int STARTING_GRACE_MS = 12000;

/** Where programs say that they are there, the first one first. */
static QStringList entryDirs()
{
    return {
        QDir::homePath() + QStringLiteral("/.local/share/applications"),
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
        QStringLiteral("/var/lib/flatpak/exports/share/applications"),
        QStringLiteral("/usr/local/share/applications"),
        QStringLiteral("/usr/share/applications")
    };
}

AppLauncher::AppLauncher(QObject *parent) : QObject(parent)
{
    m_catalog = {
        // Built into the shell: no binary, so nothing to look for on PATH.
        {"settings", {"", {}}},
        {"files",    {"symbiote-app", {"files"}}},
        /* Our own launcher, not Debian's. Theirs calls xhost, which is not
           installed, then pkexec, which strips the Wayland environment
           Calamares needs -- it opened no window at all. */
        {"install",  {"symbiote-install", {}}},
        {"terminal", {"foot", {}}},
        {"browser",  {"firefox", {}}},
        {"trash",    {"symbiote-app", {"files", "trash:"}}},
        // CLI tools open inside a terminal that stays after the command exits,
        // rather than flashing a window and vanishing.
        {"nmap",     {"foot", {"-T", "nmap", "sh", "-c", "nmap --help; exec ${SHELL:-sh}"}}},
        {"vuln",     {"foot", {"-T", "Lynis", "sh", "-c", "lynis show help 2>&1 | head -20; exec ${SHELL:-sh}"}}},
        {"monitor",  {"symbiote-app", {"monitor"}}},
        {"editor",     {"symbiote-app", {"editor"}}},
        {"pictures",   {"symbiote-app", {"pictures"}}},
        {"calculator", {"symbiote-app", {"calculator"}}},
        {"scan",       {"symbiote-app", {"scan"}}},
        {"backup",     {"symbiote-app", {"backup"}}},
        {"store",      {"symbiote-app", {"store"}}},
        {"writer", {"symbiote-app", {"writer"}}},
        {"sheet", {"symbiote-app", {"sheet"}}},
        {"slides", {"symbiote-app", {"slides"}}},
        {"clock", {"symbiote-app", {"clock"}}},
        {"notes", {"symbiote-app", {"notes"}}},
        {"calendar", {"symbiote-app", {"calendar"}}},
        {"player", {"symbiote-app", {"player"}}},
        {"reader", {"symbiote-app", {"reader"}}},
        {"archive", {"symbiote-app", {"archive"}}},
        {"fonts", {"symbiote-app", {"fonts"}}},
        {"disks", {"symbiote-app", {"disks"}}},
        {"camera", {"symbiote-app", {"camera"}}},
        {"movein", {"symbiote-app", {"movein"}}},
        {"survival", {"symbiote-app", {"survival"}}},
        /* Ollama has no interface of its own; the terminal client is the
           interface. Listing the models first turns an empty prompt into
           something you can act on. */
        {"ollama",   {"foot", {"-T", "Local Models", "sh", "-c",
                               "ollama list 2>/dev/null || echo 'ollama is not running — "
                               "sudo systemctl start ollama'; echo; "
                               "echo 'Pull a model:  ollama pull llama3.2'; "
                               "echo 'Then talk to it:  ollama run llama3.2'; echo; "
                               "exec ${SHELL:-sh}"}}},
        /* PentAI asks for a provider and a key on first run, so it opens in a
           terminal that stays after it exits — otherwise the wizard would
           flash past and the window would vanish. */
        {"pentai",   {"foot", {"-T", "PentAI", "sh", "-c",
                               "pentai; echo; echo '[PentAI exited]'; exec ${SHELL:-sh}"}}},
        {"hermes",   {"foot", {"-T", "Hermes", "sh", "-c",
                               "hermes; echo; echo '[Hermes exited]'; exec ${SHELL:-sh}"}}},
        {"firewall", {"foot", {"-T", "Firewall", "sh", "-c", "sudo nft list ruleset 2>&1 | head -40; exec ${SHELL:-sh}"}}},
    };

    // A window's own name, for the programs with a tile of the shell's own.
    for (const auto &[window, id] : std::initializer_list<std::pair<const char *, const char *>>{
             {"foot", "terminal"}, {"footclient", "terminal"},
             {"org.codeberg.dnkl.foot", "terminal"},
             {"firefox", "browser"}, {"firefox-esr", "browser"}, {"navigator", "browser"},
             {"calamares", "install"}, {"io.calamares.calamares", "install"},
             {"symbiote.files", "files"}, {"symbiote.editor", "editor"},
             {"symbiote.pictures", "pictures"}, {"symbiote.monitor", "monitor"},
             {"symbiote.calculator", "calculator"}, {"symbiote.scan", "scan"}, {"symbiote.backup", "backup"}, {"symbiote.store", "store"},
             {"symbiote.writer", "writer"}, {"symbiote.sheet", "sheet"}, {"symbiote.slides", "slides"},
             {"symbiote.clock", "clock"}, {"symbiote.notes", "notes"}, {"symbiote.calendar", "calendar"}, {"symbiote.player", "player"}, {"symbiote.reader", "reader"}, {"symbiote.archive", "archive"}, {"symbiote.fonts", "fonts"}, {"symbiote.disks", "disks"}, {"symbiote.camera", "camera"}, {"symbiote.movein", "movein"}, {"symbiote.survival", "survival"}})
        m_byWindow.insert(QString::fromLatin1(window), {{"id", QString::fromLatin1(id)}});

    m_ownWindows = m_byWindow;
    scanDesktopEntries();
    scanCommandLineTools();

    /* Programs come and go while the desktop is up: from the Store, from apt,
       from an installer of their own. They come in many steps, so it waits for
       the last one. */
    auto *settle = new QTimer(this);
    settle->setSingleShot(true);
    settle->setInterval(900);
    connect(settle, &QTimer::timeout, this, &AppLauncher::refresh);
    connect(&m_entries, &QFileSystemWatcher::directoryChanged, settle, qOverload<>(&QTimer::start));
    watchEntries();

    /* What programs print goes to files in memory. One that never stops
       talking must not fill it. */
    auto *sweep = new QTimer(this);
    connect(sweep, &QTimer::timeout, this, [this] {
        for (const QString &id : m_open.uniqueKeys()) {
            const QString log = logFor(id);
            if (QFileInfo(log).size() > 1024 * 1024)
                QFile::resize(log, 0);
        }
    });
    sweep->start(60000);
}

void AppLauncher::watchEntries()
{
    for (const QString &dir : entryDirs())
        if (QFileInfo::exists(dir) && !m_entries.directories().contains(dir))
            m_entries.addPath(dir);
}

void AppLauncher::refresh()
{
    const QVariantList apps = std::exchange(m_discovered, {});
    const QVariantList tools = std::exchange(m_tools, {});
    m_toolCategories.clear();
    m_byWindow = m_ownWindows;
    scanDesktopEntries();
    scanCommandLineTools();
    watchEntries();     // the Store's is not there before its first program
    if (apps != m_discovered || tools != m_tools)
        emit catalogChanged();
}

/* ── how the launcher decides what something is ────────────────────────────
 *
 * Two axes, and they answer two different questions.
 *
 * `kind` is "app" or "tool": is this something you use, or something you point
 * at a target? A launcher that mixes a text editor in with a password cracker
 * on one alphabetical wall makes both harder to find.
 *
 * `category` is where a tool sits within that: what job it does, not what it is
 * called. An operator looking for a way to see traffic on the wire does not
 * know in advance whether this machine has tcpdump, tshark or both.
 *
 * The categories are the phases of an attack, in the order one happens, with
 * the names MITRE ATT&CK gives them.
 * Filing by kind of program ("web", "database") asks the operator to know what
 * a tool is before they can find it; filing by phase only asks what they are
 * trying to do next.
 */
namespace {

const char *const TOOL_CATEGORY_ORDER[] = {
    "Reconnaissance",       // what is out there, asked from outside
    "Initial access",       // the way in
    "Credential access",    // passwords, hashes and whoever is holding them
    "Discovery",            // what is on this network, seen from inside
    "Wireless",
    "Command and control",  // keeping and routing the connection
    "Reversing",
    "Forensics",
    "Defense",              // this machine's own posture
    "Local AI",             // PentAI and Ollama: a terminal, like the rest
    "Other",
};

bool contains(const QString &hay, std::initializer_list<const char *> needles)
{
    for (const char *n : needles)
        if (hay.contains(QLatin1String(n)))
            return true;
    return false;
}

/* For names short enough to turn up inside other words. "evince" contains
   "nc", and a document viewer filed under command and control is not a joke
   anyone enjoys twice. */
bool isOne(const QString &name, std::initializer_list<const char *> names)
{
    for (const char *n : names)
        if (name == QLatin1String(n))
            return true;
    return false;
}

/* The security category a program belongs to, or an empty string when it is an
   ordinary application. Matched on the binary name first, because that is the
   one identifier that does not change between distributions. */
QString toolCategory(const QString &bin, const QString &categories, const QString &name)
{
    const QString b = bin.toLower();
    const QString c = categories.toLower();
    const QString n = name.toLower();

    /* Discovery before reconnaissance: "traceroute" and the scanners that only
       work on the local segment would otherwise be caught by the shorter names
       in the list after it. */
    if (contains(b, {"netdiscover", "arp-scan", "nbtscan", "traceroute", "fping",
                     "smbclient", "onesixtyone", "snmpwalk", "wireshark", "tshark",
                     "tcpdump", "ettercap", "bettercap", "dsniff", "mitmproxy",
                     "netsniff", "driftnet", "sslsplit", "sslstrip", "arpspoof"})
        || contains(n, {"network discovery"}))
        return QStringLiteral("Discovery");

    if (isOne(b, {"dig", "host"})
        || contains(b, {"nmap", "zenmap", "masscan", "whois", "nslookup",
                     "dnsenum", "dnsrecon", "fierce", "theharvester",
                     "recon-ng", "amass", "sublist3r", "nikto", "openvas",
                     "nuclei", "wpscan", "legion", "vulscan", "dirb", "gobuster",
                     "ffuf", "feroxbuster", "wfuzz", "zaproxy", "whatweb",
                     "wafw00f", "skipfish"})
        || contains(n, {"port scan", "dns lookup", "vulnerability"}))
        return QStringLiteral("Reconnaissance");

    if (contains(b, {"searchsploit", "sqlmap", "sqlninja", "jsql", "burp",
                     "commix", "cadaver", "davtest", "msfconsole", "msfvenom",
                     "metasploit", "armitage", "beef", "exploitdb", "sqlbrute",
                     "routersploit", "setoolkit", "social-engineer"}))
        return QStringLiteral("Initial access");

    if (contains(b, {"hydra", "john", "hashcat", "medusa", "ncrack", "crunch",
                     "cewl", "hashid", "ophcrack", "chntpw", "patator",
                     "hash-identifier", "rsmangler", "wordlists", "responder",
                     "mimikatz"}))
        return QStringLiteral("Credential access");

    if (contains(b, {"aircrack", "airodump", "aireplay", "airmon", "airbase",
                     "kismet", "reaver", "bully", "wifite", "fern", "mdk4",
                     "hcxdumptool", "hcxtools", "pixiewps", "macchanger"}))
        return QStringLiteral("Wireless");

    if (isOne(b, {"openvpn", "wg", "wg-quick"}))
        return QStringLiteral("Defense");

    if (contains(b, {"powersploit", "empire", "weevely", "chisel", "socat",
                     "netcat", "ncat", "rlwrap", "pwncat", "proxychains",
                     "torbrowser", "obfs4proxy", "sshuttle"})
        || isOne(b, {"nc", "tor"}))
        return QStringLiteral("Command and control");

    if (isOne(b, {"r2", "edb"})
        || contains(b, {"ghidra", "radare2", "gdb", "objdump", "cutter",
                     "hexedit", "ltrace", "strace", "jadx", "apktool",
                     "binwalk", "hopper"}))
        return QStringLiteral("Reversing");

    if (contains(b, {"autopsy", "sleuthkit", "volatility", "foremost", "scalpel",
                     "testdisk", "photorec", "bulk_extractor", "dc3dd",
                     "guymager", "exiftool", "steghide", "ddrescue"}))
        return QStringLiteral("Forensics");

    if (isOne(b, {"nft"})
        || contains(b, {"iptables", "ufw", "gufw", "firewalld", "aa-status",
                     "apparmor", "fail2ban", "clamav", "rkhunter", "chkrootkit",
                     "cryptsetup", "lynis"}))
        return QStringLiteral("Defense");

    /* A desktop entry that declares itself Security but names nothing we
       recognise is still a tool — better in Other than filed as an ordinary
       application, where nobody hunting for it would look. */
    if (contains(c, {"security", "pentest", "forensic"}))
        return QStringLiteral("Other");

    return QString();
}

} // namespace

/* Find a real icon file for an application.
 *
 * What the system brings itself — files, terminal, settings, power — is drawn
 * on the shell's own pixel grid. Everybody else's program keeps the icon it is
 * known by, in its own colours: nobody has to learn a new sign for Wireshark.
 *
 * A deliberately small XDG icon lookup: the themes in preference order, then
 * the sizes, then the legacy pixmaps directory. PNG before SVG, since PNG
 * needs no extra Qt plugin to load.
 */
QString AppLauncher::findIcon(const QString &name) const
{
    if (name.isEmpty())
        return QString();

    // An absolute path in Icon= is allowed and means exactly what it says.
    if (name.startsWith(QLatin1Char('/')))
        return QFile::exists(name) ? name : QString();

    static const QStringList themes = {
        QStringLiteral("hicolor"), QStringLiteral("Adwaita"),
        QStringLiteral("gnome"), QStringLiteral("breeze")
    };
    // Largest first: these are drawn at 24-30px but on a 2x panel that is 60.
    static const QStringList sizes = {
        QStringLiteral("128x128"), QStringLiteral("96x96"),
        QStringLiteral("64x64"), QStringLiteral("48x48"),
        QStringLiteral("scalable"), QStringLiteral("32x32")
    };
    static const QStringList exts = {
        QStringLiteral("png"), QStringLiteral("svg"), QStringLiteral("xpm")
    };
    static const QStringList roots = {
        QStringLiteral("/usr/share/icons"),
        QStringLiteral("/usr/local/share/icons"),
        QDir::homePath() + QStringLiteral("/.local/share/icons"),
        // What the Store brought.
        QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/icons"),
        QStringLiteral("/var/lib/flatpak/exports/share/icons")
    };

    for (const QString &root : roots) {
        for (const QString &theme : themes) {
            for (const QString &size : sizes) {
                for (const QString &ext : exts) {
                    const QString path = QStringLiteral("%1/%2/%3/apps/%4.%5")
                                             .arg(root, theme, size, name, ext);
                    if (QFile::exists(path))
                        return path;
                }
            }
        }
    }

    for (const QString &ext : exts) {
        const QString path = QStringLiteral("/usr/share/pixmaps/%1.%2").arg(name, ext);
        if (QFile::exists(path))
            return path;
    }

    /* The hacking tools. Hardly any of them installs an icon, so these come
       with the system; see the README beside them for whose they are. */
    const QString ours = QStringLiteral("/usr/share/symbiote/tool-icons/%1.png").arg(name);
    if (QFile::exists(ours))
        return ours;

    return QString();
}

/* Pick one of the shell's drawn glyphs for a discovered application.
 *
 * Everything here is drawn in the same line vocabulary — no theme icons, no
 * colour — so hundreds of entries would otherwise all wear the same window
 * outline and the grid would be a wall of identical squares. Categories come
 * from the desktop entry itself and are the closest thing to a declared
 * purpose; the binary name catches the well-known tools whose categories are
 * too generic to help.
 */
static QString glyphFor(const QString &bin, const QString &categories,
                        const QString &name)
{
    const QString c = categories.toLower();
    const QString b = bin.toLower();
    const QString n = name.toLower();

    auto any = [](const QString &hay, std::initializer_list<const char *> needles) {
        for (const char *nd : needles)
            if (hay.contains(QLatin1String(nd)))
                return true;
        return false;
    };

    if (any(b, {"nmap", "zenmap", "wireshark", "tshark", "tcpdump", "masscan",
                "netdiscover", "kismet"})
        || any(n, {"scan", "packet", "capture"}))
        return QStringLiteral("radar");

    if (any(b, {"nikto", "sqlmap", "dirb", "gobuster", "hydra", "john",
                "hashcat", "metasploit", "burp"})
        || any(n, {"vuln", "exploit", "crack", "brute"}))
        return QStringLiteral("bug");

    if (any(b, {"ufw", "gufw", "firewall", "openvpn", "wireguard", "proxychains"})
        || any(c, {"security"}))
        return QStringLiteral("shield");

    if (any(b, {"foot", "xterm", "alacritty", "kitty", "konsole", "gnome-terminal"})
        || any(c, {"terminalemulator"}))
        return QStringLiteral("terminal");

    if (any(b, {"firefox", "chromium", "chrome", "epiphany", "brave"})
        || any(c, {"webbrowser"}))
        return QStringLiteral("browser");

    if (any(b, {"nautilus", "thunar", "dolphin", "pcmanfm", "nemo"})
        || any(c, {"filemanager"}))
        return QStringLiteral("files");

    if (any(b, {"htop", "top", "gnome-system-monitor", "baobab"})
        || any(c, {"monitor"}))
        return QStringLiteral("pulse");

    if (any(c, {"settings", "preferences", "hardwaresettings"}))
        return QStringLiteral("settings");

    // Nothing recognised: the plain window outline.
    return QStringLiteral("app");
}

/* Reads the freedesktop desktop-entry files. Deliberately a small parser
   rather than a dependency: the fields that matter here are Name, Exec, and
   the two flags that say "do not show me". */
void AppLauncher::scanDesktopEntries()
{
    /* Highest precedence first. This used to run the other way round, which
       looks harmless and is not: freedesktop says a file in the home directory
       replaces the system one of the same name, and scanning the system first
       meant the system copy was already registered by the time the override
       was read. Every user override was silently ignored — including the ones
       whose whole purpose is to say NoDisplay=true and hide an entry. */
    const QStringList dirs = entryDirs();

    /* Programs the shell already has a tile for, under its own name and drawing.
       Their desktop entries put a second one beside it: Files and Files, Firefox
       and Firefox ESR. Matched on the whole command, so an entry that opens
       something else in the same program still gets its tile. */
    static const QSet<QString> builtIn = {
        QStringLiteral("foot"), QStringLiteral("firefox"), QStringLiteral("firefox-esr"),
        QStringLiteral("symbiote-install"), QStringLiteral("foot -T PentAI pentai"),
        QStringLiteral("foot -T Hermes hermes"),
    };

    QSet<QString> seen;
    for (const QString &dir : dirs) {
        const QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.desktop")},
                                                            QDir::Files);
        for (const QFileInfo &fi : files) {
            QFile f(fi.absoluteFilePath());
            if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
                continue;

            QString name, exec, categories, iconName, keywords, generic, wmClass;
            bool hidden = false, inDesktopEntry = false, inTerminal = false;

            /* The desktop-entry ID, which is what precedence and de-duplication
               are defined on — not the Name. Keying on the Name meant two
               unrelated programs that happen to share one lost a coin toss,
               and an override never matched the entry it was overriding. */
            const QString id = fi.completeBaseName();
            if (seen.contains(id))
                continue;
            QTextStream in(&f);
            while (!in.atEnd()) {
                const QString line = in.readLine().trimmed();
                if (line.startsWith(QLatin1Char('['))) {
                    // Only the main group; the Actions groups have their own Name/Exec.
                    inDesktopEntry = (line == QLatin1String("[Desktop Entry]"));
                    continue;
                }
                if (!inDesktopEntry)
                    continue;
                if (line.startsWith(QLatin1String("Name=")) && name.isEmpty())
                    name = line.mid(5);
                else if (line.startsWith(QLatin1String("Exec=")) && exec.isEmpty())
                    exec = line.mid(5);
                else if (line.startsWith(QLatin1String("Categories=")))
                    categories = line.mid(11);
                else if (line.startsWith(QLatin1String("Icon=")) && iconName.isEmpty())
                    iconName = line.mid(5);
                /* Searchable synonyms. Without these the filter matched only
                   the program's own name, so "terminal" found nothing — the
                   terminal here is called foot — and neither did "browser",
                   "pdf" or "archive". Every one of those words is already in
                   the desktop entry; nothing was reading them. */
                else if (line.startsWith(QLatin1String("Keywords=")) && keywords.isEmpty())
                    keywords = line.mid(9);
                else if (line.startsWith(QLatin1String("GenericName=")) && generic.isEmpty())
                    generic = line.mid(12);
                else if (line.startsWith(QLatin1String("StartupWMClass=")))
                    wmClass = line.mid(15);
                else if (line == QLatin1String("Terminal=true"))
                    inTerminal = true;
                else if (line == QLatin1String("NoDisplay=true")
                         || line == QLatin1String("Hidden=true"))
                    hidden = true;
                else if (line.startsWith(QLatin1String("Type="))
                         && line.mid(5) != QLatin1String("Application"))
                    hidden = true;
            }

            /* Its windows are its own whether or not it is listed. The first
               to claim a name keeps it, so an override wins here too. */
            const auto claim = [this](const QString &window, const QVariantMap &row) {
                if (!window.isEmpty() && !m_byWindow.contains(window.toLower()))
                    m_byWindow.insert(window.toLower(), row);
            };

            if (hidden) {
                if (!name.isEmpty()) {
                    const QVariantMap row{{"id", QStringLiteral("window:") + id}, {"title", name},
                                          {"icon", findIcon(iconName)}, {"glyph", QStringLiteral("app")}};
                    claim(wmClass, row);
                    claim(id, row);
                }
                /* Claim the ID anyway. An override whose entire content is
                   NoDisplay=true exists to bury the system entry, and letting
                   the system copy through afterwards would defeat it. */
                seen.insert(id);
                continue;
            }
            if (name.isEmpty() || exec.isEmpty())
                continue;

            /* Strip the field codes (%f, %U, …). They are placeholders for
               files being opened, and passing them through literally makes the
               program receive an argument called "%U". */
            exec.remove(QRegularExpression(QStringLiteral("%[a-zA-Z]")));
            exec = exec.trimmed();
            if (exec.isEmpty())
                continue;

            // The binary has to exist; a stale entry is worse than no entry.
            const QString bin = exec.split(QLatin1Char(' '), Qt::SkipEmptyParts).value(0);
            if (QStandardPaths::findExecutable(bin).isEmpty())
                continue;

            seen.insert(id);
            if (builtIn.contains(exec.section(QLatin1Char('/'), -1)) || bin == QLatin1String("symbiote-app"))
                continue;

            QVariantMap row;
            row["id"] = QStringLiteral("xdg:") + id;
            row["title"] = name;
            row["short"] = name;
            row["exec"] = exec;
            row["terminal"] = inTerminal;
            row["categories"] = categories;
            /* Everything the filter may match on besides the name, flattened
               into one string. Semicolons are separators in a desktop entry;
               spaces here so a search for one word does not have to know it. */
            row["search"] = QString(keywords + QLatin1Char(';') + generic + QLatin1Char(';') + bin)
                                .replace(QLatin1Char(';'), QLatin1Char(' ')).simplified();
            row["glyph"] = glyphFor(bin, categories, name);
            // Empty when the theme has nothing: QML falls back to the glyph.
            row["icon"] = findIcon(iconName);
            row["code"] = bin.section(QLatin1Char('/'), -1).left(8).toUpper();

            const QString cat = toolCategory(bin, categories, name);
            row["kind"] = cat.isEmpty() ? QStringLiteral("app") : QStringLiteral("tool");
            row["category"] = cat;

            m_discovered.append(row);
            claim(wmClass, row);
            claim(id, row);
            // Of what the Store brought, all are started by the same program.
            if (bin.section(QLatin1Char('/'), -1) != QLatin1String("flatpak"))
                claim(bin.section(QLatin1Char('/'), -1), row);
        }
    }

    std::sort(m_discovered.begin(), m_discovered.end(),
              [](const QVariant &a, const QVariant &b) {
        return a.toMap()["title"].toString() < b.toMap()["title"].toString();
    });
}

/* The tools you type.
 *
 * Nearly every program in security.list.chroot ships no desktop entry, because
 * it has no window: nmap, sqlmap, hydra, aircrack-ng, tcpdump. Built purely
 * from .desktop files the launcher showed a distribution advertised as being
 * for security work with essentially no security tools in it — they were all
 * installed, and all invisible.
 *
 * Each entry names the binary to look for, where it belongs, and a probe: the
 * harmless invocation that prints its usage, so the terminal opens with the
 * tool's own help rather than a bare prompt. Nothing here is run at scan time;
 * the probe is the command the window starts with when the tile is clicked.
 *
 * Anything not installed is simply absent — the list is filtered against PATH,
 * so an image built without a package does not advertise it.
 */
void AppLauncher::scanCommandLineTools()
{
    struct Tool {
        const char *bin;
        const char *title;
        const char *category;
        const char *glyph;
        const char *probe;      // empty: just open a shell with the tool ready
        /* The icon this tool ships, when it ships one. Wireshark, Ghidra and
           Zenmap install a real icon into the theme and are recognised by it;
           the shell's drawn glyphs are for its own furniture and for the
           hundred tools that have no logo at all. Empty means "look under the
           binary's own name", which is where most of them put it. */
        const char *iconName;
    };

    static const Tool TOOLS[] = {
        // ── reconnaissance ────────────────────────────────────────────────────
        {"nmap",        "nmap",         "Reconnaissance",      "radar",    "nmap --help", "nmap"},
        {"masscan",     "masscan",      "Reconnaissance",      "radar",    "masscan --help 2>&1 | head -40", ""},
        {"whois",       "whois",        "Reconnaissance",      "radar",    "whois --help 2>&1 | head -20", ""},
        {"dig",         "dig",          "Reconnaissance",      "radar",    "dig -h 2>&1 | head -30", ""},
        {"host",        "host",         "Reconnaissance",      "radar",    "host 2>&1 | head -20", ""},
        {"dnsrecon",    "dnsrecon",     "Reconnaissance",      "radar",    "dnsrecon --help 2>&1 | head -30", ""},
        {"dnsenum",     "dnsenum",      "Reconnaissance",      "radar",    "dnsenum --help 2>&1 | head -30", ""},
        {"theHarvester", "theharvester", "Reconnaissance",      "radar",    "theHarvester --help 2>&1 | head -35", ""},
        {"nikto",       "nikto",        "Reconnaissance",      "radar",    "nikto -Help 2>&1 | head -30", ""},
        {"wapiti",      "wapiti",       "Reconnaissance",      "radar",    "wapiti --help 2>&1 | head -30", ""},
        {"sslscan",     "sslscan",      "Reconnaissance",      "radar",    "sslscan --help 2>&1 | head -30", ""},
        {"dirb",        "dirb",         "Reconnaissance",      "radar",    "dirb 2>&1 | head -25", ""},
        {"gobuster",    "gobuster",     "Reconnaissance",      "radar",    "gobuster --help 2>&1 | head -30", ""},
        {"ffuf",        "ffuf",         "Reconnaissance",      "radar",    "ffuf -h 2>&1 | head -40", ""},
        {"wfuzz",       "wfuzz",        "Reconnaissance",      "radar",    "wfuzz --help 2>&1 | head -35", ""},
        {"whatweb",     "whatweb",      "Reconnaissance",      "radar",    "whatweb --help 2>&1 | head -30", ""},
        // ── initial access ────────────────────────────────────────────────────
        {"sqlmap",      "sqlmap",       "Initial access",      "database", "sqlmap --help 2>&1 | head -40", ""},
        {"searchsploit", "searchsploit", "Initial access",      "bug",      "searchsploit --help 2>&1 | head -30", ""},
        // ── credential access ─────────────────────────────────────────────────
        {"hydra",       "hydra",        "Credential access",   "key",      "hydra -h 2>&1 | head -40", ""},
        {"john",        "john",         "Credential access",   "key",      "john 2>&1 | head -35", ""},
        {"hashcat",     "hashcat",      "Credential access",   "key",      "hashcat --help 2>&1 | head -40", "hashcat"},
        {"medusa",      "medusa",       "Credential access",   "key",      "medusa 2>&1 | head -35", ""},
        {"ncrack",      "ncrack",       "Credential access",   "key",      "ncrack --help 2>&1 | head -30", ""},
        {"crunch",      "crunch",       "Credential access",   "key",      "crunch 2>&1 | head -25", ""},
        {"cewl",        "cewl",         "Credential access",   "key",      "cewl --help 2>&1 | head -30", ""},
        {"responder",   "responder",    "Credential access",   "key",      "responder --help 2>&1 | head -30", ""},
        // ── discovery ─────────────────────────────────────────────────────────
        {"netdiscover", "netdiscover",  "Discovery",           "pulse",    "netdiscover -h 2>&1 | head -25", ""},
        {"arp-scan",    "arp scan",     "Discovery",           "pulse",    "arp-scan --help 2>&1 | head -30", ""},
        {"fping",       "fping",        "Discovery",           "pulse",    "fping -h 2>&1 | head -30", ""},
        {"traceroute",  "traceroute",   "Discovery",           "pulse",    "traceroute --help 2>&1 | head -25", ""},
        {"nbtscan",     "nbtscan",      "Discovery",           "pulse",    "nbtscan 2>&1 | head -25", ""},
        {"smbclient",   "smbclient",    "Discovery",           "pulse",    "smbclient --help 2>&1 | head -30", ""},
        {"wireshark",   "wireshark",    "Discovery",           "pulse",    "", "wireshark"},
        {"tshark",      "tshark",       "Discovery",           "pulse",    "tshark --help 2>&1 | head -35", ""},
        {"tcpdump",     "tcpdump",      "Discovery",           "pulse",    "tcpdump --help 2>&1 | head -30", ""},
        {"ettercap",    "ettercap",     "Discovery",           "pulse",    "ettercap --help 2>&1 | head -30", "ettercap"},
        {"bettercap",   "bettercap",    "Discovery",           "pulse",    "bettercap --help 2>&1 | head -30", ""},
        {"mitmproxy",   "mitmproxy",    "Discovery",           "pulse",    "mitmproxy --help 2>&1 | head -30", ""},
        // ── wireless ──────────────────────────────────────────────────────────
        {"aircrack-ng", "aircrack-ng",  "Wireless",            "wifi",     "aircrack-ng --help 2>&1 | head -35", ""},
        {"airodump-ng", "airodump-ng",  "Wireless",            "wifi",     "airodump-ng --help 2>&1 | head -35", ""},
        {"aireplay-ng", "aireplay-ng",  "Wireless",            "wifi",     "aireplay-ng --help 2>&1 | head -35", ""},
        {"airmon-ng",   "airmon-ng",    "Wireless",            "wifi",     "sudo airmon-ng", ""},
        {"reaver",      "reaver",       "Wireless",            "wifi",     "reaver -h 2>&1 | head -30", ""},
        {"wifite",      "wifite",       "Wireless",            "wifi",     "wifite --help 2>&1 | head -35", ""},
        {"mdk4",        "mdk4",         "Wireless",            "wifi",     "mdk4 --help 2>&1 | head -30", ""},
        {"macchanger",  "macchanger",   "Wireless",            "wifi",     "macchanger --help 2>&1 | head -25", ""},
        // ── command and control ───────────────────────────────────────────────
        {"ncat",        "ncat",         "Command and control", "terminal", "ncat --help 2>&1 | head -35", ""},
        {"nc",          "netcat",       "Command and control", "terminal", "nc -h 2>&1 | head -25", ""},
        {"socat",       "socat",        "Command and control", "terminal", "socat -h 2>&1 | head -30", ""},
        {"rlwrap",      "rlwrap",       "Command and control", "terminal", "rlwrap --help 2>&1 | head -25", ""},
        {"proxychains4", "proxychains",  "Command and control", "terminal", "proxychains4 2>&1 | head -20", ""},
        {"tor",         "tor",          "Command and control", "terminal", "tor --help 2>&1 | head -25", "tor"},
        // ── reversing ─────────────────────────────────────────────────────────
        {"objdump",     "objdump",      "Reversing",           "app",      "objdump --help 2>&1 | head -30", ""},
        {"gdb",         "gdb",          "Reversing",           "app",      "gdb --help 2>&1 | head -25", ""},
        {"ltrace",      "ltrace",       "Reversing",           "app",      "ltrace --help 2>&1 | head -25", ""},
        {"strace",      "strace",       "Reversing",           "app",      "strace --help 2>&1 | head -25", ""},
        {"binwalk",     "binwalk",      "Reversing",           "app",      "binwalk --help 2>&1 | head -35", ""},
        // ── forensics ─────────────────────────────────────────────────────────
        {"foremost",    "foremost",     "Forensics",           "search",   "foremost -h 2>&1 | head -30", ""},
        {"testdisk",    "testdisk",     "Forensics",           "search",   "testdisk /help 2>&1 | head -25", ""},
        {"exiftool",    "exiftool",     "Forensics",           "search",   "exiftool 2>&1 | head -25", ""},
        {"steghide",    "steghide",     "Forensics",           "search",   "steghide --help 2>&1 | head -30", ""},
        // ── defense ───────────────────────────────────────────────────────────
        {"lynis",       "lynis",        "Defense",             "shield",   "lynis show help 2>&1 | head -30", ""},
        {"openvpn",     "openvpn",      "Defense",             "shield",   "openvpn --help 2>&1 | head -30", "openvpn"},
        {"wg",          "wireguard",    "Defense",             "shield",   "wg --help 2>&1 | head -25", ""},
        {"nft",         "nftables firewall", "Defense",             "shield",   "sudo nft list ruleset 2>&1 | head -40", ""},
        {"aa-status",   "apparmor",     "Defense",             "shield",   "sudo aa-status 2>&1 | head -30", ""},
        {"cryptsetup",  "cryptsetup",   "Defense",             "shield",   "cryptsetup --help 2>&1 | head -30", ""},
        // ── local ai ──────────────────────────────────────────────────────────
        /* PentAI and Ollama both install a .desktop entry from their hooks,
           so they are already in the discovered list — but only if the hook
           ran, which needs network at build time. Naming them here as well
           means the launcher lists them even on an image where the entry did
           not get written, and the de-duplication below drops whichever copy
           the discovered list already has. */
        {"pentai",      "pentai",       "Local AI",            "agent",    "pentai", ""},
        {"ollama",      "ollama",       "Local AI",            "agent",    "ollama-setup", ""},
    };

    /* Everything the curated list already covers, so a tool does not appear
       twice under two names.
     *
     * The curated entries do not name their tool as the command — they run
     * `foot -T "Network Scan" sh -c "nmap --help; …"` — so the binary has to be
     * dug out of the arguments. Without this the launcher showed both Network
     * Scan and nmap, which are the same program with two labels. */
    QSet<QString> curated;
    for (auto it = m_catalog.constBegin(); it != m_catalog.constEnd(); ++it) {
        QStringList words = it.value().args;
        words.prepend(it.value().cmd);
        for (const QString &arg : std::as_const(words)) {
            const QStringList tokens = arg.split(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]+")),
                                                 Qt::SkipEmptyParts);
            for (const QString &t : tokens)
                curated.insert(t);
        }
    }

    for (const Tool &t : TOOLS) {
        const QString bin = QString::fromLatin1(t.bin);
        if (QStandardPaths::findExecutable(bin).isEmpty())
            continue;   // not in this image

        /* Its own logo when it ships one. Most CLI tools ship none, and fall
           back to the drawn glyph; the few that do — Wireshark, Ettercap, Tor,
           OpenVPN, Nmap's Zenmap — are recognised by their real icon rather
           than wearing the shell's line art over their own brand. The lookup
           tries the declared name first, then the binary's own name, which is
           where a tool that installs an icon usually files it. */
        QString icon = findIcon(QString::fromLatin1(t.iconName));
        if (icon.isEmpty())
            icon = findIcon(bin);

        QVariantMap row;
        row["id"] = QStringLiteral("cli:") + bin;
        /* Listed under the command itself: it is what gets typed in the
           terminal the tile opens, and what every guide calls it. */
        row["title"] = bin;
        row["short"] = bin;
        row["search"] = QString::fromLatin1(t.title);
        row["glyph"] = QString::fromLatin1(t.glyph);
        row["icon"] = icon;
        row["code"] = bin.left(8).toUpper();
        row["kind"] = QStringLiteral("tool");
        row["category"] = QString::fromLatin1(t.category);
        row["bin"] = bin;
        row["probe"] = QString::fromLatin1(t.probe);
        m_tools.append(row);
    }

    /* Wireshark and anything else with a real window is already in the
       discovered list; it stays there and is dropped from here, so the same
       program is not two tiles that behave differently. */
    for (int i = m_tools.size() - 1; i >= 0; --i) {
        const QString bin = m_tools.at(i).toMap().value("bin").toString();
        bool duplicate = curated.contains(bin);
        if (!duplicate) {
            for (const QVariant &d : std::as_const(m_discovered)) {
                const QString exec = d.toMap().value("exec").toString();
                if (exec.section(QLatin1Char(' '), 0, 0) == bin) {
                    duplicate = true;
                    break;
                }
            }
        }
        if (duplicate)
            m_tools.removeAt(i);
    }

    // The categories that are actually populated, in the order they read in.
    QSet<QString> present;
    for (const QVariant &t : std::as_const(m_tools))
        present.insert(t.toMap().value("category").toString());
    for (const QVariant &d : std::as_const(m_discovered)) {
        const QVariantMap row = d.toMap();
        if (row.value("kind").toString() == QLatin1String("tool"))
            present.insert(row.value("category").toString());
    }
    for (const char *c : TOOL_CATEGORY_ORDER) {
        const QString name = QString::fromLatin1(c);
        if (present.contains(name))
            m_toolCategories.append(name);
    }
}

QStringList AppLauncher::categoryOrder() const
{
    QStringList out;
    for (const char *c : TOOL_CATEGORY_ORDER)
        out.append(QString::fromLatin1(c));
    return out;
}

/* The name a terminal opened for a tool gives its window, so that the taskbar
   shows sqlmap and not one more terminal. "cli:sqlmap" -> "symbiote.cli.sqlmap". */
static QString windowNameFor(const QString &id)
{
    QString n = id;
    n.replace(QLatin1Char(':'), QLatin1Char('.'));
    return QStringLiteral("symbiote.") + n;
}

void AppLauncher::launchInTerminal(const QString &id, const QString &title,
                                   const QString &probe)
{
    /* The shell stays after the command exits. A tool that prints its usage
       and vanishes is worse than useless: the window flashes and the operator
       is left wondering whether anything ran at all. */
    const QString script = probe.isEmpty()
        ? QStringLiteral("exec ${SHELL:-sh}")
        : QStringLiteral("%1; echo; exec ${SHELL:-sh}").arg(probe);
    start(id, title, QStringLiteral("foot"),
          {QStringLiteral("-a"), windowNameFor(id), QStringLiteral("-T"), title,
           QStringLiteral("sh"), QStringLiteral("-c"), script});
}

void AppLauncher::launchCommand(const QString &id, const QString &exec)
{
    /* Split as the desktop entry specification says: a quoted argument is one
       argument. Splitting at every space broke any entry with a path or a
       title in quotation marks. */
    QStringList parts = QProcess::splitCommand(exec);
    if (parts.isEmpty())
        return;
    const QString name = entry(id).value("title", id.section(QLatin1Char(':'), -1)).toString();
    const QString program = parts.takeFirst();
    if (program == QLatin1String("foot") && !parts.contains(QLatin1String("-a")))
        parts = QStringList{QStringLiteral("-a"), windowNameFor(id)} + parts;
    start(id, name, program, parts);
}

QVariantMap AppLauncher::entry(const QString &id) const
{
    for (const QVariantList *list : {&m_tools, &m_discovered})
        for (const QVariant &row : *list)
            if (row.toMap().value("id") == id)
                return row.toMap();
    return {};
}

bool AppLauncher::isInstalled(const QString &id) const
{
    if (!m_catalog.contains(id))
        return false;
    // An empty command means the shell provides it itself.
    if (m_catalog[id].cmd.isEmpty())
        return true;
    return !QStandardPaths::findExecutable(m_catalog[id].cmd).isEmpty();
}

void AppLauncher::launch(const QString &id)
{
    if (!m_catalog.contains(id)) {
        complain(QStringLiteral("Unknown app: %1").arg(id));
        return;
    }
    const Entry &e = m_catalog[id];
    QStringList args = e.args;
    if (e.cmd == QLatin1String("foot") && id != QLatin1String("terminal"))
        args = QStringList{QStringLiteral("-a"), windowNameFor(id)} + args;
    QString name = id;
    name[0] = name[0].toUpper();
    start(id, name, e.cmd, args);
}

// ── starting, and what happens afterwards ──────────────────────────────────

QString AppLauncher::logFor(const QString &id)
{
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty())
        dir = QDir::tempPath();
    dir += QStringLiteral("/symbiote-apps");
    QDir().mkpath(dir);
    QString safe = id;
    safe.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_.-]")), QStringLiteral("_"));
    return dir + QLatin1Char('/') + safe + QStringLiteral(".log");
}

void AppLauncher::complain(const QString &why)
{
    m_lastError = why;
    emit errorChanged();
}

void AppLauncher::start(const QString &id, const QString &name, const QString &program,
                        const QStringList &args)
{
    if (!m_forceNew && m_open.contains(id))
        return;
    if (QStandardPaths::findExecutable(program).isEmpty()) {
        complain(QStringLiteral("%1 is not installed").arg(program));
        return;
    }

    auto *p = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("GDK_BACKEND", "wayland");
    env.insert("QT_QPA_PLATFORM", "wayland");
    /* Chrome and what is built on it keep passwords in the keyring only on the
       desktops they know by name, and in a plain file on all others. */
    if (program.endsWith(QLatin1String("flatpak")))
        env.insert("XDG_CURRENT_DESKTOP", "Symbiote:GNOME");
    p->setProcessEnvironment(env);

    /* To a file; see the top of AppLauncher.h. Added to and not begun again
       while another copy is writing to it. */
    const QString log = logFor(id);
    p->setStandardInputFile(QProcess::nullDevice());
    p->setStandardOutputFile(log, m_open.contains(id) ? QIODevice::Append : QIODevice::Truncate);
    p->setStandardErrorFile(log, QIODevice::Append);

    p->setChildProcessModifier([] {
        ::setsid();
        /* When memory runs out the kernel picks something to kill. It should
           be one program, never the desktop with everything on it. */
        const int fd = ::open("/proc/self/oom_score_adj", O_WRONLY | O_CLOEXEC);
        if (fd >= 0) {
            if (::write(fd, "300", 3) < 0) { /* not allowed: as before, then */ }
            ::close(fd);
        }
    });

    connect(p, &QProcess::errorOccurred, this, [this, id, name, p](QProcess::ProcessError e) {
        // Every other kind also arrives as finished(), which knows more.
        if (e != QProcess::FailedToStart)
            return;
        /* "execve: Input/output error" means the kernel could not read the
           program off the disk. On a live image that is the medium failing,
           not the application — the desktop keeps running because it is
           already in memory, and only new launches die. Saying so is the
           difference between a diagnosis and a riddle. */
        const QString why = p->errorString();
        m_open.remove(id, p);
        if (!m_open.contains(id))
            m_starting.remove(id);
        p->deleteLater();
        complain(why.contains(QLatin1String("Input/output error"))
            ? QStringLiteral("%1 could not be read from the boot medium. "
                             "The USB stick is failing or was flashed "
                             "incompletely — reflash it, ideally on another "
                             "stick.").arg(name)
            : QStringLiteral("%1: %2").arg(name, why));
        emit openChanged();
    });
    connect(p, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
            [this, id, name, p](int code, QProcess::ExitStatus how) {
        ended(p, id, name, code, how == QProcess::CrashExit);
    });

    p->setProperty("startedAt", QDateTime::currentMSecsSinceEpoch());
    m_open.insert(id, p);
    m_starting.insert(id);
    p->start(program, args);

    QTimer::singleShot(STARTING_GRACE_MS, this, [this, id] { appeared(id); });
    emit openChanged();
}

void AppLauncher::appeared(const QString &id)
{
    if (m_starting.remove(id))
        emit openChanged();
}

static bool memoryIsShort()
{
    QFile f(QStringLiteral("/proc/meminfo"));
    if (!f.open(QIODevice::ReadOnly))
        return false;
    double total = 0, left = 0;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const double v = line.simplified().split(' ').value(1).toDouble();
        if (line.startsWith("MemTotal:")) total = v;
        if (line.startsWith("MemAvailable:")) left = v;
    }
    return total > 0 && left / total < 0.12;
}

void AppLauncher::ended(QProcess *p, const QString &id, const QString &name, int code,
                        bool killed)
{
    const bool asked = p->property("closing").toBool();
    m_open.remove(id, p);
    if (!m_open.contains(id))
        m_starting.remove(id);
    p->deleteLater();
    emit openChanged();
    if (asked)
        return;             // closed from the taskbar, which is not a crash

    if (killed) {
        // For a program stopped by a signal, `code` is the signal.
        if (code == SIGKILL || code == SIGTERM) {
            if (memoryIsShort())
                complain(QStringLiteral("%1 was closed because the memory ran out").arg(name));
        } else if (code != SIGHUP && code != SIGINT) {
            complain(QStringLiteral("%1 stopped unexpectedly. Open it again to carry on.").arg(name));
        }
        return;
    }

    // Dying immediately means it never really started; a later exit is the
    // user closing the window, which is not a failure.
    if (code == 0 || p->property("startedAt").toLongLong() + 5000
                         <= QDateTime::currentMSecsSinceEpoch())
        return;
    /* Warnings are not failures. foot writes "compositor does not
       implement the XDG toplevel icon protocol" and "slave exited with
       signal 1 (Hangup)" on an ordinary close, and both were being
       raised as a red banner across the desktop. Keep only lines that
       are not self-declared warnings; if nothing is left, the process
       had nothing to complain about worth showing. */
    QFile f(logFor(id));
    if (!f.open(QIODevice::ReadOnly))
        return;
    f.seek(qMax<qint64>(0, f.size() - 8192));
    QString last;
    for (const QByteArray &line : f.readAll().split('\n')) {
        const QString l = QString::fromUtf8(line).trimmed();
        if (!l.isEmpty() && !l.contains(QLatin1String("warn"), Qt::CaseInsensitive)
            && !l.contains(QLatin1String("info:")))
            last = l.left(200);
    }
    if (!last.isEmpty())
        complain(QStringLiteral("%1: %2").arg(name, last));
}

AppLauncher::~AppLauncher()
{
    /* Let go of them. The destructor of a QProcess kills what it started, and
       the shell going away is no reason for a browser to. */
    for (QProcess *p : std::as_const(m_open)) {
        p->disconnect(this);
        p->setParent(nullptr);
    }
}

QVariantMap AppLauncher::describeWindow(const QString &appId) const
{
    const QString key = appId.toLower();
    if (key.startsWith(QLatin1String("symbiote."))) {
        QString id = appId.mid(9);
        if (id.startsWith(QLatin1String("cli.")) || id.startsWith(QLatin1String("xdg.")))
            id[3] = QLatin1Char(':');
        const QVariantMap row = entry(id);
        if (!row.isEmpty())
            return row;
        if (m_catalog.contains(id))
            return {{"id", id}};
    }
    if (const auto it = m_byWindow.constFind(key); it != m_byWindow.constEnd())
        return *it;
    /* "org.example.Something" is mostly filed under its last part, and a
       program that never set a name goes by that of its binary. */
    if (const auto it = m_byWindow.constFind(key.section(QLatin1Char('.'), -1));
        it != m_byWindow.constEnd())
        return *it;
    QString name = appId.section(QLatin1Char('.'), -1);
    if (!name.isEmpty())
        name[0] = name[0].toUpper();
    QString icon = findIcon(appId);
    return {{"id", QStringLiteral("window:") + appId}, {"title", name},
            {"icon", icon.isEmpty() ? findIcon(key) : icon}, {"glyph", QStringLiteral("app")}};
}

QStringList AppLauncher::openIds() const
{
    /* Unique. A QMultiHash returns one key per value, so three terminals would
       otherwise put three identical tiles in the dock. */
    QStringList out;
    for (const QString &k : m_open.uniqueKeys())
        out << k;
    return out;
}

int AppLauncher::instanceCount(const QString &id) const
{
    return m_open.count(id);
}

void AppLauncher::launchNew(const QString &id)
{
    /* The flag is read by the three launch paths in place of their "already
       running" check. A parameter threaded through all of them would have been
       tidier; this keeps every existing caller working unchanged, and the two
       lines it touches are three functions away, not across the file. */
    m_forceNew = true;
    launch(id);
    m_forceNew = false;
}

void AppLauncher::launchEntry(const QString &id)
{
    /* Whoever asks has already looked for a window to raise. A process without
       one is a program still closing down, or one that hands its windows to an
       older copy, and neither is a reason to do nothing. */
    const QVariantMap row = entry(id);
    m_forceNew = true;
    /* It has no window of its own: Vim, started without a terminal, ended at
       once and the tile seemed to do nothing. */
    if (row.value("terminal").toBool())
        launchInTerminal(id, row.value("title").toString(), row.value("exec").toString());
    else
        launchCommand(id, row.value("exec").toString());
    m_forceNew = false;
}

void AppLauncher::launchTool(const QString &id)
{
    const QVariantMap row = entry(id);
    m_forceNew = true;
    launchInTerminal(id, row.value("title").toString(), row.value("probe").toString());
    m_forceNew = false;
}

void AppLauncher::close(const QString &id)
{
    if (!m_open.contains(id))
        return;
    /* The newest copy. QMultiHash hands back the most recently inserted value
       for a key, which is the window the operator most likely just opened and
       meant to close. */
    QProcess *p = m_open.value(id);
    p->setProperty("closing", true);
    p->terminate();                 // SIGTERM so the app can save
    QTimer::singleShot(3000, p, [p] {
        if (p->state() != QProcess::NotRunning)
            p->kill();
    });
}

void AppLauncher::clearError()
{
    if (m_lastError.isEmpty())
        return;
    m_lastError.clear();
    emit errorChanged();
}
