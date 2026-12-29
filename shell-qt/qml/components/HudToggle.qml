import QtQuick
import Symbiote

/* On or off: a square that crosses a square slot.
 *
 * Which side it is on is the state. The slot also fills with scan lines when it
 * is on and the square goes grey when it is off, so there is a second and a
 * third way to read it, and a word beside it for the fourth. */
Item {
    id: tog

    property bool on: false
    property bool enabled: true
    signal toggled()

    implicitWidth: bed.width + label.width + Theme.space3
    implicitHeight: 22
    width: implicitWidth
    height: implicitHeight

    activeFocusOnTab: enabled
    Keys.onSpacePressed: flip()
    Keys.onReturnPressed: flip()

    function flip() {
        if (!tog.enabled) return
        Fx.burst(bed, 12)
        tog.toggled()
    }

    HoverHandler { id: hover; enabled: tog.enabled; cursorShape: Qt.PointingHandCursor }
    TapHandler { id: tap; enabled: tog.enabled; onTapped: tog.flip() }

    Item {
        id: bed
        width: 33
        height: 15
        anchors.verticalCenter: parent.verticalCenter
        opacity: tog.enabled ? 1 : 0.35

        // Where Tab has got to.
        Rectangle {
            visible: tog.activeFocus
            anchors { fill: parent; margins: -3 }
            color: "transparent"
            border.width: 1; border.color: Theme.textMuted
        }
        Column {
            anchors { fill: parent; margins: 1 }
            spacing: 2
            topPadding: 1
            opacity: tog.on ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
            Repeater {
                model: 4
                Rectangle { width: bed.width - 2; height: 1; color: Theme.hairline }
            }
        }
        Rectangle {
            anchors.fill: parent
            color: "transparent"
            border.width: 1
            border.color: hover.hovered || tog.activeFocus ? Theme.accent : tog.on ? Theme.accent : Theme.hairline
        }
        Rectangle {
            readonly property int reach: tap.pressed && Prefs.motionMoves ? 14 : 9
            width: reach
            height: 9
            y: 3
            x: tog.on ? bed.width - width - 3 : 3
            color: Theme.accent
            opacity: tog.on ? 1 : 0.5
            Behavior on x { NumberAnimation { duration: Prefs.dur(240); easing.type: Easing.OutBack } }
            Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durInstant) } }
        }
    }

    Text {
        id: label
        anchors { left: bed.right; leftMargin: Theme.space3; verticalCenter: parent.verticalCenter }
        text: tog.on ? "On" : "Off"
        color: tog.on && tog.enabled ? Theme.textBody : Theme.textMuted
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
    }
}
