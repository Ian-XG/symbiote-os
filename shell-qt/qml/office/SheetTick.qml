import QtQuick
import Symbiote

/* A line of a list that is ticked or not. */
Item {
    id: tick
    property bool on: false
    property string text: ""
    property int count: 0
    signal tapped()
    anchors.fill: parent
    Rectangle { anchors.fill: parent; radius: 7; color: hover.hovered ? Theme.tint(0.07) : "transparent" }
    Rectangle {
        id: box
        x: 6
        anchors.verticalCenter: parent.verticalCenter
        width: 13; height: 13; radius: 4
        color: tick.on ? Theme.accent : "transparent"
        border.width: 1; border.color: tick.on ? Theme.accent : Theme.hairline
        Rectangle { anchors.centerIn: parent; width: 5; height: 5; radius: 2; color: Theme.paper; visible: tick.on }
    }
    Text {
        anchors { left: box.right; leftMargin: 9; right: number.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
        elide: Text.ElideRight
        textFormat: Text.PlainText
        text: tick.text
        color: Theme.accent
        font.family: Theme.face; font.pixelSize: Theme.sizeXs
    }
    Text {
        id: number
        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
        text: tick.count || ""
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.size2xs
    }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: tick.tapped() }
}
