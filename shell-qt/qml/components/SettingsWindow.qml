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
    signal lowered()
    /** Something to be said where messages are. */
    signal told(string text, bool bad)

    property string section: "APPEARANCE"

    /* Order matters: what people change often at the top, what only reports
       at the bottom. `key` is what the capture harness and Main.qml address. */
    readonly property string pointerLabel: Inputs.pad ? "Mouse & touchpad" : "Mouse"
    readonly property var sections: [
        { key: "APPEARANCE", label: "Appearance", glyph: "settings", more: "dark light theme glass wallpaper animation" },
        { key: "NIGHT",      label: "Night",      glyph: "moon", more: "blue light warm dark" },
        { key: "TASKBAR",    label: "Taskbar",    glyph: "taskbar" },
        { key: "SCREENS",    label: "Screens",    glyph: "display", more: "monitor resolution scale rotate refresh hdmi" },
        { key: "SOUND", label: "Sound", glyph: "volume", more: "speaker headphones microphone volume audio output input" },
        { key: "POWER",      label: "Power",      glyph: "power", more: "battery saver performance balanced sleep suspend lock screen off idle energy blackout emergency" },
        { key: "NETWORK",    label: "Network",    glyph: "wifi", first: true, more: "wi-fi internet hotspot ethernet password country" },
        { key: "BLUETOOTH",  label: "Bluetooth",  glyph: "bluetooth", more: "headphones mouse pair" },
        { key: "VPN",        label: "VPN",        glyph: "lock" },
        { key: "PRINTERS",   label: "Printers",   glyph: "printer", more: "print scan scanner paper cups" },
        { key: "DEFAULT APPS", label: "Default apps", glyph: "app", first: true, more: "browser open with pdf video music pictures mail" },
        { key: "MOUSE",      label: pointerLabel, glyph: "mouse", more: "mouse touchpad trackpad pointer speed scroll natural tap click left handed cursor wheel" },
        { key: "KEYBOARD",   label: "Keyboard",   glyph: "keyboard", more: "layout language mac command control caps lock escape repeat" },
        { key: "SHORTCUTS",  label: "Shortcuts",  glyph: "shortcut" },
        { key: "ACCOUNT",    label: "Account",    glyph: "key", first: true, more: "user name sign in login lock password fingerprint finger reader" },
        { key: "SECURITY",   label: "Security",   glyph: "shield" },
        { key: "UPDATES",    label: "Updates",    glyph: "download", more: "upgrade version release security patches firmware bios uefi" },
        { key: "HARDWARE",   label: "Hardware",   glyph: "chip", more: "components drivers firmware camera fingerprint sound card not working nvidia graphics geforce rtx gtx" },
        { key: "SYSTEM",     label: "System",     glyph: "pulse" },
        { key: "ABOUT",      label: "About",      glyph: "info" }
    ]

    function minutes(list) {
        return list.map(function (m) { return { v: String(m), t: m === 60 ? "1 hour" : m > 60 ? m / 60 + " hours" : m + " minutes" } })
                   .concat([{ v: "0", t: "Never" }])
    }
    /** Where a row starts. The ones marked `first` open a group: the look, the
        connections, the keys, the machine. */
    function rowTop(index) {
        var y = 8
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

    /** Every setting whose name, or whose section, has these words in it. Read
        off the pages themselves, so that a new one is found without a list. */
    function find(text) {
        var words = text.toLowerCase().split(/\s+/).filter(function (w) { return w })
        var out = []
        if (!words.length) return out
        function has(s) { return words.every(function (w) { return s.indexOf(w) >= 0 }) }
        function walk(item, sec) {
            for (var i = 0; i < item.children.length; i++) {
                var c = item.children[i]
                if (c.hint !== undefined && c.stacked !== undefined && c.label
                        && c.label !== "Last error" && has((c.label + " " + c.hint).toLowerCase()))
                    out.push({ key: sec.key, label: c.label, where: sec.label, glyph: sec.glyph, item: c,
                               first: has(c.label.toLowerCase()) })
                walk(c, sec)
            }
        }
        for (var s = 0; s < sections.length; s++) {
            var sec = sections[s]
            if (has((sec.label + " " + (sec.more || "")).toLowerCase()))
                out.push({ key: sec.key, label: sec.label, where: "", glyph: sec.glyph, item: null, first: true })
            for (var p = 0; p < pages.children.length; p++)
                if (pages.children[p].key === sec.key) walk(pages.children[p], sec)
        }
        return out.filter(function (r) { return r.first })
            .concat(out.filter(function (r) { return !r.first })).slice(0, 30)
    }
    /** Go to what was found: its section, and as far down as it is. */
    function show(result) {
        section = result.key
        lookFor.clear()
        if (result.item) Qt.callLater(function () {
            var y = result.item.mapToItem(pages, 0, 0).y - 40
            bodyScroll.contentY = Math.max(0, Math.min(y, bodyScroll.contentHeight - bodyScroll.height))
        })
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
        if (section === "DEFAULT APPS") Defaults.look()
        if (section === "HARDWARE") Hardware.look()
        if (section === "SCREENS") Media.lookAtMonitors()
        if (section === "MOUSE") Inputs.look()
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
        height: 54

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

        // Where you are, without having to find the highlighted row.
        Row {
            id: where
            readonly property var of: root.sections[root.indexOfSection(root.section)]
            anchors { left: parent.left; leftMargin: 20; verticalCenter: parent.verticalCenter }
            spacing: 10
            GlyphIcon { anchors.verticalCenter: parent.verticalCenter; width: Theme.navIcon; height: width; glyph: where.of.glyph; stroke: Theme.accent }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: where.of.label
                color: Theme.accent
                font.family: Theme.face
                font.pixelSize: Theme.sizeMd
                font.weight: Font.Medium
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Settings"
                color: Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
            }
        }

        Rectangle {
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            width: marks.width + 6; height: 34
            radius: 17
            color: "transparent"
            border { width: 1; color: Theme.line }
            Row {
                id: marks
                anchors.centerIn: parent
                WindowButton { kind: "minimise"; onClicked: root.lowered() }
                WindowButton { onClicked: root.closed() }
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
        clip: true

        HudField {
            id: lookFor
            anchors { left: parent.left; right: parent.right; top: parent.top
                      leftMargin: 12; rightMargin: 8; topMargin: 10 }
            placeholder: "Search"
            onAccepted: if (found.model.length) root.show(found.model[0])
            onEscaped: if (text) clear(); else root.closed()
        }
        Shortcut {
            sequence: StandardKey.Find
            enabled: root.visible
            onActivated: lookFor.focusInput()
        }

        // ── what was found ──
        ListView {
            id: found
            anchors { left: parent.left; right: parent.right; top: lookFor.bottom; bottom: foot.top
                      topMargin: 8; bottomMargin: 8 }
            visible: lookFor.text.trim() !== ""
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: visible ? root.find(lookFor.text) : []
            delegate: Item {
                id: hit
                required property var modelData
                required property int index
                width: found.width
                height: 40
                readonly property bool lit: hitHover.hovered || index === 0
                HoverHandler { id: hitHover; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.show(hit.modelData) }
                Rectangle {
                    x: 12; width: parent.width - 20; height: parent.height - 2
                    radius: 10
                    color: Theme.tint(hitHover.hovered ? 0.08 : 0.04)
                    visible: hit.lit
                }
                GlyphIcon {
                    x: 22; width: Theme.navIcon; height: Theme.navIcon
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: hit.modelData.glyph
                    stroke: Theme.accent
                }
                Column {
                    anchors { left: parent.left; leftMargin: 22 + Theme.navIcon + Theme.navGap
                              right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: hit.modelData.label
                        color: Theme.textBody
                        font { family: Theme.face; pixelSize: Theme.sizeXs }
                    }
                    Text {
                        visible: text !== ""
                        width: parent.width; elide: Text.ElideRight
                        text: hit.modelData.where
                        color: Theme.textMuted
                        font { family: Theme.face; pixelSize: Theme.size2xs }
                    }
                }
            }
        }
        Text {
            x: 22; y: found.y + 10
            visible: found.visible && found.count === 0
            text: "Nothing by that name"
            color: Theme.textMuted
            font { family: Theme.face; pixelSize: Theme.sizeXs }
        }

        /* Scrolls where the window is too low for all of it: the last rows
           used to lie on top of what is written at the foot. */
        Flickable {
            id: navList
            anchors { left: parent.left; right: parent.right; top: lookFor.bottom; bottom: foot.top
                      bottomMargin: 8 }
            visible: !found.visible
            clip: true
            contentHeight: root.rowTop(root.sections.length - 1) + Theme.navRow
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            function reach() {
                var y = root.rowTop(root.indexOfSection(root.section))
                if (contentHeight <= height) contentY = 0
                else if (y < contentY) contentY = Math.max(0, y - 8)
                else if (y + Theme.navRow > contentY + height) contentY = y + Theme.navRow - height
            }
            onHeightChanged: reach()
            Connections { target: root; function onSectionChanged() { navList.reach() } }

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
            width: nav.width; height: navList.contentHeight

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

        }

        // What this boot actually is, at the foot of the list.
        Column {
            id: foot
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
                text: !Medium.live ? "Installed" : Medium.persistent ? "Live, persistent" : "Live, not persistent"
                /* Marked, not alarmed. Running from the USB without
                   persistence is the ordinary state of a live image, not a
                   fault. It is still worth saying: settings changed here do
                   not survive a reboot. */
                state_: Medium.live && !Medium.persistent ? "attention" : "idle"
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
                key: "APPEARANCE"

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
                        hint: "Reduced keeps the fades and drops the movement. Off is instant, "
                            + "which helps on an old or slow machine."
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
                            ? "No graphics card is in use, so the glass does not bend light and "
                              + "the signal stands still."
                            : "Light swaps the glass that bends light for plain translucent panels and "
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
                key: "NIGHT"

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
                key: "TASKBAR"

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

            // SOUND ────────────────────────────────────────────
            Section {
                id: soundPage
                key: "SOUND"
                readonly property bool seen: shown && root.visible
                onSeenChanged: { Sound.watching = seen; if (!seen) Sound.listening = false }
                function first(list) { for (var i = 0; i < list.length; i++) if (list[i].first) return list[i]; return null }
                readonly property var out: first(Sound.outputs)
                readonly property var mic: first(Sound.inputs)
                function names(list) { return list.map(function (o) { return { v: String(o.id), t: o.title } }) }
                function ways(o) {
                    return (o ? o.ways : []).filter(function (w) { return w.plugged || w.on })
                        .map(function (w) { return { v: String(w.index), t: w.title } })
                }
                function wayNow(o) { var l = o ? o.ways : []; for (var i = 0; i < l.length; i++) if (l[i].on) return String(l[i].index); return "" }

                Notice {
                    visible: !Sound.alive || (!Sound.outputs.length && !Sound.inputs.length)
                    text: !Sound.alive ? "The sound system does not answer. Signing out and in again starts it anew."
                                       : "No speakers and no microphone were found. Hardware, further down in this list, says what the system knows about them."
                }
                SettingGroup {
                    title: "Speakers"
                    SettingRow {
                        label: "Play through"
                        hint: Sound.outputs.length ? "New ones take their place when they are plugged in" : "Nothing was found to play through"
                        HudDropdown {
                            width: 250
                            enabled: Sound.outputs.length > 0
                            placeholder: "None"
                            options: soundPage.names(Sound.outputs)
                            current: soundPage.out ? String(soundPage.out.id) : ""
                            onPicked: function (v) { Sound.use(Number(v)) }
                        }
                    }
                    SettingRow {
                        readonly property var list: soundPage.ways(soundPage.out)
                        visible: list.length > 1
                        label: "Out of"
                        hint: "One sound card, with more than one way out"
                        HudDropdown {
                            width: 250
                            options: soundPage.ways(soundPage.out)
                            current: soundPage.wayNow(soundPage.out)
                            onPicked: function (v) { Sound.setWay(soundPage.out.card, Number(v)) }
                        }
                    }
                    SettingRow {
                        label: "Volume"
                        hint: Media.audioAvailable ? "The keys on the keyboard change it too" : "No audio device found"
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
                    SettingRow {
                        label: "Try them"
                        hint: Sound.trying === "left" ? "From the left" : Sound.trying === "right" ? "From the right" : "A few notes from one side at a time"
                        separator: false
                        Row {
                            spacing: 8
                            HudButton { text: "Left"; enabled: Sound.trying === "" && Sound.outputs.length > 0; onClicked: Sound.tryOut("left") }
                            HudButton { text: "Right"; enabled: Sound.trying === "" && Sound.outputs.length > 0; onClicked: Sound.tryOut("right") }
                        }
                    }
                }
                SettingGroup {
                    title: "Microphone"
                    SettingRow {
                        label: "Listen with"
                        hint: Sound.inputs.length ? "What calls and recordings hear" : "No microphone was found"
                        HudDropdown {
                            width: 250
                            enabled: Sound.inputs.length > 0
                            placeholder: "None"
                            options: soundPage.names(Sound.inputs)
                            current: soundPage.mic ? String(soundPage.mic.id) : ""
                            onPicked: function (v) { Sound.use(Number(v)) }
                        }
                    }
                    SettingRow {
                        visible: soundPage.ways(soundPage.mic).length > 1
                        label: "Out of"
                        hint: "The one inside, or the one on the headphones"
                        HudDropdown {
                            width: 250
                            options: soundPage.ways(soundPage.mic)
                            current: soundPage.wayNow(soundPage.mic)
                            onPicked: function (v) { Sound.setWay(soundPage.mic.card, Number(v)) }
                        }
                    }
                    SettingRow {
                        visible: soundPage.mic !== null
                        label: "Sensitivity"
                        hint: "How much a voice is raised"
                        stacked: true
                        HudSlider {
                            width: parent ? parent.width : 300
                            label: "Level"
                            value: soundPage.mic ? soundPage.mic.volume : 0
                            muted: soundPage.mic ? soundPage.mic.muted : false
                            onMoved: function (v) { if (soundPage.mic) Sound.setVolume(soundPage.mic.id, v) }
                            HudButton {
                                text: soundPage.mic && soundPage.mic.muted ? "Unmute" : "Mute"
                                danger: soundPage.mic ? soundPage.mic.muted : false
                                onClicked: if (soundPage.mic) Sound.mute(soundPage.mic.id, !soundPage.mic.muted)
                            }
                        }
                    }
                    SettingRow {
                        visible: soundPage.mic !== null
                        label: "Does it hear you?"
                        hint: Sound.trying === "recording" ? "Say something: three seconds" : Sound.trying === "playing" ? "This is what it heard" : "The bar moves with your voice. Nothing of it is kept"
                        stacked: true
                        separator: false
                        Item {
                            width: parent ? parent.width : 300
                            height: 40
                            Row {
                                id: meter
                                readonly property int cells: 40
                                anchors { left: parent.left; right: hearers.left; rightMargin: 18; verticalCenter: parent.verticalCenter }
                                height: 14
                                spacing: 2
                                Repeater {
                                    model: meter.cells
                                    Rectangle {
                                        required property int index
                                        width: (meter.width - (meter.cells - 1) * 2) / meter.cells
                                        height: 14
                                        color: Sound.listening && index / meter.cells < Sound.level ? Theme.accent : Theme.tint(0.1)
                                    }
                                }
                            }
                            Row {
                                id: hearers
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                spacing: 8
                                HudButton { text: Sound.listening ? "Stop" : "Listen"; enabled: Sound.trying === ""; onClicked: Sound.listening = !Sound.listening }
                                HudButton { text: "Record and play"; enabled: Sound.trying === ""; onClicked: { Sound.listening = false; Sound.tryIn() } }
                            }
                        }
                    }
                }
                SettingGroup {
                    title: "Programs"
                    visible: Sound.programs.length > 0
                    Repeater {
                        model: Sound.programs
                        delegate: SettingRow {
                            id: playing
                            required property var modelData
                            required property int index
                            label: modelData.title
                            hint: modelData.what
                            stacked: true
                            separator: index < Sound.programs.length - 1
                            HudSlider {
                                width: parent ? parent.width : 300
                                label: "Level"
                                value: playing.modelData.volume
                                muted: playing.modelData.muted
                                onMoved: function (v) { Sound.setVolume(playing.modelData.id, v) }
                                HudButton { text: playing.modelData.muted ? "Unmute" : "Mute"; danger: playing.modelData.muted
                                            onClicked: Sound.mute(playing.modelData.id, !playing.modelData.muted) }
                            }
                        }
                    }
                }
                SettingGroup {
                    title: "Sound cards"
                    visible: Sound.cards.length > 0
                    Repeater {
                        model: Sound.cards
                        delegate: SettingRow {
                            id: cardRow
                            required property var modelData
                            required property int index
                            label: modelData.title
                            hint: "What the card is used for: speakers, a screen's speakers, a microphone with them or none"
                            separator: index < Sound.cards.length - 1
                            HudDropdown {
                                width: 250
                                options: cardRow.modelData.modes.map(function (m) { return { v: String(m.index), t: m.title } })
                                current: String(cardRow.modelData.now)
                                onPicked: function (v) { Sound.setMode(cardRow.modelData.id, Number(v)) }
                            }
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
                key: "SCREENS"

                SettingGroup {
                    title: "Display"
                    SettingRow {
                        label: Media.together ? "All the monitors" : "Screen brightness"
                        hint: Media.backlightAvailable
                              ? "Never goes fully dark — an unlit panel hides the control that undoes it."
                              : "This screen does not take it from the computer: use the buttons it has."
                        stacked: true
                        separator: Media.monitors.length > 0
                        HudSlider {
                            width: parent ? parent.width : 300
                            label: Media.together ? "Light" : "Backlight"
                            value: Media.brightness
                            minimum: 5
                            enabled: Media.backlightAvailable
                            absent: !Media.backlightAvailable
                            absentText: "this screen has its own buttons"
                            onMoved: function (v) { Media.setBrightness(v) }
                        }
                    }
                    Repeater {
                        model: Media.monitors
                        SettingRow {
                            id: monRow
                            required property var modelData
                            required property int index
                            label: modelData.name
                            hint: "The light of the monitor itself, sent over its cable."
                            stacked: true
                            separator: index < Media.monitors.length - 1
                            HudSlider {
                                width: parent ? parent.width : 300
                                label: "Light"
                                value: Media.lights[monRow.modelData.id] || 0
                                minimum: 5
                                onMoved: function (v) { Media.setLight(monRow.modelData.id, v) }
                            }
                        }
                    }
                }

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
                              : "A program is missing (wlr-randr), so the layout can be read but not changed."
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
                key: "VPN"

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

            // MOUSE ────────────────────────────────────────────
            component Flip: SettingRow {
                id: flip
                required property string what
                /** What is written and what is asked are opposites. */
                property bool other: false
                HudToggle { on: !!Inputs.now[flip.what] !== flip.other; onToggled: Inputs.set(flip.what, !Inputs.now[flip.what]) }
            }
            component Slide: SettingRow {
                id: slide
                required property string what
                property string word: ""
                property int from: -100
                property int to: 100
                stacked: true
                HudSlider {
                    width: parent ? parent.width : 300
                    label: slide.word
                    suffix: slide.from < 0 ? "" : "%"
                    minimum: slide.from; maximum: slide.to
                    value: Inputs.now[slide.what]
                    onMoved: function (v) { Inputs.set(slide.what, v) }
                }
            }
            Section {
                key: "MOUSE"

                SettingGroup {
                    title: "Touchpad"
                    visible: Inputs.pad
                    Slide { what: "padSpeed"; label: "Speed"; hint: "How far the pointer goes for the same finger."; word: "Pointer" }
                    Flip { what: "padNatural"; label: "The page follows the fingers"; hint: "Fingers up, page up, as on a phone or a Mac. Off is as on Windows of old." }
                    Flip { what: "tap"; label: "Tap to click"; hint: "One finger clicks, two open the menu, three are the middle button." }
                    SettingRow {
                        label: "Pressing it"
                        hint: Inputs.now.corners ? "The lower right corner opens the menu." : "With two fingers anywhere it opens the menu."
                        HudSegmented {
                            options: [{ v: "two", t: "Two fingers" }, { v: "corner", t: "Corner" }]
                            current: Inputs.now.corners ? "corner" : "two"
                            onPicked: function (v) { Inputs.set("corners", v === "corner") }
                        }
                    }
                    Slide { what: "padScroll"; label: "Scrolling"; hint: "How far the page goes."; word: "Page"; from: 20; to: 300 }
                    Flip { what: "typing"; label: "Quiet while you type"; hint: "So that the palm does not move the pointer." }
                    Flip { what: "alone"; label: "Off with a mouse"; hint: "While a mouse is plugged in."; separator: false }
                }
                SettingGroup {
                    title: "Mouse"
                    Slide { what: "mouseSpeed"; label: "Speed"; hint: "How far the pointer goes for the same hand."; word: "Pointer" }
                    Flip { what: "steady"; other: true; label: "Faster goes further"; hint: "The pointer gains when the mouse is moved quickly. Off, the same distance is always the same, which is better for games." }
                    Flip { what: "mouseNatural"; label: "The page follows the wheel"; hint: "As on a Mac. Off is as on Windows." }
                    Slide { what: "mouseScroll"; label: "Wheel"; hint: "How far the page goes for each step."; word: "Page"; from: 20; to: 300 }
                    Flip { what: "left"; label: "For the left hand"; hint: "The right button clicks, and the left one opens the menu."; separator: false }
                }
            }

            // KEYBOARD ─────────────────────────────────────────
            Section {
                key: "KEYBOARD"

                SettingGroup {
                    title: "Layout"
                    SettingRow {
                        label: "Keyboard layout"
                        hint: "If a password you know is refused, look here first: on the wrong "
                            + "layout some of its letters come out as others."
                        HudDropdown {
                            options: {
                                var out = []
                                for (var i = 0; i < Keyboard.layouts.length; i++)
                                    out.push({ v: Keyboard.layouts[i].code,
                                               t: Keyboard.layouts[i].name })
                                return out
                            }
                            current: Keyboard.layout
                            onPicked: function (v) { Keyboard.setLayout(v) }
                        }
                    }
                    SettingRow {
                        label: "And another"
                        hint: "For a second language. Alt and Shift together change from one to the other."
                        separator: false
                        HudDropdown {
                            options: [{ v: "", t: "None" }].concat(Keyboard.layouts.filter(function (l) { return l.code !== Keyboard.layout }).map(function (l) { return { v: l.code, t: l.name } }))
                            current: Inputs.now.also === Keyboard.layout ? "" : Inputs.now.also
                            onPicked: function (v) { Inputs.set("also", v) }
                        }
                    }
                }
                SettingGroup {
                    title: "Keys"
                    Flip {
                        what: "mac"
                        label: "As on a Mac"
                        hint: "Command copies, pastes, saves and closes. With it, Tab goes to another window, Space opens the programs, Shift and 3, 4 or 5 take a picture, and in a terminal Control is still Control. On other keyboards Command is the key with the logo."
                    }
                    SettingRow {
                        label: "Caps Lock"
                        hint: "A big key for something seldom used."
                        HudDropdown {
                            options: [{ v: "", t: "Caps Lock" }, { v: "escape", t: "Escape" }, { v: "ctrl", t: "Control" }]
                            current: Inputs.now.caps
                            onPicked: function (v) { Inputs.set("caps", v) }
                        }
                    }
                    SettingRow {
                        label: "A key held down"
                        hint: "How long until it repeats, and how fast it does."
                        separator: false
                        Row {
                            spacing: 8
                            HudDropdown {
                                width: 120
                                options: [{ v: "250", t: "Soon" }, { v: "400", t: "Less soon" }, { v: "600", t: "Normal" }, { v: "900", t: "Late" }]
                                current: String(Inputs.now.delay)
                                onPicked: function (v) { Inputs.set("delay", Number(v)) }
                            }
                            HudDropdown {
                                width: 110
                                options: [{ v: "12", t: "Slow" }, { v: "25", t: "Normal" }, { v: "40", t: "Fast" }, { v: "60", t: "Very fast" }]
                                current: String(Inputs.now.rate)
                                onPicked: function (v) { Inputs.set("rate", Number(v)) }
                            }
                        }
                    }
                }
            }

            // SHORTCUTS ────────────────────────────────────────
            Section {
                key: "SHORTCUTS"

                SettingGroup {
                    title: "Keys"
                    note: "Super is the key with the logo"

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
                key: "NETWORK"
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
                key: "BLUETOOTH"
                BluetoothPanel {
                    width: parent.width
                    height: Math.max(340, bodyScroll.height - 20)
                }
            }

            // HARDWARE ─────────────────────────────────────────
            Section {
                key: "HARDWARE"
                Notice {
                    visible: CardDriver.plain
                    text: "No driver here knows this graphics card yet, so the desktop is drawn on the plain screen that the computer starts with: in one size, without its video and a little slower. Newer versions of the system bring more drivers."
                }
                SettingGroup {
                    title: "This computer"
                    SettingRow {
                        label: Hardware.computer || "Unknown"
                        hint: Hardware.looking ? "Looking" : Hardware.troubles === 0 ? "Every part has a driver"
                            : Hardware.troubles === 1 ? "One part does not work fully" : Hardware.troubles + " parts do not work fully"
                        HudButton { text: "Look again"; enabled: !Hardware.looking; onClicked: Hardware.look() }
                    }
                    SettingRow {
                        label: "Write a report"
                        hint: "A text file in Documents, to send to whoever helps. It has the parts and what the system says about them, and no names, addresses or serial numbers"
                        separator: false
                        HudButton {
                            text: "Save"
                            enabled: !Hardware.looking
                            onClicked: { var f = Hardware.report(); root.told(f ? "Saved in Documents as “Hardware report.txt”" : "It could not be saved", !f) }
                        }
                    }
                }
                SettingGroup {
                    title: "NVIDIA"
                    visible: CardDriver.card || CardDriver.state === "busy"
                    Notice {
                        visible: !!CardDriver.code
                        text: "At the next start a blue screen asks about a key, because Secure Boot is on. Choose Enroll MOK, Continue, Yes, and type " + CardDriver.code + ". Write it down now: it is asked only once."
                    }
                    SettingRow {
                        readonly property string now: CardDriver.state
                        label: now === "busy" ? "One moment" : now === "on" ? "Their driver is in use" : now === "restart" ? "It is in" : now === "idle" ? "It is in, and did not start"
                             : now === "failed" ? "That did not work" : "The driver NVIDIA makes"
                        hint: now === "busy" ? (CardDriver.step || "Getting ready") : now === "on" ? "Games, video and hashcat use the whole card"
                            : now === "restart" ? "It is used from the next start"
                            : now === "idle" ? (CardDriver.code ? "The blue screen was passed without the key. Take it out and put it in again to be asked once more" : "The desktop goes on without it. Take it out, and the card has the one it had")
                            : now === "failed" ? CardDriver.error
                            : Updates.live ? "For games, video and hashcat. It can be put in once the system is installed"
                            : "For games, video and hashcat. It downloads 260 MB from Debian and takes 860 on the disk, some minutes and a restart. It is not free software, and the desktop does not need it"
                        separator: now === "busy"
                        Row {
                            spacing: 8
                            visible: CardDriver.state !== "busy"
                            HudButton { visible: CardDriver.state === "restart" || CardDriver.state === "on" || CardDriver.state === "idle"; text: "Take it out"; onClicked: CardDriver.turn(false) }
                            HudButton { visible: CardDriver.state === "restart"; text: "Restart"; variant: "solid"; onClicked: Leaving.begin("restart") }
                            HudButton { visible: !Updates.live && (CardDriver.state === "off" || CardDriver.state === "failed"); text: CardDriver.state === "failed" ? "Try again" : "Put it in"; onClicked: CardDriver.turn(true) }
                        }
                    }
                    Item {
                        visible: CardDriver.state === "busy"
                        width: parent.width; height: 26
                        Rectangle {
                            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
                            height: 4; radius: 2; color: Theme.rule
                            Rectangle { height: parent.height; radius: 2; color: Theme.accent; width: parent.width * CardDriver.percent / 100
                                        Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durMed) } } }
                        }
                    }
                }
                SettingGroup {
                    title: "Parts"
                    Repeater {
                        model: Hardware.parts
                        delegate: SettingRow {
                            id: partRow
                            required property var modelData
                            required property int index
                            label: modelData.title
                            hint: modelData.note || (modelData.kind + (modelData.driver ? "  ·  " + modelData.driver : ""))
                            separator: index < Hardware.parts.length - 1
                            StateTag {
                                text: ({ ok: "Driver found", none: "No driver", firmware: "Firmware missing", silent: "Silent" })[partRow.modelData.state]
                                state_: partRow.modelData.state === "ok" ? "ok" : "attention"
                            }
                        }
                    }
                }
            }

            // POWER ────────────────────────────────────────────
            Section {
                key: "POWER"

                SettingGroup {
                    title: "Battery"
                    visible: Power.present
                    SettingRow {
                        label: Power.percent + "%"
                        hint: Power.onAc ? (Power.remaining ? Power.remaining + " to full" : Power.state === "full" ? "Full" : "Plugged in")
                                         : Power.remaining ? "About " + Power.remaining + " left" : "On battery"
                        separator: false
                        BatteryGauge { percent: Power.percent; charging: Power.onAc; showLabel: false }
                    }
                }

                SettingGroup {
                    title: "How hard it works"
                    SettingRow {
                        label: "Mode"
                        hint: !Modes.list.length ? "This computer has one way of working, and it is in it"
                            : Modes.now === "power-saver" ? "Slower and quieter, and the battery lasts longer"
                            : Modes.now === "performance" ? (Modes.held || "As fast as it can, with more heat and noise")
                            : "Fast when it has to be, quiet when it does not"
                        separator: false
                        HudSegmented {
                            visible: Modes.list.length > 0
                            options: Modes.list
                            current: Modes.now
                            onPicked: function (v) { Modes.set(v) }
                        }
                    }
                }

                SettingGroup {
                    title: "No power, or little of it"
                    SettingRow {
                        label: "Blackout mode"
                        hint: Prefs.blackout ? "On. Everything goes back to how it was when you turn it off" : "Dark, dim, slow and quiet, until you turn it off"
                        separator: false
                        HudToggle { on: Prefs.blackout; onToggled: Windows.asked(Prefs.blackout ? "blackout:off" : "blackout:on") }
                    }
                }

                SettingGroup {
                    title: "When nobody is there"
                    note: "Not while something plays or is shown"
                    SettingRow {
                        label: "Lock after"
                        HudDropdown {
                            options: root.minutes([2, 5, 10, 15, 30, 60])
                            current: String(Prefs.idleLock)
                            onPicked: function (v) { Prefs.idleLock = parseInt(v); Modes.idleChanged() }
                        }
                    }
                    SettingRow {
                        label: "Turn the screen off after"
                        separator: !Updates.live
                        HudDropdown {
                            options: root.minutes([2, 5, 10, 15, 30, 60])
                            current: String(Prefs.idleScreen)
                            onPicked: function (v) { Prefs.idleScreen = parseInt(v); Modes.idleChanged() }
                        }
                    }
                    SettingRow {
                        visible: !Updates.live && Power.present
                        label: "Sleep after, on battery"
                        HudDropdown {
                            options: root.minutes([10, 15, 30, 60, 120])
                            current: String(Prefs.sleepBattery)
                            onPicked: function (v) { Prefs.sleepBattery = parseInt(v); Modes.idleChanged() }
                        }
                    }
                    SettingRow {
                        visible: !Updates.live
                        label: Power.present ? "Sleep after, plugged in" : "Sleep after"
                        separator: false
                        HudDropdown {
                            options: root.minutes([15, 30, 60, 120, 240])
                            current: String(Prefs.sleepMains)
                            onPicked: function (v) { Prefs.sleepMains = parseInt(v); Modes.idleChanged() }
                        }
                    }
                }
            }
            Connections {
                target: Modes
                function onRefused(why) { root.told(why, true) }
            }

            // SYSTEM ───────────────────────────────────────────
            Section {
                key: "SYSTEM"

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

            // ACCOUNT ──────────────────────────────────────────
            Section {
                key: "ACCOUNT"
                onShownChanged: { Account.clear(); pwNow.clear(); pwNew.clear(); pwAgain.clear(); if (shown) Fingers.look(); else Fingers.stop() }

                SettingGroup {
                    title: "You"
                    SettingRow {
                        label: Account.name
                        hint: Account.name === Account.user ? "Signs in with this name"
                                                            : "Signs in as " + Account.user
                        separator: false
                        Text {
                            text: Account.hasPassword === "no" ? "No password" : ""
                            color: Theme.textBody
                            font.family: Theme.face
                            font.pixelSize: Theme.sizeXs
                        }
                    }
                }

                SettingGroup {
                    title: "Password"
                    SettingRow {
                        label: Account.hasPassword === "no" ? "Set a password" : "Change the password"
                        hint: "Asked for when you sign in, when the screen is locked and by sudo."
                              + (Updates.live ? " On the live system it lasts until the machine is turned off."
                                              : " An encrypted disk has its own, which stays as it is.")
                        stacked: true
                        separator: false

                        Column {
                            id: pwForm
                            width: parent ? parent.width : 300
                            spacing: 8
                            function send() { Account.change(pwNow.text, pwNew.text, pwAgain.text) }
                            // Nobody should find them here later.
                            onVisibleChanged: if (!visible) { pwNow.clear(); pwNew.clear(); pwAgain.clear() }
                            Connections {
                                target: Account
                                function onChanged() {
                                    if (!Account.saved) return
                                    pwNow.clear(); pwNew.clear(); pwAgain.clear()
                                }
                            }

                            HudField {
                                id: pwNow
                                visible: Account.hasPassword !== "no"
                                width: Math.min(360, parent.width)
                                label: "Current"
                                password: true
                                onAccepted: pwNew.focusInput()
                                onEdited: function (t) { if (t) Account.clear() }
                            }
                            HudField {
                                id: pwNew
                                width: Math.min(360, parent.width)
                                label: "New"
                                password: true
                                onAccepted: pwAgain.focusInput()
                                onEdited: function (t) { if (t) Account.clear() }
                            }
                            HudField {
                                id: pwAgain
                                width: Math.min(360, parent.width)
                                label: "Again"
                                password: true
                                onAccepted: pwForm.send()
                                onEdited: function (t) { if (t) Account.clear() }
                            }
                            Row {
                                spacing: 12
                                HudButton {
                                    id: pwSend
                                    text: Account.hasPassword === "no" ? "Set" : "Change"
                                    busy: Account.busy
                                    enabled: pwNew.text !== "" && pwAgain.text !== ""
                                    onClicked: pwForm.send()
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: Account.error || (Account.saved ? "Changed." : "")
                                    color: Theme.accent
                                    font.family: Theme.face
                                    font.pixelSize: Theme.sizeXs
                                }
                            }
                        }
                    }
                }

                SettingGroup {
                    title: "Fingerprint"
                    visible: Fingers.present
                    Repeater {
                        model: Fingers.known
                        delegate: SettingRow {
                            id: finger
                            required property var modelData
                            label: modelData.t
                            hint: "It opens the locked screen"
                            HudButton { text: "Forget"; variant: "outline"; enabled: Fingers.learning === ""; onClicked: Fingers.forget(finger.modelData.v) }
                        }
                    }
                    SettingRow {
                        label: Fingers.learning === "" ? (Fingers.known.length ? "Add another" : "Add a finger") : Fingers.say || "Waiting for your password"
                        hint: Account.hasPassword === "no" ? "An account without a password opens by itself. Set one first."
                            : Fingers.error ? Fingers.error
                            : Fingers.learning !== "" && Fingers.say === "" ? "So that nobody else teaches it theirs"
                            : Fingers.learning !== "" ? Fingers.known.length ? "Another finger, or the same one a bit to the side" : "The one you would touch it with"
                            : "The reader keeps what it learns on this computer. After it was turned off, it is the password that opens it."
                        separator: Fingers.known.length > 0
                        stacked: true
                        Row {
                            spacing: 10
                            HudDropdown {
                                id: whichFinger
                                property string chosen: ""
                                visible: Fingers.learning === ""
                                width: visible ? 190 : 0
                                options: Fingers.others
                                current: Fingers.others.some(function (f) { return f.v === whichFinger.chosen }) ? chosen : Fingers.others.length ? Fingers.others[0].v : ""
                                onPicked: function (v) { chosen = v }
                            }
                            HudButton { visible: Fingers.learning === ""; text: "Add"; enabled: Account.hasPassword !== "no" && Fingers.others.length > 0; onClicked: Fingers.learn(whichFinger.current) }
                            // One square for every time it has to be touched.
                            Row {
                                visible: Fingers.ready && Fingers.steps > 0
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 3
                                Repeater {
                                    model: Fingers.steps
                                    delegate: Rectangle {
                                        required property int index
                                        width: Fingers.steps > 24 ? 6 : 9; height: 9
                                        color: index < Fingers.step ? Theme.accent : "transparent"
                                        border { width: 1; color: index < Fingers.step ? Theme.accent : Theme.tint(0.3) }
                                    }
                                }
                            }
                            HudButton { visible: Fingers.learning !== ""; text: "Cancel"; variant: "outline"; onClicked: Fingers.stop() }
                        }
                    }
                    SettingRow {
                        visible: Fingers.known.length > 0
                        label: "Open the locked screen"
                        hint: "With a finger or with the password, whichever comes first"
                        HudToggle { on: Fingers.locks; onToggled: Fingers.locks = !Fingers.locks }
                    }
                    SettingRow {
                        visible: Fingers.known.length > 0
                        label: "In a terminal, with sudo"
                        hint: "It waits ten seconds for the finger and then asks for the password"
                        separator: false
                        HudToggle { on: Fingers.sudo; onToggled: Fingers.setSudo(!Fingers.sudo) }
                    }
                }
            }

            // DEFAULT APPS ─────────────────────────────────────
            Section {
                key: "DEFAULT APPS"

                SettingGroup {
                    title: "What opens"
                    Repeater {
                        model: Defaults.kinds
                        delegate: SettingRow {
                            id: opens
                            required property var modelData
                            required property int index
                            label: modelData.title
                            hint: modelData.note + (modelData.apps.length ? "" : ". Nothing here opens these yet")
                            separator: index < Defaults.kinds.length - 1
                            HudDropdown {
                                visible: opens.modelData.apps.length > 0
                                width: visible ? implicitWidth : 0
                                placeholder: "Not chosen"
                                options: opens.modelData.apps.map(function (a) { return { v: a.id, t: a.name } })
                                current: opens.modelData.now
                                onPicked: function (v) { Defaults.choose(opens.modelData.kind, v) }
                            }
                            HudButton { visible: !opens.modelData.apps.length; text: "Store"; onClicked: Host.app("store", []) }
                        }
                    }
                }
            }

            // PRINTERS ─────────────────────────────────────────
            Section {
                key: "PRINTERS"

                SettingGroup {
                    title: "Printing"
                    Notice {
                        visible: Updates.live && Printing.state !== "on"
                        text: "This is the live system: it works, and has to be turned on again after each start."
                    }
                    SettingRow {
                        label: Printing.busy ? "Turning it on" : Printing.state === "on" ? "On" : Printing.state === "failed" ? "That did not work" : "Off"
                        hint: Printing.busy ? (Printing.step || "One moment")
                            : Printing.state === "on" ? "Printers on this network and on a cable are found by themselves"
                            : Printing.state === "failed" ? Printing.error
                            : "Up to 120 MB from Debian. While it is on, this machine asks the network which printers there are"
                        separator: Printing.busy
                        HudToggle {
                            visible: !Printing.busy && Printing.state !== "failed"
                            on: Printing.state === "on"
                            onToggled: Printing.turn(Printing.state !== "on")
                        }
                        HudButton { visible: !Printing.busy && Printing.state === "failed"; text: "Try again"; onClicked: Printing.turn(true) }
                    }
                    Item {
                        visible: Printing.busy
                        width: parent.width; height: 26
                        Rectangle {
                            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
                            height: 4; radius: 2; color: Theme.rule
                            Rectangle { height: parent.height; radius: 2; color: Theme.accent; width: parent.width * Printing.percent / 100
                                        Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durMed) } } }
                        }
                    }
                }
                SettingGroup {
                    title: "Printers"
                    visible: Printing.state === "on" && !Printing.busy
                    Repeater {
                        model: Printing.list
                        delegate: SettingRow {
                            id: paperRow
                            required property var modelData
                            label: modelData.title
                            hint: modelData.first ? "Used unless another is chosen" : modelData.here ? "Set up here" : "On this network"
                            Row {
                                spacing: 8
                                HudButton { text: "Test page"; onClicked: Printing.testPage(paperRow.modelData.name) }
                                HudButton { visible: !paperRow.modelData.first; text: "Use this one"; onClicked: Printing.prefer(paperRow.modelData.name) }
                            }
                        }
                    }
                    SettingRow {
                        label: Printing.looking ? "Looking" : Printing.list.length ? "Another one" : "None answers"
                        hint: Printing.list.length ? "One that is not in the list can be added by its address"
                                                   : "Is it switched on, and on the same network or plugged in?"
                        separator: false
                        Row {
                            spacing: 8
                            HudButton { text: "Look again"; enabled: !Printing.looking; onClicked: Printing.look() }
                            HudButton { text: "Add by hand…"; onClicked: Printing.setUp() }
                        }
                    }
                }
            }

            // UPDATES ──────────────────────────────────────────
            Section {
                key: "UPDATES"

                SettingGroup {
                    title: "System"

                    Notice {
                        visible: Updates.live
                        text: "This is the live system: updates are looked for, and installed once "
                              + "Symbiote is on a disk. Here they would go to memory and be gone at "
                              + "the next start."
                    }
                    Notice {
                        visible: Updates.restart && Updates.state !== "installing"
                        alert: true
                        text: "Restart to finish. What was updated is in use only after that."
                    }

                    SettingRow {
                        label: {
                            switch (Updates.state) {
                            case "checking":   return "Looking for updates"
                            case "installing": return "Installing updates"
                            case "failed":     return "That did not work"
                            case "done":       return Updates.desktop ? "Symbiote OS " + Updates.desktop + " is installed"
                                                    : Updates.installed === 1 ? "1 update was installed"
                                                    : Updates.installed + " updates were installed"
                            case "ready":      return Updates.count === 0 ? "Everything is up to date"
                                                    : Updates.count === 1 ? "1 update" : Updates.count + " updates"
                            }
                            return "Not looked for yet"
                        }
                        hint: {
                            if (Updates.state === "failed") return Updates.error
                            if (Updates.busy) return Updates.step || "One moment"
                            if (Updates.state === "ready" && Updates.count > 0)
                                return [Updates.security ? Updates.security + " for security" : "",
                                        Updates.size ? Updates.size + " to download" : ""]
                                       .filter(function (s) { return s }).join("   ·   ")
                            if (Updates.checked)
                                return "Looked for at " + Qt.formatDateTime(new Date(Updates.checked * 1000),
                                                        Prefs.clock24 ? "HH:mm, d MMM" : "h:mm ap, d MMM")
                            return "Nothing is asked of the network until you do"
                        }
                        separator: Updates.busy || upList.visible

                        Row {
                            spacing: 8
                            HudButton {
                                text: "Restart"
                                hold: true
                                visible: Updates.restart && !Updates.busy
                                onClicked: Leaving.begin("restart")
                            }
                            HudButton {
                                text: Updates.state === "failed" ? "Try again" : "Look"
                                visible: !Updates.busy
                                onClicked: Updates.check()
                            }
                            HudButton {
                                text: "Install"
                                variant: "solid"
                                visible: !Updates.live && !Updates.busy && Updates.count > 0
                                         && Updates.state !== "done"
                                onClicked: Updates.install()
                            }
                        }
                    }

                    Item {
                        visible: Updates.busy
                        width: parent.width
                        height: 26
                        Rectangle {
                            id: upTrack
                            anchors { left: parent.left; right: upPart.left; rightMargin: 12
                                      verticalCenter: parent.verticalCenter }
                            height: 4; radius: 2
                            color: Theme.rule
                            Rectangle {
                                height: parent.height; radius: 2
                                color: Theme.accent
                                width: parent.width * Updates.percent / 100
                                Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durMed) } }
                            }
                        }
                        Text {
                            id: upPart
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            text: Updates.state === "installing" ? Updates.percent + "%" : ""
                            color: Theme.textMuted
                            font.family: Theme.face
                            font.pixelSize: Theme.size2xs
                        }
                    }

                    Column {
                        id: upList
                        visible: !Updates.busy && Updates.count > 0 && Updates.state !== "done"
                        width: parent.width
                        property bool all: false
                        Repeater {
                            // What matters first, and the rest when asked: there may be hundreds.
                            model: {
                                var l = Updates.list.filter(function (u) { return u.security })
                                    .concat(Updates.list.filter(function (u) { return !u.security }))
                                return upList.all ? l : l.slice(0, 8)
                            }
                            delegate: FactRow {
                                required property var modelData
                                width: upList.width
                                name: modelData.name
                                value: modelData.there + (modelData.security ? "   ·   security" : "")
                            }
                        }
                        HudButton {
                            visible: Updates.list.length > 8
                            variant: "ghost"
                            text: upList.all ? "Fewer" : "All " + Updates.list.length
                            onClicked: upList.all = !upList.all
                        }
                    }
                }

                SettingGroup {
                    title: "Symbiote OS"
                    SettingRow {
                        label: Updates.release ? "Symbiote OS " + Updates.release + " is out" : "Symbiote OS " + System.release
                        hint: Updates.release
                              ? (Updates.reachable ? "The desktop, its apps and its settings. Your files stay where they are."
                                 : "This one comes with a new image. Keep your files elsewhere before installing it.")
                              : "New versions are looked for together with the updates"
                        separator: false
                        Row {
                            spacing: 8
                            HudButton {
                                visible: Updates.release !== ""
                                text: Updates.reachable ? "What is new" : "Open the page"
                                onClicked: Qt.openUrlExternally("https://github.com/Ian-XG/symbiote-os/releases/latest")
                            }
                            HudButton {
                                visible: Updates.release !== "" && Updates.reachable && !Updates.busy
                                text: "Install"
                                variant: "solid"
                                onClicked: Updates.installDesktop()
                            }
                        }
                    }
                }

                SettingGroup {
                    id: fw
                    title: "Firmware"
                    readonly property string now: Firmware.busy && Firmware.state !== "installing" ? "checking" : Firmware.state
                    Notice {
                        visible: Firmware.news.some(function (n) { return n.locks }) && !Updates.live
                        text: "One of these changes how the computer starts. If there is a Windows here with BitLocker, have its recovery key at hand: it may ask for it once."
                    }
                    SettingRow {
                        label: fw.now === "checking" ? "Looking for firmware" : fw.now === "installing" ? "Putting it in"
                             : fw.now === "failed" ? "That did not work" : fw.now === "done" ? "It is in"
                             : fw.now === "restart" ? "Restart to finish" : fw.now === "shutdown" ? "Shut down to finish"
                             : fw.now === "ready" ? (Firmware.news.length ? (Firmware.news.length === 1 ? "1 part has newer firmware" : Firmware.news.length + " parts have newer firmware")
                                                     : Firmware.parts.length ? "Everything has the newest" : "No part of this computer gets it this way")
                             : "Of the computer and its parts"
                        hint: Firmware.busy ? (Firmware.step || "One moment") : fw.now === "failed" ? Firmware.error
                            : fw.now === "restart" ? "It is written before the system starts, and takes some minutes. Leave it on and plugged in"
                            : fw.now === "shutdown" ? "It is used once the computer was fully off"
                            : fw.now === "ready" && !Firmware.news.length && Firmware.parts.length ? Firmware.parts.map(function (p) { return p.name }).filter(function (n, i, l) { return l.indexOf(n) === i }).slice(0, 6).join(", ")
                            : "The computer's own program, and those of its drives, docks and mice, from fwupd.org and signed by their makers. The whole list comes: nobody is told what you have"
                        separator: Firmware.busy || newsOf.count > 0
                        Row {
                            spacing: 8
                            visible: !Firmware.busy
                            HudButton { visible: fw.now === "restart"; text: "Restart"; hold: true; onClicked: Leaving.begin("restart") }
                            HudButton { visible: fw.now === "shutdown"; text: "Shut down"; hold: true; onClicked: Leaving.begin("shutdown") }
                            HudButton { visible: fw.now !== "restart" && fw.now !== "shutdown"; text: fw.now === "failed" ? "Look again" : "Look"; onClicked: Firmware.check() }
                        }
                    }
                    Item {
                        visible: Firmware.state === "installing"
                        width: parent.width; height: 26
                        Rectangle {
                            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter }
                            height: 4; radius: 2; color: Theme.rule
                            Rectangle { height: parent.height; radius: 2; color: Theme.accent; width: parent.width * Firmware.percent / 100
                                        Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durMed) } } }
                        }
                    }
                    Repeater {
                        id: newsOf
                        model: Firmware.busy ? [] : Firmware.news
                        SettingRow {
                            id: fwRow
                            required property var modelData
                            required property int index
                            label: modelData.name
                            hint: [modelData.here + " → " + modelData.there, modelData.urgency === "critical" || modelData.urgency === "high" ? "Important" : "",
                                   modelData.restart ? "Needs a restart" : "", modelData.plug ? "Plugged in" : ""].filter(function (t) { return t }).join("   ·   ")
                                  + (modelData.notes || modelData.what ? "\n" + (modelData.notes || modelData.what).slice(0, 400) : "")
                            separator: index < newsOf.count - 1
                            HudButton {
                                visible: !Updates.live && fw.now !== "restart" && fw.now !== "shutdown"
                                text: "Put it in"
                                // What is written here is what the computer starts with.
                                hold: true
                                onClicked: Firmware.install(fwRow.modelData.id)
                            }
                        }
                    }
                }
            }

            // SECURITY ─────────────────────────────────────────
            Section {
                key: "SECURITY"

                SettingGroup {
                    title: "This boot"
                    note: Security.okCount + " of " + Security.rows.length + " ok"

                    /* States what is actually true of this boot rather than
                       assuming. Settings that quietly evaporate on reboot are
                       worse than settings that tell you they will. */
                    Notice {
                        visible: Medium.live
                        alert: !Medium.persistent
                        text: Medium.persistent
                            ? "Persistent storage is active. Settings, pinned icons, saved Wi-Fi "
                              + "networks and files written to your home directory survive a reboot."
                            : "No persistent storage. Everything changed this session — settings, "
                              + "pinned icons, joined networks, saved files — is lost on reboot."
                              + (Medium.canOffer ? "" : " A stick with more room than the image can keep it.")
                    }
                    HudButton {
                        visible: Medium.canOffer
                        text: "Keep it on this stick, " + Medium.freeHuman + " free…"
                        onClicked: Medium.openSetup()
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
                key: "ABOUT"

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
                            { k: "Persistence", v: !Medium.live ? "installed on this machine" : Medium.persistent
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
        property string key: ""
        property bool shown: root.section === key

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
