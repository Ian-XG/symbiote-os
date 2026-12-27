import QtQuick
import QtQuick.Window
import Symbiote

/* What has been copied, the newest first. Pressing one pastes it where the
   keyboard was; typing looks for one. */
Item {
    id: root
    signal dismissed()
    signal chosen(int id)

    property string edge: "bottom"
    property real inset: 0
    property int over: 0
    function takeKeys() { find.focusInput() }
    readonly property var found: {
        var q = find.text.trim().toLowerCase()
        return Clipboard.entries.filter(function (e) { return !q || String(e.text).toLowerCase().indexOf(q) >= 0 })
    }
    onVisibleChanged: if (visible) { find.text = ""; over = 0; find.focusInput() }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: root.dismissed()
    }

    TraySheet {
        width: 360
        height: Math.min(520, root.height - root.inset - 40, 66 + (root.found.length ? list.contentHeight + 44 : 90))
        edge: root.edge
        inset: root.inset
        shown: root.visible

        HudField {
            id: find
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
            placeholder: "Search what was copied"
            onEdited: root.over = 0
            onEscaped: root.dismissed()
            onAccepted: if (root.found[root.over]) root.chosen(root.found[root.over].id)
            Keys.onPressed: function (e) {
                if (e.key === Qt.Key_Down) root.over = Math.min(root.found.length - 1, root.over + 1)
                else if (e.key === Qt.Key_Up) root.over = Math.max(0, root.over - 1)
                else return
                list.positionViewAtIndex(root.over, ListView.Contain)
                e.accepted = true
            }
        }
        Text {
            visible: !root.found.length
            anchors { horizontalCenter: parent.horizontalCenter; top: find.bottom; topMargin: 30 }
            text: Clipboard.entries.length ? "Nothing like that" : "Nothing has been copied yet"
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeSm
        }
        ListView {
            id: list
            anchors { left: parent.left; right: parent.right; top: find.bottom; bottom: foot.top; margins: 8; bottomMargin: 4 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.found
            spacing: 2
            delegate: Item {
                id: entry
                required property var modelData
                required property int index
                readonly property bool on: root.over === index
                width: list.width
                height: modelData.kind === "image" ? 92 : Math.min(60, body.implicitHeight + (more.visible ? 32 : 18))
                Rectangle { anchors.fill: parent; radius: 11; color: Theme.tint(entry.on ? 0.1 : 0) }
                Text {
                    id: body
                    visible: entry.modelData.kind !== "image"
                    anchors { left: parent.left; leftMargin: 12; right: acts.left; rightMargin: 6 }
                    y: 8
                    text: String(entry.modelData.text).trim()
                    textFormat: Text.PlainText
                    maximumLineCount: 2
                    wrapMode: Text.WrapAnywhere
                    elide: Text.ElideRight
                    color: Theme.accent
                    font.family: Theme.face; font.pixelSize: Theme.sizeSm
                }
                Image {
                    id: thumb
                    visible: entry.modelData.kind === "image"
                    x: 12; y: 8; height: 76; width: 200
                    horizontalAlignment: Image.AlignLeft
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                    sourceSize: Qt.size(400, 152)
                    source: visible ? "image://clip/" + entry.modelData.id : ""
                }
                Text {
                    id: more
                    visible: text !== ""
                    anchors { left: parent.left; leftMargin: entry.modelData.kind === "image" ? 24 + thumb.paintedWidth : 12; bottom: parent.bottom; bottomMargin: 7 }
                    text: entry.modelData.kind === "files" ? "Files" : entry.modelData.more
                    color: Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.size2xs
                }
                HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor; onHoveredChanged: if (hovered) root.over = entry.index }
                TapHandler { onTapped: { Fx.burst(entry, 14); root.chosen(entry.modelData.id) } }
                Row {
                    id: acts
                    anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    component Act: Item {
                        id: act
                        property string glyph: ""
                        property bool held: false
                        signal clicked()
                        width: 26; height: 26
                        opacity: held || entry.on ? 1 : 0
                        Rectangle { anchors.fill: parent; radius: 8; color: act.held ? Theme.accent : Theme.tint(overAct.hovered ? 0.12 : 0) }
                        GlyphIcon { anchors.centerIn: parent; width: 11; height: 11; glyph: act.glyph; stroke: act.held ? Theme.paper : Theme.accent }
                        HoverHandler { id: overAct; cursorShape: Qt.PointingHandCursor }
                        MouseArea { anchors.fill: parent; onClicked: act.clicked() }
                    }
                    Act { glyph: "lock"; held: entry.modelData.kept; onClicked: Clipboard.keep(entry.modelData.id, !entry.modelData.kept) }
                    Act { glyph: "close"; onClicked: Clipboard.remove(entry.modelData.id) }
                }
            }
        }
        Item {
            id: foot
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: root.found.length ? 38 : 0
            visible: height > 0
            Text {
                anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter }
                text: "Kept in memory only"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
            HudButton {
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                variant: "ghost"
                text: "Clear"
                onClicked: Clipboard.clear()
            }
        }
    }
}
