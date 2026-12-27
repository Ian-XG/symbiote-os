import QtQuick
import Symbiote

/* Minimise, maximise, restore, close: the title bar's marks, for the places
 * outside a title bar that can do the same. Drawn on whole pixels. */
Item {
    id: root
    property string kind: "close"
    property color ink: Theme.textBody
    readonly property alias hovered: hover.hovered
    signal clicked()

    width: 24
    height: 24

    HoverHandler { id: hover; cursorShape: Qt.PointingHandCursor }
    // Takes the press for itself, so that what it sits on does not get it too.
    // A little taller than it looks: just missing it would raise the window.
    MouseArea { anchors { fill: parent; topMargin: -3; bottomMargin: -3 }
                onClicked: root.clicked() }

    Rectangle {
        anchors { fill: parent; margins: 2 }
        radius: 7
        color: hover.hovered ? Theme.tint(0.12) : "transparent"
    }
    Item {
        x: Math.round((parent.width - 8) / 2)
        y: x
        width: 8; height: 8
        Rectangle { visible: root.kind === "minimise"; y: 6; width: 8; height: 1; color: root.ink }
        Rectangle {
            visible: root.kind === "maximise"
            width: 8; height: 8; color: "transparent"
            border { width: 1; color: root.ink }
        }
        Rectangle {
            visible: root.kind === "restore"
            y: 2; width: 6; height: 6; color: "transparent"
            border { width: 1; color: root.ink }
        }
        Rectangle { visible: root.kind === "restore"; x: 2; width: 6; height: 1; color: root.ink }
        Rectangle { visible: root.kind === "restore"; x: 7; width: 1; height: 6; color: root.ink }
        Repeater {
            model: root.kind === "close" ? 16 : 0
            Rectangle {
                required property int index
                x: index % 8
                y: index < 8 ? x : 7 - x
                width: 1; height: 1
                color: root.ink
            }
        }
    }
}
