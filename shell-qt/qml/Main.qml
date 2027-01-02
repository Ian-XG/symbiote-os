import QtQuick
import QtQml
import QtQuick.Window
import Symbiote

/* The desktop: icon column, the spider, a status rail, a taskbar.
   Lays out at the display's real size — no fixed artboard scaled to fit, which
   is what rendered the 8-11px type at half size on a high-density panel. */
Window {
    id: win
    visible: true
    visibility: Window.FullScreen
    color: Theme.bgVoid
    title: "Symbiote Shell"

    // main.cpp picks a scale from the panel's pixel width; Prefs can override
    // it live, so a wrong guess is a click to fix rather than a rebuild.
    readonly property real s: Prefs.scaleMode === "auto" ? uiScale : Number(Prefs.scaleMode)
    readonly property int railWidth: 236 * s
    readonly property int iconColWidth: 84 * s

    /* How much of each edge the taskbar has taken. Everything that used to
       anchor to `taskbar.top` reads these instead — the bar can now be on any
       of the four sides, and a desktop that only knows how to avoid the bottom
       one would put its icon column underneath a left-hand bar. */
    readonly property real barSize: Prefs.taskbarThickness * s
    readonly property real insetLeft:   Prefs.taskbarEdge === "left"   ? barSize : 0
    readonly property real insetRight:  Prefs.taskbarEdge === "right"  ? barSize : 0
    readonly property real insetTop:    Prefs.taskbarEdge === "top"    ? barSize : 0
    readonly property real insetBottom: Prefs.taskbarEdge === "bottom" ? barSize : 0

    /* And the same for everybody else's windows. Moving the bar changes the
       edge and often its size too, and a monitor coming or going can move the
       desktop, so wait for things to settle and tell the compositor once. */
    readonly property string barPlace: [Prefs.taskbarEdge, barSize, win.screen ? win.screen.name : "",
                                        Displays.count].join()
    onBarPlaceChanged: reserveTimer.restart()
    Timer {
        id: reserveTimer
        interval: 150
        running: true
        onTriggered: WorkArea.reserve(win, Prefs.taskbarEdge, win.barSize)
    }

    property bool settingsOpen: false
    property bool launcherOpen: false
    property bool wifiOpen: false
    property bool powerOpen: false
    property bool mediaOpen: false
    property bool dropOpen: false
    property bool btOpen: false
    property bool clipOpen: false
    /** A device wants an answer. It may ask with every panel closed. */
    readonly property bool btAsks: Bluetooth.question.kind !== undefined
    property string clockText: ""

    /* Menus above other people's windows.
     *
     * The desktop is kept below everything, and so was all that opens from it:
     * with a maximised window the launcher unrolled behind it and the click
     * looked dead. So when there are windows about, the menus move to a second,
     * see-through one that the compositor treats like any other and puts in
     * front. On a bare desktop they stay in this window, because the glass can
     * only bend what is drawn in the same one. */
    readonly property bool menuUp: launcherOpen || wifiOpen || powerOpen || mediaOpen || btOpen
                                   || dropOpen || clipOpen || btAsks
                                   || desktopMenu.visible || iconMenu.visible
    property bool lifted: false
    readonly property Item deck: lifted ? front.contentItem : win.contentItem
    function lift(anyway) {
        // Settings may be in a window too, with every other one put away.
        var up = anyway === true || Windows.windows.some(function (w) { return !w.minimized }) || settingsShown && settingsLifted
        if (up !== lifted) {
            Fx.crossing = true
            lifted = up
            Fx.crossing = false
        }
        // Shown afresh each time: a new window arrives on top, an old one may
        // be under something by now.
        front.visible = false
        // What is behind, for the glass to bend: once this one is out of the way.
        Photos.dropScreen()
        if (lifted) settle.restart()
        else { settle.stop(); if (!win.active) { win.requestActivate(); deaf.restart() } }
    }
    /* With the last window closed or put away, the compositor leaves the
       keyboard with nobody: it does not look among what is kept at the bottom.
       So a menu opened by its key showed a field that took nothing, and no key
       moved the icons. The desktop asks for it. */
    readonly property bool bare: !(settingsShown && settingsLifted) && !Windows.windows.some(function (w) { return !w.minimized })
    onBareChanged: if (bare) backToUs.restart(); else backToUs.stop()
    // It is refused while the pointer is taken to be over what was just put
    // away. A window that has just come is given the keyboard, whatever else.
    Timer { id: deaf; interval: 150; onTriggered: if (win.menuUp && !win.lifted && !win.active) win.lift(true) }
    Timer { id: backToUs; interval: 120; onTriggered: if (win.bare) win.requestActivate() }
    function handKeys() { if (launcherOpen) launcherPanel.takeKeys(); else if (clipOpen) clipPanel.takeKeys() }
    /* The click that opens a menu may be the one that brings the keyboard to
       the desktop. Opened in the same breath, the menu got the keyboard first
       and Qt then asked for it back, and what was typed went nowhere. */
    Timer {
        id: settle
        interval: 40
        onTriggered: if (win.frontNeeded) {
            Photos.take(win.screen.name)
            late.restart()
        }
    }
    // A menu does not wait for its picture longer than anybody would notice.
    Timer { id: late; interval: 250; onTriggered: { Photos.dropScreen(); win.showFront() } }
    Connections { target: Photos; function onTaken() { if (late.running) win.showFront() } }
    function showFront() {
        late.stop()
        if (frontNeeded && lifted) front.showFullScreen()
    }

    /* Settings, which goes about like a window.
     *
     * On a bare desktop it is drawn in the desktop, where its glass can bend
     * what is behind. That also put it behind every program opened after it,
     * and there it stayed: a click on it did what it said and brought nothing
     * forward, and with no button on the bar there was no way back to it. So it
     * has a button like the rest, and coming back to it moves it into a window
     * of its own, over the others. */
    property bool settingsAway: false
    property bool settingsFront: false
    property bool settingsLifted: false
    function openSettings() {
        var up = Windows.windows.some(function (w) { return !w.minimized })
        var seen = settingsOpen && !settingsAway && settingsFront && (settingsLifted || !up)
        settingsOpen = true
        settingsAway = false
        settingsFront = true
        if (seen) return
        // Shown afresh, as the menus are: that is what brings it to the front.
        over.visible = false
        if (up !== settingsLifted) {
            Fx.crossing = true
            settingsLifted = up
            Fx.crossing = false
        }
        if (up) raiseOver.restart()
        else raiseOver.stop()
    }
    function settingsDo(what) {
        if (what === "raise") openSettings()
        else if (what === "lower") { settingsAway = true; settingsFront = false }
        else if (what === "close") settingsOpen = false
    }
    readonly property bool settingsShown: settingsOpen && !settingsAway
    onSettingsShownChanged: if (!settingsShown) { raiseOver.stop(); over.visible = false }
    onSettingsOpenChanged: if (!settingsOpen) { settingsAway = false; settingsFront = false }
    // As with the menus: not in the same breath as the click that asked.
    Timer { id: raiseOver; interval: 40; onTriggered: if (win.settingsShown && win.settingsLifted) over.showFullScreen() }
    /** Goes up each time any window comes to the front. */
    readonly property real lastFront: Windows.windows.reduce(function (m, w) { return Math.max(m, w.fronted) }, 0)
    property real seenFront: 0
    onLastFrontChanged: {
        // It goes down when the last one used is closed; nothing came forward then.
        if (lastFront > seenFront) settingsFront = false
        seenFront = lastFront
    }

    Window {
        id: over
        // The same name as the menus, for the same rule in rc.xml.
        title: "Symbiote Menus"
        transientParent: null
        visible: false
        screen: win.screen
        color: "transparent"
        flags: Qt.FramelessWindowHint
        readonly property bool overWindows: true
        // It stays open while you work, and takes only what lands on it.
        readonly property rect catches: Qt.rect(settingsPanel.x + settingsPanel.dragX,
                                                settingsPanel.y + settingsPanel.dragY,
                                                settingsPanel.width, settingsPanel.height)
        onCatchesChanged: WorkArea.catchInside(over, catches)
        onVisibleChanged: if (visible) WorkArea.catchInside(over, catches)
        onActiveChanged: if (active && win.settingsShown) win.settingsFront = true

        // A menu over it goes first.
        Shortcut { sequences: ["Escape"]; onActivated: win.closeTopmost() }
    }
    /** One of these at a time: opened by a key, two used to lie on each other. */
    function alone(which) {
        var all = ["launcherOpen", "wifiOpen", "powerOpen", "mediaOpen", "btOpen", "dropOpen", "clipOpen"]
        for (var i = 0; i < all.length; i++) if (all[i] !== which && win[all[i]]) win[all[i]] = false
        lift()
    }
    onLauncherOpenChanged: if (launcherOpen) alone("launcherOpen")
    onWifiOpenChanged: if (wifiOpen) alone("wifiOpen")
    onPowerOpenChanged: if (powerOpen) alone("powerOpen")
    onMediaOpenChanged: if (mediaOpen) alone("mediaOpen")
    onBtOpenChanged: if (btOpen) alone("btOpen")
    onDropOpenChanged: if (dropOpen) alone("dropOpen")
    onClipOpenChanged: if (clipOpen) alone("clipOpen")
    readonly property bool frontNeeded: menuUp
    onFrontNeededChanged: if (!frontNeeded) { front.visible = false; if (bare) backToUs.restart() }

    Window {
        id: front
        // rc.xml knows it by this name.
        title: "Symbiote Menus"
        // Its own, not a child of the desktop: a child goes where its parent is.
        transientParent: null
        visible: false
        screen: win.screen
        color: "transparent"
        flags: Qt.FramelessWindowHint
        /** Read by Glass: there is no ground in here to look at. */
        readonly property bool overWindows: true

        onActiveChanged: if (active) win.handKeys()

        Shortcut { sequences: ["Escape"]; onActivated: win.closeTopmost() }
    }

    readonly property string wifiName: Network.current.ssid || ""
    readonly property bool wifiOn: wifiName !== ""

    /* What asking for a program does, from anywhere: its window if it has one,
     * otherwise a new one.
     *
     * The bar raised it, the desktop and the launcher closed it, and a click
     * in the wrong place threw away whatever was in that terminal. Closing is
     * now something you say: a cross, a middle click, or the menu. */
    function openEntry(id, again) {
        if (id === "settings") { win.openSettings(); return }    // there is only ever one
        var wins = taskbar.windowsOf(id)
        if (wins.length && !again) {
            // Only the bar puts a window away; anywhere else means "show me".
            wins.sort(function (a, b) { return b.fronted - a.fronted })
            taskbar.raise(wins[0].key)
            return
        }
        // A second click while the first is still on its way is not a second copy.
        if (!again && Apps.startingIds.indexOf(id) !== -1) return
        var e = Apps.entry(id)
        if (e.bin !== undefined) Apps.launchTool(id)
        else if (e.exec !== undefined) Apps.launchEntry(id)
        else Apps.launchNew(id)
    }
    readonly property var shownIds: Windows.available
        ? taskbar.windows.map(function (w) { return w.app }) : Apps.openIds
    function pressPinned(id) {
        var wins = taskbar.windowsOf(id)
        if (wins.length) taskbar.press(wins)
        else openEntry(id)
    }

    // ── the menu of a window on the bar ────────────────────────
    property string menuKeys: ""
    function openWindowMenu(app, keys, gx, gy) {
        desktopMenu.dismiss()
        win.menuTargetPid = 0
        win.menuTargetId = app
        win.menuKeys = keys
        var wins = taskbar.windowsIn(keys)
        if (!wins.length) return
        var rows = []
        if (wins.length > 1) {
            for (var i = 0; i < wins.length; i++)
                rows.push({ label: wins[i].title, action: "raise " + wins[i].key })
            rows.push({ separator: true })
        } else {
            var w = wins[0]
            rows.push({ label: w.minimized ? "Restore" : "Minimise",
                        action: (w.minimized ? "raise " : "lower ") + w.key })
            if (w.key !== "settings")
                rows.push({ label: w.maximized ? "Unmaximise" : "Maximise", action: "maximise " + w.key })
            rows.push({ separator: true })
        }
        if (Prefs.appById(app)) {
            if (app !== "settings") rows.push({ label: "New window", action: "another" })
            rows.push({ label: Prefs.taskbarIds.indexOf(app) !== -1 ? "Unpin from taskbar" : "Pin to taskbar",
                        action: "pinbar" })
            rows.push({ separator: true })
        }
        rows.push({ label: wins.length > 1 ? "Close all " + wins.length : "Close",
                    action: "shut", danger: true })
        iconMenu.entries = rows
        iconMenu.popup(gx, gy)
    }

    property string menuTargetId: ""

    function openDesktopMenu(gx, gy) {
        iconMenu.dismiss()
        desktopMenu.entries = [
            { label: "Open terminal", action: "terminal" },
            { label: "Applications", action: "launcher" },
            { separator: true },
            { label: Prefs.dark ? "Light" : "Dark", action: "dark" },
            { label: Prefs.scanline ? "Turn the signal off" : "Turn the signal on", action: "scanline" },
            { label: Prefs.spider ? "Hide the spider" : "Show the spider", action: "spider" },
            { label: Prefs.spin ? "Hold it still" : "Let it move", action: "spin" },
            { separator: true },
            /* Where the bar goes, from where you are looking at it. The
               control is in Settings, but nobody opens Settings to move a
               taskbar — they right-click the desktop. */
            { label: "Taskbar: " + Prefs.taskbarEdge, action: "taskbar" },
            { label: "Settings", action: "settings" },
            { separator: true },
            { label: "Capture the screen", action: "shot" },
            { label: "Capture a part of it", action: "shotregion" },
            { label: Recorder.on ? "Stop recording" : "Record the screen", action: "record" },
            { label: "Clipboard", action: "clipboard" },
            { separator: true },
            { label: "Lock screen", action: "lock" },
            { label: "Session / power", action: "power" }
        ]
        desktopMenu.popup(gx, gy)
    }

    property int menuTargetPid: 0
    property string menuTargetName: ""

    function openProcessMenu(pid, name, gx, gy) {
        desktopMenu.dismiss()
        win.menuTargetPid = pid
        win.menuTargetName = name
        iconMenu.entries = [
            { label: name + "  ·  PID " + pid, enabled: false },
            { separator: true },
            { label: "End process", action: "kill", danger: true }
        ]
        iconMenu.popup(gx, gy)
    }

    function openIconMenu(id, gx, gy) {
        desktopMenu.dismiss()
        win.menuTargetPid = 0
        win.menuTargetId = id
        var onDesktop = Prefs.desktopIds.indexOf(id) !== -1
        var onTaskbar = Prefs.taskbarIds.indexOf(id) !== -1
        desktopMenu.dismiss()
        var wins = taskbar.windowsOf(id)
        win.menuKeys = wins.map(function (w) { return w.key }).join(" ")
        var rows = []
        for (var i = 0; wins.length > 1 && i < wins.length; i++)
            rows.push({ label: wins[i].title, action: "raise " + wins[i].key })
        if (rows.length) rows.push({ separator: true })
        /* A new window appears only once something is running — offering it on a
           closed application would just be Open under a second name. */
        rows.push(wins.length ? { label: "New window", action: "another" }
                              : { label: "Open", action: "open" })
        if (wins.length)
            rows.push({ label: wins.length > 1 ? "Close all " + wins.length : "Close",
                        action: "shut", danger: true })
        rows.push({ separator: true })
        rows.push({ label: onTaskbar ? "Unpin from taskbar" : "Pin to taskbar", action: "pinbar" })
        rows.push({ label: onDesktop ? "Remove from desktop" : "Add to desktop",
                    action: "pindesk", danger: onDesktop })
        iconMenu.entries = rows
        iconMenu.popup(gx, gy)
    }
    property string dateText: ""

    // Only ever set by a capture run; see SYMBIOTE_OPEN in main.cpp.
    Component.onCompleted: {
        Themes.apply(Prefs.dark)
        filterScreen()
        // "settings", "settings:BLUETOOTH", "launcher:tools", "wifi", "media"…
        var parts = String(openAtStart).split(":")
        if (parts[0] === "settings") {
            openSettings()
            if (parts.length > 1) settingsPanel.section = parts[1]
        } else if (parts[0] === "launcher") {
            launcherOpen = true
            // "launcher:tools" or "launcher:tools:Wireless", so the drawer and
            // the category can both be reviewed without booting an ISO.
            if (parts.length > 1) launcherPanel.mode = parts[1]
            if (parts.length > 2) launcherPanel.category = parts[2]
        } else if (parts[0] === "wifi") {
            wifiOpen = true
        } else if (parts[0] === "power") {
            powerOpen = true
        } else if (parts[0] === "bt") {
            btOpen = true
        } else if (parts[0] === "media") {
            mediaOpen = true
        } else if (parts[0] === "clip") {
            clipOpen = true
        } else if (parts[0] === "drop") {
            dropOpen = true
        } else if (parts[0] === "edge") {
            /* Capture-only: move the bar *after* the desktop has settled.
               Starting up on an edge and moving to it are different code
               paths, and only the second one was broken — the bar ended up
               holding its old position as well as its new one and covered the
               screen. A check that only ever started on an edge reported the
               layout as fine while the reported fault sat untouched. */
            edgeFlip.to = parts.length > 1 ? parts[1] : "left"
            edgeFlip.start()
        } else if (parts[0] === "toast") {
            /* Capture only. The notification surface is a separate always-on-top
               window that exists only while a message is up, so nothing in a
               still capture would ever create it — and a fault in it would show
               up first on somebody's desk. */
            win.notify("Firefox — download finished", false)
            win.notify("Could not reach the update server", true)
        } else if (parts[0] === "ctx") {
            // Deferred: the capture path resizes the window after the QML
            // loads, so at this point it has no useful size yet.
            ctxPreview.start()
        }
    }

    /* Keyboard.
     *
     * The shell had exactly one key binding — Escape, inside the launcher's
     * search box — so every panel could only be dismissed with the mouse, and
     * nothing could be opened without one.
     */
    function closeTopmost() {
        // Innermost first, so Escape peels one layer at a time rather than
        // clearing the screen in one press.
        if (desktopMenu.visible || iconMenu.visible) {
            desktopMenu.dismiss(); iconMenu.dismiss()
        } else if (btAsks) {
            Bluetooth.answer(false)
        } else if (powerOpen) {
            powerOpen = false
        } else if (mediaOpen) {
            mediaOpen = false
        } else if (dropOpen) {
            dropOpen = false
        } else if (clipOpen) {
            clipOpen = false
        } else if (wifiOpen) {
            wifiOpen = false
        } else if (btOpen) {
            btOpen = false
        } else if (launcherOpen) {
            launcherOpen = false
        } else if (settingsShown) {
            settingsOpen = false
        } else {
            icons.selectedIds = []
        }
    }

    Shortcut { sequences: ["Escape"]; onActivated: win.closeTopmost() }

    /** See Prefs.blackout. */
    function blackout(on) {
        if (on === Prefs.blackout) return
        if (on) {
            Store.setValue("power/before", JSON.stringify({ theme: Prefs.theme, night: Prefs.nightMode, motion: Prefs.motion, spin: Prefs.spin, scanline: Prefs.scanline,
                screen: Prefs.idleScreen, sleep: Prefs.sleepBattery, mode: Modes.now, light: Media.backlightAvailable ? Media.brightness : -1, bluetooth: Bluetooth.powered }))
            Prefs.blackout = true
            Prefs.theme = "dark"; Prefs.motion = "off"; Prefs.spin = false; Prefs.scanline = false
            Prefs.idleScreen = 2; Prefs.sleepBattery = 10
            if (Modes.list.length) Modes.set("power-saver")
            if (Media.backlightAvailable) Media.setBrightness(Math.min(15, Media.brightness))
            if (Bluetooth.powered) Bluetooth.setPowered(false)
        } else {
            var b = {}
            try { b = JSON.parse(Store.value("power/before", "") || "{}") } catch (e) {}
            Store.setValue("power/before", "")
            Prefs.blackout = false
            Prefs.theme = b.theme || "light"; Prefs.nightMode = !!b.night; Prefs.motion = b.motion || "full"
            Prefs.spin = b.spin !== false; Prefs.scanline = b.scanline !== false
            Prefs.idleScreen = b.screen === undefined ? 15 : b.screen; Prefs.sleepBattery = b.sleep === undefined ? 30 : b.sleep
            if (Modes.list.length) Modes.set(b.mode || "balanced")
            if (Media.backlightAvailable) Media.setBrightness(b.light > 0 ? b.light : 60)
            if (b.bluetooth) Bluetooth.setPowered(true)
        }
        Modes.idleChanged()
    }

    /* All of these are in rc.xml as well, and come in through here when some
       program has the keyboard. As shortcuts of this window alone they did
       nothing as soon as anything was open. */
    Connections {
        target: Windows
        function onAsked(what) {
            // From the programs that take pictures: symbiote-shot and Capture.
            if (what.indexOf("shot:") === 0) { win.pictured(what.slice(5)); return }
            if (what.indexOf("say:") === 0) { win.notify(what.slice(4)); return }
            if (what.indexOf("fail:") === 0) { win.notify(what.slice(5), true); return }
            if (what.indexOf("start:") === 0) { Apps.refresh(); win.openEntry(what.slice(6)); return }
            if (what.indexOf("blackout:") === 0) { win.blackout(what.slice(9) === "on"); return }
            if (what.indexOf("settings:") === 0) { settingsPanel.section = what.slice(9); win.openSettings(); return }
            switch (what) {
            case "programs":  Apps.refresh(); break
            case "hush":      Above.hush(); break
            case "brighter":  Media.stepBrightness(5); break
            case "dimmer":    Media.stepBrightness(-5); break
            case "clipboard": win.clipOpen = !win.clipOpen; break
            case "record":    Recorder.toggle(win.screen.name); break
            case "applications": win.launcherOpen = !win.launcherOpen; break
            case "terminal":  win.openEntry("terminal", true); break
            case "files":     win.openEntry("files", true); break
            case "settings":  win.openSettings(); break
            case "session":   win.powerOpen = !win.powerOpen; break
            case "power":     if (Leaving.pressed()) win.powerOpen = !win.powerOpen; break
            case "wireless":  win.wifiOpen = !win.wifiOpen; break
            case "bluetooth": win.btOpen = !win.btOpen; break
            }
        }
    }
    Shortcut { sequences: ["Meta+Space"]; onActivated: win.launcherOpen = !win.launcherOpen }
    Shortcut { sequences: ["Ctrl+Alt+T"]; onActivated: win.openEntry("terminal", true) }
    Shortcut { sequences: ["Meta+E"]; onActivated: win.openEntry("files", true) }
    Shortcut { sequences: ["Meta+I"]; onActivated: win.openSettings() }
    Shortcut { sequences: ["Meta+L"]; onActivated: win.powerOpen = true }
    // The tray's Wi-Fi menu, without hunting for an 18px icon.
    Shortcut { sequences: ["Meta+W"]; onActivated: win.wifiOpen = !win.wifiOpen }
    Shortcut { sequences: ["Meta+B"]; onActivated: win.btOpen = !win.btOpen }
    Shortcut { sequences: ["Meta+V"]; onActivated: win.clipOpen = !win.clipOpen }
    Shortcut { sequences: ["Meta+Shift+S"]; onActivated: PowerActions.screenshot("region") }
    Shortcut { sequences: ["Meta+Shift+R"]; onActivated: Recorder.toggle(win.screen.name) }
    /* Lock and capture are also bound in the compositor, so they work even
       when the shell is busy or restarting. These are the same actions from
       inside it. */
    Shortcut { sequences: ["Meta+Escape"]; onActivated: PowerActions.lockScreen() }
    Shortcut { sequences: ["Print"]; onActivated: PowerActions.screenshot("full") }
    Shortcut { sequences: ["Shift+Print"]; onActivated: PowerActions.screenshot("region") }

    // ── the signal, and everything that moves with it ──────────
    Ground {
        id: ground
        anchors.fill: parent
        // On the display's own middle, not on what is left between the columns.
        spider.centreX: win.insetLeft + (win.width - win.insetLeft - win.insetRight) / 2
        spider.centreY: win.insetTop + (win.height - win.insetTop - win.insetBottom) * 0.49
        /* Fed from the same readings the rail shows, so the two cannot
           disagree. */
        spider.load: (System.cpu.usage || 0) / 100
        spider.memory: (System.memory.usage || 0) / 100
        // Stops when asked to, or when something is actually covering it.
        spider.paused: !Prefs.spin || !Prefs.motionMoves || win.settingsShown
    }
    Binding { target: Fx; property: "traffic"
              value: netTrace.series.length ? netTrace.series[netTrace.series.length - 1] : 0 }

    /* What it is showing, once, in words. An animation that means something
       and does not say what is only decoration that costs more. */
    Text {
        visible: Prefs.spider && !win.settingsShown && !win.launcherOpen
        x: Math.round(ground.spider.centreX - width / 2)
        y: Math.round(ground.spider.centreY + ground.spider.unit * 1.22)
        text: win.inTrouble ? "Security needs a look"
            : "CPU " + (System.cpu.usage || 0) + "%   Memory " + (System.memory.usage || 0) + "%"
        color: win.inTrouble ? Theme.accent : Theme.textMuted
        style: Text.Outline
        styleColor: Theme.halo
        font.family: Theme.face
        font.pixelSize: Theme.size2xs
    }

    readonly property bool inTrouble: {
        for (var i = 0; i < Security.rows.length; i++)
            if (Security.rows[i].state === "critical") return true
        return false
    }

    /* One clock for the whole picture. Thirty times a second is as smooth as a
       signal needs to look, fifteen on battery, and nothing at all when motion
       is off: then the picture is drawn once and left. */
    property real sinceTick: 0
    FrameAnimation {
        running: win.visible && Prefs.motionOn
        onTriggered: {
            win.sinceTick += Math.min(0.1, frameTime)
            var every = Fx.sparks.busy ? 0 : Power.present && !Power.onAc ? 1 / 15 : 1 / 30
            if (win.sinceTick < every * 0.9) return
            Fx.advance(win.sinceTick)
            win.sinceTick = 0
        }
    }

    /* It arrives out of static. The same dissolve comes back, faintly and now
       and then, while a security check is failing: the picture itself tears. */
    NumberAnimation {
        id: arrive
        target: Fx; property: "dissolve"
        from: 0.85; to: 0
        duration: Prefs.dur(1500); easing.type: Easing.OutCubic
        running: Prefs.motionOn && Fx.rich
    }
    SequentialAnimation {
        running: win.inTrouble && Prefs.motionMoves && Fx.rich && !arrive.running
        loops: Animation.Infinite
        PauseAnimation { duration: 5200 }
        NumberAnimation { target: Fx; property: "dissolve"; to: 0.34; duration: 90 }
        NumberAnimation { target: Fx; property: "dissolve"; to: 0.08; duration: 70 }
        NumberAnimation { target: Fx; property: "dissolve"; to: 0.26; duration: 60 }
        NumberAnimation { target: Fx; property: "dissolve"; to: 0; duration: 420 }
        onStopped: Fx.dissolve = 0
    }

    // ── light, dark, and how much blue ─────────────────────────
    function filterScreen() {
        if (Prefs.loaded)
            NightLight.apply(Prefs.kelvinNow, 1 - Prefs.dimNow / 100, Prefs.filterNow === "none",
                             Prefs.dark)
    }
    readonly property string screenState: Prefs.kelvinNow + "/" + Prefs.dimNow + "/" + Prefs.filterNow
                                          + "/" + Prefs.dark
    onScreenStateChanged: filterScreen()
    readonly property bool dark: Prefs.dark
    onDarkChanged: {
        Themes.apply(dark)
        // The picture is lost for an instant, and comes back the other way round.
        if (Prefs.motionMoves && Fx.rich && !arrive.running) turn.restart()
    }
    NumberAnimation {
        id: turn
        target: Fx; property: "dissolve"
        from: 0.6; to: 0
        duration: Prefs.dur(700); easing.type: Easing.OutCubic
    }

    // Watches the pointer without taking a single event from anything.
    HoverHandler {
        onHoveredChanged: Fx.pointerInside = hovered
        onPointChanged: Fx.pointer = point.position
    }
    TapHandler {
        gesturePolicy: TapHandler.DragThreshold
        grabPermissions: PointerHandler.ApprovesTakeOverByAnything
        onPressedChanged: if (pressed) Fx.click(point.position.x, point.position.y)
    }
    Sparks {
        id: sparks
        anchors.fill: parent
        z: 90
        Component.onCompleted: Fx.sparks = sparks
    }

    /* One desktop surface per extra monitor.
     *
     * `Displays.count` is in the expression on purpose. The screen list itself
     * is what gets used; reading the count alongside it ties this binding to a
     * signal that is known to fire when a monitor is plugged in or unplugged,
     * so a second screen lights up as soon as it is attached instead of at the
     * next restart of the shell.
     */
    /* What the shell sees, in the session log, once per change.
       Kept after the extra-monitor desktop was removed: when the next display
       report arrives this line is the difference between knowing how many
       outputs Qt found and guessing at it, which is what the last three
       attempts at this were. */
    property string lastScreenReport: ""
    function reportScreens() {
        var line = "displays: primary=" + Displays.primaryName
                 + " of " + Displays.count + " (no extra desktops by design)"
        if (line === win.lastScreenReport)
            return
        win.lastScreenReport = line
        console.info(line)
    }
    Connections {
        target: Displays
        function onChanged() { win.reportScreens() }
    }

    /* There is no desktop on a second monitor, and that is deliberate.
     *
     * There was one: a wallpaper and a taskbar on every extra output. It was
     * removed after breaking the primary display three times on real hardware,
     * each time the same way — an empty desktop painted on top of the real one,
     * the two of them fighting over the same panel.
     *
     * The cause is structural, not a slip. Wayland gives a client no way to
     * say which output a window belongs on; the only lever is
     * xdg_toplevel.set_fullscreen, which takes an output but depends on Qt
     * sending the right one at the right moment. Two fixes went out on that
     * theory and neither held, and none of it can be reproduced here: no
     * second output exists in the build container or in VirtualBox without
     * guest additions. Shipping a third guess at a fault that costs the
     * operator their screen is not a trade worth making.
     *
     * Doing it properly means wlr-layer-shell, which can target an output and
     * is what every real Wayland panel uses — and which Qt does not speak. The
     * Screens page in Settings stays: it reads the layout and drives
     * wlr-randr, and neither of those puts a window anywhere.
     */

    // See the "edge" branch above. Does nothing unless a capture asks for it.
    Timer {
        id: edgeFlip
        property string to: "left"
        interval: 400
        onTriggered: Prefs.taskbarEdge = edgeFlip.to
    }

    Timer {
        interval: 1000; running: true; repeat: true; triggeredOnStart: true
        onTriggered: {
            var now = new Date()
            Prefs.minuteNow = Prefs.minuteOf(now)
            win.clockText = Qt.formatTime(now,
                        (Prefs.clock24 ? "HH:mm" : "hh:mm") + (Prefs.seconds ? ":ss" : "")
                        + (Prefs.clock24 ? "" : " ap"))
            win.dateText = Qt.formatDate(now, "ddd d MMM")
        }
    }

    /* The area the desktop actually has, once the taskbar has taken its edge.
       Drawn nothing, anchored to by everything: the icon column, the marquee
       surface, the stage and the status rail all measure themselves against
       this rather than against the window, so moving the bar moves the
       desktop with it. */
    Item {
        id: content
        anchors {
            fill: parent
            leftMargin: win.insetLeft
            rightMargin: win.insetRight
            topMargin: win.insetTop
            bottomMargin: win.insetBottom
        }
    }

    // ── desktop icons ──────────────────────────────────────────
    DesktopIcons {
        id: icons
        anchors { left: content.left; top: content.top; margins: 14 * win.s }
        /* Above the marquee surface. Same z, and the surface — declared later —
           would sit on top and swallow every click on an icon. */
        z: 2
        width: win.iconColWidth
        openIds: win.shownIds
        startingIds: Apps.startingIds
        onContextRequested: function (id, sx, sy) { win.openIconMenu(id, sx, sy) }
        onActivated: function (id) {
            win.openEntry(id)
        }
    }

    /* Desktop surface: rubber-band selection and the desktop menu.
       Below every panel, above the signal — dragging over the rail or the
       taskbar must not start a marquee. */
    MouseArea {
        id: surface
        anchors { left: content.left; right: rail.left; top: content.top; bottom: content.bottom }
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        z: 1

        property real ox: 0
        property real oy: 0
        property bool dragging: false

        onPressed: function (mouse) {
            if (mouse.button === Qt.RightButton) {
                var g = surface.mapToItem(null, mouse.x, mouse.y)
                win.openDesktopMenu(g.x, g.y)
                return
            }
            desktopMenu.dismiss()
            iconMenu.dismiss()
            Windows.leaveFront()
            ox = mouse.x; oy = mouse.y
            marquee.x = mouse.x; marquee.y = mouse.y
            marquee.width = 0; marquee.height = 0
            dragging = true
        }
        onPositionChanged: function (mouse) {
            if (!dragging) return
            marquee.x = Math.min(ox, mouse.x)
            marquee.y = Math.min(oy, mouse.y)
            marquee.width = Math.abs(mouse.x - ox)
            marquee.height = Math.abs(mouse.y - oy)
            // A click is a click, not a zero-sized drag.
            if (marquee.width > 3 || marquee.height > 3) {
                var p = surface.mapToItem(icons, marquee.x, marquee.y)
                icons.selectedIds = icons.idsInRect(p.x, p.y, marquee.width, marquee.height)
            }
        }
        onReleased: {
            if (dragging && marquee.width < 4 && marquee.height < 4)
                icons.selectedIds = []      // a bare click clears the selection
            dragging = false
        }

        Rectangle {
            id: marquee
            visible: surface.dragging && (width > 3 || height > 3)
            color: Theme.tint(0.05)
            border.width: 1
            border.color: Theme.accent
        }
    }

    // ── status rail ────────────────────────────────────────────
    /* Processes takes the leftover height, down to a floor of four rows. Sized
       purely by what was left, an 800px-tall screen gave it 45px and it showed
       nothing at all; below the floor the rail scrolls instead, which is the
       honest failure — the panel is short, not empty. */
    Flickable {
        id: rail
        /* Around the panels, inside what is clipped: their shadows fall here.
           Without it they end in a straight line, and show as a grey strip. */
        readonly property real edge: 12 * win.s
        contentHeight: Math.max(height, edge + railCol.height + 10 * win.s + procPanel.height)
        boundsBehavior: Flickable.StopAtBounds
        width: win.railWidth + 2 * edge
        anchors {
            right: content.right
            top: content.top
            bottom: content.bottom; bottomMargin: 6 * win.s
        }
        clip: true

        Column {
            id: railCol
            x: rail.edge
            width: win.railWidth
            anchors { top: parent.top; topMargin: rail.edge }
            spacing: 10 * win.s

            Panel {
                width: parent.width
                title: "System"
                                Column {
                    width: parent.width
                    spacing: 9
                    MicroReadout {
                        code: System.cpu.cores + " cores"
                              + (System.cpu.ghz ? " · " + System.cpu.ghz + " GHz" : "")
                        label: "Processor"
                        value: System.cpu.usage + "%"
                        level: System.cpu.usage
                    }
                    MicroReadout {
                        code: System.memory.usedGb + " / " + System.memory.totalGb + " GB"
                        label: "Memory"
                        value: System.memory.usage + "%"
                        level: System.memory.usage
                    }
                    MicroReadout {
                        code: System.storage.freeGb + " / " + System.storage.totalGb + " GB free"
                        label: "Storage"
                        value: System.storage.usage + "%"
                        level: System.storage.usage
                    }
                    MicroReadout {
                        code: System.thermal.fanRpm ? "Fan " + System.thermal.fanRpm + " RPM" : "No fan data"
                        label: "Temperature"
                        known: System.thermal.celsius !== undefined
                               && System.thermal.celsius !== null
                        value: known ? System.thermal.celsius + "°C" : "No sensor"
                        level: System.thermal.celsius || 0
                        critical: System.thermal.celsius > 85
                    }
                    /* Not a MicroReadout: a battery has its own drawing, and it
                       says charging as well as how much. */
                    Item {
                        width: parent.width
                        height: 34

                        /* Same reading order as the MicroReadouts above it:
                           name and reading on one line, detail quiet below.
                           This row kept the old arrangement -- "2H 40M
                           REMAINING" on top and the word BATTERY under it --
                           after the others were changed, so the rail asked the
                           eye to run the last row backwards. */
                        Text {
                            id: battName
                            anchors { left: parent.left; top: parent.top }
                            text: "Battery"
                            color: Theme.textBody
                            font.family: Theme.face
                            font.pixelSize: Theme.sizeXs
                        }
                        Text {
                            anchors { left: parent.left; top: battName.bottom; topMargin: 2 }
                            text: !Power.present ? "No battery"
                                : Power.onAc ? (Power.remaining ? Power.remaining + " to full"
                                                                : "Charging")
                                : (Power.remaining ? Power.remaining + " remaining"
                                                   : Power.state)
                            color: Theme.textMuted
                            font.family: Theme.face
                            font.pixelSize: Theme.size2xs
                        }
                        BatteryGauge {
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            percent: Power.present ? Power.percent : 100
                            charging: Power.onAc
                            present: Power.present
                        }
                    }
                }
            }

            Panel {
                width: parent.width
                title: "Network"
                code: {
                    var p = System.primary
                    return p && p.name ? p.name : "No link"
                }
                Column {
                    width: parent.width
                    spacing: 8
                    Waveform {
                        id: netTrace
                        width: parent.width
                        height: 34 * win.s
                        live: {
                            var p = System.primary
                            return !!(p && p.name)
                        }

                        /* Real throughput, scaled against the highest rate seen
                           this session so a 2 MB/s burst on a quiet link is
                           still visible. */
                        property real peak: 0.25

                        Connections {
                            target: System
                            function onChanged() {
                                var p = System.primary
                                var total = (p.downMbs || 0) + (p.upMbs || 0)
                                netTrace.peak = Math.max(netTrace.peak, total)
                                var h = netTrace.series.slice(-59)
                                h.push(total / netTrace.peak)
                                netTrace.series = h
                            }
                        }
                    }
                    Item {
                        width: parent.width
                        height: downText.implicitHeight
                        Text {
                            id: downText
                            anchors.left: parent.left
                            text: "Down " + (System.primary.downMbs || 0) + " MB/s"
                            color: Theme.textMuted
                            font.family: Theme.face
                            font.pixelSize: Theme.sizeXs
                        }
                        Text {
                            anchors.right: parent.right
                            text: "Up " + (System.primary.upMbs || 0) + " MB/s"
                            color: Theme.textMuted
                            font.family: Theme.face
                            font.pixelSize: Theme.sizeXs
                        }
                    }
                }
            }

            Panel {
                width: parent.width
                title: "Security"
                code: Security.okCount + " of " + Security.rows.length + " ok"
                /* The mark by the title is the only thing on the rail that says
                   "look here", and it was hardcoded on two panels and off on
                   the other two -- decoration where a signal was implied. It
                   is worth something only if it tracks a condition, so the
                   panel is marked when a check wants attention and is otherwise
                   as quiet as the rest. */
                active: {
                    for (var i = 0; i < Security.rows.length; i++) {
                        var st = Security.rows[i].state
                        if (st === "attention" || st === "critical")
                            return true
                    }
                    return false
                }
                StatusList {
                    width: parent.width
                    rows: Security.rows
                }
            }

        }

        Panel {
            id: procPanel
            anchors {
                left: railCol.left; right: railCol.right
                top: railCol.bottom; topMargin: 10 * win.s
            }
            height: Math.max(140 * win.s,
                             rail.height - rail.edge - railCol.height - 10 * win.s)
            stretch: true
            title: "Processes"
            code: procList.shown + " of " + Processes.top.length
            ProcessList {
                id: procList
                anchors.fill: parent
                rows: Processes.top
                onContextRequested: function (pid, name, sx, sy) {
                    win.openProcessMenu(pid, name, sx, sy)
                }
            }
        }
    }

    /* Says there is more rail below.
     *
     * On an 800px-tall screen System, Network and Security use nearly the
     * whole column, so Processes starts a few pixels above the fold: its
     * header showed, its rows did not, and the header cheerfully said "2 of
     * 8" about two rows nobody could see. The rail has always scrolled --
     * there was simply nothing anywhere saying so, and a panel cut off with
     * no scroll affordance reads as a rendering fault rather than as content
     * continuing. */
    Rectangle {
        anchors {
            left: rail.left; leftMargin: rail.edge
            right: rail.right; rightMargin: rail.edge
            bottom: rail.bottom
        }
        height: 28 * win.s
        visible: rail.contentHeight > rail.height + 1
        opacity: rail.atYEnd ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
        gradient: Gradient {
            GradientStop { position: 0.0; color: "transparent" }
            GradientStop { position: 1.0; color: Theme.bgVoid }
        }
    }

    // ── app launcher ───────────────────────────────────────────
    AppLauncher {
        id: launcherPanel
        openIds: win.shownIds
        parent: win.deck
        anchors.fill: parent
        edge: Prefs.taskbarEdge
        inset: win.barSize
        visible: win.launcherOpen
        z: 55
        onLaunched: function (id, exec) {
            win.launcherOpen = false
            win.openEntry(id)
        }
        /* A command-line tool has no window of its own, so the shell gives it
           one that stays open after the command exits. */
        onLaunchedTool: function (id, title, probe) {
            win.launcherOpen = false
            win.openEntry(id)
        }
        onContextRequested: function (id, sx, sy) { win.openIconMenu(id, sx, sy) }
        onDismissed: win.launcherOpen = false
    }

    Timer {
        id: ctxPreview
        interval: 900
        onTriggered: win.openDesktopMenu(win.width * 0.28, win.height * 0.22)
    }

    // ── wireless popup ─────────────────────────────────────────
    WifiPopup {
        parent: win.deck
        anchors.fill: parent
        edge: Prefs.taskbarEdge
        inset: win.barSize
        visible: win.wifiOpen
        z: 60
        onDismissed: win.wifiOpen = false
    }

    BluetoothPopup {
        parent: win.deck
        anchors.fill: parent
        edge: Prefs.taskbarEdge
        inset: win.barSize
        visible: win.btOpen
        z: 60
        onDismissed: win.btOpen = false
    }

    BluetoothQuestion {
        parent: win.deck
        anchors.fill: parent
        visible: win.btAsks
        z: 70
    }

    PasswordWindow { transientParent: null }

    MediaPopup {
        parent: win.deck
        anchors.fill: parent
        edge: Prefs.taskbarEdge
        inset: win.barSize
        visible: win.mediaOpen
        z: 61
        onDismissed: win.mediaOpen = false
    }

    DropPopup {
        parent: win.deck
        anchors.fill: parent
        edge: Prefs.taskbarEdge
        inset: win.barSize
        visible: win.dropOpen
        z: 61
        onDismissed: win.dropOpen = false
    }
    Connections {
        target: Drop
        // Somebody is at the door, or the file manager has something to send.
        function onWanted() {
            win.dropOpen = true
        }
        function onFailed(message) { win.notify(message, true) }
    }

    ClipboardPopup {
        id: clipPanel
        parent: win.deck
        anchors.fill: parent
        edge: Prefs.taskbarEdge
        inset: win.barSize
        visible: win.clipOpen
        z: 61
        onDismissed: win.clipOpen = false
        onChosen: function (id) {
            var to = Windows.windows.filter(function (w) { return w.activated && !w.minimized })[0]
            win.clipOpen = false
            if (to) Clipboard.paste(id, /foot|term/i.test(to.appId))
            else { Clipboard.use(id); win.notify("Copied") }
        }
    }
    Binding { target: Above; property: "dark"; value: Prefs.dark }
    Binding { target: Above; property: "family"; value: Theme.face }
    Connections { target: Above; function onWanted(what, path) { PowerActions.withPicture(what, path) } }
    Connections {
        target: Recorder
        function onSaved(path) { win.notify("Recorded, in Videos: " + path.replace(/.*\//, "")) }
        function onFailed(why) { win.notify(why, true) }
    }
    function pictured(path) { if (Above.available) Above.picture(path); else notify("Saved in Pictures: " + path.replace(/.*\//, "")) }

    PowerMenu {
        parent: win.deck
        anchors.fill: parent
        visible: win.powerOpen
        z: 62
        onDismissed: win.powerOpen = false
    }

    // ── context menus ──────────────────────────────────────────
    ContextMenu {
        id: desktopMenu
        parent: win.deck
        onVisibleChanged: if (visible) win.lift()
        anchors.fill: parent
        z: 70
        onPicked: function (action) {
            switch (action) {
            case "terminal":  win.openEntry("terminal", true); break
            case "launcher":  win.launcherOpen = true; break
            case "dark":      Prefs.setDark(!Prefs.dark); break
            case "scanline":  Prefs.scanline = !Prefs.scanline; break
            case "spider":    Prefs.spider = !Prefs.spider; break
            case "spin":      Prefs.spin = !Prefs.spin; break
            case "taskbar": {
                // Round the four edges, ending back where it started.
                var order = ["bottom", "left", "top", "right"]
                var i = order.indexOf(Prefs.taskbarEdge)
                Prefs.taskbarEdge = order[(i + 1) % order.length]
                win.notify("Taskbar moved to the " + Prefs.taskbarEdge)
                break
            }
            case "settings":  win.openSettings(); break
            case "power":     win.powerOpen = true; break
            case "shot":       PowerActions.screenshot("full"); break
            case "shotregion": PowerActions.screenshot("region"); break
            case "record":     Recorder.toggle(win.screen.name); break
            case "clipboard":  win.clipOpen = true; break
            case "lock":       PowerActions.lockScreen(); break
            }
        }
    }

    ContextMenu {
        id: iconMenu
        parent: win.deck
        onVisibleChanged: if (visible) win.lift()
        anchors.fill: parent
        z: 71
        onPicked: function (action) {
            if (action === "kill") {
                var why = Processes.terminate(win.menuTargetPid)
                // Refusals and failures both come back as text; say it rather
                // than leaving the row sitting there unchanged.
                win.notify(why === ""
                           ? "Asked " + win.menuTargetName + " to quit"
                           : why, why !== "")
                return
            }
            var words = action.split(" ")
            if (words.length > 1) {
                if (words[0] === "raise") taskbar.raise(words[1])
                else if (words[0] === "lower") taskbar.lower(words[1])
                else if (words[0] === "maximise") Windows.toggleMaximized(words[1])
                return
            }
            var id = win.menuTargetId
            if (!id) return
            switch (action) {
            case "open": win.launcherOpen = false; win.openEntry(id); break
            case "another": win.launcherOpen = false; win.openEntry(id, true); break
            case "shut":
                String(win.menuKeys).split(" ").forEach(function (k) { taskbar.shut(k) })
                break
            case "pinbar":  Prefs.toggleIn("taskbar", id); break
            case "pindesk": Prefs.toggleIn("desktop", id); break
            }
        }
    }

    // ── settings ───────────────────────────────────────────────
    SettingsWindow {
        id: settingsPanel
        parent: win.settingsLifted ? over.contentItem : win.contentItem
        visible: win.settingsShown
        // A tap on a menu was also felt by whatever row was right behind it.
        enabled: !win.menuUp
        // The middle of `content`, spelled out: it may be in the other window.
        x: Math.round((win.width + win.insetLeft - win.insetRight - width) / 2)
        y: Math.round((win.height + win.insetTop - win.insetBottom - height) / 2)
        width: Math.min(860 * win.s, win.width - 60)
        height: Math.min(690 * win.s, win.height - 90)
        z: 50
        onClosed: win.settingsOpen = false
        onLowered: { win.settingsAway = true; win.settingsFront = false }
        onTold: function (text, bad) { win.notify(text, bad) }
    }
    /* Pressed anywhere, it comes forward: once the hand is off it, or the
       button under the pointer would be moved to another window half pressed. */
    Item {
        parent: settingsPanel
        anchors.fill: parent
        z: 100
        PointHandler {
            // In a window of its own, coming forward is the compositor's part.
            property bool behind: false
            onActiveChanged: {
                if (active) behind = !win.settingsLifted && !win.settingsFront
                else if (behind) { behind = false; Qt.callLater(win.openSettings) }
            }
        }
    }

    // ── notifications ──────────────────────────────────────────
    /* Inside the desktop window, where the glass can be drawn, for as long as
       nothing covers it. With windows open they go over them; see Above.h. */
    Notifications {
        id: toasts
        anchors.fill: parent
        bottomInset: win.insetBottom
        z: 80
    }

    /* Notifications raised by applications, over the bus every Linux program
       already uses. Until this the stack above the taskbar could only ever
       show what the shell itself had to say — a download finishing or a job
       failing went nowhere at all. */
    Connections {
        target: Notify
        function onPosted(id, appName, summary, body, error, timeoutMs) {
            // Summary is the headline and body the detail; senders use either
            // or both, so joining them is the only form that never loses text.
            var text = summary
            if (body) text = text ? text + " — " + body : body
            if (!text) text = appName
            win.notify(text, error)
        }
    }

    function notify(text, isError) {
        // Seen from under a window it would not be seen at all.
        if (Above.available && Windows.windows.some(function (w) { return !w.minimized })) Above.message(text, isError === true)
        else toasts.push(text, isError === true)
    }

    /* Everything that used to happen silently now says so. A launch that fails
       is one of these, not the only one. */
    Connections { target: Leaving; function onRefused(why) { win.notify(why, true) } }
    Connections {
        target: System
        function onRoomLow(megabytes) {
            win.notify("Only " + megabytes + " MB left "
                       + (Medium.live && !Medium.persistent ? "in this session, which lives in memory." : "to save in.")
                       + " Empty the trash or delete something big.", megabytes < 200)
        }
    }
    Connections {
        target: Power
        function onLow(percent, remaining) {
            win.notify(percent > 5 ? "Battery at " + percent + "%." + (remaining ? " About " + remaining + " left." : "")
                                   : "Battery at " + percent + "%. Save your work and plug in: soon this shuts down by itself.", percent <= 10)
        }
    }
    // When the desktop has settled: what was not saved the last time.
    Timer { interval: 3500; running: true; onTriggered: Leaving.offer() }

    Connections {
        target: Apps
        function onErrorChanged() {
            if (Apps.lastError) {
                win.notify(Apps.lastError, true)
                Apps.clearError()
            }
        }
    }

    Connections {
        target: Network
        property string wasOn: ""
        property string told: ""
        readonly property bool seen: win.wifiOpen
                                     || (win.settingsShown && settingsPanel.section === "NETWORK")
        // What there is a panel open to show is not said a second time.
        function onChanged() {
            var now = win.wifiName
            if (now !== wasOn) {
                if (seen) {}
                else if (now) win.notify("Connected to " + now)
                else if (!Network.joining) win.notify("Disconnected from " + wasOn)
                if (now || !Network.joining) wasOn = now
            }
            if (Network.lastError !== told) {
                told = Network.lastError
                if (told && !seen)
                    win.notify(told, true)
            }
        }
    }

    Connections {
        target: Bluetooth
        readonly property bool seen: win.btOpen
                                     || (win.settingsShown && settingsPanel.section === "BLUETOOTH")
        property string told: ""
        function onArrived(name) { if (!seen) win.notify("Connected to " + name) }
        function onDeparted(name) { if (!seen) win.notify(name + " disconnected") }
        function onBatteryLow(name, percent) { win.notify(name + " is at " + percent + "%", true) }
        function onQuestionChanged() { if (win.btAsks) win.lift() }
        function onChanged() {
            if (Bluetooth.lastError === told) return
            told = Bluetooth.lastError
            if (told && !seen) win.notify(told, true)
        }
    }

    // ── taskbar ────────────────────────────────────────────────
    Taskbar {
        id: taskbar
        edge: Prefs.taskbarEdge
        thickness: win.barSize
        band: Prefs.taskbarBase * win.s

        /* Placed with plain geometry, not anchors, and that is the whole fix
           for a bar that ate the screen.
         *
         * It used to switch anchors per edge, setting the two that did not
         * apply to undefined. That is the documented way to clear an anchor
         * and it works at load — every edge looked right on a fresh start.
         * Changing the edge while running is where it came apart: the anchors
         * for the old edge did not reliably let go, so moving the bar from the
         * bottom to the left left it anchored left *and* right *and* top *and*
         * bottom. Anchored on all four sides an Item fills its parent, so the
         * bar became the size of the screen — and since the bar paints itself
         * a nearly solid background, the entire desktop went behind a sheet
         * with the icons stranded in the middle of it. It read as the bar
         * having lost its position; it had actually swallowed the display.
         *
         * Four bindings that each compute one number cannot get into that
         * state. There is nothing to clear.
         */
        width:  Prefs.taskbarVertical ? win.barSize : win.width
        height: Prefs.taskbarVertical ? win.height : win.barSize
        x: Prefs.taskbarEdge === "right"  ? win.width  - win.barSize : 0
        y: Prefs.taskbarEdge === "bottom" ? win.height - win.barSize : 0
        z: 30
        settings: ({ open: win.settingsOpen, away: win.settingsAway, front: win.settingsFront })
        onSettingsAsked: function (what) { win.settingsDo(what) }
        openIds: Apps.openIds
        startingIds: Apps.startingIds
        clock: win.clockText
        date: win.dateText
        vpnUp: {
            for (var i = 0; i < Security.rows.length; i++)
                if (Security.rows[i].label === "VPN")
                    return Security.rows[i].state === "ok"
            return false
        }
        ifaceName: {
            var p = System.primary
            return p && p.name ? p.name : ""
        }
        battery: Power.percent
        batteryPresent: Power.present
        batteryCharging: Power.onAc
        onLaunched: function (id) { win.pressPinned(id) }
        onNewWindowRequested: function (id) { win.openEntry(id, true) }
        onWindowMenuRequested: function (app, keys, sx, sy) { win.openWindowMenu(app, keys, sx, sy) }
        launcherOpen: win.launcherOpen
        onMenuToggled: win.launcherOpen = !win.launcherOpen
        onWifiRequested: win.wifiOpen = !win.wifiOpen
        onPowerRequested: win.powerOpen = !win.powerOpen
        powerOpen: win.powerOpen
        onMediaRequested: win.mediaOpen = !win.mediaOpen
        onBatteryRequested: { settingsPanel.section = "POWER"; win.openSettings() }
        mediaOpen: win.mediaOpen
        onDropRequested: win.dropOpen = !win.dropOpen
        dropOpen: win.dropOpen
        wifiOpen: win.wifiOpen
        wifiAvailable: Network.available
        wifiConnected: win.wifiOn
        wifiSsid: win.wifiName
        onContextRequested: function (id, sx, sy) { win.openIconMenu(id, sx, sy) }
        /* The Bluetooth badge used to be a label with nothing behind it: the
           radio's state was visible and unreachable, so the only way to connect
           a headset was to know that Settings had a Bluetooth section. */
        onBluetoothRequested: win.btOpen = !win.btOpen
        btOpen: win.btOpen
    }
}
