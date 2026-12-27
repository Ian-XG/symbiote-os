import QtQuick
import Symbiote

/* Settings.
 *
 * Every control here acts on something real: the ones that only changed a
 * label — a "Firewall" switch that never touched the firewall — are gone.
 *
 * Three things were wrong with it as a window, independent of what it
 * contained:
 *
 *  - Nothing swallowed clicks. The window drew on top of the desktop but the
 *    desktop's marquee MouseArea was still underneath it, so pressing on any
 *    empty part of Settings started a rubber-band selection on the desktop and
 *    dragging inside the window selected desktop icons. That is most of what
 *    "Settings does not respond properly" was.
 *
 *  - Nothing scrolled. The body clipped, so any section taller than the window
 *    simply had its bottom rows amputated, with no indication they existed.
 *
 *  - The nine sections lived in a horizontally scrolling tab strip that had to
 *    be dragged sideways to reach the last two. A fixed list down the side has
 *    room for all of them and shows where you are.
 */
Item {
    id: root
    signal closed()

    property string section: "APPEARANCE"

    /* Order matters: what people change often at the top, what only reports
       at the bottom. `key` is what the capture harness and Main.qml address. */
    readonly property var sections: [
        { key: "APPEARANCE", label: "Appearance", glyph: "settings" },
        { key: "NIGHT",      label: "Night",      glyph: "moon" },
        { key: "TASKBAR",    label: "Taskbar",    glyph: "taskbar" },
        { key: "SCREENS",    label: "Screens",    glyph: "display" },
        { key: "SOUND & DISPLAY", label: "Sound & display", glyph: "volume" },
        { key: "NETWORK",    label: "Network",    glyph: "wifi", first: true },
        { key: "BLUETOOTH",  label: "Bluetooth",  glyph: "bluetooth" },
        { key: "VPN",        label: "VPN",        glyph: "lock" },
        { key: "KEYBOARD",   label: "Keyboard",   glyph: "keyboard", first: true },
        { key: "SHORTCUTS",  label: "Shortcuts",  glyph: "shortcut" },
        { key: "SECURITY",   label: "Security",   glyph: "shield", first: true },
        { key: "SYSTEM",     label: "System",     glyph: "pulse" },
        { key: "ABOUT",      label: "About",      glyph: "info" }
    ]

    /** Where a row starts. The ones marked `first` open a group: the look, the
        connections, the keys, the machine. */
    function rowTop(index) {
        var y = 10
        for (var i = 0; i <= index; i++)
            y += (i < index ? Theme.navRow : 0) + (sections[i].first ? 11 : 0)
        return y
    }

    /** Times to choose from, as the taskbar would write them. */
    function halfHours(from, to) {
        var out = []
        for (var m = from; m <= to; m += 30)
            out.push({ v: String(m), t: Qt.formatTime(new Date(2000, 0, 1, m / 60, m % 60),
                                                      Prefs.clock24 ? "HH:mm" : "h:mm ap") })
        return out
    }

    function indexOfSection(key) {
        for (var i = 0; i < sections.length; i++)
            if (sections[i].key === key) return i
        return 0
    }

    /* Which way the next section should come in from. A transition that always
       slides the same way tells you a change happened; one that follows the
       direction of travel tells you which way you moved through the list. */
    property int lastIndex: 0
    property int travel: 1
    onSectionChanged: {
        var i = indexOfSection(section)
        travel = i >= lastIndex ? 1 : -1
        lastIndex = i
        bodyScroll.contentY = 0
    }

    /* Draggable, and it has to be: the window is centred on the desktop and
       covers the spider and half the status rail, with no way to see what a
       setting was doing to either. */
    property real dragX: 0
    property real dragY: 0
    transform: Translate { x: root.dragX; y: root.dragY }

    // ── the window itself ──────────────────────────────────────
    /* Swallows everything. Accepting both buttons matters: the desktop's own
       right-click menu was opening from under the Settings window. */
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        onWheel: function (wheel) { wheel.accepted = true }
    }

    // A window with this much to read on it is mostly frosted, whatever the look.
    Glass { moves: true; fleeting: false; clarity: Math.min(0.10, Prefs.clarity * 0.4); radius: 22 }

    // Arrives rather than appears.
    opacity: root.visible ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durMed) } }

    // ── title bar ──────────────────────────────────────────────
    Item {
        id: titleBar
        anchors { left: parent.left; right: parent.right; top: parent.top }
        height: 46

        MouseArea {
            anchors.fill: parent
            cursorShape: Qt.SizeAllCursor
            property real ox: 0
            property real oy: 0
            onPressed: function (mouse) { ox = mouse.x; oy = mouse.y }
            onPositionChanged: function (mouse) {
                if (!pressed) return
                root.dragX += mouse.x - ox
                root.dragY += mouse.y - oy
            }
            // Double-click puts it back in the middle, which is the only way
            // out of having dragged it somewhere unhelpful.
            onDoubleClicked: { root.dragX = 0; root.dragY = 0 }
        }

        Row {
            anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter }
            spacing: Theme.space4

            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Settings"
                color: Theme.accent
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 1; height: 12
                color: Theme.line
            }
            // Says where you are without making you find the highlighted row.
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: root.sections[root.indexOfSection(root.section)].label
                color: Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.size2xs
            }
        }

        Item {
            width: 28; height: 28
            anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            HoverHandler { id: closeHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.closed() }
            ScanFill {
                level: closeHover.hovered ? 1 : 0
                Behavior on level { NumberAnimation { duration: Prefs.dur(180) } }
            }
            GlyphIcon {
                anchors.fill: parent
                anchors.margins: 9
                glyph: "close"
                stroke: closeHover.hovered ? Theme.paper : Theme.accent
            }
        }

        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width; height: 1
            color: Theme.line
        }
    }

    // ── section list ───────────────────────────────────────────
    Item {
        id: nav
        anchors { left: parent.left; top: titleBar.bottom; bottom: parent.bottom }
        width: 190

        /* The marker travels between rows rather than being redrawn on each
           one. It is the same object moving, which is what makes the list feel
           like a place you are in rather than ten states it can be in. */
        Rectangle {
            id: marker
            width: nav.width - 20
            height: Theme.navRow - 2
            radius: 10
            x: 12
            y: root.rowTop(root.indexOfSection(root.section)) + 1
            color: Theme.accent
            Behavior on y { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                              easing.type: Theme.easeOut } }
        }

        Item {
            anchors.fill: parent

            Repeater {
                model: root.sections

                delegate: Item {
                    id: navRow
                    required property var modelData
                    required property int index
                    width: nav.width
                    height: Theme.navRow
                    y: root.rowTop(index)

                    Rectangle {
                        visible: navRow.modelData.first === true
                        x: 22; y: -6
                        width: parent.width - 42; height: 1
                        color: Theme.rule
                    }

                    readonly property bool on: navRow.modelData.key === root.section

                    HoverHandler { id: navHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.section = navRow.modelData.key }

                    GlyphIcon {
                        anchors { left: parent.left; leftMargin: 22; verticalCenter: parent.verticalCenter }
                        width: Theme.navIcon; height: Theme.navIcon
                        glyph: navRow.modelData.glyph
                        stroke: navRow.on ? Theme.paper : Theme.accent
                    }

                    Text {
                        anchors { left: parent.left; leftMargin: 22 + Theme.navIcon + Theme.navGap
                                  right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: navRow.modelData.label
                        color: navRow.on ? Theme.paper : Theme.textBody
                        font.family: Theme.face
                        font.pixelSize: Theme.navText
                        font.weight: Theme.navWeight
                        elide: Text.ElideRight
                        Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
                    }
                }
            }
        }

        // What this boot actually is, at the foot of the list.
        Column {
            anchors { left: parent.left; leftMargin: 22; right: parent.right; rightMargin: 12
                      bottom: parent.bottom; bottomMargin: 14 }
            spacing: 3
            Text {
                text: "Symbiote OS"
                color: Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.size2xs
            }
            StateTag {
                text: Store.persistent() ? "Persistent" : "Live, not persistent"
                /* Marked, not alarmed. Running from the USB without
                   persistence is the ordinary state of a live image, not a
                   fault. It is still worth saying: settings changed here do
                   not survive a reboot. */
                state_: Store.persistent() ? "idle" : "attention"
            }
        }
    }

    // ── body ───────────────────────────────────────────────────
    Flickable {
        id: bodyScroll
        anchors {
            left: nav.right; leftMargin: 22
            right: parent.right; rightMargin: 22
            top: titleBar.bottom; topMargin: 6
            bottom: parent.bottom; bottomMargin: 18
        }
        clip: true
        contentHeight: pages.height
        boundsBehavior: Flickable.StopAtBounds
        // Only scrolls when there is something to scroll to.
        interactive: contentHeight > height

        Item {
            id: pages
            width: bodyScroll.width
            /* As tall as whatever is on screen. Sections are stacked at the
               same position and only one is shown, so the height follows the
               visible one rather than the tallest. */
            height: {
                for (var i = 0; i < children.length; i++)
                    if (children[i].shown) return children[i].implicitHeight + 24
                return bodyScroll.height
            }

            // APPEARANCE ───────────────────────────────────────
            Section {
                shown: root.section === "APPEARANCE"

                SettingGroup {
                    title: "Look"
                    SettingRow {
                        label: "Theme"
                        hint: Prefs.nightMode ? "Night mode is on, and that is always dark."
                            : "Windows, Files, the terminal and the lock screen follow. Automatic is "
                              + "dark between the hours set under Night."
                        enabled: !Prefs.nightMode
                        HudSegmented {
                            enabled: !Prefs.nightMode
                            options: [{ v: "light", t: "Light" }, { v: "dark", t: "Dark" },
                                      { v: "auto", t: "Automatic" }]
                            current: Prefs.nightMode ? "dark" : Prefs.theme
                            onPicked: function (v) { Prefs.theme = v }
                        }
                    }
                    SettingRow {
                        label: "Glass and signal"
                        hint: "How clear the glass is and how strong the picture behind it."
                        HudSegmented {
                            options: [{ v: "clean", t: "Clean" }, { v: "signal", t: "Signal" },
                                      { v: "broadcast", t: "Broadcast" }, { v: "frosted", t: "Frosted" }]
                            current: Prefs.look
                            onPicked: function (v) { Prefs.look = v }
                        }
                    }
                    SettingRow {
                        label: "Television signal"
                        hint: "Scan lines and static behind the desktop. The static thickens with "
                            + "network traffic. Off is plain paper."
                        HudToggle { on: Prefs.scanline; onToggled: Prefs.scanline = !Prefs.scanline }
                    }
                    SettingRow {
                        label: "Interface scale"
                        hint: "Doubled automatically on high-density panels. Change it if the text is the wrong size."
                        separator: false
                        HudDropdown {
                            options: [{ v: "auto", t: "Automatic" }, { v: "1", t: "1×" },
                                      { v: "1.25", t: "1.25×" }, { v: "1.5", t: "1.5×" },
                                      { v: "2", t: "2×" }]
                            current: Prefs.scaleMode
                            onPicked: function (v) { Prefs.scaleMode = v }
                        }
                    }
                }

                SettingGroup {
                    title: "Motion"
                    SettingRow {
                        label: "Interface animation"
                        hint: "Reduced keeps the fades and drops the movement. Off is instant — "
                            + "worth it on a machine with no GPU, where every transition is "
                            + "rasterised by the processor."
                        HudDropdown {
                            options: [{ v: "full", t: "Full" }, { v: "reduced", t: "Reduced" },
                                      { v: "off", t: "Off" }]
                            current: Prefs.motion
                            onPicked: function (v) { Prefs.motion = v }
                        }
                    }
                    SettingRow {
                        label: "Effects"
                        hint: softwareRender
                            ? "This machine draws without a GPU, so the glass does not refract and "
                              + "the signal stands still."
                            : "Light swaps the refracting glass for plain translucent panels and "
                              + "stops the signal moving."
                        enabled: !softwareRender
                        HudDropdown {
                            options: [{ v: "auto", t: "Automatic" }, { v: "light", t: "Light" }]
                            current: softwareRender ? "light" : Prefs.effects === "full" ? "auto" : Prefs.effects
                            onPicked: function (v) { Prefs.effects = v }
                        }
                    }
                    SettingRow {
                        label: "Spider"
                        hint: "Restless when the processor is busy; its breath deepens as memory fills."
                        HudToggle { on: Prefs.spider; onToggled: Prefs.spider = !Prefs.spider }
                    }
                    SettingRow {
                        label: "Spider moves"
                        hint: "Off, it stands still. It also stops while a panel is covering it."
                        separator: false
                        enabled: Prefs.spider
                        HudToggle { on: Prefs.spin; onToggled: Prefs.spin = !Prefs.spin }
                    }
                }
            }

            // NIGHT ────────────────────────────────────────────
            Section {
                shown: root.section === "NIGHT"

                SettingGroup {
                    title: "Night mode"
                    SettingRow {
                        label: "Night mode"
                        hint: "Dark, warm and dimmed, in one switch. Turned off, everything goes "
                            + "back to what is chosen below."
                        separator: false
                        HudToggle { on: Prefs.nightMode; onToggled: Prefs.nightMode = !Prefs.nightMode }
                    }
                }

                SettingGroup {
                    title: "Blue light"
                    SettingRow {
                        label: "Filter"
                        hint: ({ off: "The screen as the maker set it.",
                                 warm: "Night shift. Whites turn warm; colours can still be told apart.",
                                 low: "Blue light filter. Candle light, with most of the blue gone.",
                                 none: "Blue light blocking. No blue at all: everything is amber or black."
                               })[Prefs.filter] || ""
                        stacked: true
                        HudSegmented {
                            options: [{ v: "off", t: "Off" }, { v: "warm", t: "Night shift" },
                                      { v: "low", t: "Filter" }, { v: "none", t: "Block" }]
                            current: Prefs.filter
                            onPicked: function (v) { Prefs.filter = v }
                        }
                    }
                    SettingRow {
                        label: "Warmth"
                        hint: "How far night shift goes."
                        stacked: true
                        enabled: Prefs.filterNow === "warm"
                        HudSlider {
                            width: parent ? parent.width : 300
                            label: Prefs.warmth < 34 ? "A little" : Prefs.warmth < 67 ? "Warm" : "Very warm"
                            value: Prefs.warmth
                            enabled: Prefs.filterNow === "warm"
                            onMoved: function (v) { Prefs.warmth = v }
                        }
                    }
                    SettingRow {
                        label: "When"
                        hint: Prefs.nightMode ? "Night mode is on, so the filter is too."
                            : Prefs.filterWhen === "night"
                              ? (Prefs.isNight ? "It is night now." : "It is day now, so nothing is filtered.")
                              : "On until it is turned off."
                        separator: NightLight.tinted
                        HudSegmented {
                            options: [{ v: "always", t: "Always" }, { v: "night", t: "At night" }]
                            current: Prefs.filterWhen
                            onPicked: function (v) { Prefs.filterWhen = v }
                        }
                    }
                    Notice {
                        visible: NightLight.tinted
                        text: "This graphics driver cannot change the colour of the screen, which is "
                            + "usual in a virtual machine. A sheet of tint is laid over the picture "
                            + "instead: weaker, and it does not block all the blue."
                    }
                }

                SettingGroup {
                    title: "Light"
                    SettingRow {
                        label: "Extra dim"
                        hint: "Below what the brightness keys can do, and on external monitors too."
                        stacked: true
                        separator: false
                        HudSlider {
                            width: parent ? parent.width : 300
                            label: "Held back"
                            value: Prefs.dim
                            maximum: 60
                            onMoved: function (v) { Prefs.dim = v }
                        }
                    }
                }

                SettingGroup {
                    title: "Hours"
                    note: Prefs.isNight ? "night now" : "day now"
                    SettingRow {
                        label: "Night starts"
                        hint: "For the automatic theme and a filter set to come on at night."
                        HudDropdown {
                            options: root.halfHours(17 * 60, 23 * 60 + 30)
                            current: String(Prefs.nightFrom)
                            onPicked: function (v) { Prefs.nightFrom = Number(v) }
                        }
                    }
                    SettingRow {
                        label: "Night ends"
                        separator: false
                        HudDropdown {
                            options: root.halfHours(4 * 60, 10 * 60)
                            current: String(Prefs.nightTo)
                            onPicked: function (v) { Prefs.nightTo = Number(v) }
                        }
                    }
                }
            }

            // TASKBAR ──────────────────────────────────────────
            Section {
                shown: root.section === "TASKBAR"

                SettingGroup {
                    title: "Position"
                    note: "default: bottom"

                    SettingRow {
                        label: "Edge"
                        hint: "Where the bar lives. On a 16:9 laptop panel vertical pixels are "
                            + "the scarce ones, and a bar down the side gives back sixty of them."
                        stacked: true
                        EdgePicker {
                            current: Prefs.taskbarEdge
                            onPicked: function (v) { Prefs.taskbarEdge = v }
                        }
                    }
                    SettingRow {
                        label: "Thickness"
                        hint: "How much room the bar takes from the desktop"
                        HudSegmented {
                            options: [{ v: "compact", t: "Compact" }, { v: "normal", t: "Normal" },
                                      { v: "large", t: "Large" }]
                            current: Prefs.taskbarSize
                            onPicked: function (v) { Prefs.taskbarSize = v }
                        }
                    }
                    SettingRow {
                        label: "Window titles"
                        hint: "Names beside the open windows rather than icons alone. "
                            + "On a vertical bar this is what the extra width is for."
                        separator: false
                        HudToggle { on: Prefs.taskbarLabels
                                    onToggled: Prefs.taskbarLabels = !Prefs.taskbarLabels }
                    }
                }

                SettingGroup {
                    title: "Pinned"
                    note: Prefs.taskbarIds.length + " on the bar"

                    Repeater {
                        model: Prefs.apps
                        delegate: Item {
                            id: pinRow
                            required property var modelData
                            width: parent.width
                            height: 34

                            readonly property bool pinned: Prefs.taskbarIds.indexOf(pinRow.modelData.id) !== -1

                            HoverHandler { id: pinHover; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: Prefs.toggleIn("taskbar", pinRow.modelData.id) }

                            Rectangle {
                                anchors.fill: parent
                                color: pinHover.hovered ? Theme.tint(0.05) : "transparent"
                            }
                            AppIcon {
                                anchors { left: parent.left; leftMargin: 4; verticalCenter: parent.verticalCenter }
                                width: Theme.navIcon; height: Theme.navIcon
                                glyph: pinRow.modelData.glyph
                                source: Prefs.iconPaths[pinRow.modelData.id] || ""
                                lit: pinRow.pinned
                                stroke: pinRow.pinned ? Theme.accent : Theme.textMuted
                            }
                            Text {
                                anchors { left: parent.left; leftMargin: 34; verticalCenter: parent.verticalCenter }
                                text: pinRow.modelData.title
                                color: pinRow.pinned ? Theme.textBody : Theme.textMuted
                                font.family: Theme.face
                                font.pixelSize: Theme.sizeXs
                            }
                            Text {
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                text: pinRow.pinned ? "on the bar" : "—"
                                color: pinRow.pinned ? Theme.accent : Theme.textMuted
                                font.family: Theme.face
                                font.pixelSize: Theme.size2xs
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width; height: 1
                                color: Theme.rule
                            }
                        }
                    }
                }
            }

            // SOUND & DISPLAY ──────────────────────────────────
            Section {
                shown: root.section === "SOUND & DISPLAY"

                SettingGroup {
                    title: "Output"
                    SettingRow {
                        label: "Volume"
                        hint: Media.audioAvailable
                              ? "Output level. The laptop's own volume keys change this too."
                              : "No audio device found."
                        stacked: true
                        HudSlider {
                            width: parent ? parent.width : 300
                            label: "Level"
                            value: Media.volume
                            muted: Media.muted
                            enabled: Media.audioAvailable
                            absent: !Media.audioAvailable
                            absentText: "no audio device"
                            onMoved: function (v) { Media.setVolume(v) }

                            HudButton {
                                text: Media.muted ? "Unmute" : "Mute"
                                danger: Media.muted
                                enabled: Media.audioAvailable
                                onClicked: Media.setMuted(!Media.muted)
                            }
                        }
                    }
                }

                SettingGroup {
                    title: "Display"
                    SettingRow {
                        label: "Screen brightness"
                        hint: Media.backlightAvailable
                              ? "Never goes fully dark — an unlit panel hides the control that undoes it."
                              : "No backlight on this machine, or an external display."
                        stacked: true
                        separator: false
                        HudSlider {
                            width: parent ? parent.width : 300
                            label: "Backlight"
                            value: Media.brightness
                            minimum: 5
                            enabled: Media.backlightAvailable
                            absent: !Media.backlightAvailable
                            absentText: "no backlight — external display?"
                            onMoved: function (v) { Media.setBrightness(v) }
                        }
                    }
                }
            }

            // SCREENS ──────────────────────────────────────────
            /* Monitors, and where they sit relative to each other. There was
               nowhere in the shell to see a second display, let alone move it,
               so a laptop plugged into a monitor got whatever arrangement the
               compositor guessed at and no way to change it. */
            Section {
                shown: root.section === "SCREENS"

                SettingGroup {
                    title: "Attached"

                    Repeater {
                        model: Displays.screens

                        delegate: Item {
                            id: scr
                            required property var modelData
                            width: parent ? parent.width : 300
                            height: 58

                            Text {
                                id: scrName
                                anchors { left: parent.left; top: parent.top; topMargin: 6 }
                                text: scr.modelData.name
                                      + (scr.modelData.primary ? "   ·   primary" : "")
                                color: scr.modelData.primary ? Theme.accent : Theme.textBody
                                font.family: Theme.face
                                font.pixelSize: Theme.sizeXs
                            }

                            Text {
                                anchors { left: parent.left; top: scrName.bottom; topMargin: 4 }
                                text: {
                                    var m = scr.modelData
                                    var bits = [m.label + " at " + m.refresh + " Hz"]
                                    if (m.scale !== 1) bits.push("scale " + m.scale + "×")
                                    bits.push("at " + m.x + "," + m.y)
                                    if (m.model) bits.push(m.model)
                                    return bits.join("   ")
                                }
                                color: Theme.textMuted
                                font.family: Theme.face
                                font.pixelSize: Theme.size2xs
                            }

                            HudButton {
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                text: "Turn off"
                                danger: true
                                // The primary is never offered: switching off the
                                // screen holding the panel leaves nothing to undo it with.
                                visible: Displays.manageable && !scr.modelData.primary
                                onClicked: Displays.setEnabled(scr.modelData.name, false)
                            }

                            Rectangle {
                                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                                height: 1
                                color: Theme.rule
                            }
                        }
                    }

                    SettingRow {
                        label: "Arrangement"
                        hint: Displays.manageable
                              ? "Side by side puts them in the order listed above, tops aligned."
                              : "wlr-randr is not installed, so the layout can only be read, not changed."
                        separator: false
                        enabled: Displays.manageable && Displays.count > 1

                        /* Wrapped in a Row on purpose: SettingRow places one
                           control against its right edge, so two of them land
                           on the same spot and print over each other. */
                        Row {
                            spacing: 8

                            HudButton {
                                text: "Side by side"
                                enabled: Displays.manageable && Displays.count > 1
                                onClicked: {
                                    var order = []
                                    for (var i = 0; i < Displays.screens.length; i++)
                                        order.push(Displays.screens[i].name)
                                    Displays.arrangeHorizontally(order)
                                }
                            }

                            HudButton {
                                text: "Mirror"
                                enabled: Displays.manageable && Displays.count > 1
                                onClicked: Displays.mirrorAll()
                            }
                        }
                    }
                }

                SettingGroup {
                    title: "Notes"
                    visible: Displays.count < 2 || Displays.lastError !== ""

                    SettingRow {
                        visible: Displays.count < 2
                        label: "One display"
                        hint: "Only one monitor is attached. Plug in another and it appears here, "
                              + "straight away. The desktop itself stays on the main one."
                        separator: false
                        enabled: false
                    }

                    SettingRow {
                        visible: Displays.lastError !== ""
                        label: "Last error"
                        hint: Displays.lastError
                        separator: false
                        HudButton {
                            text: "Dismiss"
                            onClicked: Displays.clearError()
                        }
                    }
                }
            }

            // VPN ──────────────────────────────────────────────
            /* Any provider, not two of them.
               Preinstalling Mullvad's and Proton's own clients would mean two
               third-party apt repositories and their signing keys inside an
               image built for security work — and would still leave out
               everyone else. NetworkManager already runs OpenVPN and
               WireGuard; a profile from anywhere imports here. */
            Section {
                shown: root.section === "VPN"

                SettingGroup {
                    title: "Tunnels"
                    note: Vpn.anyActive ? "up · " + Vpn.activeName : "none up"

                    Repeater {
                        model: Vpn.connections

                        delegate: Item {
                            id: vrow
                            required property var modelData
                            width: parent ? parent.width : 300
                            height: 52

                            Text {
                                id: vname
                                anchors { left: parent.left; top: parent.top; topMargin: 8 }
                                text: vrow.modelData.name
                                color: vrow.modelData.active ? Theme.accent : Theme.textBody
                                font.family: Theme.face
                                font.pixelSize: Theme.sizeXs
                            }
                            Text {
                                anchors { left: parent.left; top: vname.bottom; topMargin: 3 }
                                text: vrow.modelData.type
                                      + (vrow.modelData.active ? "   ·   connected" : "")
                                color: Theme.textMuted
                                font.family: Theme.face
                                font.pixelSize: Theme.size2xs
                            }

                            Row {
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                spacing: 8
                                HudButton {
                                    text: vrow.modelData.active ? "Disconnect" : "Connect"
                                    danger: vrow.modelData.active
                                    enabled: !Vpn.busy
                                    onClicked: vrow.modelData.active
                                               ? Vpn.deactivate(vrow.modelData.uuid)
                                               : Vpn.activate(vrow.modelData.uuid)
                                }
                                HudButton {
                                    text: "Forget"
                                    danger: true
                                    enabled: !Vpn.busy && !vrow.modelData.active
                                    onClicked: Vpn.forget(vrow.modelData.uuid)
                                }
                            }

                            Rectangle {
                                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                                height: 1
                                color: Theme.rule
                            }
                        }
                    }

                    SettingRow {
                        visible: Vpn.connections.length === 0
                        label: "No profiles yet"
                        hint: "Download a configuration from your provider — Mullvad, Proton, "
                              + "or anyone else — and import it below. OpenVPN and WireGuard both work."
                        separator: false
                        enabled: false
                    }
                }

                SettingGroup {
                    title: "Import"

                    SettingRow {
                        label: "Profile file"
                        hint: "Full path to a .ovpn or a WireGuard .conf. "
                              + "Save it somewhere first — the browser puts downloads in ~/Downloads."
                        stacked: true
                        separator: Vpn.lastError !== ""

                        Column {
                            width: parent ? parent.width : 300
                            spacing: 6

                            HudField {
                                id: vpnPath
                                width: parent.width
                                placeholder: "~/Downloads/mullvad-xx.conf"
                            }
                            HudButton {
                                text: "Import"
                                enabled: !Vpn.busy && vpnPath.text !== ""
                                onClicked: {
                                    Vpn.importProfile(vpnPath.text)
                                    if (Vpn.lastError === "") vpnPath.text = ""
                                }
                            }
                        }
                    }

                    SettingRow {
                        visible: Vpn.lastError !== ""
                        label: "Last error"
                        hint: Vpn.lastError
                        separator: false
                        HudButton { text: "Dismiss"; onClicked: Vpn.clearError() }
                    }
                }
            }

            // KEYBOARD ─────────────────────────────────────────
            Section {
                shown: root.section === "KEYBOARD"

                SettingGroup {
                    title: "Layout"
                    SettingRow {
                        label: "Keyboard layout"
                        hint: "Where the symbols are. On the wrong layout a Wi-Fi password fails "
                            + "as though it were wrong, because the characters are masked."
                        HudDropdown {
                            options: {
                                var out = []
                                for (var i = 0; i < Keyboard.layouts.length; i++)
                                    out.push({ v: Keyboard.layouts[i].code,
                                               t: Keyboard.layouts[i].name })
                                return out
                            }
                            current: Keyboard.pendingLayout
                            onPicked: function (v) { Keyboard.setLayout(v) }
                        }
                    }

                    /* Stated rather than hidden. A wlroots compositor cannot
                       change its keymap while running, and a control that
                       silently does nothing until some later reboot is worse
                       than one that says so. */
                    Notice {
                        visible: Keyboard.restartNeeded
                        text: "Saved, but not yet in effect. The compositor reads the layout once, "
                            + "at start. Sign out and back in (Super+L, Log out) to apply it."
                    }
                }
            }

            // SHORTCUTS ────────────────────────────────────────
            Section {
                shown: root.section === "SHORTCUTS"

                SettingGroup {
                    title: "Keys"
                    note: "13 bindings"

                    Text {
                        width: parent.width
                        topPadding: 4
                        bottomPadding: 10
                        text: "Nothing in the interface announced these, so until now they only "
                            + "existed if somebody told you."
                        color: Theme.textMuted
                        font.family: Theme.face
                        font.pixelSize: Theme.size2xs
                        wrapMode: Text.WordWrap
                    }

                    Repeater {
                        /* Written out by hand, and it has to match Main.qml's
                           Shortcut declarations — a reference that drifts from
                           the bindings is worse than none. */
                        model: [
                            { k: "Super",        v: "Applications" },
                            { k: "Ctrl+Alt+T",   v: "Terminal" },
                            { k: "Super+E",      v: "File manager" },
                            { k: "Super+1 … 9",  v: "A window on the bar, from the left" },
                            { k: "Super+D",      v: "Show the desktop, and back" },
                            { k: "Super+W",      v: "Wi-Fi" },
                            { k: "Super+B",      v: "Bluetooth" },
                            { k: "Super+I",      v: "Settings" },
                            { k: "Super+L",      v: "Session and power" },
                            { k: "Super+Escape", v: "Lock the screen" },
                            { k: "Super+V",      v: "What has been copied" },
                            { k: "Print",        v: "Capture the screen" },
                            { k: "Super+Shift+S", v: "Capture a part of it, or Shift+Print" },
                            { k: "Super+Shift+R", v: "Record the screen, and stop" },
                            { k: "Escape",       v: "Close the top panel" },
                            { k: "Super+Return", v: "Terminal" },
                            { k: "Alt+Tab",      v: "Switch window" },
                            { k: "Ctrl+Alt+F2",  v: "Text console, if the desktop will not start" }
                        ]

                        delegate: Item {
                            id: keyRow
                            required property var modelData
                            width: parent.width
                            height: 30

                            Rectangle {
                                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                width: keyLabel.implicitWidth + 18
                                height: 20
                                radius: 6
                                color: "transparent"
                                border.width: 1
                                border.color: Theme.hairline
                                Text {
                                    id: keyLabel
                                    anchors.centerIn: parent
                                    text: keyRow.modelData.k
                                    color: Theme.accent
                                    font.family: Theme.face
                                    font.pixelSize: Theme.size2xs
                                }
                            }
                            Text {
                                anchors { left: parent.left; leftMargin: 150
                                          verticalCenter: parent.verticalCenter }
                                text: keyRow.modelData.v
                                color: Theme.textBody
                                font.family: Theme.face
                                font.pixelSize: Theme.sizeXs
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width; height: 1
                                color: Theme.rule
                            }
                        }
                    }
                }
            }

            // NETWORK ──────────────────────────────────────────
            Section {
                shown: root.section === "NETWORK"
                NetworkPanel {
                    width: parent.width
                    // All of it: the page scrolls, not a list inside the page.
                    height: Math.max(340, wanted)
                }

                /* Which channels the radio looks at depends on the country.
                   When the guess is wrong, networks on 5 GHz are missing and
                   nothing else on the machine says why. */
                SettingGroup {
                    title: "Region"
                    SettingRow {
                        label: Region.name || "Not known yet"
                        hint: Region.lastError !== "" ? Region.lastError
                            : Region.code === "" ? "Networks on 5 GHz may be missing until it is. "
                                                   + "It is taken from the networks in reach."
                            : Region.source === "chosen" ? "Chosen here"
                            : Region.source === "zone" ? "From the time zone"
                            : "From the networks in reach"
                        separator: false
                        stacked: true
                        Column {
                            width: parent ? parent.width : 300
                            spacing: 6
                            HudField {
                                id: regionSearch
                                width: parent.width
                                placeholder: "Another country: type its name in English"
                            }
                            Repeater {
                                model: Region.search(regionSearch.text)
                                delegate: Item {
                                    id: regionRow
                                    required property var modelData
                                    readonly property bool inUse: modelData.code === Region.code
                                                                  && Region.source === "chosen"
                                    width: parent.width
                                    height: 26
                                    Text {
                                        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                        text: regionRow.modelData.name
                                        color: regionRow.inUse ? Theme.accent : Theme.textMuted
                                        font.family: Theme.face
                                        font.pixelSize: Theme.size2xs
                                    }
                                    HudButton {
                                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                        text: regionRow.inUse ? "Current" : "Use"
                                        enabled: !regionRow.inUse
                                        onClicked: { Region.choose(regionRow.modelData.code); regionSearch.text = "" }
                                    }
                                }
                            }
                            HudButton {
                                visible: Region.source === "chosen"
                                text: "Back to automatic"
                                onClicked: Region.choose("auto")
                            }
                        }
                    }
                }
            }

            // BLUETOOTH ────────────────────────────────────────
            Section {
                shown: root.section === "BLUETOOTH"
                BluetoothPanel {
                    width: parent.width
                    height: Math.max(340, bodyScroll.height - 20)
                }
            }

            // SYSTEM ───────────────────────────────────────────
            Section {
                shown: root.section === "SYSTEM"

                SettingGroup {
                    title: "Identity"
                    SettingRow {
                        label: "Device name"
                        hint: "Read from the running system"
                        Text {
                            text: System.hostname
                            color: Theme.textBody
                            font.family: Theme.face
                            font.pixelSize: Theme.sizeXs
                        }
                    }
                    SettingRow {
                        label: "Edition"
                        hint: "From /etc/os-release"
                        separator: false
                        Text {
                            text: System.edition
                            color: Theme.textBody
                            font.family: Theme.face
                            font.pixelSize: Theme.sizeXs
                        }
                    }
                }

                SettingGroup {
                    title: "Clock"
                    SettingRow {
                        label: "24-hour clock"
                        hint: "Affects the taskbar clock"
                        HudToggle { on: Prefs.clock24; onToggled: Prefs.clock24 = !Prefs.clock24 }
                    }
                    SettingRow {
                        label: "Show seconds"
                        hint: "Taskbar clock precision"
                        HudToggle { on: Prefs.seconds; onToggled: Prefs.seconds = !Prefs.seconds }
                    }

                    /* The zone the clock reads in.
                       A live image starts with none set, which means UTC, which
                       means the clock in the corner is confidently wrong for
                       almost everybody who boots it. Nothing in the system
                       offered to fix that until this. */
                    SettingRow {
                        label: "Time zone"
                        hint: Clock.timezone === ""
                              ? "Not set — the clock is running on UTC."
                              : Clock.timezone + "   ·   " + Clock.offset
                                + (Clock.ntpSynced ? "   ·   synced over the network"
                                                   : (Clock.ntpEnabled ? "   ·   waiting to sync"
                                                                       : "   ·   network time off"))
                        stacked: true

                        Column {
                            width: parent ? parent.width : 300
                            spacing: 6

                            HudField {
                                id: tzSearch
                                width: parent.width
                                placeholder: "type a city or region — madrid, mexico, tokyo"
                            }

                            Repeater {
                                model: Clock.search(tzSearch.text, 6)

                                delegate: Item {
                                    id: tzRow
                                    required property var modelData
                                    width: parent.width
                                    height: 26

                                    Text {
                                        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                        text: tzRow.modelData
                                        color: tzRow.modelData === Clock.timezone
                                               ? Theme.accent : Theme.textMuted
                                        font.family: Theme.face
                                        font.pixelSize: Theme.size2xs
                                    }

                                    HudButton {
                                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                        text: tzRow.modelData === Clock.timezone ? "Current" : "Use"
                                        enabled: tzRow.modelData !== Clock.timezone
                                        onClicked: Clock.setTimezone(tzRow.modelData)
                                    }
                                }
                            }
                        }
                    }

                    SettingRow {
                        label: "Network time"
                        hint: "Keeps the clock correct without setting it by hand. "
                              + "Turning it off leaves the clock wherever it is now."
                        separator: Clock.lastError !== ""
                        HudToggle { on: Clock.ntpEnabled; onToggled: Clock.setNtp(!Clock.ntpEnabled) }
                    }

                    SettingRow {
                        visible: Clock.lastError !== ""
                        label: "Last error"
                        hint: Clock.lastError
                        separator: false
                        HudButton { text: "Dismiss"; onClicked: Clock.clearError() }
                    }
                }
            }

            // SECURITY ─────────────────────────────────────────
            Section {
                shown: root.section === "SECURITY"

                SettingGroup {
                    title: "This boot"
                    note: Security.okCount + (Security.okCount === 1 ? " check ok" : " checks ok")

                    /* States what is actually true of this boot rather than
                       assuming. Settings that quietly evaporate on reboot are
                       worse than settings that tell you they will. */
                    Notice {
                        alert: !Store.persistent()
                        text: Store.persistent()
                            ? "Persistent storage is active. Settings, pinned icons, saved Wi-Fi "
                              + "networks and files written to your home directory survive a reboot."
                            : "No persistent storage. Everything changed this session — settings, "
                              + "pinned icons, joined networks, saved files — is lost on reboot. To "
                              + "fix that, open a terminal and run:  sudo symbiote-persist list"
                    }

                    StatusList {
                        width: parent.width
                        topPadding: Theme.space3
                        rows: Security.rows
                    }
                }
            }

            // ABOUT ────────────────────────────────────────────
            Section {
                shown: root.section === "ABOUT"

                SettingGroup {
                    title: "Machine"

                    Repeater {
                        model: [
                            { k: "Symbiote OS", v: System.release },
                            { k: "Device name", v: System.hostname },
                            { k: "Edition", v: System.edition },
                            { k: "Processor", v: System.cpu.cores + " cores"
                                + (System.cpu.ghz ? " · " + System.cpu.ghz + " GHz" : "") },
                            { k: "Memory", v: System.memory.totalGb + " GB" },
                            { k: "Storage", v: System.storage.totalGb + " GB" },
                            { k: "Uptime", v: Math.floor(System.uptime / 3600) + "h "
                                + Math.floor((System.uptime % 3600) / 60) + "m" },
                            { k: "Kernel", v: System.kernel || "—" },
                            { k: "Shell", v: "Symbiote Shell (Qt)" },
                            { k: "Licence", v: "MIT OR GPL-3.0-or-later" },
                            { k: "Settings file", v: Store.path() },
                            { k: "Persistence", v: Store.persistent()
                                ? "active" : "none — changes are lost on reboot" }
                        ]

                        delegate: Item {
                            id: aboutRow
                            required property var modelData
                            width: parent.width
                            height: 30
                            Text {
                                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                text: aboutRow.modelData.k
                                color: Theme.textMuted
                                font.family: Theme.face
                                font.pixelSize: Theme.sizeXs
                            }
                            Text {
                                anchors { right: parent.right; left: parent.left; leftMargin: 140
                                          verticalCenter: parent.verticalCenter }
                                horizontalAlignment: Text.AlignRight
                                text: aboutRow.modelData.v
                                color: Theme.textBody
                                font.family: Theme.face
                                font.pixelSize: Theme.sizeXs
                                elide: Text.ElideMiddle
                            }
                            Rectangle {
                                anchors.bottom: parent.bottom
                                width: parent.width; height: 1
                                color: Theme.rule
                            }
                        }
                    }
                }
            }
        }
    }

    // A scrollbar, so a section that continues below the fold says so.
    Rectangle {
        visible: bodyScroll.interactive
        anchors { right: parent.right; rightMargin: 8 }
        y: bodyScroll.y + (bodyScroll.contentY / Math.max(1, bodyScroll.contentHeight))
                          * bodyScroll.height
        width: 2
        height: Math.max(24, bodyScroll.height * (bodyScroll.height
                         / Math.max(1, bodyScroll.contentHeight)))
        color: Theme.tint(0.35)
    }

    /* ── section container ──────────────────────────────────────
       Sections cross-fade and slide in the direction of travel. The window had
       no transitions anywhere, which made every change of section feel like a
       redraw rather than a move. */
    component Section: Column {
        id: page
        property bool shown: false

        width: pages.width
        // Not merely transparent: an invisible section still takes clicks, and
        // a stack of ten of them meant the top one swallowed everything.
        visible: opacity > 0.01
        enabled: shown
        opacity: shown ? 1 : 0
        spacing: Theme.space6

        Behavior on opacity {
            NumberAnimation { duration: Prefs.dur(Theme.durMed); easing.type: Theme.easeOut }
        }
        transform: Translate {
            x: page.shown || !Prefs.motionMoves ? 0 : root.travel * Theme.slide * 2
            y: page.shown || !Prefs.motionMoves ? 0 : Theme.slide
            Behavior on x { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                              easing.type: Theme.easeOut } }
            Behavior on y { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                              easing.type: Theme.easeOut } }
        }
    }

    /* A boxed statement. Three panels were drawing this by hand with slightly
       different padding and two different ideas of what "this is a problem"
       looks like. */
    component Notice: Rectangle {
        id: notice
        property string text: ""
        property bool alert: false

        width: parent ? parent.width : 400
        height: visible ? noticeText.implicitHeight + 22 : 0
        radius: Theme.radiusSm
        color: notice.alert ? Theme.accent : Theme.tint(0.03)
        border.width: 1
        border.color: notice.alert ? Theme.accent : Theme.line

        Text {
            id: noticeText
            /* Anchored on three sides, not filled.
               `fill` also ties this Text's height to the box's, and the box
               takes its height from this Text's implicitHeight — a cycle, which
               QML reported as a binding loop and then broke by freezing one
               side of it. Left, right and top give the Text its width, the
               wrapped text gives its implicit height, and the box follows. */
            anchors { left: parent.left; right: parent.right; top: parent.top
                      margins: 11 }
            text: notice.text
            color: notice.alert ? Theme.paper : Theme.textBody
            font.family: Theme.face
            font.pixelSize: Theme.size2xs
            wrapMode: Text.WordWrap
            lineHeight: 1.4
        }
    }

    /* ── the edge picker ────────────────────────────────────────
       A dropdown reading "Left / right / top / bottom" makes you translate a
       word into a place. Four positions around a rectangle do not: the control
       is a small picture of the screen, and you click the side you want the
       bar on. */
    component EdgePicker: Item {
        id: picker
        property string current: "bottom"
        signal picked(string v)

        width: 214
        // The caption lives inside the control's own height. Anchored below it
        // instead, it sat outside the bounds the row measures and printed
        // itself over the next setting's label.
        height: 140

        Rectangle {
            id: screen
            width: parent.width
            height: 118
            radius: 12
            color: Theme.sunk
            border.width: 1
            border.color: Theme.line
        }

        /* The desktop inside, shrinking away from whichever edge is chosen.
           Positioned rather than anchored: anchor margins cannot carry a
           Behavior, and the point of this control is that you watch the
           desktop give up the space. */
        Rectangle {
            x: picker.current === "left" ? 30 : 5
            y: picker.current === "top" ? 22 : 5
            width: screen.width - x - (picker.current === "right" ? 30 : 5)
            height: screen.height - y - (picker.current === "bottom" ? 22 : 5)
            radius: 6
            color: "transparent"
            border.width: 1
            border.color: Theme.hairline
            Behavior on x { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                              easing.type: Theme.easeOut } }
            Behavior on y { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                              easing.type: Theme.easeOut } }
            Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                                  easing.type: Theme.easeOut } }
            Behavior on height { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                                   easing.type: Theme.easeOut } }
        }

        Repeater {
            /* The four hit areas, inset so they do not overlap. The top and
               bottom strips used to run the full width and start at the same
               corner as the left one, so the top-left of the control answered
               to whichever had the higher z rather than to what was under the
               pointer — aiming at "top" near the corner selected "left". */
            model: [
                { v: "top",    x: 31,  y: 5,   w: 152, h: 17 },
                { v: "bottom", x: 31,  y: 96,  w: 152, h: 17 },
                { v: "left",   x: 5,   y: 5,   w: 25,  h: 108 },
                { v: "right",  x: 184, y: 5,   w: 25,  h: 108 }
            ]

            delegate: Item {
                id: edge
                required property var modelData
                x: edge.modelData.x
                y: edge.modelData.y
                width: edge.modelData.w
                height: edge.modelData.h
                z: (edge.modelData.v === "left" || edge.modelData.v === "right") ? 2 : 1

                readonly property bool on: edge.modelData.v === picker.current

                HoverHandler { id: edgeHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: picker.picked(edge.modelData.v) }

                Rectangle {
                    anchors.fill: parent
                    radius: 7
                    color: edge.on ? Theme.accent
                         : edgeHover.hovered ? Theme.tint(0.14) : "transparent"
                    Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durFast) } }
                }

                // Three dots, so a strip reads as a bar rather than a border.
                Row {
                    anchors.centerIn: parent
                    spacing: 3
                    rotation: (edge.modelData.v === "left" || edge.modelData.v === "right") ? 90 : 0
                    Repeater {
                        model: 3
                        Rectangle {
                            width: 3; height: 3
                            color: edge.on ? Theme.paper : Theme.tint(0.35)
                        }
                    }
                }
            }
        }

        Text {
            anchors { left: parent.left; top: screen.bottom; topMargin: 7 }
            text: picker.current
            color: Theme.accent
            font.family: Theme.face
            font.pixelSize: Theme.size2xs
        }
    }
}
