import QtQuick
import Symbiote

/* How large a table: point at its last cell. */
Item {
    id: grid
    visible: false
    anchors.fill: parent
    z: 30
    property int r: 3
    property int c: 3
    property real atX: 0
    property real atY: 0
    signal picked(int rows, int cols)
    signal closed()
    function open(x, y) { atX = x; atY = y; r = 3; c = 3; visible = true; keys.forceActiveFocus() }
    function close() { visible = false; closed() }

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: grid.close() }
    Item {
        id: keys
        Keys.onEscapePressed: grid.close()
        Keys.onReturnPressed: { grid.visible = false; grid.picked(grid.r, grid.c) }
        Keys.onLeftPressed: grid.c = Math.max(1, grid.c - 1)
        Keys.onRightPressed: grid.c = Math.min(8, grid.c + 1)
        Keys.onUpPressed: grid.r = Math.max(1, grid.r - 1)
        Keys.onDownPressed: grid.r = Math.min(8, grid.r + 1)
    }
    Item {
        x: Math.max(10, Math.min(grid.width - width - 10, grid.atX - width / 2)); y: grid.atY
        width: 8 * 22 + 24; height: 8 * 22 + 48
        Glass { radius: 16; clarity: 0.2; fixed: true }
        Text {
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 11 }
            text: grid.r + (grid.r === 1 ? " row, " : " rows, ") + grid.c + (grid.c === 1 ? " column" : " columns")
            color: Theme.accent
            font.family: Theme.face; font.pixelSize: Theme.sizeXs
        }
        Repeater {
            model: 64
            Rectangle {
                required property int index
                readonly property int row: Math.floor(index / 8) + 1
                readonly property int col: index % 8 + 1
                x: 13 + (col - 1) * 22; y: 13 + (row - 1) * 22
                width: 18; height: 18; radius: 4
                color: row <= grid.r && col <= grid.c ? Theme.accent : "transparent"
                border.width: 1
                border.color: row <= grid.r && col <= grid.c ? Theme.accent : Theme.hairline
            }
        }
        MouseArea {
            x: 12; y: 12; width: 176; height: 176
            hoverEnabled: true
            onPositionChanged: function (m) {
                grid.c = Math.max(1, Math.min(8, Math.floor(m.x / 22) + 1))
                grid.r = Math.max(1, Math.min(8, Math.floor(m.y / 22) + 1))
            }
            onClicked: { grid.visible = false; grid.picked(grid.r, grid.c) }
        }
    }
}
