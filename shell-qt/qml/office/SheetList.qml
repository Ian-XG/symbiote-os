import QtQuick
import Symbiote

/* A short list that opens where something is typed: names of functions, or
   what may stand in a cell. The arrows move in it, a press takes one. */
Item {
    id: list
    property var rows: []            // { name, more, does }
    property int at: 0
    property int most: 8
    signal taken(int i)
    visible: rows.length > 0
    onRowsChanged: at = Math.min(at, Math.max(0, rows.length - 1))
    function shift(by) {
        at = (at + by + rows.length) % rows.length
        view.positionViewAtIndex(at, ListView.Contain)
    }
    readonly property bool wordy: rows.length > 0 && !!rows[0].does
    implicitWidth: wordy ? 400 : 200
    width: implicitWidth
    height: Math.min(rows.length, most) * 28 + 10
    Glass { radius: 12; clarity: 0.3 }
    ListView {
        id: view
        anchors { fill: parent; margins: 5 }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: list.rows
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool here: index === list.at
            width: view.width
            height: 28
            Rectangle { anchors.fill: parent; radius: 8; color: row.here ? Theme.accent : "transparent" }
            Text {
                id: word
                x: 10
                width: Math.min(implicitWidth, row.width - 20)
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.modelData.name
                color: row.here ? Theme.paper : Theme.accent
                font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Medium
            }
            Text {
                visible: list.wordy
                anchors { left: word.right; leftMargin: 10; right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.modelData.does || ""
                color: row.here ? Theme.paper : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
            HoverHandler { onHoveredChanged: if (hovered) list.at = row.index }
            TapHandler { onTapped: list.taken(row.index) }
        }
    }
}
