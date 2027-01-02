#include "Starter.h"

#include "apps/Desk.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QStandardPaths>
#include <QUrl>

#define s QStringLiteral

Starter::Starter(QObject *parent) : QObject(parent)
{
    QDBusConnection::sessionBus().registerObject(s("/start"), this, QDBusConnection::ExportScriptableSlots);
}

Desk *Starter::desk()
{
    if (!m_desk) {
        m_desk = new Desk(this);
        connect(m_desk, &Desk::trouble, this, &Starter::trouble);
    }
    return m_desk;
}

bool Starter::held() { return qEnvironmentVariableIsSet("SYMBIOTE_HELD"); }

bool Starter::ask(const char *what, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(s("org.symbiote.Shell"), s("/start"), s("org.symbiote.Start"), QString::fromLatin1(what));
    m.setArguments(args);
    // Waited for: the window may be closed right after.
    const QDBusMessage r = QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
    return r.type() == QDBusMessage::ReplyMessage && r.arguments().value(0).toBool();
}

static bool files(const QStringList &paths)
{
    return std::all_of(paths.begin(), paths.end(), [](const QString &p) { return p.startsWith(u'/') && !p.contains(QChar(0)); });
}

bool Starter::fitting(const QString &app, const QStringList &args)
{
    // Not the ones that take what they are told for more than a file to show.
    static const QStringList ours{s("files"), s("editor"), s("pictures"), s("player"), s("reader"), s("archive"), s("fonts"), s("store"),
                                  s("writer"), s("sheet"), s("slides"), s("calendar"), s("notes"), s("disks")};
    static const QStringList words{s("--select"), s("--add"), s("--extract-here")};
    const bool word = !args.isEmpty() && words.contains(args[0]);
    return ours.contains(app) && files(word ? args.mid(1) : args);
}

bool Starter::installed(const QString &file)
{
    if (!file.endsWith(QLatin1String(".desktop"))) return false;
    const QString real = QFileInfo(file).canonicalFilePath();
    if (real.isEmpty()) return false;
    bool there = false;
    QStringList roots = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    // What is in there from Flatpak is links into its own folder.
    roots << s("/var/lib/flatpak") << QDir::homePath() + s("/.local/share/flatpak");
    for (const QString &r : std::as_const(roots)) {
        const QString root = QFileInfo(r).canonicalFilePath();
        there = there || (!root.isEmpty() && real.startsWith(root + u'/'));
    }
    QFile f(real);
    if (!there || !f.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &l : f.read(1 << 18).split('\n'))
        if (l.trimmed() == "Terminal=true") return false;       // a shell, or something that has one
    return true;
}

bool Starter::page(const QString &url)
{
    const QUrl u(url, QUrl::StrictMode);
    const QString k = u.scheme();
    return u.isValid() && (((k == s("http") || k == s("https")) && !u.host().isEmpty()) || k == s("mailto"));
}

bool Starter::App(const QString &name, const QStringList &args)
{
    if (!fitting(name, args)) return false;
    desk()->app(name, args);
    return true;
}

bool Starter::With(const QString &file, const QStringList &paths)
{
    if (!installed(file) || !files(paths)) return false;
    for (const QString &p : paths)
        if (Desk::program(QMimeDatabase().mimeTypeForFile(p).name())) return false;     // some open a program by running it
    desk()->openWith(file, paths);
    return true;
}

bool Starter::Open(const QString &path)
{
    if (!files({path})) return false;
    desk()->open(path);
    return true;
}

bool Starter::Page(const QString &url)
{
    return page(url) && QDesktopServices::openUrl(QUrl(url, QUrl::StrictMode));
}

bool Starter::Send(const QStringList &paths)
{
    if (paths.isEmpty() || !files(paths)) return false;
    desk()->sendWithDrop(paths);
    return true;
}
