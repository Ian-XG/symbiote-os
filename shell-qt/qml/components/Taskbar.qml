import QtQuick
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
    signal dropRequested()
    signal menuToggled()

    property bool mediaOpen: false
    property bool dropOpen: false
    property bool powerOpen: false
    property bool wifiConnected: false
    property bool wifiAvailable: false
    property string wifiSsid: ""
    property bool wifiOpen: false

    // Icon buttons scale with the bar rather than staying 46px on a 88px bar.
    /* Windows, grouped by the application that owns them.
     *
     * The bar listed every window flat. Three terminals meant three tiles all
     * called foot, each squeezed to 46px and none of them saying which was
     * which — and that is with three. This is what Ubuntu's dock and the macOS
     * Dock both do instead: one tile per application, a count when there is
     * more than one, and clicking cycles through them.
     */
    readonly property var windowGroups: {
        var order = []
        var byApp = {}
        var list = Windows.windows
        for (var i = 0; i < list.length; i++) {
            var w = list[i]
            /* Fall back to the title when the surface reports no app id.
               Grouping every anonymous window together under "" would collect
               unrelated programs into one tile. */
            var k = String(w.appId || ("title:" + w.title))
            if (byApp[k] === undefined) {
                byApp[k] = { key: k, name: String(w.appId || w.title), wins: [],
                             activated: false, minimized: true }
                order.push(k)
            }
            var g = byApp[k]
            g.wins.push(w)
            if (w.activated) g.activated = true
            // A group counts as minimised only when every window in it is.
            if (!w.minimized) g.minimized = false
        }
        var out = []
        for (var j = 0; j < order.length; j++) {
            var grp = byApp[order[j]]
            /* The label is the focused window's title when one of them has
               focus, so the bar says what you are actually looking at rather
               than the application's name over and over. */
            var label = grp.name
            for (var m = 0; m < grp.wins.length; m++)
                if (grp.wins[m].activated) label = grp.wins[m].title
            if (grp.wins.length === 1) label = grp.wins[0].title
            grp.label = label
            grp.count = grp.wins.length
            out.push(grp)
        }
        return out
    }

    /* Click a group: raise the next of its windows.
       No cursor is stored anywhere. Which window has focus is the position in
       the cycle, and the compositor already knows it — keeping a second copy
       here would only be something to get out of step. */
    function cycleGroup(group) {
        var focused = -1
        for (var i = 0; i < group.count; i++)
            if (group.wins[i].activated) focused = i

        // The only window, and it is in front: put it away, as everywhere else.
        if (group.count === 1 && focused === 0) {
            Windows.minimize(group.wins[0].key)
            return
        }
        Windows.activate(group.wins[(focused + 1) % group.count].key)
    }

    /* What stands for a window where its name does not fit: the drawing its
       program already has on the bar, else the program's own icon. */
    function windowGlyph(appId) {
        var id = String(appId).toLowerCase()
        if (id === "foot") return Prefs.appById("terminal").glyph
        if (id.indexOf("nautilus") !== -1) return Prefs.appById("files").glyph
        if (id.indexOf("firefox") !== -1) return Prefs.appById("browser").glyph
        return "app"
    }
    function windowIcon(appId) {
        return windowGlyph(appId) === "app" ? Apps.findIcon(String(appId)) : ""
    }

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

    // ── the name of what is under the pointer ──────────────────
    property Item tipFor: null
    property string tipText: ""
    function tip(item, text) { tipFor = item; tipText = text }
    function untip(item) { if (tipFor === item) tipFor = null }

    Item {
        id: tipBox
        readonly property point at: root.tipFor
            ? root.tipFor.mapToItem(root, root.tipFor.width / 2, root.tipFor.height / 2)
            : Qt.point(0, 0)
        visible: opacity > 0
        opacity: root.tipFor && root.tipText !== "" ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
        width: tipLabel.implicitWidth + 22
        height: 24
        x: Math.round(root.edge === "left" ? root.width + 4
                    : root.edge === "right" ? -width - 4
                    : Math.max(root.gap, Math.min(root.width - width - root.gap, at.x - width / 2)))
        y: Math.round(root.edge === "top" ? root.height + 2
                    : root.edge === "bottom" ? -height - 2
                    : at.y - height / 2)
        Glass { radius: 12; clarity: Math.min(0.5, Prefs.clarity) }
        Text {
            id: tipLabel
            anchors.centerIn: parent
            text: root.tipText
            color: Theme.textBody
            font.family: Theme.face
            font.pixelSize: Theme.sizeXs
        }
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
                TapHandler { onTapped: { Fx.burst(parent, 20); root.menuToggled() } }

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

                    readonly property bool isOpen: root.openIds.indexOf(pin.modelData.id) !== -1
                    readonly property bool isStarting: root.startingIds.indexOf(pin.modelData.id) !== -1
                    readonly property bool lit: pinHover.hovered || isOpen || isStarting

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
                            ? root.tip(pin, pin.modelData.title) : root.untip(pin)
                    }
                    TapHandler { onTapped: { Fx.burst(pin, 18); root.launched(pin.modelData.id) } }
                    TapHandler {
                        acceptedButtons: Qt.MiddleButton
                        onTapped: root.newWindowRequested(pin.modelData.id)
                    }
                    TapHandler {
                        acceptedButtons: Qt.RightButton
                        onTapped: function (point) {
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
                        source: Prefs.iconPaths[pin.modelData.id] || ""
                        lit: pin.lit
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
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: parent.bottom
                        anchors.bottomMargin: 1
                        width: (pin.isOpen || pin.isStarting) ? 10 : 0
                        height: 2
                        color: Theme.accent
                        Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
                        SequentialAnimation on opacity {
                            running: pin.isStarting && Prefs.motionOn
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.25; duration: 520 }
                            NumberAnimation { to: 1.0;  duration: 520 }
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

            /* Wi-Fi. The tray used to print the interface name and nothing
               else — no way in, and "wlp3s0" tells an operator nothing about
               whether they are online. */
            TrayButton {
                id: wifiButton
                active: root.wifiOpen
                glyph: "wifi"
                lit: root.wifiConnected
                text: root.vertical || !root.wifiConnected ? "" : root.wifiSsid
                hint: root.wifiConnected ? (root.vertical ? root.wifiSsid : "Wi-Fi")
                    : root.wifiAvailable ? "Wi-Fi, not connected" : "Wi-Fi, no adapter"
                onClicked: root.wifiRequested()
            }

            /* Only shown when there is a radio. A machine without Bluetooth
               should say nothing about it rather than carry a dead badge. */
            TrayButton {
                visible: Bluetooth.present
                glyph: "bluetooth"
                hint: "Bluetooth"
                lit: Bluetooth.powered || root.btOpen
                text: {
                    var n = 0
                    for (var i = 0; i < Bluetooth.devices.length; i++)
                        if (Bluetooth.devices[i].connected) n++
                    return n ? String(n) : ""
                }
                onClicked: root.bluetoothRequested()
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
            }

            BarRule {}

            /* Date over time.
               Horizontal: "Sun 9 Aug" above the clock, right-aligned in the
               corner. Vertical: that date is wider than a 52px dock, so it is
               broken into its three words stacked, each small and centred, over
               the time — the only way the clock fits the strip without being
               unreadably small or running off the edge. */
            Column {
                spacing: root.vertical ? 0 : 1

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
        visible: Windows.available && root.windowGroups.length > 0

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
            height: root.vertical ? Math.min(parent.height - 12, contentHeight) : 30
            orientation: root.vertical ? ListView.Vertical : ListView.Horizontal
            model: root.windowGroups
            spacing: 4
            clip: true
            interactive: root.vertical ? contentHeight > height : contentWidth > width
            boundsBehavior: Flickable.StopAtBounds

            displaced: Transition {
                NumberAnimation { properties: "x,y"; duration: Prefs.dur(Theme.durFast)
                                  easing.type: Theme.easeOut }
            }
            add: Transition {
                NumberAnimation { property: "opacity"; from: 0; to: 1
                                  duration: Prefs.dur(Theme.durFast) }
            }

            delegate: Item {
                id: winButton
                required property var modelData

                /* Elastic, within limits. One window gets a readable name;
                   nine get abbreviations rather than nine windows of which
                   four are off the end of the bar. */
                readonly property real ideal: winLabel.implicitWidth + 24
                width: root.vertical
                       ? winList.width
                       : Math.max(46, Math.min(168, Math.min(ideal,
                              (windowZone.width - 12 - (root.windowGroups.length - 1) * 4)
                              / Math.max(1, root.windowGroups.length))))
                height: root.vertical ? 28 : 30

                // A slim dock has no room for a name, so there it is an icon.
                readonly property bool iconOnly: root.vertical && !Prefs.taskbarLabels
                readonly property string label: modelData.count > 1
                    // "foot ·3" rather than three tiles all called foot.
                    ? modelData.label + "  ·" + modelData.count : modelData.label
                readonly property color ink: modelData.activated ? Theme.paper
                    : modelData.minimized ? Theme.textMuted : Theme.textBody

                HoverHandler {
                    id: winHover
                    cursorShape: Qt.PointingHandCursor
                    onHoveredChanged: hovered && winButton.iconOnly
                        ? root.tip(winButton, winButton.label) : root.untip(winButton)
                }
                TapHandler { onTapped: root.cycleGroup(winButton.modelData) }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    /* Closes the focused window of the group, or the first when
                       none has focus. Closing all of them from one click is not
                       something to do by accident. */
                    onTapped: {
                        var g = winButton.modelData
                        var pick = g.wins[0]
                        for (var i = 0; i < g.count; i++)
                            if (g.wins[i].activated) pick = g.wins[i]
                        Windows.closeWindow(pick.key)
                    }
                }

                // The one in front is printed solid. Hovering another fills it
                // halfway, which says "this one next" and not "this one".
                ScanFill {
                    radius: 10
                    level: winButton.modelData.activated ? 1 : winHover.hovered ? hint : 0
                    opacity: winButton.modelData.activated ? 1 : hintOpacity
                    Behavior on level { NumberAnimation { duration: Prefs.dur(200) } }
                }

                AppIcon {
                    visible: winButton.iconOnly
                    anchors.centerIn: parent
                    width: Theme.navIcon
                    height: width
                    source: winButton.iconOnly ? root.windowIcon(winButton.modelData.key) : ""
                    glyph: root.windowGlyph(winButton.modelData.key)
                    stroke: winButton.ink
                }
                Text {
                    id: winLabel
                    anchors { left: parent.left; leftMargin: 11
                              right: parent.right; rightMargin: 11
                              verticalCenter: parent.verticalCenter }
                    visible: !winButton.iconOnly
                    text: winButton.label
                    color: winButton.ink
                    font.family: Theme.face
                    font.pixelSize: Theme.navText
                    font.weight: Theme.navWeight
                    elide: Text.ElideRight
                    // Minimised is stated by the label going quiet, not by an
                    // extra badge competing with the open-app marks.
                    font.italic: winButton.modelData.minimized
                }
            }
        }

        // More windows than fit. Better than silently dropping them.
        Text {
            visible: winList.interactive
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
        TapHandler { onTapped: { Fx.burst(tb, 14); tb.clicked() } }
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
            GlyphIcon {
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
