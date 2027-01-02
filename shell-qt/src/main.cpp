#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#ifdef SYMBIOTE_TESTING
#include <QQmlExpression>
#endif
#include <QFont>
#include <QScreen>
#include <QSurfaceFormat>
#include <QLoggingCategory>
#include <QQuickWindow>
#include <QFile>
#include <QVariant>
#include <QTimer>
#include <memory>

#include "Above.h"
#include "ClipboardService.h"
#include "Recorder.h"
#include "SystemMonitor.h"
#include "SecurityMonitor.h"
#include "ProcessMonitor.h"
#include "NetworkService.h"
#include "BluetoothService.h"
#include "apps/AppMain.h"
#include "Lens.h"
#include "DisplayService.h"
#include "RegionService.h"
#include "UpdateService.h"
#include "Printers.h"
#include "Defaults.h"
#include "Hardware.h"
#include "Playing.h"
#include "Sound.h"
#include "AccountService.h"
#include "TimeService.h"
#include "NotificationService.h"
#include "VpnService.h"
#include "CardDriver.h"
#include "Fingers.h"
#include "Firmware.h"
#include "Inputs.h"
#include "Modes.h"
#include "PowerService.h"
#include "AppLauncher.h"
#include "Authority.h"
#include "PacedAnimationDriver.h"
#include "Leaving.h"
#include "Reminder.h"
#include "daily/Bell.h"
#include "daily/Reader.h"
#include "daily/Ringer.h"
#include "PowerActions.h"
#include "PixelIcons.h"
#include "PrefsStore.h"
#include "ToplevelManager.h"
#include "MediaService.h"
#include "KeyboardService.h"
#include "WorkArea.h"
#include "LiveMedium.h"
#include "NightLight.h"
#include "DropService.h"
#include "FileManagerService.h"
#include "Starter.h"
#include "ThemeService.h"

/*
 * Symbiote Shell — Qt/QML.
 *
 * Replaces the Electron shell, which needed ~550 MB across two processes and a
 * whole CPU core to animate the desktop. Everything the shell needs is here in
 * one process: procfs readers, QtDBus clients for NetworkManager/BlueZ/UPower,
 * and a Qt Quick scene graph that leaves the drawing to the GPU.
 */

/* On a high-density panel Qt would otherwise draw the 8-11px type at half its
   intended physical size. Same rule the Electron shell ended up with: above
   this pixel width, double it. */
static qreal chooseScale(const QScreen *screen)
{
    /* The session sets QT_SCALE_FACTOR from the panel's own mode, which scales
       the whole toolkit — type included — rather than the handful of layout
       values this function used to feed. Doubling again on top of it would
       give a 4x interface. */
    if (!qgetenv("QT_SCALE_FACTOR").isEmpty())
        return 1.0;

    const QByteArray env = qgetenv("SYMBIOTE_SCALE");
    if (!env.isEmpty()) {
        bool ok = false;
        const qreal v = env.toDouble(&ok);
        if (ok && v >= 0.5 && v <= 4.0)
            return v;
    }
    if (!screen)
        return 1.0;
    const int px = int(screen->geometry().width() * screen->devicePixelRatio());
    return px >= 2200 ? 2.0 : 1.0;
}

int main(int argc, char *argv[])
{
    if (argc == 5 && !qstrcmp(argv[1], "--look")) {
        QCoreApplication app(argc, argv);
        return pdfLook(QString::fromLocal8Bit(argv[2]), QSize(atoi(argv[3]), atoi(argv[4])));
    }

    // Wayland first: the session runs under labwc with no X server behind it.
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "wayland;xcb");

    /* Our own windows are drawn by us from the first pixel to the last. The Qt
       programs started from here, from the launcher or by opening a file, are
       not: Wireshark and its like take our colours and lines from qt6ct. */
    qunsetenv("QT_QPA_PLATFORMTHEME");
    QGuiApplication app(argc, argv);
    qputenv("QT_QPA_PLATFORMTHEME", "qt6ct");
    app.setApplicationName(QStringLiteral("Symbiote Shell"));
    app.setDesktopFileName(QStringLiteral("symbiote-shell"));

    /* Inter, light: the freely licensed face nearest to the thin Helvetica the
       design is drawn with. Set here as well as in Theme.qml so that a Text
       that names no weight still gets the right one. */
    QFont face(QStringLiteral("Inter"));
    face.setStyleHint(QFont::SansSerif);
    face.setWeight(QFont::Light);
    app.setFont(face);

    const QString asked = appWanted(argc, argv);
    if (!asked.isEmpty())
        return runApp(app, asked, app.arguments().mid(app.arguments().indexOf(asked) + 1));

    const qreal scale = chooseScale(app.primaryScreen());

    /* Software rendering has no vsync, so animations and repaints run flat out
       and pin the CPU on a machine with no GPU. Pace them. The rate is
       overridable because the right ceiling depends on what a frame costs on
       the panel in front of you. */
    const bool software = qgetenv("QT_QUICK_BACKEND") == "software"
                          || !qgetenv("QMLSCENE_DEVICE").isEmpty();

    std::unique_ptr<PacedAnimationDriver> pacer;
    if (software) {
        bool ok = false;
        const int hz = qgetenv("SYMBIOTE_ANIM_HZ").toInt(&ok);
        pacer = std::make_unique<PacedAnimationDriver>(ok && hz > 0 ? hz : 12);
        pacer->install();
    }

    SystemMonitor system;
    SecurityMonitor security;
    ProcessMonitor processes;
    NetworkService network;
    BluetoothService bluetooth;
    Photos photos;
    qmlRegisterType<Lens>("Symbiote.Parts", 1, 0, "Lens");
    DisplayService displays;
    TimeService timeService;
    RegionService region;
    UpdateService updates;
    Printers printers;
    Defaults defaults;
    Playing playing;
    Sound sound;
    Hardware hardware;
    AccountService account;
    Authority authority;
    NotificationService notifications;
    VpnService vpn;
    PowerService power;
    Modes modes;
    CardDriver cardDriver;
    Firmware firmware;
    Fingers fingers;
    AppLauncher apps;
    PowerActions powerActions;
    // What the security panel says about updates is ten minutes old at most;
    // after looking, or installing, it is wrong straight away.
    QObject::connect(&updates, &UpdateService::changed, &security, [&] {
        if (!updates.busy())
            security.forgetUpdates();
    });
    PrefsStore prefsStore;
    ToplevelManager toplevels;
    MediaService media;
    KeyboardService keyboard;
    Inputs inputs;
    QObject::connect(&keyboard, &KeyboardService::changed, &inputs, &Inputs::again);
    WorkArea workArea;
    LiveMedium medium;
    NightLight nightLight;
    ThemeService themeService;
    DropService drop;
    FileManagerService fileManager;
    Starter starter;
    QObject::connect(&starter, &Starter::trouble, &toplevels, [&toplevels](const QString &why) { toplevels.Open(QStringLiteral("fail:") + why); });
    ClipboardService clipboard;
    Above above;
    Leaving leaving(&toplevels, &powerActions, &above, &medium);
    Reminder reminder(&above);
    Ringer ringer(&above);
    Bell bell(&above);
    Recorder recorder;

    QQmlApplicationEngine engine;
    engine.addImageProvider(QStringLiteral("px"), new PixelProvider);
    engine.addImageProvider(QStringLiteral("art"), new ArtProvider);
    auto *ctx = engine.rootContext();
    ctx->setContextProperty(QStringLiteral("System"), &system);
    ctx->setContextProperty(QStringLiteral("Security"), &security);
    ctx->setContextProperty(QStringLiteral("Processes"), &processes);
    ctx->setContextProperty(QStringLiteral("Network"), &network);
    ctx->setContextProperty(QStringLiteral("Bluetooth"), &bluetooth);
    ctx->setContextProperty(QStringLiteral("Displays"), &displays);
    ctx->setContextProperty(QStringLiteral("Clock"), &timeService);
    ctx->setContextProperty(QStringLiteral("Region"), &region);
    ctx->setContextProperty(QStringLiteral("Updates"), &updates);
    ctx->setContextProperty(QStringLiteral("Printing"), &printers);
    ctx->setContextProperty(QStringLiteral("Defaults"), &defaults);
    ctx->setContextProperty(QStringLiteral("Playing"), &playing);
    ctx->setContextProperty(QStringLiteral("Sound"), &sound);
    ctx->setContextProperty(QStringLiteral("Hardware"), &hardware);
    ctx->setContextProperty(QStringLiteral("Account"), &account);
    ctx->setContextProperty(QStringLiteral("Authority"), &authority);
    authority.enrol();
    ctx->setContextProperty(QStringLiteral("Notify"), &notifications);
    ctx->setContextProperty(QStringLiteral("Vpn"), &vpn);
    ctx->setContextProperty(QStringLiteral("Power"), &power);
    ctx->setContextProperty(QStringLiteral("Modes"), &modes);
    ctx->setContextProperty(QStringLiteral("CardDriver"), &cardDriver);
    ctx->setContextProperty(QStringLiteral("Firmware"), &firmware);
    ctx->setContextProperty(QStringLiteral("Fingers"), &fingers);
    ctx->setContextProperty(QStringLiteral("Apps"), &apps);
    ctx->setContextProperty(QStringLiteral("PowerActions"), &powerActions);
    ctx->setContextProperty(QStringLiteral("Store"), &prefsStore);
    ctx->setContextProperty(QStringLiteral("Windows"), &toplevels);
    ctx->setContextProperty(QStringLiteral("Media"), &media);
    ctx->setContextProperty(QStringLiteral("Photos"), &photos);
    ctx->setContextProperty(QStringLiteral("Keyboard"), &keyboard);
    ctx->setContextProperty(QStringLiteral("Inputs"), &inputs);
    ctx->setContextProperty(QStringLiteral("Medium"), &medium);
    ctx->setContextProperty(QStringLiteral("WorkArea"), &workArea);
    ctx->setContextProperty(QStringLiteral("NightLight"), &nightLight);
    ctx->setContextProperty(QStringLiteral("Drop"), &drop);
    engine.addImageProvider(QStringLiteral("clip"), new ClipProvider(&clipboard));
    ctx->setContextProperty(QStringLiteral("Clipboard"), &clipboard);
    ctx->setContextProperty(QStringLiteral("Above"), &above);
    ctx->setContextProperty(QStringLiteral("Leaving"), &leaving);
    ctx->setContextProperty(QStringLiteral("Recorder"), &recorder);
    ctx->setContextProperty(QStringLiteral("Themes"), &themeService);
    ctx->setContextProperty(QStringLiteral("uiScale"), scale);
    /* Whether there are shaders at all. The software renderer has none, and the
       glass and the signal are drawn a plainer way without them; see Fx.qml. */
    ctx->setContextProperty(QStringLiteral("softwareRender"), software);

    /* Lets a headless capture open a panel that normally needs a click, so
       Settings and the launcher can be reviewed without booting an ISO.
       Empty in every normal run. */
    ctx->setContextProperty(QStringLiteral("openAtStart"),
                            QString::fromLocal8Bit(qgetenv("SYMBIOTE_OPEN")));

    // A QML error must not leave a blank screen with no explanation — that is
    // exactly the failure the Electron shell shipped with.
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     []() {
                         qCritical("symbiote: QML failed to load; see messages above");
                         QCoreApplication::exit(2);
                     },
                     Qt::QueuedConnection);

    // Belt and braces alongside QTP0001: search both the current and the
    // legacy resource prefix, so a policy change cannot silently break the
    // import path again.
    engine.addImportPath(QStringLiteral(":/qt/qml"));
    engine.addImportPath(QStringLiteral(":/"));

    engine.loadFromModule("Symbiote", "Main");
    if (engine.rootObjects().isEmpty())
        return 2;

    // Tell the session wrapper the window is really up. Without a positive
    // signal its watchdog could only ask "is the process still alive after 45
    // seconds?" — which is true of every healthy shell, so it fired on success.
    if (auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first())) {
        /* Frame counter, for working out what a frame costs.
         *
         * Read it as work-per-frame, never as CPU. The offscreen platform has
         * no vsync, so the render thread runs flat out and pins a core no
         * matter what the scene contains — measuring CPU there says nothing
         * about the shell and everything about the harness. Frame rate is the
         * usable signal: a cheaper frame shows up as a higher number here, and
         * under a real compositor capped at 60 Hz that same saving comes back
         * as idle CPU.
         *
         * Off unless asked for. */
        if (!qgetenv("SYMBIOTE_FPS").isEmpty()) {
            auto *frames = new int(0);
            QObject::connect(w, &QQuickWindow::frameSwapped, &app, [frames] { ++*frames; });
            auto *t = new QTimer(&app);
            QObject::connect(t, &QTimer::timeout, &app, [frames] {
                qInfo("FPS %d", *frames);
                *frames = 0;
            });
            t->start(1000);
        }

        QObject::connect(w, &QQuickWindow::frameSwapped, &app, [] {
            static bool once = false;
            if (once) return;
            once = true;
            QFile f(qEnvironmentVariable("SYMBIOTE_READY", QStringLiteral("/tmp/symbiote-shell-ready")));
            f.open(QIODevice::WriteOnly);
            f.close();
        });

        /* Self-portrait. Booting an ISO to look at the shell costs 25 minutes;
           this renders the same scene offscreen in seconds, which is the only
           reason the spider and the glyphs could be iterated on at all.
           Off unless asked for, so it never runs on the real machine. */
        const QByteArray shot = qgetenv("SYMBIOTE_SHOT");
        if (!shot.isEmpty()) {
            /* The offscreen platform reports a small square screen, so a
               fullscreen window is nothing like the 1920x1080 this is designed
               for — and a layout bug that only shows at the real aspect ratio
               would go unseen. Drop out of fullscreen and take the size asked
               for. */
            const QList<QByteArray> wh = qgetenv("SYMBIOTE_SHOT_SIZE").split('x');
            if (wh.size() == 2) {
                w->setVisibility(QWindow::Windowed);
                w->setGeometry(0, 0, wh[0].toInt(), wh[1].toInt());
            }
            const int afterMs = qMax(0, qgetenv("SYMBIOTE_SHOT_DELAY").toInt());
            QTimer::singleShot(afterMs ? afterMs : 1200, &app, [w, shot, &app] {
                w->grabWindow().save(QString::fromUtf8(shot));
                app.quit();
            });
        }
    }

#ifdef SYMBIOTE_TESTING
    /* "900 Prefs.spider = false\n1500 win.openSettings()": lines of the
       interface's own language run at a moment after start. How a sequence of
       clicks is checked without a person to click. Never in the shipped build. */
    if (!engine.rootObjects().isEmpty()) {
        QObject *top = engine.rootObjects().first();
        const QStringList steps = QString::fromUtf8(qgetenv("SYMBIOTE_STEPS")).split('\n', Qt::SkipEmptyParts);
        for (const QString &line : steps) {
            const QString js = line.section(' ', 1);
            QTimer::singleShot(line.section(' ', 0, 0).toInt(), &app, [&engine, top, js] {
                if (js.startsWith(QLatin1String("shot "))) {
                    qobject_cast<QQuickWindow *>(top)->grabWindow().save(js.mid(5));
                    return;
                }
                QQmlExpression e(qmlContext(top), top, js);
                const QVariant v = e.evaluate();
                qInfo().noquote() << "step:" << js << "->"
                                  << (e.hasError() ? e.error().toString() : v.toString());
            });
        }
    }
#endif

    return app.exec();
}
