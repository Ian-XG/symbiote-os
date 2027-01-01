import QtQuick
import Symbiote

/* Numbers that stay where they are while they change: every digit has the same
 * room, whatever its own width. */
Item {
    id: root
    property string text: ""
    property color color: Theme.accent
    property real size: 40
    property int weight: Font.Thin
    readonly property var letters: text.split("")
    implicitWidth: row.width
    implicitHeight: one.height
    width: implicitWidth
    height: implicitHeight
    baselineOffset: one.ascent

    FontMetrics { id: one; font.family: Theme.face; font.pixelSize: root.size; font.weight: root.weight }
    readonly property real cell: Math.ceil(one.advanceWidth("0"))
    Row {
        id: row
        Repeater {
            model: root.letters.length
            Text {
                required property int index
                readonly property string is: root.letters[index] || ""
                width: is >= "0" && is <= "9" ? root.cell : implicitWidth
                horizontalAlignment: Text.AlignHCenter
                text: is
                color: root.color
                font.family: Theme.face; font.pixelSize: root.size; font.weight: root.weight
            }
        }
    }
}
