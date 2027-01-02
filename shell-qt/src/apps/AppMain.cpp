#include "../Awake.h"
#include "Capture.h"
#include "../daily/Diary.h"
#include "../daily/Hours.h"
#include "../daily/Mpris.h"
#include "../daily/Notes.h"
#include "../daily/Player.h"
#include "../daily/Archive.h"
#include "../daily/Fonts.h"
#include "../daily/Gps.h"
#include "../daily/MapView.h"
#include "../daily/Maps.h"
#include "../daily/Models.h"
#include "../daily/Shelf.h"
#include "../daily/Survive.h"
#include "../daily/Disks.h"
#include "../daily/Camera.h"
#include "../daily/Scanner.h"
#include "../daily/MoveIn.h"
#include "../daily/Reader.h"
#include "../daily/Screen.h"
#include "../office/Book.h"
#include "../office/Deck.h"
#include "../office/DeckView.h"
#include "../office/Paper.h"
#include "../office/SheetGrid.h"
#include "../office/PaperView.h"
#include "AppMain.h"

#include "../Greeter.h"
#include "../Lens.h"
#include "../PacedAnimationDriver.h"
#include "../PixelIcons.h"
#include "../PrefsStore.h"
#include "../SystemMonitor.h"
#include "Desk.h"
#include "Elsewhere.h"
#include "Document.h"
#include "Drafts.h"
#include "FileWork.h"
#include "Folder.h"
#include "Pictures.h"
#include "Scan.h"
#include "Backup.h"
#include "Shop.h"
#include "../Printers.h"
#include "Sums.h"
#include "Tasks.h"
#include "Looks.h"
#include "Thumbs.h"

#include <QImageReader>
#include <QQmlApplicationEngine>
#include "../Starter.h"
#include <QDesktopServices>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QQmlContext>
#include <QQmlExpression>
#include <QQuickWindow>
#include <QSocketNotifier>
#include <QTimer>

#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

/* The programs the desktop brings with it: Files, Editor, Pictures, Monitor,
 * Calculator, Scan, Backup, Store. The same executable as the desktop, so that they are
 * drawn by the same code and cost no space of their own, and a process each,
 * so that one falling over is one window gone. */

namespace {

struct Known { const char *name, *type, *title; };
const Known APPS[] = {
    {"files", "FilesApp", "Files"},       {"editor", "EditorApp", "Editor"},
    {"pictures", "PicturesApp", "Pictures"}, {"monitor", "MonitorApp", "Monitor"},
    {"calculator", "CalculatorApp", "Calculator"}, {"scan", "ScanApp", "Scan"},
    {"backup", "BackupApp", "Backup"}, {"store", "StoreApp", "Store"},
    {"capture", "CaptureApp", "Capture"}, {"writer", "WriterApp", "Writer"},
    {"sheet", "SheetApp", "Sheet"},       {"slides", "SlidesApp", "Slides"},
    {"clock", "ClockApp", "Clock"},       {"notes", "NotesApp", "Notes"},
    {"calendar", "CalendarApp", "Calendar"}, {"player", "PlayerApp", "Player"},
    {"reader", "ReaderApp", "Reader"},   {"archive", "ArchiveApp", "Archives"},
    {"fonts", "FontsApp", "Fonts"},
    {"disks", "DisksApp", "Disks"},
    {"camera", "CameraApp", "Camera"}, {"scanner", "ScannerApp", "Paper Scanner"},
    {"movein", "MoveInApp", "Move in"},
    {"survival", "SurvivalApp", "Survival"},
    {"models", "ModelsApp", "Models"},
    {"maps", "MapsApp", "Maps"},
    // Before there is a desktop: run by symbiote-signin, for greetd.
    {"signin", "SignIn", "Sign in"},
};

/** Prefs asks the shell's launcher for icons. In here nobody else has one. */
class NoApps : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE QString findIcon(const QString &) const { return {}; }
    Q_INVOKABLE QVariantMap entry(const QString &) const { return {}; }
};

/** What an app may ask of the process it is. */
class Host : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList args MEMBER args CONSTANT)
    Q_PROPERTY(QString title MEMBER title CONSTANT)
    Q_PROPERTY(QString draft MEMBER draft CONSTANT)
public:
    using QObject::QObject;
    QStringList args;
    QString title;
    /** Something that was left behind and is to be brought back. */
    QString draft;
    /** Tell the desktop, which can be seen when this window is gone. */
    Q_INVOKABLE void shell(const QString &what)
    {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.symbiote.Shell"), QStringLiteral("/windows"),
                                                        QStringLiteral("org.symbiote.Windows"), QStringLiteral("Open"));
        m << what;
        // Waited for: the program may be over right after this.
        QDBusConnection::sessionBus().call(m, QDBus::Block, 1500);
    }
    Q_INVOKABLE void say(const QString &text) { shell(QStringLiteral("say:") + text); }
    Q_INVOKABLE void complain(const QString &text) { qWarning("%s", qPrintable(text)); shell(QStringLiteral("fail:") + text); }
    Q_INVOKABLE void page(const QUrl &url)
    {
        if (!Starter::ask("Page", {url.toString(QUrl::FullyEncoded)})) complain(QStringLiteral("The link was not opened"));
    }
    /** While `on`, the screen neither locks nor goes dark by itself. */
    Q_INVOKABLE void stayAwake(bool on, const QString &why)
    {
        if (on) m_awake.hold(why); else m_awake.release();
    }
    /** What is on the window now, for the glass of a menu to bend. */
    Q_INVOKABLE void photograph(QQuickWindow *w)
    {
        if (w && Photos::one())
            Photos::one()->setDesk(w->grabWindow());
    }
    /** While `on`, what is typed goes to heldKey and nowhere else. The focus
     *  stays where it is: a text that lost it would let go of its selection. */
    Q_INVOKABLE void holdKeys(QQuickWindow *w, bool on)
    {
        if (!w) return;
        w->removeEventFilter(this);
        if (on) w->installEventFilter(this);
    }
    bool eventFilter(QObject *o, QEvent *e) override
    {
        switch (e->type()) {
        case QEvent::ShortcutOverride: e->accept(); return true;
        case QEvent::KeyPress: { const auto *k = static_cast<QKeyEvent *>(e); emit heldKey(k->key(), k->text()); return true; }
        case QEvent::KeyRelease: return true;
        default: return QObject::eventFilter(o, e);
        }
    }
signals:
    void heldKey(int key, const QString &text);

private:
    Awake m_awake{QStringLiteral("Symbiote OS")};
};

/* Told to end, as when the machine goes down: what is not saved is kept aside
 * first. A handler may do next to nothing, so it only writes one byte. */
int endPipe[2] = {-1, -1};
void onEnd(int) { const char c = 1; const auto n = ::write(endPipe[1], &c, 1); Q_UNUSED(n) }

void mindTheEnd(QGuiApplication &app)
{
    if (::pipe2(endPipe, O_CLOEXEC | O_NONBLOCK) != 0)
        return;
    auto *n = new QSocketNotifier(endPipe[0], QSocketNotifier::Read, &app);
    QObject::connect(n, &QSocketNotifier::activated, &app, [n, &app] {
        n->setEnabled(false);
        for (const auto &keep : Drafts::endings())
            keep();
        app.exit(0);
    });
    struct sigaction s = {};
    s.sa_handler = onEnd;
    s.sa_flags = SA_RESTART | SA_RESETHAND;     // a second one is meant
    for (const int sig : {SIGTERM, SIGINT, SIGHUP})
        ::sigaction(sig, &s, nullptr);
}

} // namespace

QString appWanted(int argc, char **argv)
{
    for (int i = 1; i + 1 < argc; ++i)
        if (!std::strcmp(argv[i], "--app"))
            return QString::fromLocal8Bit(argv[i + 1]);
    return {};
}

int runApp(QGuiApplication &app, const QString &name, const QStringList &given)
{
    // From a terminal a name is one of the folder it is typed in.
    QStringList args = given;
    if (name != QLatin1String("scan"))
        for (QString &a : args)
            if (!a.isEmpty() && !a.startsWith(u'-') && !a.startsWith(u'/') && !a.startsWith(u'~') && QFileInfo::exists(a))
                a = QFileInfo(a).absoluteFilePath();
    const Known *which = nullptr;
    for (const Known &k : APPS)
        if (name == QLatin1String(k.name))
            which = &k;
    if (!which) {
        qCritical("There is no app called %s", qPrintable(name));
        return 2;
    }
    std::unique_ptr<PacedAnimationDriver> pacer;
    const bool software = qgetenv("QT_QUICK_BACKEND") == "software" || !qgetenv("QMLSCENE_DEVICE").isEmpty();
    if (software) {
        pacer = std::make_unique<PacedAnimationDriver>(24);     // as in main.cpp
        pacer->install();
    }
    app.setDesktopFileName(QStringLiteral("symbiote.") + name);
    app.setApplicationDisplayName(QString());
    QImageReader::setAllocationLimit(700);

    qmlRegisterType<Lens>("Symbiote.Parts", 1, 0, "Lens");
    qmlRegisterType<Folder>("Symbiote.Parts", 1, 0, "Folder");
    qmlRegisterType<Document>("Symbiote.Parts", 1, 0, "Document");
    qmlRegisterType<Tasks>("Symbiote.Parts", 1, 0, "Tasks");
    qmlRegisterType<Scan>("Symbiote.Parts", 1, 0, "Scan");
    qmlRegisterType<Backup>("Symbiote.Parts", 1, 0, "Backup");
    qmlRegisterType<Shop>("Symbiote.Parts", 1, 0, "Shop");
    qmlRegisterType<Sums>("Symbiote.Parts", 1, 0, "Sums");
    qmlRegisterType<Pictures>("Symbiote.Parts", 1, 0, "Pictures");
    qmlRegisterType<Capture>("Symbiote.Parts", 1, 0, "Capture");
    qmlRegisterType<Clock>("Symbiote.Parts", 1, 0, "Clock");
    qmlRegisterType<Diary>("Symbiote.Parts", 1, 0, "Diary");
    qmlRegisterType<Player>("Symbiote.Parts", 1, 0, "Player");
    qmlRegisterType<Reader>("Symbiote.Parts", 1, 0, "Reader");
    qmlRegisterType<Archive>("Symbiote.Parts", 1, 0, "Archive");
    qmlRegisterType<Survive>("Symbiote.Parts", 1, 0, "Survive");
    qmlRegisterType<Shelf>("Symbiote.Parts", 1, 0, "Shelf");
    qmlRegisterType<Gps>("Symbiote.Parts", 1, 0, "Gps");
    qmlRegisterType<MapView>("Symbiote.Parts", 1, 0, "MapView");
    qmlRegisterType<Maps>("Symbiote.Parts", 1, 0, "Maps");
    qmlRegisterType<Models>("Symbiote.Parts", 1, 0, "Models");
    qmlRegisterType<Fonts>("Symbiote.Parts", 1, 0, "Fonts");
    qmlRegisterType<Disks>("Symbiote.Parts", 1, 0, "Disks");
    qmlRegisterType<Scanner>("Symbiote.Parts", 1, 0, "Scanner");
    qmlRegisterType<Camera>("Symbiote.Parts", 1, 0, "Camera");
    qmlRegisterType<MoveIn>("Symbiote.Parts", 1, 0, "MoveIn");
    qmlRegisterType<CameraView>("Symbiote.Parts", 1, 0, "CameraView");
    qmlRegisterType<PageView>("Symbiote.Parts", 1, 0, "PageView");
    qmlRegisterType<PageThumb>("Symbiote.Parts", 1, 0, "PageThumb");
    qmlRegisterType<Mpris>("Symbiote.Parts", 1, 0, "Mpris");
    qmlRegisterType<Screen>("Symbiote.Parts", 1, 0, "Screen");
    qmlRegisterType<SoftScreen>("Symbiote.Parts", 1, 0, "SoftScreen");
    qmlRegisterType<Notes>("Symbiote.Parts", 1, 0, "Notes");
    qmlRegisterType<Paper>("Symbiote.Parts", 1, 0, "Paper");
    qmlRegisterType<PaperView>("Symbiote.Parts", 1, 0, "PaperView");
    qmlRegisterType<PaperThumb>("Symbiote.Parts", 1, 0, "PaperThumb");
    qmlRegisterType<Book>("Symbiote.Parts", 1, 0, "Book");
    qmlRegisterType<SheetGrid>("Symbiote.Parts", 1, 0, "SheetGrid");
    qmlRegisterType<Deck>("Symbiote.Parts", 1, 0, "Deck");
    qmlRegisterType<DeckSlide>("Symbiote.Parts", 1, 0, "DeckSlide");
    qmlRegisterType<DeckCanvas>("Symbiote.Parts", 1, 0, "DeckCanvas");
    qmlRegisterType<DeckShape>("Symbiote.Parts", 1, 0, "DeckShape");

    Photos photos;
    NoApps none;
    PrefsStore store(true);
    Desk desk;
    FileWork work;
    std::unique_ptr<SystemMonitor> system;
    if (name == QLatin1String("monitor"))
        system = std::make_unique<SystemMonitor>();
    std::unique_ptr<Greeter> greeter;
    if (name == QLatin1String("signin"))
        greeter = std::make_unique<Greeter>();
    std::unique_ptr<Elsewhere> elsewhere;
    if (name == QLatin1String("files"))
        elsewhere = std::make_unique<Elsewhere>();
    Host host;
    // Held to what it needs: a link is opened by the desktop.
    if (Starter::held())
        for (const char *scheme : {"http", "https", "mailto"})
            QDesktopServices::setUrlHandler(QString::fromLatin1(scheme), &host, "page");
    Printers printers;
    host.title = QString::fromLatin1(which->title);
    host.args = args;
    if (const qsizetype i = host.args.indexOf(QStringLiteral("--draft")); i >= 0) {
        host.draft = host.args.value(i + 1);
        host.args.remove(i, qMin<qsizetype>(2, host.args.size() - i));
    }
    mindTheEnd(app);
    // One player is enough: what is opened while it is there is played in it.
    if (name == QLatin1String("player") && args.size() == 1 && QDBusConnection::sessionBus().interface()->isServiceRegistered(Mpris::service())) {
        QDBusMessage m = QDBusMessage::createMethodCall(Mpris::service(), QStringLiteral("/org/mpris/MediaPlayer2"),
                                                        QStringLiteral("org.mpris.MediaPlayer2.Player"), QStringLiteral("OpenUri"));
        m << QString::fromUtf8(QUrl::fromLocalFile(desk.toPath(args[0])).toEncoded());
        if (QDBusConnection::sessionBus().call(m, QDBus::Block, 3000).type() != QDBusMessage::ErrorMessage) {
            host.shell(QStringLiteral("start:player"));
            return 0;
        }
    }

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("px"), new PixelProvider);
    engine.addImageProvider(QStringLiteral("art"), new ArtProvider);
    engine.addImageProvider(QStringLiteral("thumb"), new ThumbProvider);
    engine.addImageProvider(QStringLiteral("look"), new LookProvider);
    engine.addImageProvider(QStringLiteral("sheet"), new SheetProvider);
    auto *ctx = engine.rootContext();
    ctx->setContextProperty(QStringLiteral("Store"), &store);
    ctx->setContextProperty(QStringLiteral("Apps"), &none);
    ctx->setContextProperty(QStringLiteral("Photos"), &photos);
    ctx->setContextProperty(QStringLiteral("Desk"), &desk);
    ctx->setContextProperty(QStringLiteral("Work"), &work);
    ctx->setContextProperty(QStringLiteral("Host"), &host);
    ctx->setContextProperty(QStringLiteral("Printing"), &printers);
    ctx->setContextProperty(QStringLiteral("Elsewhere"), elsewhere.get());
    ctx->setContextProperty(QStringLiteral("System"), system.get());
    ctx->setContextProperty(QStringLiteral("Door"), greeter.get());
    ctx->setContextProperty(QStringLiteral("uiScale"), 1.0);
    ctx->setContextProperty(QStringLiteral("softwareRender"), software);

    engine.addImportPath(QStringLiteral(":/qt/qml"));
    engine.addImportPath(QStringLiteral(":/"));
    engine.loadFromModule("Symbiote", which->type);
    if (engine.rootObjects().isEmpty())
        return 2;

    auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
    const QByteArray shot = qgetenv("SYMBIOTE_SHOT");
    if (w && !shot.isEmpty()) {
        const QList<QByteArray> wh = qgetenv("SYMBIOTE_SHOT_SIZE").split('x');
        if (wh.size() == 2)
            w->resize(wh[0].toInt(), wh[1].toInt());
        QTimer::singleShot(qMax(800, qgetenv("SYMBIOTE_SHOT_DELAY").toInt()), &app, [w, shot, &app] {
            w->grabWindow().save(QString::fromUtf8(shot));
            app.quit();
        });
    }
#ifdef SYMBIOTE_TESTING
    // As in main.cpp: lines of "<ms> <js>".
    for (const QString &line : QString::fromUtf8(qgetenv("SYMBIOTE_STEPS")).split('\n', Qt::SkipEmptyParts)) {
        const QString js = line.section(' ', 1);
        QTimer::singleShot(line.section(' ', 0, 0).toInt(), Qt::PreciseTimer, &app, [w, js] {
            if (js.startsWith(QLatin1String("shot "))) {
                w->grabWindow().save(js.mid(5));
                return;
            }
            // "key Ctrl+C", "type words", "mouse press|move|release|double|right x y [Ctrl+Shift]"
            if (js.startsWith(QLatin1String("key ")) || js.startsWith(QLatin1String("type "))) {
                const auto press = [w](int key, Qt::KeyboardModifiers m, const QString &t) { QKeyEvent d(QEvent::KeyPress, key, m, t), u(QEvent::KeyRelease, key, m, t); QCoreApplication::sendEvent(w, &d); QCoreApplication::sendEvent(w, &u); };
                if (js[0] == u'k') { const QKeyCombination k = QKeySequence(js.mid(4))[0]; press(k.key(), k.keyboardModifiers(), {}); }
                else for (const QChar c : js.mid(5)) press(c.toUpper().unicode(), {}, c);
                return;
            }
            if (js.startsWith(QLatin1String("mouse "))) {
                const QStringList a = js.split(u' ');
                const QPointF at(a.value(2).toDouble(), a.value(3).toDouble());
                const Qt::KeyboardModifiers m = (a.value(4).contains(QLatin1String("Ctrl")) ? Qt::ControlModifier : Qt::NoModifier) | (a.value(4).contains(QLatin1String("Shift")) ? Qt::ShiftModifier : Qt::NoModifier);
                const bool right = a[1] == QLatin1String("right"), move = a[1] == QLatin1String("move"), up = a[1] == QLatin1String("release");
                const Qt::MouseButton b = move ? Qt::NoButton : right ? Qt::RightButton : Qt::LeftButton;
                QMouseEvent e(move ? QEvent::MouseMove : up ? QEvent::MouseButtonRelease : a[1] == QLatin1String("double") ? QEvent::MouseButtonDblClick : QEvent::MouseButtonPress, at, w->mapToGlobal(at), b, up ? Qt::NoButton : right ? Qt::RightButton : Qt::LeftButton, m);
                QCoreApplication::sendEvent(w, &e);
                if (right) { QMouseEvent r(QEvent::MouseButtonRelease, at, w->mapToGlobal(at), b, Qt::NoButton, m); QCoreApplication::sendEvent(w, &r); }
                return;
            }
            QQmlExpression e(qmlContext(w), w, js);
            const QVariant v = e.evaluate();
            qInfo().noquote() << "step:" << js << "->" << (e.hasError() ? e.error().toString() : v.toString());
        });
    }
#endif
    return app.exec();
}

#include "AppMain.moc"
