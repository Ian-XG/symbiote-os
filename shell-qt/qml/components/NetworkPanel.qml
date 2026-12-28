import QtQuick
import Symbiote

/* Wi-Fi, the way it is on a phone.
 *
 * Opening it is looking for networks; there is nothing to press for that. One
 * press joins a network that is open or known. Any other asks for its password
 * right there in its row, and if the password is wrong it says so there too,
 * with the field still open. What is in use is at the top, with its details
 * one press away. */
Item {
    id: root

    /** The row that is open, by name: to type in, or to see its options. */
    property string opened: ""
    property bool details: false
    /** What the list and all above it would take, for a sheet to be as tall. */
    readonly property real wanted: list.y + list.contentHeight

    readonly property var current: Network.current
    readonly property bool online: current.ssid !== undefined
    readonly property var byName: {
        var out = {}
        for (var i = 0; i < Network.networks.length; i++) out[Network.networks[i].ssid] = Network.networks[i]
        return out
    }

    // While it can be seen, somebody is looking.
    property bool looking: false
    onVisibleChanged: look(visible)
    Component.onCompleted: look(visible)
    Component.onDestruction: look(false)
    function look(on) {
        if (on === looking) return
        looking = on
        Network.watch(on)
        if (!on) { opened = ""; details = false; Network.clearError() }
    }

    // A refused password opens the row it belongs to.
    Connections {
        target: Network
        function onChanged() {
            if (Network.badPassword && root.looking && root.byName[Network.errorSsid])
                root.opened = Network.errorSsid
            else if (root.opened !== "" && root.opened === root.current.ssid)
                root.opened = ""
        }
    }

    KeyedModel { id: rows }
    readonly property var wantedRows: {
        var known = [], other = []
        for (var i = 0; i < Network.networks.length; i++) {
            var n = Network.networks[i]
            if (n.connected) continue
            ;(n.saved ? known : other).push({ key: "net " + n.ssid, kind: "net", ssid: n.ssid, label: "" })
        }
        var out = []
        if (known.length)
            out = out.concat([{ key: "known", kind: "head", ssid: "", label: "Known networks" }], known)
        if (Network.enabled)
            out = out.concat([{ key: "other", kind: "head", ssid: "",
                                label: known.length || root.online ? "Other networks" : "Networks" }], other,
                             [{ key: "hidden", kind: "hidden", ssid: "", label: "" }])
        return out
    }
    onWantedRowsChanged: rows.sync(wantedRows)

    function press(n) {
        if (n.joining) { Network.disconnect(); return }
        if (n.security === "enterprise" && !n.saved) { toggle(n.ssid); return }
        if (n.saved || !n.secure) {
            opened = ""
            Network.connectTo(n.ssid, "")
        } else toggle(n.ssid)
    }
    function toggle(ssid) {
        Network.clearError()
        opened = opened === ssid ? "" : ssid
    }

    component Words: Text {
        color: Theme.textMuted
        textFormat: Text.PlainText
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
        wrapMode: Text.WordWrap
    }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: Theme.rule }

    Column {
        id: top
        width: parent.width

        // ── on and off ─────────────────────────────────────────
        Item {
            width: parent.width
            height: 40
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Wi-Fi"
                color: Theme.textBody
                font.family: Theme.face
                font.pixelSize: Theme.sizeMd
                font.weight: Font.Normal
            }
            HudToggle {
                visible: Network.available
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                on: Network.enabled
                enabled: !Network.blocked
                onToggled: Network.setEnabled(!Network.enabled)
            }
        }
        Line {}

        // ── the cable ──────────────────────────────────────────
        Item {
            visible: Network.wired.name !== undefined
            width: parent.width
            height: visible ? 44 : 0
            GlyphIcon {
                id: plug
                width: Theme.navIcon; height: width
                anchors.verticalCenter: parent.verticalCenter
                glyph: "wired"
                stroke: Network.wired.connected ? Theme.accent : Theme.textMuted
            }
            Column {
                anchors { left: plug.right; leftMargin: 12; verticalCenter: parent.verticalCenter }
                spacing: 2
                Text {
                    text: "Cable"
                    color: Theme.textBody
                    font.family: Theme.face
                    font.pixelSize: Theme.sizeSm
                }
                Words {
                    font.pixelSize: Theme.size2xs
                    text: !Network.wired.connected ? "Getting an address…"
                        : ["Connected", Network.wired.address].filter(function (t) { return t }).join(" · ")
                }
            }
            Line { anchors.bottom: parent.bottom }
        }

        // ── the network in use ─────────────────────────────────
        Item {
            visible: root.online
            width: parent.width
            height: visible ? 48 : 0
            HoverHandler { id: useHover; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.details = !root.details }
            Rectangle {
                anchors { fill: parent; topMargin: 3; bottomMargin: 3; leftMargin: -8; rightMargin: -8 }
                radius: 10
                color: useHover.hovered ? Theme.tint(0.05) : "transparent"
            }
            SignalIcon {
                id: useSignal
                anchors.verticalCenter: parent.verticalCenter
                bars: root.current.bars || 0
                stroke: Theme.accent
            }
            Column {
                anchors { left: useSignal.right; leftMargin: 12; right: more.left; rightMargin: 8
                          verticalCenter: parent.verticalCenter }
                spacing: 2
                Text {
                    width: parent.width
                    text: root.current.ssid || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.accent
                    font.family: Theme.face
                    font.pixelSize: Theme.sizeSm
                    font.weight: Font.Medium
                }
                Words {
                    width: parent.width
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    font.pixelSize: Theme.size2xs
                    text: Network.portal ? "Connected, but it wants you to sign in"
                        : ["Connected", root.current.band, root.current.label]
                          .filter(function (t) { return t }).join(" · ")
                }
            }
            HudButton {
                id: more
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                variant: "ghost"
                text: Network.portal ? "Sign in" : root.details ? "Less" : "Details"
                onClicked: Network.portal ? Qt.openUrlExternally("http://neverssl.com/")
                                          : root.details = !root.details
            }
        }
        Item {
            width: parent.width
            height: root.online && root.details ? facts.height + 14 : 0
            visible: height > 0
            clip: true
            Behavior on height { NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut } }
            Column {
                id: facts
                x: 34
                width: parent.width - 34
                FactRow { name: "Address"; value: root.current.address
                                                 ? root.current.address + "/" + root.current.prefix : "" }
                FactRow { name: "Router"; value: root.current.gateway || "" }
                FactRow { name: "DNS"; value: root.current.dns || "" }
                FactRow { name: "IPv6"; value: root.current.address6 || "" }
                FactRow { name: "Speed"; value: root.current.speed ? root.current.speed + " Mbit/s" : "" }
                FactRow { name: "Adapter"; value: [Network.device, root.current.mac]
                                                  .filter(function (t) { return t }).join(" · ") }
                Item {
                    width: parent.width
                    height: 34
                    Words { anchors.verticalCenter: parent.verticalCenter; text: "Join by itself" }
                    HudToggle {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        on: root.current.autoJoin === true
                        onToggled: Network.setAutoJoin(root.current.ssid, !on)
                    }
                }
                Item {
                    width: parent.width
                    height: 34
                    Words { anchors.verticalCenter: parent.verticalCenter; text: "Private address, for this network alone" }
                    HudToggle {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        on: root.current.ownAddress === true
                        onToggled: Network.setOwnAddress(root.current.ssid, !on)
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: Theme.space3
                    HudButton { text: "Forget"; danger: true
                                onClicked: Network.forget(root.current.ssid) }
                    HudButton { text: "Disconnect"; onClicked: Network.disconnect() }
                }
            }
        }
        Line { visible: root.online }

        // ── one being joined that is not in the list, being hidden ─
        Item {
            visible: Network.joining !== "" && !root.byName[Network.joining]
            width: parent.width
            height: visible ? 48 : 0
            SignalIcon { id: unseen; anchors.verticalCenter: parent.verticalCenter; searching: true }
            Column {
                anchors { left: unseen.right; leftMargin: 12; right: stop.left; rightMargin: 8
                          verticalCenter: parent.verticalCenter }
                spacing: 2
                Text {
                    width: parent.width
                    text: Network.joining
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.textBody
                    font.family: Theme.face
                    font.pixelSize: Theme.sizeSm
                }
                Words { font.pixelSize: Theme.size2xs; text: Network.stage }
            }
            HudButton {
                id: stop
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                variant: "ghost"
                text: "Cancel"
                onClicked: Network.disconnect()
            }
        }

        // ── what went wrong, when there is no row to say it in ─
        Item {
            readonly property bool here: Network.lastError !== "" && !root.byName[Network.errorSsid]
            width: parent.width
            height: here ? wrong.height + 20 : 0
            visible: here
            Text {
                id: wrong
                y: 10
                width: parent.width
                text: Network.lastError
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: Theme.accent
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
                font.weight: Font.Medium
            }
        }

        Words {
            visible: text !== ""
            width: parent.width
            topPadding: 14; bottomPadding: 14
            text: !Network.available ? "This machine has no Wi-Fi adapter, or its driver did not load. "
                                       + "A cable or a phone plugged in by USB still works."
                : Network.blocked ? "Wi-Fi is off by a switch or a key on this machine."
                : !Network.enabled ? "Turn it on to see the networks around you." : ""
        }
    }

    ListView {
        id: list
        // Wider than the panel's text, so that a lit row is not cut at its edge.
        x: -8
        y: top.height
        width: parent.width + 16
        height: Math.max(0, root.height - y)
        clip: true
        model: rows
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height

        /** Brings into sight what Tab has got to. */
        function reveal(item) {
            var at = item.mapToItem(contentItem, 0, 0).y
            if (at < contentY) contentY = Math.max(originY, at - 8)
            else if (at + item.height > contentY + height) contentY = at + item.height - height + 8
        }

        displaced: Transition {
            NumberAnimation { properties: "y"; duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut }
        }
        add: Transition {
            NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Prefs.dur(Theme.durFast) }
        }

        delegate: Item {
            id: slot
            required property int index
            required property string kind
            required property string ssid
            required property string label
            width: list.width
            height: body.height
            Loader {
                id: body
                x: 8
                width: parent.width - 16
                sourceComponent: slot.kind === "head" ? heading : slot.kind === "net" ? network : unlisted
            }

            Component {
                id: heading
                Item {
                    height: 32
                    Words {
                        anchors { left: parent.left; bottom: parent.bottom; bottomMargin: 5 }
                        text: slot.label
                        font.pixelSize: Theme.size2xs
                    }
                    // It is always looking; this is only when it is at it.
                    Row {
                        id: dots
                        visible: Network.scanning && slot.index === rows.lastHead()
                        anchors { right: parent.right; rightMargin: 4; bottom: parent.bottom; bottomMargin: 9 }
                        spacing: 3
                        property int at: 0
                        Timer { running: dots.visible && Prefs.motionOn; interval: 260; repeat: true
                                onTriggered: dots.at = (dots.at + 1) % 3 }
                        Repeater {
                            model: 3
                            Rectangle { required property int index
                                        width: 3; height: 3
                                        color: Theme.tint(index === dots.at ? 0.8 : 0.2) }
                        }
                    }
                }
            }
            Component { id: network; NetworkRow { ssid: slot.ssid } }
            Component { id: unlisted; HiddenRow {} }
        }

        footer: Item {
            width: list.width
            height: Network.available && Network.enabled ? notes.height + 22 : 0
            visible: height > 0
            Column {
                id: notes
                x: 8; y: 14
                width: parent.width - 16
                spacing: 8
                // What a phone does that no list can show.
                Words {
                    width: parent.width
                    font.pixelSize: Theme.size2xs
                    text: "Your phone's hotspot is not here? Keep its hotspot screen open while you look. "
                        + "On an iPhone, turn on Maximize Compatibility there too."
                }
                Words {
                    visible: !Network.profilesPersist()
                    width: parent.width
                    font.pixelSize: Theme.size2xs
                    text: "Networks joined here are remembered until you restart: this is a live "
                        + "system without storage of its own."
                }
            }
        }
    }

    // ── a network ──────────────────────────────────────────────
    component NetworkRow: Column {
        id: row
        property string ssid: ""
        readonly property var net: root.byName[ssid] || ({})
        readonly property bool joining: net.joining === true
        readonly property bool open: root.opened === ssid && !joining
        readonly property bool failed: Network.lastError !== "" && Network.errorSsid === ssid
        readonly property bool asks: net.secure === true && (net.saved !== true || (failed && Network.badPassword)
                                                             || retype)
        property bool retype: false
        onOpenChanged: if (!open) retype = false

        Item {
            width: parent.width
            height: 38
            activeFocusOnTab: true
            onActiveFocusChanged: if (activeFocus) list.reveal(this)
            Keys.onReturnPressed: root.press(row.net)
            Keys.onSpacePressed: root.press(row.net)
            Keys.onRightPressed: if (!row.open) root.toggle(row.ssid)
            Keys.onLeftPressed: if (row.open) root.toggle(row.ssid)
            Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
            Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: if (!info.hovered) root.press(row.net) }
            TapHandler { acceptedButtons: Qt.RightButton; onTapped: root.toggle(row.ssid) }
            Rectangle {
                anchors { fill: parent; topMargin: 1; bottomMargin: 1; leftMargin: -8; rightMargin: -8 }
                radius: 10
                color: row.open ? Theme.tint(0.04) : over.hovered ? Theme.tint(0.06) : "transparent"
                border.width: parent.activeFocus ? 1 : 0
                border.color: Theme.accent
                Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
            }
            SignalIcon {
                id: heard
                anchors.verticalCenter: parent.verticalCenter
                bars: row.net.bars || 0
                searching: row.joining
            }
            Column {
                anchors { left: heard.right; leftMargin: 12; right: marks.left; rightMargin: 8
                          verticalCenter: parent.verticalCenter }
                spacing: 1
                Text {
                    width: parent.width
                    text: row.ssid
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: Theme.textBody
                    font.family: Theme.face
                    font.pixelSize: Theme.sizeSm
                }
                Words {
                    visible: text !== ""
                    width: parent.width
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    font.pixelSize: Theme.size2xs
                    text: row.joining ? Network.stage
                        : row.failed && !row.open ? Network.lastError
                        : row.net.justOn === true && !row.net.connected ? "Just turned on"
                        : row.net.security === "wep" || (row.net.security === "open" && row.net.saved !== true
                                                         && over.hovered) ? row.net.label : ""
                }
            }
            Row {
                id: marks
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 8
                Words {
                    visible: row.joining && over.hovered
                    anchors.verticalCenter: parent.verticalCenter
                    text: "Cancel"
                }
                GlyphIcon {
                    visible: row.net.secure === true
                    width: 11; height: 11
                    anchors.verticalCenter: parent.verticalCenter
                    glyph: "lock"
                    stroke: Theme.textMuted
                }
                Item {
                    id: info
                    readonly property bool hovered: infoHover.hovered
                    width: 22; height: 22
                    HoverHandler { id: infoHover }
                    TapHandler { onTapped: root.toggle(row.ssid) }
                    Rectangle { anchors.fill: parent; radius: 7
                                color: info.hovered ? Theme.tint(0.1) : "transparent" }
                    Row {
                        anchors.centerIn: parent
                        spacing: 2
                        Repeater { model: 3; Rectangle { width: 2; height: 2; color: Theme.textMuted } }
                    }
                }
            }
        }

        // What opens under it.
        Item {
            width: parent.width
            height: row.open ? under.item ? under.item.height + 12 : 0 : 0
            visible: height > 0
            clip: true
            Behavior on height { NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut } }
            Loader {
                id: under
                x: 34
                width: parent.width - 34
                active: row.open
                sourceComponent: row.asks ? password : options
            }
        }
        Component {
            id: password
            SignIn {
                security: row.net.security || "psk"
                wrong: row.failed ? Network.lastError : ""
                onJoin: function (user, secret, check) {
                    if (security === "enterprise") Network.connectAs(row.ssid, user, secret, check)
                    else Network.connectTo(row.ssid, secret)
                }
            }
        }
        Component {
            id: options
            Column {
                topPadding: 2
                spacing: 6
                FactRow { name: "Security"; value: row.net.label || "" }
                FactRow { name: "Signal"; value: row.net.strength !== undefined
                                                 ? row.net.strength + "% · " + row.net.band : "" }
                Item {
                    visible: row.net.saved === true
                    width: parent.width
                    height: 28
                    Words { anchors.verticalCenter: parent.verticalCenter; text: "Join by itself" }
                    HudToggle {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        on: row.net.autoJoin === true
                        onToggled: Network.setAutoJoin(row.ssid, !on)
                    }
                }
                Item {
                    visible: row.net.saved === true
                    width: parent.width
                    height: 28
                    Words { anchors.verticalCenter: parent.verticalCenter; text: "Private address, for this network alone" }
                    HudToggle {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        on: row.net.ownAddress === true
                        onToggled: Network.setOwnAddress(row.ssid, !on)
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: Theme.space3
                    HudButton { visible: row.net.saved === true; text: "Forget"; danger: true
                                onClicked: { root.opened = ""; Network.forget(row.ssid) } }
                    HudButton { visible: row.net.saved === true && row.net.secure === true; text: "New password"
                                onClicked: row.retype = true }
                    HudButton { text: "Join"; onClicked: { root.opened = ""; Network.connectTo(row.ssid, "") } }
                }
            }
        }
    }

    // ── signing in ─────────────────────────────────────────────
    component SignIn: Column {
        id: form
        property string security: "psk"
        property string wrong: ""
        readonly property bool named: security === "enterprise"
        signal join(string user, string secret, bool check)
        spacing: 8
        topPadding: 2

        readonly property string problem: Network.passwordProblem(security, secret.text)
        readonly property bool ready: problem === "" && (!named || user.text !== "")
        function send() { if (ready) join(user.text, secret.text, check.on) }
        Component.onCompleted: named ? user.focusInput() : secret.focusInput()

        HudField {
            id: user
            visible: form.named
            width: parent.width
            placeholder: "User name"
            onAccepted: secret.focusInput()
            onEscaped: root.opened = ""
        }
        HudField {
            id: secret
            width: parent.width
            placeholder: "Password"
            password: !show.on
            onAccepted: form.send()
            onEscaped: root.opened = ""
            // Beginning to put it right is the end of the complaint.
            onEdited: if (Network.lastError !== "" && text !== "") Network.clearError()
        }
        Item {
            visible: form.named
            width: parent.width
            height: 26
            Words { anchors.verticalCenter: parent.verticalCenter
                    text: "Check the server's certificate" }
            HudToggle { id: check; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        onToggled: on = !on }
        }
        Words {
            visible: form.named && !check.on
            width: parent.width
            font.pixelSize: Theme.size2xs
            text: "Without it, somebody nearby could pose as this network and be given your password."
        }
        Item {
            width: parent.width
            height: Theme.ctrlHeight
            Text {
                anchors { left: parent.left; right: buttons.left; rightMargin: 8
                          verticalCenter: parent.verticalCenter }
                text: form.wrong !== "" ? form.wrong : secret.text !== "" ? form.problem : ""
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: form.wrong !== "" ? Theme.accent : Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.size2xs
                font.weight: form.wrong !== "" ? Font.Medium : Font.Normal
            }
            Row {
                id: buttons
                anchors.right: parent.right
                spacing: Theme.space3
                HudButton { id: show; property bool on: false
                            variant: "ghost"; text: on ? "Hide" : "Show"; onClicked: on = !on }
                HudButton { text: "Join"; enabled: form.ready; onClicked: form.send() }
            }
        }
    }

    // ── one that does not show itself ──────────────────────────
    component HiddenRow: Column {
        id: hidden
        readonly property bool open: root.opened === " hidden"
        property string kind: "psk"
        Item {
            width: parent.width
            height: 38
            activeFocusOnTab: true
            onActiveFocusChanged: if (activeFocus) list.reveal(this)
            Keys.onReturnPressed: root.toggle(" hidden")
            Keys.onSpacePressed: root.toggle(" hidden")
            HoverHandler { id: hiddenOver; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.toggle(" hidden") }
            Rectangle {
                anchors { fill: parent; topMargin: 1; bottomMargin: 1; leftMargin: -8; rightMargin: -8 }
                radius: 10
                color: hidden.open ? Theme.tint(0.04) : hiddenOver.hovered ? Theme.tint(0.06) : "transparent"
                border.width: parent.activeFocus ? 1 : 0
                border.color: Theme.accent
            }
            Words { x: 34; anchors.verticalCenter: parent.verticalCenter
                    font.pixelSize: Theme.sizeSm; text: "Other…" }
        }
        Item {
            width: parent.width
            height: hidden.open ? fields.height + 12 : 0
            visible: height > 0
            clip: true
            Behavior on height { NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut } }
            Column {
                id: fields
                x: 34
                width: parent.width - 34
                spacing: 8
                HudField { id: called; width: parent.width; placeholder: "Name of the network"
                           onEscaped: root.opened = "" }
                HudSegmented {
                    options: [{ v: "psk", t: "WPA2" }, { v: "sae", t: "WPA3" },
                              { v: "open", t: "Open" }]
                    current: hidden.kind
                    onPicked: function (key) { hidden.kind = key }
                }
                HudField { id: word; visible: hidden.kind !== "open"; width: parent.width
                           placeholder: "Password"; password: true
                           onAccepted: join.clicked(); onEscaped: root.opened = "" }
                Item {
                    width: parent.width
                    height: Theme.ctrlHeight
                    HudButton {
                        id: join
                        anchors.right: parent.right
                        text: "Join"
                        enabled: called.text !== "" && Network.passwordProblem(hidden.kind, word.text) === ""
                        onClicked: if (enabled) {
                            Network.connectHidden(called.text, hidden.kind, hidden.kind === "open" ? "" : word.text)
                            root.opened = ""
                        }
                    }
                }
            }
        }
    }
}
