import QtQuick
import QtQuick.Window
import Symbiote

/* The taskbar, on whichever edge it has been put.
 *
 * Two things were wrong with it.
 *
 * The pinned row was centred on the bar and the open-window list was anchored
 * between that row and the tray. So the more was pinned, the less room the
 * window list had — and since the centred row grows in both directions, past a
 * certain point the space between it and the tray went to zero and the window
 * list was simply not drawn, or drawn under the clock. Open windows are the
 * part of a taskbar people actually use, and they were the part that got
 * squeezed out.
 *
 * And it could only ever be at the bottom. A 16:9 laptop panel has vertical
 * pixels to spare in neither direction, and 72 of them at the bottom is a real
 * cost; on the side it is width, of which there is plenty.
 *
 * So the bar is three pieces of glass — launcher and pinned, then windows, then the tray
 * — laid out along whichever axis it is on. The window zone takes what is left
 * after the two fixed ends and scrolls inside itself. It cannot be covered,
 * because nothing is on top of it.
 *
 * There is no strip behind them. The desktop runs to the edge of the screen and
 * each piece floats on it, as wide as what it holds.
 */
Item {
    id: root

    /** "bottom" | "top" | "left" | "right" */
    property string edge: "bottom"
    readonly property bool vertical: edge === "left" || edge === "right"
    /** The whole bar, label column included. */
    property int thickness: 72
    /* Just the band the icons sit in. On a vertical bar the rest is the column
       the names are written in, and sizing buttons from the full thickness
       made them half as big again as they should be, with the spacing to
       match. */
    property int band: 72

    /* A sensible default for a bar filling one edge of its parent. Both real
       callers override all four of x, y, width and height with plain
       geometry — see the note in Main.qml about what anchoring this thing per
       edge used to do to the screen. */
    height: vertical ? (parent ? parent.height : 0) : thickness
    width: vertical ? thickness : (parent ? parent.width : 0)

    property var openIds: []
    property var startingIds: []
    property string clock: ""
    property string date: ""
    property bool vpnUp: false
    property string ifaceName: ""
    property int battery: 100
    property bool batteryPresent: false
    property bool batteryCharging: false
    property bool launcherOpen: false

    signal launched(string id)
    /* Middle click. The convention on every dock that has more than one window
       per application, and the only way to get a second terminal without going
       through a context menu. */
    signal newWindowRequested(string id)
    signal contextRequested(string id, real sx, real sy)
    signal wifiRequested()
    signal powerRequested()
    signal mediaRequested()
    signal batteryRequested()
    signal dropRequested()
    signal menuToggled()

    property bool mediaOpen: false
    property bool dropOpen: false
    property bool powerOpen: false
    property bool wifiConnected: false
    property bool wifiAvailable: false
    property string wifiSsid: ""
    property bool wifiOpen: false

    /* ── what is open ───────────────────────────────────────────
     *
     * A button for every window, as long as each still has room for a name.
     * After that, one for every program, with a count. The order is the order
     * they were opened in, until a button is dragged somewhere else; nothing
     * else moves one but a window closing.
     *
     * The list is kept and changed in place. It used to be replaced as a whole,
     * and a terminal that rewrites its title with every command threw away the
     * button you were about to press. */
    ListModel { id: tiles }

    /** Every window, with the program it belongs to. */
    readonly property var windows: programs.concat(settings.open ? [{
        key: "settings", title: "Settings", app: "settings", name: "Settings",
        activated: settings.front, minimized: settings.away, maximized: false,
        // Last used or not only matters among windows of one program.
        fronted: 0, glyph: "settings", icon: Prefs.iconPaths["settings"] || "" }] : [])
    /** Settings is drawn by the shell and the compositor has no window for it. */
    property var settings: ({ open: false, away: false, front: false })
    signal settingsAsked(string what)
    function raise(key) { if (key === "settings") settingsAsked("raise"); else Windows.activate(key) }
    function lower(key) { if (key === "settings") settingsAsked("lower"); else Windows.minimize(key) }
    function shut(key) { if (key === "settings") settingsAsked("close"); else Windows.closeWindow(key) }

    readonly property var programs: Windows.windows.map(function (w) {
        var who = Apps.describeWindow(w.appId)
        var own = Prefs.appById(who.id)
        var name = own ? own.short : who.title || w.title
        // A window that only gives its program's name gets the one we call it by.
        var title = w.title === w.appId ? name : w.title
        // "Inbox - Mozilla Firefox", next to Firefox's icon, is "Inbox".
        var tail = title.match(/^(.+?)\s+[-–—]\s+([^-–—]+)$/)
        if (tail && (tail[2].indexOf(name) !== -1 || tail[2] === who.title)) title = tail[1]
        return { key: w.key, title: title, activated: w.activated && !root.settings.front, minimized: w.minimized,
                 maximized: w.maximized, fronted: w.fronted, app: who.id,
                 name: name,
                 glyph: own ? own.glyph : who.glyph || "app",
                 icon: own ? (Prefs.iconPaths[who.id] || own.icon || "") : who.icon || "" }
    })
    function windowsOf(id) {
        return root.windows.filter(function (w) { return w.app === id })
    }
    function windowsIn(keys) {
        var set = String(keys).split(" ")
        return root.windows.filter(function (w) { return set.indexOf(w.key) !== -1 })
    }

    /** The narrowest a button can be and still say something. */
    readonly property int tileLeast: 112
    readonly property bool grouped: vertical
        || root.windows.length * (tileLeast + 4) > windowZone.width - 12

    /* Where each window was put, by key. The order buttons are in has to
       outlive them: they come and go when the bar starts or stops grouping. */
    property var order: []
    function remember() {
        var out = []
        for (var i = 0; i < tiles.count; i++)
            if (tiles.get(i).keys !== "") out = out.concat(tiles.get(i).keys.split(" "))
        root.order = out
    }
    /** The button being dragged, and nothing is rearranged under the hand. */
    property bool dragging: false
    onDraggingChanged: if (!dragging) { remember(); sync() }

    function sync() {
        if (root.dragging) return
        var want = [], at = {}
        var open = root.windows.slice()
        var place = function (w) {
            var p = root.order.indexOf(w.key)
            return p === -1 ? root.order.length + root.windows.indexOf(w) : p
        }
        open.sort(function (a, b) { return place(a) - place(b) })
        for (var i = 0; i < open.length; i++) {
            var w = open[i]
            var k = root.grouped ? "app " + w.app : w.key
            if (at[k] === undefined) {
                at[k] = want.length
                want.push({ key: k, app: w.app, keys: w.key, count: 1, label: w.title,
                            glyph: w.glyph, icon: w.icon, front: w.activated,
                            resting: w.minimized, starting: false })
                continue
            }
            var t = want[at[k]]
            t.keys += " " + w.key
            t.count++
            t.label = w.name
            t.front = t.front || w.activated
            t.resting = t.resting && w.minimized
        }
        /* On its way. A program that takes ten seconds to show itself is
           announced where its window will be, or the click looks lost. */
        for (var s = 0; s < root.startingIds.length; s++) {
            var id = root.startingIds[s]
            if (root.windowsOf(id).length) { Qt.callLater(Apps.appeared, id); continue }
            if (Prefs.taskbarIds.indexOf(id) !== -1) continue
            var e = Prefs.appById(id)
            if (e) want.push({ key: "start " + id, app: id, keys: "", count: 0,
                               label: e.short || e.title, glyph: e.glyph || "app",
                               icon: Prefs.iconPaths[id] || e.icon || "", front: false,
                               resting: true, starting: true })
        }

        for (var n = 0; n < want.length; n++) {
            var j = n
            while (j < tiles.count && tiles.get(j).key !== want[n].key) j++
            if (j === tiles.count) { tiles.insert(n, want[n]); continue }
            if (j !== n) tiles.move(j, n, 1)
            var have = tiles.get(n)
            for (var role in want[n])
                if (have[role] !== want[n][role]) tiles.setProperty(n, role, want[n][role])
        }
        if (tiles.count > want.length) tiles.remove(want.length, tiles.count - want.length)
        remember()
        // The last window went while its card was up.
        if (root.tipKeys !== "" && !root.tipWindows.length) root.hideTip()
    }
    Connections {
        target: Windows
        // Super and a number: the button at that place, as if it were clicked.
        function onNumberPressed(n) {
            if (n >= 1 && n <= tiles.count) root.press(root.windowsIn(tiles.get(n - 1).keys))
        }
    }
    onWindowsChanged: sync()
    onGroupedChanged: sync()
    onStartingIdsChanged: sync()
    Component.onCompleted: sync()

    /* A click on a program or on its windows. One window comes to the front,
       or goes away if it is there already. Of several, the last one used comes
       first and every further click brings the next. */
    function press(list) {
        if (!list.length) return
        var front = -1, last = 0
        for (var i = 0; i < list.length; i++) {
            if (list[i].activated) front = i
            if (list[i].fronted > list[last].fronted) last = i
        }
        if (front === -1) root.raise(list[last].key)
        else if (list.length === 1) root.lower(list[0].key)
        else root.raise(list[(front + 1) % list.length].key)
    }

    /** Right click on a button: `keys` are its windows, `app` its program. */
    signal windowMenuRequested(string app, string keys, real sx, real sy)

    readonly property int cell: Math.round(root.band * 0.70)
    /* Whole pixels to a cell of the drawing, and the same number for every icon
       on the bar, tray included. */
    readonly property int iconSize: Theme.navIcon / 2 * Math.max(2, Math.round(
        (Prefs.taskbarSize === "large" ? 3 : 2) * root.band / Prefs.taskbarBase))
    readonly property int trayIcon: Theme.navIcon

    /* What is pinned, everyday programs first and hacking tools after them, each
       in the order they were pinned. A `null` is the line between the two. */
    readonly property var pinned: {
        var apps = [], tools = []
        for (var i = 0; i < Prefs.taskbarIds.length; i++) {
            var a = Prefs.appById(Prefs.taskbarIds[i])
            if (a) (a.kind === "tool" ? tools : apps).push(a)
        }
        return apps.length && tools.length ? apps.concat([null], tools) : apps.concat(tools)
    }

    /** From the screen edge to the glass, on every side. */
    readonly property int gap: 6
    /** Across the bar: the thickness of the glass itself. */
    readonly property int depth: thickness - gap * 2

    // ── what is under the pointer ──────────────────────────────
    /* Asked for by resting on a button, not by crossing it. Once one is up the
       next is immediate, and it waits a moment before going, so that the hand
       can get from the button to the card. */
    property Item tipFor: null
    property string tipText: ""
    /** The windows it is about, when it is about windows. */
    property string tipKeys: ""
    property string tipApp: ""
    readonly property var tipWindows: tipKeys !== "" ? windowsIn(tipKeys)
                                    : tipApp !== "" ? windowsOf(tipApp) : []
    property bool tipUp: false
    /** The pointer is on the button itself. Leaving the card for it is heard
     *  after arriving on it, so the one must not undo the other. */
    property bool tipHeld: false
    function tip(item, text, app, keys) {
        tipFor = item
        tipText = text
        tipApp = app || ""
        tipKeys = keys || ""
        tipHeld = true
        tipGoes.stop()
        if (!tipUp) tipComes.restart()
    }
    function untip(item) { if (tipFor === item) { tipHeld = false; tipComes.stop(); tipGoes.restart() } }
    function hideTip() { tipComes.stop(); tipGoes.stop(); tipUp = false }
    Timer { id: tipComes; interval: 380; onTriggered: root.tipUp = !!root.tipFor }
    Timer { id: tipGoes; interval: 220; onTriggered: if (!card.hovered && !root.tipHeld) root.hideTip() }

    BarCard {
        id: card
        desktop: root.Window.window
        edge: root.edge
        bar: Qt.rect(root.x, root.y, root.width, root.height)
        shown: root.tipUp && (root.tipText !== "" || rich)
        words: root.tipText
        list: root.tipWindows
        name: list.length ? list[0].name : ""
        glyph: list.length ? list[0].glyph : ""
        icon: list.length ? list[0].icon : ""
        /* Worked out when it is asked for, and again when the button moves. */
        at: {
            var it = root.tipFor
            if (!it) return 0
            var q = it.x + it.y + it.width + winList.contentX + winList.contentY + winList.x + winList.y
            var c = it.mapToItem(root, it.width / 2, it.height / 2)
            return q === undefined ? 0 : root.vertical ? c.y : c.x
        }
        onHoveredChanged: if (!hovered) tipGoes.restart(); else tipGoes.stop()
        onRaise: function (key) { root.hideTip(); root.raise(key) }
        onLower: function (key) { root.lower(key) }
        onMaximise: function (key) { Windows.toggleMaximized(key) }
        onShut: function (key) { root.shut(key) }
    }

    // ── zone one: the mark, then what is pinned ────────────────
    Item {
        id: leadZone
        // Always the near corner, so this needs no anchors at all.
        x: root.gap
        y: root.gap
        width: root.vertical ? root.depth : lead.width + 16
        height: root.vertical ? lead.height + 16 : root.depth

        Glass { radius: Theme.radius }
        HoverHandler { id: leadHover }

        Grid {
            id: lead
            /* On a vertical bar the icons centre in the band, not in the whole
               width — the rest of the width is the column their names are
               written in, and centring across both put every icon halfway into
               its own label. */
            anchors.verticalCenter: parent.verticalCenter
            /* Centred with a coordinate rather than a switching anchor: on a
               vertical bar within the icon band, on a horizontal one within
               the zone. The old form also read `x: ... : x`, a binding on
               itself, which QML resolves by leaving x wherever it happened to
               be — so after a move the zone's contents kept the offset from
               the layout they had just left. */
            x: root.vertical ? Math.round((root.band - root.gap * 2 - width) / 2)
                             : Math.round((parent.width - width) / 2)
            /* Grid rather than a Row and a Column with the same children
               written out twice.

               Only `columns` is ever set, and it is never zero.
               Setting rows and columns together looked tidy and was a trap:
               the two bindings do not update in the same instant, so moving
               the bar between a horizontal edge and a vertical one passed
               through a moment where both read 1. A Grid told it has one row
               and one column drops everything past the first item — the bar
               kept its shape and its background and simply came back empty.
               One column stacks; a column count past the item count is a row. */
            columns: root.vertical ? 1 : 99
            flow: Grid.LeftToRight
            spacing: 4

            // The launcher mark.
            Item {
                width: root.cell
                height: root.cell

                HoverHandler {
                    id: menuHover
                    cursorShape: Qt.PointingHandCursor
                    onHoveredChanged: hovered ? root.tip(parent, "Applications") : root.untip(parent)
                }
                TapHandler { onTapped: { root.hideTip(); Fx.burst(parent, 20); root.menuToggled() } }

                /* No frame. The mark is a shape with its own silhouette, and
                   boxing it made the corner look like a button with a sticker
                   on it. Reached for, it lifts, like everything beside it. */
                Image {
                    anchors.centerIn: parent
                    width: root.iconSize + 6
                    height: width
                    source: "qrc:/assets/symbiote-128" + Theme.night + ".png"
                    fillMode: Image.PreserveAspectFit
                    smooth: true
                    sourceSize.width: 128
                    sourceSize.height: 128
                    scale: (menuHover.hovered || root.launcherOpen) && Prefs.motionMoves ? 1.12 : 1.0
                    Behavior on scale { NumberAnimation { duration: Prefs.dur(Theme.durFast)
                                                          easing.type: Theme.easeOut } }
                }
            }

            BarRule {}

            Repeater {
                model: root.pinned

                delegate: Loader {
                    id: slot
                    required property var modelData
                    sourceComponent: modelData ? pinned : between
                    Component { id: between; BarRule {} }
                    Component { id: pinned; Pin { modelData: slot.modelData } }
                }
            }
        }
    }

    // One pinned program.
    component Pin: Item {
                    id: pin
                    property var modelData
                    width: root.cell
                    height: root.cell

                    readonly property var wins: root.windowsOf(pin.modelData.id)
                    /* A window on the screen is what "open" means. Whether the
                       process is one the shell started is nobody's concern. */
                    readonly property bool isOpen: Windows.available
                        ? wins.length > 0 : root.openIds.indexOf(pin.modelData.id) !== -1
                    readonly property bool inFront: wins.some(function (w) { return w.activated })
                    readonly property bool isStarting: root.startingIds.indexOf(pin.modelData.id) !== -1

                    /* How near the pointer is, 0..1. The neighbours of the one
                       being pointed at rise with it, less the further off they
                       are, so the row swells towards the hand. */
                    readonly property real near: {
                        if (!leadHover.hovered || !Prefs.motionMoves) return 0
                        var p = leadHover.point.position
                        var c = pin.mapToItem(leadZone, pin.width / 2, pin.height / 2)
                        var d = root.vertical ? Math.abs(p.y - c.y) : Math.abs(p.x - c.x)
                        return Math.max(0, 1 - d / (root.cell * 2.2))
                    }
                    property real lift: near
                    Behavior on lift { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }

                    HoverHandler {
                        id: pinHover
                        cursorShape: Qt.PointingHandCursor
                        onHoveredChanged: hovered && !(root.vertical && Prefs.taskbarLabels)
                            || (hovered && pin.wins.length)
                            ? root.tip(pin, pin.modelData.title, pin.modelData.id) : root.untip(pin)
                    }
                    TapHandler { onTapped: { root.hideTip(); Fx.burst(pin, 18); root.launched(pin.modelData.id) } }
                    TapHandler {
                        acceptedButtons: Qt.MiddleButton
                        onTapped: root.newWindowRequested(pin.modelData.id)
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: function (point) {
                            root.hideTip()
                            var g = pin.mapToItem(null, point.position.x, point.position.y)
                            root.contextRequested(pin.modelData.id, g.x, g.y)
                        }
                    }

                    // Drawn glyphs, not the app's initial letter — a row of
                    // bare capitals told you nothing about what each does.
                    AppIcon {
                        anchors.centerIn: parent
                        // Whole pixels, or the drawing smears on the way up.
                        anchors.verticalCenterOffset: root.vertical ? 0
                            : Math.round((root.edge === "top" ? 5 : -5) * pin.lift)
                        anchors.horizontalCenterOffset: !root.vertical ? 0
                            : Math.round((root.edge === "left" ? 5 : -5) * pin.lift)
                        width: root.iconSize; height: root.iconSize
                        glyph: pin.modelData.glyph
                        source: Prefs.iconPaths[pin.modelData.id] || pin.modelData.icon || ""
                        stroke: Theme.accent
                    }

                    /* Open indicator: a bar that grows out of nothing.
                     *
                     * It used to rest at 4px in Theme.line rather than at
                     * zero, so every pinned icon carried an identical grey
                     * dash underneath whether it was running or not -- seven
                     * marks saying seven different things and looking the
                     * same, which is the one thing a running indicator must
                     * not do. Now the mark exists only while the app does. */
                    Rectangle {
                        id: mark
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 1
                        // Longest under the one you are in.
                        width: pin.inFront ? 18 : (pin.isOpen || pin.isStarting) ? 7 : 0
                        height: 2
                        color: Theme.accent
                        Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
                        SequentialAnimation {
                            running: pin.isStarting && Prefs.motionOn
                            loops: Animation.Infinite
                            // Stopped halfway it stayed as faint as it was.
                            onStopped: mark.opacity = 1
                            NumberAnimation { target: mark; property: "opacity"; to: 0.25; duration: 520 }
                            NumberAnimation { target: mark; property: "opacity"; to: 1.0;  duration: 520 }
                        }
                    }

                    // The name, once there is somewhere to put it.
                    Text {
                        visible: root.vertical && Prefs.taskbarLabels
                        anchors { left: parent.right; leftMargin: 8
                                  verticalCenter: parent.verticalCenter }
                        width: root.thickness - root.band - 8
                        text: pin.modelData.short || pin.modelData.title
                        color: Theme.textBody
                        font.family: Theme.face
                        font.pixelSize: Theme.navText
                        font.weight: Theme.navWeight
                        elide: Text.ElideRight
                    }
    }

    /** The line between two groups on the bar. */
    component BarRule: Item {
        width: root.vertical ? root.cell : 13
        height: root.vertical ? 13 : root.cell
        Rectangle {
            anchors.centerIn: parent
            width: root.vertical ? root.iconSize : 1
            height: root.vertical ? 1 : root.iconSize
            color: Theme.line
        }
    }

    // ── zone three: the tray ───────────────────────────────────
    Item {
        id: trayZone
        // Always the far corner. Same reasoning as leadZone.
        width: root.vertical ? root.depth : tray.width + 24
        height: root.vertical ? tray.height + 20 : root.depth
        x: root.width - width - root.gap
        y: root.height - height - root.gap

        Glass { radius: Theme.radius }

        Grid {
            id: tray
            anchors.verticalCenter: parent.verticalCenter
            /* Centred with a coordinate rather than a switching anchor: on a
               vertical bar within the icon band, on a horizontal one within
               the zone. The old form also read `x: ... : x`, a binding on
               itself, which QML resolves by leaving x wherever it happened to
               be — so after a move the zone's contents kept the offset from
               the layout they had just left. */
            x: root.vertical ? Math.round((root.band - root.gap * 2 - width) / 2)
                             : Math.round((parent.width - width) / 2)
            /* Grid rather than a Row and a Column with the same children
               written out twice.

               Only `columns` is ever set, and it is never zero.
               Setting rows and columns together looked tidy and was a trap:
               the two bindings do not update in the same instant, so moving
               the bar between a horizontal edge and a vertical one passed
               through a moment where both read 1. A Grid told it has one row
               and one column drops everything past the first item — the bar
               kept its shape and its background and simply came back empty.
               One column stacks; a column count past the item count is a row. */
            columns: root.vertical ? 1 : 99
            flow: Grid.LeftToRight
            spacing: root.vertical ? 4 : 2
            horizontalItemAlignment: Grid.AlignHCenter
            verticalItemAlignment: Grid.AlignVCenter

            /* Connections, then power, then the time, then the way out: what is
               read most sits nearest the corner, and the one button that ends
               the session is alone at the end of the row. */
            TrayBadge {
                label: "VPN"
                on: root.vpnUp
            }

            /* How the machine is connected: how well the network is heard,
               or the cable when that is what is in use. Its name is a rest of
               the pointer away. */
            TrayButton {
                id: wifiButton
                readonly property bool cable: Network.wired.connected === true && !root.wifiConnected
                active: root.wifiOpen
                glyph: cable ? "wired" : "wifi"
                bars: cable ? -1 : Network.current.bars || 0
                searching: Network.joining !== ""
                lit: root.wifiConnected || cable
                hint: Network.joining !== "" ? "Joining " + Network.joining
                    : root.wifiConnected ? root.wifiSsid : cable ? "Cable"
                    : !root.wifiAvailable ? "No Wi-Fi adapter"
                    : Network.enabled ? "Wi-Fi, not connected" : "Wi-Fi is off"
                onClicked: root.wifiRequested()
            }

            /* Only shown when there is a radio. A machine without Bluetooth
               should say nothing about it rather than carry a dead badge. */
            TrayButton {
                visible: Bluetooth.present
                active: root.btOpen
                glyph: "bluetooth"
                hint: Bluetooth.summary || (Bluetooth.powered ? "Bluetooth" : "Bluetooth is off")
                lit: Bluetooth.summary !== ""
                onClicked: root.bluetoothRequested()
            }

            // Only there while the screen is being recorded. A press ends it.
            TrayButton {
                visible: Recorder.on
                glyph: "record"
                text: root.vertical ? "" : Recorder.time
                hint: "Recording the screen, " + Recorder.time + ". Press to stop"
                lit: true
                onClicked: Recorder.stop()
            }

            // Files to and from the phone. Lit while this machine can be seen.
            TrayButton {
                active: root.dropOpen
                glyph: "drop"
                hint: Drop.state.on ? "Drop, visible" : "Drop"
                lit: Drop.state.on === true
                onClicked: root.dropRequested()
            }

            /* Volume and brightness. Neither existed anywhere in the
               interface before, and the icon is now the mute state as well:
               the icon changes, not its shade. */
            TrayButton {
                active: root.mediaOpen
                glyph: !Media.audioAvailable ? "moon" : Media.muted ? "mute" : "volume"
                hint: Media.muted ? "Sound, muted" : "Sound and screen"
                lit: !Media.muted
                onClicked: root.mediaRequested()
                /* Right-click mutes without opening anything. The taskbar is
                   where people reach when a video starts playing loudly. */
                onSecondaryClicked: Media.setMuted(!Media.muted)
            }

            BatteryGauge {
                visible: root.batteryPresent
                percent: root.battery
                charging: root.batteryCharging
                present: root.batteryPresent
                TapHandler { onTapped: root.batteryRequested() }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }

            BarRule {}

            /* Date over time.
               Horizontal: "Sun 9 Aug" above the clock, right-aligned in the
               corner. Vertical: that date is wider than a 52px dock, so it is
               broken into its three words stacked, each small and centred, over
               the time — the only way the clock fits the strip without being
               unreadably small or running off the edge. */
            Column {
                id: dateAndTime
                spacing: root.vertical ? 0 : 1
                // Pressed, it is the calendar.
                HoverHandler {
                    cursorShape: Qt.PointingHandCursor
                    onHoveredChanged: hovered ? root.tip(dateAndTime, "Calendar") : root.untip(dateAndTime)
                }
                TapHandler { onTapped: { root.hideTip(); root.launched("calendar") } }

                // The wide, one-line date, for the horizontal bar only.
                Text {
                    visible: !root.vertical
                    anchors.right: parent.right
                    text: root.date
                    color: Theme.textMuted
                    font.family: Theme.face
                    font.pixelSize: Theme.size2xs
                }

                // The same date, stacked, for the dock.
                Repeater {
                    model: root.vertical ? root.date.split(" ") : []
                    Text {
                        required property string modelData
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: modelData
                        color: Theme.textMuted
                        font.family: Theme.face
                        font.pixelSize: Theme.size2xs
                    }
                }

                Item { visible: root.vertical; width: 1; height: 3 }

                Text {
                    // Centred on a vertical bar, right-aligned on a horizontal
                    // one — as a coordinate, for the reason above.
                    x: root.vertical ? Math.round((parent.width - width) / 2)
                                     : parent.width - width
                    /* "05:46:48" is wider than a dock, so there the seconds and
                       the am or pm go on a line of their own. */
                    readonly property var parts: root.clock.match(/^(\d+:\d+)(?::(\d+))?\s*(.*)$/)
                    text: root.vertical && parts ? parts[1] : root.clock
                    /* As wide as the widest time there is. A one is narrower
                       than an eight, and with every second the whole bar
                       moved over a little and back. */
                    width: Math.ceil(widest.advanceWidth)
                    horizontalAlignment: Text.AlignRight
                    TextMetrics {
                        id: widest
                        font.family: Theme.face
                        font.pixelSize: root.vertical ? Theme.navText : Theme.sizeMd
                        font.weight: Theme.navWeight
                        text: (root.vertical ? root.clock.slice(0, 5) : root.clock).replace(/[0-9]/g, "0")
                    }
                    color: Theme.accent
                    font.family: Theme.face
                    font.pixelSize: root.vertical ? Theme.navText : Theme.sizeMd
                    font.weight: Theme.navWeight
                }
                Text {
                    visible: root.vertical && text !== ""
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: {
                        var p = root.clock.match(/^(\d+:\d+)(?::(\d+))?\s*(.*)$/)
                        return p ? ((p[2] || "") + " " + (p[3] || "")).trim() : ""
                    }
                    color: Theme.textMuted
                    font.family: Theme.face
                    font.pixelSize: Theme.size2xs
                }
            }

            BarRule {}

            /* The way out. There was none: on a live image the only exit was
               the power button on the case, which is how you corrupt a USB
               stick. */
            TrayButton {
                active: root.powerOpen
                glyph: "power"
                hint: "Session"
                lit: true
                onClicked: root.powerRequested()
            }
        }
    }

    /* ── zone two: what is open ─────────────────────────────────
       Bounded by the other two zones and nothing else, so it cannot be
       covered by them however much is pinned. It scrolls when it runs out of
       room, which is the honest failure: too many windows for the bar, rather
       than windows that quietly vanish. */
    Item {
        id: windowZone
        // Plain coordinates here too; nothing to let go of when the edge changes.
        readonly property int from: (root.vertical ? leadZone.y + leadZone.height
                                                   : leadZone.x + leadZone.width) + root.gap
        readonly property int to: (root.vertical ? trayZone.y : trayZone.x) - root.gap
        x: root.vertical ? root.gap : from
        y: root.vertical ? from : root.gap
        width: root.vertical ? root.depth : Math.max(0, to - from)
        height: root.vertical ? Math.max(0, to - from) : root.depth
        visible: tiles.count > 0

        // As wide as the windows in it, and no wider than there is room for.
        Item {
            anchors.centerIn: parent
            width: root.vertical ? parent.width : winList.width + 12
            height: root.vertical ? winList.height + 12 : parent.height
            Glass { radius: Theme.radius }
        }

        ListView {
            id: winList
            anchors.centerIn: parent
            width: root.vertical ? parent.width - 12 : Math.min(parent.width - 12, contentWidth)
            height: root.vertical ? Math.min(parent.height - 12, contentHeight) : root.cell
            orientation: root.vertical ? ListView.Vertical : ListView.Horizontal
            model: tiles
            spacing: 4
            clip: true
            // Dragging moves a button; what is out of sight comes with the wheel.
            interactive: false
            readonly property bool overflows: root.vertical ? contentHeight > height + 1
                                                            : contentWidth > width + 1
            boundsBehavior: Flickable.StopAtBounds

            displaced: Transition {
                NumberAnimation { properties: "x,y"; duration: Prefs.dur(Theme.durFast)
                                  easing.type: Theme.easeOut }
            }
            add: Transition {
                NumberAnimation { property: "opacity"; from: 0; to: 1
                                  duration: Prefs.dur(Theme.durFast) }
            }
            remove: Transition {
                NumberAnimation { property: "opacity"; to: 0; duration: Prefs.dur(Theme.durInstant) }
            }
            moveDisplaced: displaced

            // The one in front is never the one off the end.
            WheelHandler {
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                onWheel: function (event) {
                    if (!winList.overflows) return
                    var d = event.angleDelta.y || event.angleDelta.x
                    if (root.vertical)
                        winList.contentY = Math.max(0, Math.min(winList.contentHeight - winList.height,
                                                                winList.contentY - d))
                    else
                        winList.contentX = Math.max(0, Math.min(winList.contentWidth - winList.width,
                                                                winList.contentX - d))
                }
            }

            delegate: Item {
                id: winButton
                required property int index
                required property string key
                required property string app
                required property string keys
                required property int count
                required property string label
                required property string glyph
                required property string icon
                required property bool front
                required property bool resting
                required property bool starting

                /* All the same width, whatever they are called. Cut to the
                   length of their names they were a ragged row, and a title
                   changing in one pushed all the others about. */
                readonly property real share: (windowZone.width - 12 - (tiles.count - 1) * 4)
                                              / Math.max(1, tiles.count)
                // Three letters and dots are not a name. Then it is the icon alone.
                width: root.vertical ? winList.width : share < 88 ? 46 : Math.min(172, Math.floor(share))
                Behavior on width {
                    enabled: !root.vertical
                    NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut }
                }
                height: root.vertical ? 40 : root.cell

                // A slim dock has no room for a name, so there it is an icon.
                readonly property bool iconOnly: root.vertical ? !Prefs.taskbarLabels : share < 88
                readonly property color ink: resting ? Theme.textMuted
                                           : front ? Theme.accent : Theme.textBody
                onFrontChanged: if (front) winList.positionViewAtIndex(index, ListView.Contain)
                z: carry.active ? 2 : 0

                HoverHandler {
                    id: winHover
                    cursorShape: Qt.PointingHandCursor
                    onHoveredChanged: hovered && !root.dragging
                        ? root.tip(winButton, winButton.label, "", winButton.keys) : root.untip(winButton)
                }
                TapHandler {
                    onTapped: if (!shut.hovered) {
                        root.hideTip()
                        root.press(root.windowsIn(winButton.keys))
                    }
                }
                TapHandler {
                    acceptedButtons: Qt.MiddleButton
                    onTapped: winButton.shutOne()
                }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: function (point) {
                        if (winButton.starting) return
                        root.hideTip()
                        var g = winButton.mapToItem(null, point.position.x, point.position.y)
                        root.windowMenuRequested(winButton.app, winButton.keys, g.x, g.y)
                    }
                }
                /* Picked up and put down elsewhere. The button follows the
                   hand and the others step aside as it passes their middle. */
                DragHandler {
                    id: carry
                    target: null
                    enabled: !winButton.starting
                    xAxis.enabled: !root.vertical
                    yAxis.enabled: root.vertical
                    property real grip: 0
                    onActiveChanged: {
                        if (active) {
                            root.hideTip()
                            var p = winButton.mapFromItem(null, centroid.scenePressPosition)
                            grip = root.vertical ? p.y : p.x
                        }
                        root.dragging = active
                        follow()
                    }
                    onCentroidChanged: if (active) follow()
                    function follow() {
                        if (!active) { winButton.carried = 0; return }
                        var p = winList.contentItem.mapFromItem(null, centroid.scenePosition)
                        var size = root.vertical ? winButton.height : winButton.width
                        var here = winButton.index * (size + winList.spacing)
                        var want = Math.max(0, Math.min((tiles.count - 1) * (size + winList.spacing),
                                                        (root.vertical ? p.y : p.x) - grip))
                        var to = Math.round(want / (size + winList.spacing))
                        if (to !== winButton.index) {
                            tiles.move(winButton.index, to, 1)
                            here = to * (size + winList.spacing)
                        }
                        winButton.carried = want - here
                    }
                }
                property real carried: 0

                /** One window, never the lot: the one in front, or the last used. */
                function shutOne() {
                    var list = root.windowsIn(keys)
                    if (!list.length) return
                    list.sort(function (a, b) { return b.activated - a.activated || b.fronted - a.fronted })
                    root.shut(list[0].key)
                }

                // A hairline between two that are both at rest, as between tabs.
                Rectangle {
                    visible: !root.vertical && winButton.index > 0 && !winButton.quiet
                    x: -3
                    anchors.verticalCenter: parent.verticalCenter
                    width: 1; height: 16
                    color: Theme.line
                }
                readonly property bool quiet: {
                    var before = winButton.index > 0 && winButton.index <= tiles.count
                        ? winList.itemAtIndex(winButton.index - 1) : null
                    return raised || root.dragging || !!(before && before.raised)
                }
                readonly property bool raised: front || winHover.hovered

                Item {
                id: face
                width: parent.width
                height: parent.height
                x: root.vertical ? 0 : Math.round(winButton.carried)
                y: root.vertical ? Math.round(winButton.carried) : 0

                Rectangle {
                    anchors { fill: parent; topMargin: 4; bottomMargin: 5 }
                    radius: 10
                    // Lifted, it is over others and must not show them through.
                    color: carry.active ? Theme.sheet(0.94) : "transparent"
                    border { width: carry.active ? 1 : 0; color: Theme.line }
                    Rectangle {
                        anchors.fill: parent
                        radius: parent.radius
                        color: Theme.tint(winButton.front ? 0.10 : winHover.hovered || carry.active ? 0.05 : 0)
                        Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durFast) } }
                    }
                }
                /* The same mark as under the pinned icons, meaning the same:
                   long for the one in front, short for open, none for put away. */
                Rectangle {
                    // Under the icon, where the bar stands and the pins have theirs.
                    x: Math.round((root.vertical ? winIcon.x + winIcon.width / 2 : parent.width / 2) - width / 2)
                    anchors { bottom: parent.bottom; bottomMargin: 1 }
                    width: winButton.front ? 18 : winButton.resting ? 0 : 7
                    height: 2
                    color: Theme.accent
                    Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durFast)
                                                          easing.type: Theme.easeOut } }
                }

                AppIcon {
                    id: winIcon
                    x: root.vertical ? Math.round((root.band - root.gap * 2 - width) / 2) - 6
                       : winButton.iconOnly ? Math.round((parent.width - width) / 2) : 9
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.navIcon
                    height: width
                    source: winButton.icon
                    glyph: winButton.glyph
                    stroke: winButton.ink
                    // Put away: still there, further back.
                    property real pulse: 1
                    opacity: (winButton.resting ? 0.55 : 1) * pulse
                    SequentialAnimation {
                        running: winButton.starting && Prefs.motionOn
                        loops: Animation.Infinite
                        onStopped: winIcon.pulse = 1
                        NumberAnimation { target: winIcon; property: "pulse"; to: 0.35; duration: 520 }
                        NumberAnimation { target: winIcon; property: "pulse"; to: 1.4; duration: 520 }
                    }
                }
                Text {
                    id: winLabel
                    anchors { left: winIcon.right
                              // On a side bar, under the names of the pins.
                              leftMargin: root.vertical ? (root.cell - winIcon.width) / 2 + 8 : 7
                              right: parent.right
                              rightMargin: shut.shown ? 28 : tally.visible && !tally.small ? 26 : root.vertical ? 4 : 10
                              verticalCenter: parent.verticalCenter }
                    visible: !winButton.iconOnly
                    text: winButton.label
                    textFormat: Text.PlainText
                    color: winButton.ink
                    font.family: Theme.face
                    font.pixelSize: Theme.navText
                    font.weight: winButton.front ? Font.Medium : Theme.navWeight
                    elide: Text.ElideRight
                }
                // How many, when it stands for more than one.
                Text {
                    id: tally
                    visible: winButton.count > 1 && (small || !shut.shown)
                    // Up by the icon where there is no room beside the name.
                    readonly property bool small: winButton.iconOnly || root.vertical
                    x: small ? winIcon.x + winIcon.width + 1 : parent.width - width - 10
                    y: small ? 5 : Math.round((parent.height - height) / 2)
                    text: winButton.count
                    color: winButton.ink
                    font.family: Theme.face
                    font.pixelSize: Theme.size2xs
                }
                // The way to close it, where every tab has it.
                WindowButton {
                    id: shut
                    side: 24
                    readonly property bool shown: winHover.hovered && !winButton.iconOnly
                                                  && !winButton.starting && !root.dragging
                                                  // In a narrow one it would be all there is to hit.
                                                  && winButton.width >= 120
                    visible: shown
                    anchors { right: parent.right; rightMargin: 3; verticalCenter: parent.verticalCenter }
                    onClicked: winButton.shutOne()
                }
                }
            }
        }

        // More windows than fit. Better than silently dropping them.
        Text {
            visible: winList.overflows
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: "›"
            color: Theme.textMuted
            font.family: Theme.face
            font.pixelSize: Theme.sizeMd
        }
    }

    /* Opening Settings on the Bluetooth section. The tray badge used to be a
       label with nothing behind it: the radio's state was visible and
       unreachable. */
    /* The badge opened Settings on its section. That works, but it is the whole
       window for what is usually one action — turn the radio on, pick a device.
       Wi-Fi, sound and power all answer from the tray; this now does too. */
    signal bluetoothRequested()

    property bool btOpen: false

    // ── tray furniture ─────────────────────────────────────────
    component TrayButton: Item {
        id: tb
        property string glyph: ""
        /** For the Wi-Fi mark, how much of it is lit; -1 for any other. */
        property int bars: -1
        property bool searching: false
        property string text: ""
        property bool lit: false
        property bool active: false
        signal clicked()
        signal secondaryClicked()

        /** What it says when pointed at: the icon alone has to be guessed. */
        property string hint: ""

        width: root.vertical ? 34 : tbRow.implicitWidth + 12
        height: 34

        HoverHandler {
            id: tbHover
            cursorShape: Qt.PointingHandCursor
            onHoveredChanged: hovered ? root.tip(tb, tb.hint) : root.untip(tb)
        }
        TapHandler { onTapped: { root.hideTip(); Fx.burst(tb, 14); tb.clicked() } }
        TapHandler { acceptedButtons: Qt.RightButton; onTapped: tb.secondaryClicked() }

        Rectangle {
            anchors.fill: parent
            radius: 10
            color: tb.active ? Theme.tint(0.12) : tbHover.hovered ? Theme.tint(0.06) : "transparent"
            Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
        }

        Row {
            id: tbRow
            anchors.centerIn: parent
            spacing: 6
            SignalIcon {
                visible: tb.bars >= 0
                width: root.trayIcon; height: root.trayIcon
                bars: tb.bars
                searching: tb.searching
                stroke: tb.lit || tbHover.hovered || tb.active ? Theme.accent : Theme.textMuted
            }
            GlyphIcon {
                visible: tb.bars < 0
                width: root.trayIcon; height: root.trayIcon
                anchors.verticalCenter: parent.verticalCenter
                glyph: tb.glyph
                stroke: tb.lit || tbHover.hovered || tb.active ? Theme.accent : Theme.textMuted
            }
            Text {
                visible: tb.text !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: tb.text
                color: tb.lit ? Theme.accent : Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.navText
                font.weight: Theme.navWeight
                elide: Text.ElideRight
                // Long SSIDs must not push the clock off the bar.
                width: Math.min(implicitWidth, 110)
            }
        }
    }

    component TrayBadge: Rectangle {
        id: badge
        property string label: ""
        property bool on: false

        width: badgeText.implicitWidth + 16
        height: 22
        radius: 11
        color: badge.on ? Theme.accent : "transparent"
        border.width: 1
        border.color: badge.on ? Theme.accent : Theme.line

        Text {
            id: badgeText
            anchors.centerIn: parent
            text: badge.label
            color: badge.on ? Theme.paper : Theme.textMuted
            font.family: Theme.face
            font.pixelSize: Theme.size2xs
        }
    }
}
