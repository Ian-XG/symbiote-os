import QtQuick
import Symbiote

/* Drop: files to and from whatever is nearby.
 *
 * Opening it does nothing yet. Switched on, this machine can be seen for ten
 * minutes: by the LocalSend app, which finds it by itself, and by any phone
 * through the code, which opens a page in its browser. Whoever sends has to be
 * let in from here. */
Item {
    id: root
    signal dismissed()

    property string edge: "bottom"
    property real inset: 0

    readonly property var s: Drop.state
    readonly property bool on: s.on === true
    readonly property var peers: s.peers || []
    readonly property var asks: s.asks || []
    readonly property var moves: s.moves || []
    readonly property var code: s.code || []
    readonly property int offered: s.offerCount || 0

    function size(n) {
        return n < 1e3 ? n + " B" : n < 1e6 ? Math.round(n / 1e3) + " KB"
             : n < 1e9 ? (n / 1e6).toFixed(1) + " MB" : (n / 1e9).toFixed(2) + " GB"
    }
    function files(n) { return n === 1 ? "1 file" : n + " files" }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: root.dismissed()
    }

    TraySheet {
        id: sheet
        width: 368
        height: Math.min(col.implicitHeight + 34, root.height - root.inset - 30)
        edge: root.edge
        inset: root.inset
        shown: root.visible

        DropArea {
            id: catcher
            anchors.fill: parent
            keys: ["text/uri-list"]
            onDropped: function (drop) {
                Drop.offerUrls(drop.urls)
                drop.accept(Qt.CopyAction)
            }
        }
        Rectangle {
            anchors { fill: parent; margins: 6 }
            visible: catcher.containsDrag
            radius: 14
            color: "transparent"
            border.width: 1
            border.color: Theme.accent
        }

        Flickable {
            anchors { fill: parent; margins: 17 }
            clip: true
            contentHeight: col.implicitHeight
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: col
                width: parent.width
                spacing: 14

                Item {
                    width: parent.width
                    height: 30
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Words { text: "Drop"; font.pixelSize: Theme.sizeXs }
                        Words {
                            quiet: true
                            text: !root.on ? "Files to and from nearby devices"
                                : "Visible as " + root.s.name + until
                            readonly property string until: root.s.until > 0
                                ? " until " + Qt.formatTime(new Date(root.s.until * 1000),
                                                            Prefs.clock24 ? "HH:mm" : "h:mm ap") : ""
                        }
                    }
                    HudToggle {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        on: root.on
                        onToggled: root.on ? Drop.hide() : Drop.show()
                    }
                }

                // ── somebody at the door ───────────────────────
                Repeater {
                    model: root.asks
                    Rectangle {
                        id: ask
                        required property var modelData
                        width: col.width
                        height: question.implicitHeight + 28
                        radius: Theme.radiusSm
                        color: Theme.sunk
                        border.width: 1
                        border.color: Theme.accent
                        Column {
                            id: question
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
                            spacing: 8
                            Words {
                                width: parent.width
                                font.pixelSize: Theme.sizeXs
                                text: ask.modelData.from + " wants to send "
                                    + root.files(ask.modelData.count) + ", " + root.size(ask.modelData.size)
                                wrapMode: Text.Wrap
                            }
                            Words {
                                width: parent.width
                                quiet: true
                                text: ask.modelData.text
                                    || ask.modelData.files.join("\n")
                                       + (ask.modelData.count > ask.modelData.files.length ? "\n…" : "")
                                wrapMode: Text.WrapAnywhere
                                maximumLineCount: 5
                                elide: Text.ElideRight
                            }
                            Row {
                                anchors.right: parent.right
                                spacing: 8
                                HudButton { text: "Decline"; variant: "ghost"
                                            onClicked: Drop.answer(ask.modelData.id, false) }
                                HudButton { text: "Accept"; variant: "solid"
                                            onClicked: Drop.answer(ask.modelData.id, true) }
                            }
                        }
                    }
                }

                // ── what is going to be sent ───────────────────
                Item {
                    visible: root.offered > 0
                    width: parent.width
                    height: 30
                    Words {
                        anchors { left: parent.left; right: clear.left; rightMargin: 8
                                  verticalCenter: parent.verticalCenter }
                        text: root.offered === 1 ? root.s.offer[0].name : root.files(root.offered)
                        font.pixelSize: Theme.sizeXs
                        elide: Text.ElideMiddle
                    }
                    HudButton {
                        id: clear
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        text: "Clear"
                        variant: "ghost"
                        onClicked: Drop.withdraw()
                    }
                }
                Words {
                    visible: root.on && root.offered === 0 && root.asks.length === 0
                    width: parent.width
                    quiet: true
                    wrapMode: Text.Wrap
                    text: "To send, drag files here, or right-click them in Files and pick "
                        + "Scripts, Send with Drop."
                }

                // ── who is there ───────────────────────────────
                Column {
                    visible: root.on
                    width: parent.width
                    Words {
                        visible: root.peers.length === 0
                        width: parent.width
                        quiet: true
                        wrapMode: Text.Wrap
                        text: "Looking for devices with LocalSend open…"
                    }
                    Repeater {
                        model: root.peers
                        Item {
                            id: peer
                            required property var modelData
                            width: col.width
                            height: 40
                            GlyphIcon {
                                anchors { left: parent.left; verticalCenter: parent.verticalCenter }
                                width: 22; height: 22
                                glyph: peer.modelData.kind === "mobile" ? "phone" : "display"
                                stroke: Theme.accent
                            }
                            Column {
                                anchors { left: parent.left; leftMargin: 34; right: give.left; rightMargin: 8
                                          verticalCenter: parent.verticalCenter }
                                Words { width: parent.width; text: peer.modelData.name; elide: Text.ElideRight
                                        font.pixelSize: Theme.sizeXs }
                                Words { width: parent.width; quiet: true; text: peer.modelData.model
                                        visible: text !== ""; elide: Text.ElideRight }
                            }
                            HudButton {
                                id: give
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                text: "Send"
                                enabled: root.offered > 0
                                onClicked: Drop.send(peer.modelData.id)
                            }
                        }
                    }
                }

                // ── on their way ───────────────────────────────
                Column {
                    visible: root.moves.length > 0
                    width: parent.width
                    spacing: 10
                    Rectangle { width: parent.width; height: 1; color: Theme.rule }
                    Repeater {
                        model: root.moves
                        Item {
                            id: move
                            required property var modelData
                            readonly property bool going: modelData.state === "moving" || modelData.state === "waiting"
                            readonly property bool here: modelData.way === "in" && modelData.state === "done"
                            width: col.width
                            height: 34
                            Column {
                                anchors { left: parent.left; right: act.left; rightMargin: 8
                                          verticalCenter: parent.verticalCenter }
                                spacing: 3
                                Words { width: parent.width; text: move.modelData.name; elide: Text.ElideMiddle }
                                Words {
                                    width: parent.width
                                    quiet: true
                                    elide: Text.ElideRight
                                    text: {
                                        var m = move.modelData
                                        var who = (m.way === "in" ? "From " : "To ") + m["with"]
                                        return m.state === "waiting" ? who + ", waiting for a yes"
                                             : m.state === "moving" ? who + ", " + Math.floor(100 * m.done / Math.max(1, m.total)) + "%"
                                             : m.state === "done" ? who
                                             : m.note || (m.state === "stopped" ? "Stopped" : "Failed")
                                    }
                                }
                                Rectangle {
                                    visible: move.modelData.state === "moving"
                                    width: parent.width; height: 2
                                    color: Theme.line
                                    Rectangle {
                                        height: 2
                                        width: parent.width * Math.min(1, move.modelData.done / Math.max(1, move.modelData.total))
                                        color: Theme.accent
                                    }
                                }
                            }
                            HudButton {
                                id: act
                                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                visible: move.going || move.here
                                width: visible ? implicitWidth : 0
                                variant: "ghost"
                                text: move.going ? "Stop" : "Open"
                                onClicked: {
                                    if (move.going) Drop.stop(move.modelData.id)
                                    else { Drop.openDownloads(); root.dismissed() }
                                }
                            }
                        }
                    }
                }

                // ── a phone with nothing installed ─────────────
                Row {
                    visible: root.on && root.code.length > 0
                    width: parent.width
                    spacing: 14
                    /* Black on white in both themes: half the readers in the
                       world cannot make out one printed the other way round. */
                    Rectangle {
                        width: 144; height: 144
                        radius: 10
                        color: "#ffffff"
                        border.width: 1
                        border.color: Theme.line
                        Canvas {
                            anchors { fill: parent; margins: 14 }
                            readonly property var code: root.code
                            onCodeChanged: requestPaint()
                            onPaint: {
                                var ctx = getContext("2d"), n = code.length
                                ctx.clearRect(0, 0, width, height)
                                if (!n) return
                                ctx.fillStyle = "#000000"
                                var cell = Math.floor(width * 2 / n) / 2, off = (width - cell * n) / 2
                                for (var y = 0; y < n; y++)
                                    for (var x = 0; x < n; x++)
                                        if (code[y][x] === "1")
                                            ctx.fillRect(off + x * cell, off + y * cell, cell, cell)
                            }
                        }
                    }
                    Column {
                        width: parent.width - 158
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Words { width: parent.width; font.pixelSize: Theme.sizeXs
                                text: "iPhone or Android"; wrapMode: Text.Wrap }
                        Words {
                            width: parent.width
                            quiet: true
                            wrapMode: Text.Wrap
                            text: "Same Wi-Fi, camera on the code. It opens a page that sends and "
                                + "receives. The page is not encrypted; LocalSend is."
                        }
                    }
                }
                Words {
                    visible: root.on && root.s.address === ""
                    width: parent.width
                    quiet: true
                    wrapMode: Text.Wrap
                    text: "Not on a network. Join the Wi-Fi the other device is on."
                }
            }
        }
    }

    component Words: Text {
        property bool quiet: false
        color: quiet ? Theme.textMuted : Theme.textBody
        // Names come from other machines, and none of them get to be markup.
        textFormat: Text.PlainText
        font.family: Theme.face
        font.pixelSize: Theme.size2xs
        lineHeight: quiet ? 1.25 : 1
    }
}
