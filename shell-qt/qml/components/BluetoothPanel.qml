import QtQuick
import Symbiote

/* Bluetooth, the way it is on a phone.
 *
 * Opening it is searching, and closing it stops the search. One press on a
 * device uses it, and whatever has to happen for that, happens. The questions
 * a device may have come up on their own: see BluetoothQuestion.qml. */
Item {
    id: root

    property string opened: ""
    /** What the list and all above it would take, for a sheet to be as tall. */
    readonly property real wanted: list.y + list.contentHeight

    readonly property var byPath: {
        var out = {}
        for (var i = 0; i < Bluetooth.devices.length; i++) out[Bluetooth.devices[i].path] = Bluetooth.devices[i]
        return out
    }

    property bool looking: false
    onVisibleChanged: look(visible)
    Component.onCompleted: look(visible)
    Component.onDestruction: look(false)
    function look(on) {
        if (on === looking) return
        looking = on
        Bluetooth.watch(on)
        if (!on) { opened = ""; Bluetooth.clearError() }
    }

    KeyedModel { id: rows }
    readonly property var wantedRows: {
        var mine = [], near = []
        for (var i = 0; i < Bluetooth.devices.length; i++) {
            var d = Bluetooth.devices[i]
            ;(d.paired ? mine : near).push({ key: "dev " + d.path, kind: "device", path: d.path, label: "" })
        }
        if (!Bluetooth.powered) return []
        var out = []
        if (mine.length)
            out = out.concat([{ key: "mine", kind: "head", path: "", label: "My devices" }], mine)
        out = out.concat([{ key: "near", kind: "head", path: "", label: "Nearby" }], near)
        if (!near.length)
            out.push({ key: "none", kind: "note", path: "",
                       label: "Put the device in pairing mode and it will show up here." })
        return out
    }
    onWantedRowsChanged: rows.sync(wantedRows)

    function press(d) {
        Bluetooth.clearError()
        if (d.doing !== "") Bluetooth.disconnectDevice(d.path)
        else if (d.connected) opened = opened === d.path ? "" : d.path
        else Bluetooth.connectDevice(d.path)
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

        Item {
            width: parent.width
            height: 40
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: "Bluetooth"
                color: Theme.textBody
                font.family: Theme.face
                font.pixelSize: Theme.sizeMd
                font.weight: Font.Normal
            }
            HudToggle {
                visible: Bluetooth.present
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                on: Bluetooth.powered
                enabled: !Bluetooth.blocked
                onToggled: Bluetooth.setPowered(!Bluetooth.powered)
            }
        }
        Line {}

        // Off unless asked for: this machine does not announce itself.
        Item {
            visible: Bluetooth.powered
            width: parent.width
            height: visible ? 46 : 0
            Column {
                anchors { left: parent.left; right: seen.left; rightMargin: 10
                          verticalCenter: parent.verticalCenter }
                spacing: 2
                Text {
                    text: "Visible to others"
                    color: Theme.textBody
                    font.family: Theme.face
                    font.pixelSize: Theme.sizeSm
                }
                Words {
                    width: parent.width
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                    font.pixelSize: Theme.size2xs
                    text: Bluetooth.visible ? "As “" + Bluetooth.adapterName + "”, for three minutes"
                                            : "To pair from the phone's side"
                }
            }
            HudToggle {
                id: seen
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                on: Bluetooth.visible
                onToggled: Bluetooth.setVisible(!Bluetooth.visible)
            }
        }
        Line { visible: Bluetooth.powered }

        Item {
            readonly property bool here: Bluetooth.lastError !== "" && !root.byPath[Bluetooth.errorPath]
            visible: here
            width: parent.width
            height: here ? wrong.height + 20 : 0
            Words { id: wrong; y: 10; width: parent.width; text: Bluetooth.lastError
                    color: Theme.accent; font.weight: Font.Medium }
        }

        /* Naming the likeliest cause: some radios need
           firmware that Debian may not carry. */
        Words {
            visible: text !== ""
            width: parent.width
            topPadding: 14; bottomPadding: 14
            text: !Bluetooth.present ? "This machine has no Bluetooth adapter, or its firmware did not load. "
                                       + "Macs need a Broadcom file that Debian may not include; "
                                       + "a USB dongle works without it."
                : Bluetooth.blocked ? "Bluetooth is off by a switch or a key on this machine."
                : !Bluetooth.powered ? "Turn it on to use headphones, keyboards and the like." : ""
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

        /** Brings into sight what Tab has got to. */
        function reveal(item) {
            var at = item.mapToItem(contentItem, 0, 0).y
            if (at < contentY) contentY = Math.max(originY, at - 8)
            else if (at + item.height > contentY + height) contentY = at + item.height - height + 8
        }

        interactive: contentHeight > height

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
            required property string path
            required property string label
            width: list.width
            height: body.height
            Loader {
                id: body
                x: 8
                width: parent.width - 16
                sourceComponent: slot.kind === "head" ? heading : slot.kind === "note" ? note : device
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
                    Row {
                        id: dots
                        visible: Bluetooth.discovering && slot.index === rows.lastHead()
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
            Component { id: note; Words { text: slot.label; topPadding: 4; bottomPadding: 10 } }
            Component { id: device; DeviceRow { path: slot.path } }
        }
    }

    component DeviceRow: Column {
        id: row
        property string path: ""
        readonly property var dev: root.byPath[path] || ({ name: "", doing: "", kind: "", battery: -1 })
        readonly property bool open: root.opened === path
        readonly property bool failed: Bluetooth.lastError !== "" && Bluetooth.errorPath === path

        Item {
            width: parent.width
            height: Math.max(38, words.height + 12)
            activeFocusOnTab: true
            onActiveFocusChanged: if (activeFocus) list.reveal(this)
            Keys.onReturnPressed: root.press(row.dev)
            Keys.onSpacePressed: root.press(row.dev)
            Keys.onRightPressed: if (row.dev.paired) root.opened = row.path
            Keys.onLeftPressed: if (row.open) root.opened = ""
            Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus(Qt.TabFocusReason)
            Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus(Qt.BacktabFocusReason)
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: if (!info.hovered) root.press(row.dev) }
            TapHandler { acceptedButtons: Qt.RightButton
                         onTapped: if (row.dev.paired) root.opened = row.open ? "" : row.path }
            Rectangle {
                anchors { fill: parent; topMargin: 1; bottomMargin: 1; leftMargin: -8; rightMargin: -8 }
                radius: 10
                color: row.open ? Theme.tint(0.04) : over.hovered ? Theme.tint(0.06) : "transparent"
                border.width: parent.activeFocus ? 1 : 0
                border.color: Theme.accent
                Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
            }
            GlyphIcon {
                id: sort
                width: Theme.navIcon; height: width
                anchors.verticalCenter: parent.verticalCenter
                glyph: row.dev.glyph || "bluetooth"
                stroke: row.dev.connected ? Theme.accent : Theme.textBody
                // While it is being waited for.
                SequentialAnimation on opacity {
                    running: row.dev.doing !== "" && Prefs.motionOn
                    loops: Animation.Infinite
                    onStopped: sort.opacity = 1
                    NumberAnimation { to: 0.25; duration: 500 }
                    NumberAnimation { to: 1; duration: 500 }
                }
            }
            Column {
                id: words
                anchors { left: sort.right; leftMargin: 12; right: marks.left; rightMargin: 8
                          verticalCenter: parent.verticalCenter }
                spacing: 1
                Text {
                    width: parent.width
                    text: row.dev.name
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: row.dev.connected ? Theme.accent : Theme.textBody
                    font.family: Theme.face
                    font.pixelSize: Theme.sizeSm
                    font.weight: row.dev.connected ? Font.Medium : Theme.weight
                }
                Words {
                    visible: text !== ""
                    width: parent.width
                    maximumLineCount: 3
                    elide: Text.ElideRight
                    font.pixelSize: Theme.size2xs
                    color: row.failed ? Theme.accent : Theme.textMuted
                    text: row.dev.doing !== "" ? row.dev.doing
                        : row.failed ? Bluetooth.lastError
                        : row.dev.connected ? ["Connected", row.dev.battery >= 0 ? row.dev.battery + "%" : ""]
                                              .filter(function (t) { return t }).join(" · ") : ""
                }
            }
            Row {
                id: marks
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 8
                Words {
                    visible: over.hovered && !row.dev.connected
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.dev.doing === "" ? "Connect" : row.dev.doing === "Disconnecting…" ? "" : "Cancel"
                }
                Item {
                    id: info
                    readonly property bool hovered: visible && infoHover.hovered
                    visible: row.dev.paired === true
                    width: 22; height: 22
                    HoverHandler { id: infoHover }
                    TapHandler { onTapped: root.opened = row.open ? "" : row.path }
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

        Item {
            width: parent.width
            height: row.open ? options.height + 12 : 0
            visible: height > 0
            clip: true
            Behavior on height { NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut } }
            Column {
                id: options
                x: 34
                width: parent.width - 34
                topPadding: 2
                spacing: 6
                FactRow { name: "Kind"; value: row.dev.kind || "" }
                FactRow { name: "Address"; value: row.dev.address || "" }
                Row {
                    anchors.right: parent.right
                    spacing: Theme.space3
                    HudButton { text: "Forget"; danger: true
                                onClicked: { root.opened = ""; Bluetooth.forget(row.path) } }
                    HudButton {
                        text: row.dev.connected ? "Disconnect" : "Connect"
                        onClicked: {
                            root.opened = ""
                            if (row.dev.connected) Bluetooth.disconnectDevice(row.path)
                            else Bluetooth.connectDevice(row.path)
                        }
                    }
                }
            }
        }
    }
}
