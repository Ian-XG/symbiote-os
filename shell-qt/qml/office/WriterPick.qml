import QtQuick
import Symbiote

/* A word in the bar that opens a list. */
Item {
    id: pick
    property string text: ""
    property string tip: ""
    property real room: 90
    signal clicked()
    width: room + 24
    height: 30
    Rectangle { anchors.fill: parent; radius: 9; color: hover.hovered ? Theme.tint(0.09) : "transparent" }
    Text {
        anchors { left: parent.left; leftMargin: 9; verticalCenter: parent.verticalCenter }
        width: pick.room
        text: pick.text
        elide: Text.ElideRight
        color: Theme.accent
        font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Normal
    }
    GlyphIcon { anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
                width: 11; height: 11; glyph: "below"; stroke: Theme.textMuted }
    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: pick.clicked() }
}
