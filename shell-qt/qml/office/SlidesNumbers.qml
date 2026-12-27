import QtQuick
import Symbiote

/* The numbers behind a chart, to be written over. */
Item {
    id: root
    property var deck
    property var rows: []
    signal done()
    visible: false
    function begin() { rows = deck.chartRows(); visible = rows.length > 0 }
    Connections { target: root.deck; enabled: root.visible; function onChanged() { root.rows = root.deck.chartRows(); if (!root.rows.length) root.visible = false } }
    function put(r, c, t) { deck.setChartCell(r, c, t) }

    Glass { radius: 20; clarity: 0.25; fixed: true }
    MouseArea { anchors.fill: parent; onWheel: {} }
    Text { x: 20; y: 16; text: "Numbers"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeMd }
    Row {
        anchors { right: parent.right; rightMargin: 14; top: parent.top; topMargin: 11 }
        spacing: 6
        HudButton { text: "Row"; variant: "outline"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.deck.chart("addRow") }
        HudButton { text: "Column"; variant: "outline"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.deck.chart("addCol") }
        HudButton { text: "Done"; implicitHeight: Theme.ctrlHeightSm; onClicked: { root.forceActiveFocus(); root.visible = false; root.done() } }
    }
    Flickable {
        id: flick
        anchors { fill: parent; margins: 14; topMargin: 48 }
        clip: true
        contentWidth: grid.width; contentHeight: grid.height
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: grid
            Repeater {
                id: lines
                model: root.rows.length
                Row {
                    id: line
                    required property int index
                    Repeater {
                        model: root.rows.length ? root.rows[0].length : 0
                        Rectangle {
                            id: cell
                            required property int index
                            readonly property int r: line.index
                            property alias box: box
                            width: index ? 86 : 120; height: 27
                            color: box.activeFocus ? Theme.tint(0.08) : r === 0 || index === 0 ? Theme.sunk : "transparent"
                            border.width: 0.5; border.color: Theme.rule
                            TextInput {
                                id: box
                                anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                                verticalAlignment: Text.AlignVCenter
                                horizontalAlignment: cell.index && cell.r ? Text.AlignRight : Text.AlignLeft
                                clip: true
                                selectByMouse: true
                                enabled: cell.r > 0 || cell.index > 0
                                readonly property string is: (root.rows[cell.r] || [])[cell.index] || ""
                                text: is
                                onIsChanged: text = is
                                color: Theme.accent; selectionColor: Theme.accent; selectedTextColor: Theme.paper
                                font.family: Theme.face; font.pixelSize: Theme.sizeXs
                                onActiveFocusChanged: if (activeFocus) selectAll(); else root.put(cell.r, cell.index, text)
                                function go(dr, dc) {
                                    var l = lines.itemAt(cell.r + dr)
                                    if (l && l.children[cell.index + dc] && l.children[cell.index + dc].box) l.children[cell.index + dc].box.forceActiveFocus()
                                    else root.put(cell.r, cell.index, text)
                                }
                                Keys.onReturnPressed: go(1, 0)
                                Keys.onEnterPressed: go(1, 0)
                                Keys.onDownPressed: go(1, 0)
                                Keys.onUpPressed: go(-1, 0)
                                Keys.onTabPressed: go(0, 1)
                                Keys.onBacktabPressed: go(0, -1)
                                Keys.onEscapePressed: { text = is; root.visible = false; root.done() }
                            }
                            HoverHandler { id: over }
                            Text {      // take this row or column away
                                visible: over.hovered && ((cell.r === 0) !== (cell.index === 0))
                                anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                                text: "×"
                                color: Theme.textMuted
                                font.pixelSize: 14
                                TapHandler { onTapped: cell.r === 0 ? root.deck.chart("dropCol", cell.index - 1) : root.deck.chart("dropRow", cell.r - 1) }
                            }
                        }
                    }
                }
            }
        }
    }
}
