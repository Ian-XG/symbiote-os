import QtQuick
import Symbiote

/* Minimise, maximise, restore, close. The one set for every place that has
 * them: the windows of our own programs, Settings, and the card of the taskbar.
 * The title bars of the rest are drawn to match by branding/window_buttons.py. */
Item {
    id: root
    property string kind: "close"
    property real side: 28
    readonly property alias hovered: hover.hovered
    signal clicked()

    width: side
    height: side

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    Rectangle {
        anchors.fill: parent
        radius: width / 2
        color: hover.hovered ? Theme.accent : "transparent"
        scale: press.pressed ? 0.88 : 1
        Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
        Behavior on scale { NumberAnimation { duration: Prefs.dur(Theme.durInstant) } }
    }
    GlyphIcon {
        x: Math.round((parent.width - 11) / 2)
        y: x
        width: 11; height: 11
        glyph: root.kind === "minimise" ? "minus" : root.kind === "maximise" ? "grow" : root.kind === "restore" ? "ungrow" : "close"
        stroke: hover.hovered ? Theme.paper : Theme.accent
    }
    // Takes the press for itself, so that what it sits on does not get it too.
    // A little taller than it looks: just missing it would raise the window.
    MouseArea {
        id: press
        anchors { fill: parent; topMargin: -3; bottomMargin: -3 }
        onClicked: root.clicked()
    }
}
