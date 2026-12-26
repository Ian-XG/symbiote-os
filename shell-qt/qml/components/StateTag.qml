import QtQuick
import Symbiote

/* A reading and whether it wants looking at.
 *
 * With one ink there is no amber and no red, so the alarm is the oldest one in
 * print: the words are reversed out of a black bar. It reads the same to
 * someone who cannot tell colours apart. Critical blinks as well. */
Item {
    id: tag
    property string text: ""
    /** ok / attention / critical / idle */
    property string state_: "ok"
    readonly property bool loud: state_ === "attention" || state_ === "critical"

    implicitWidth: label.implicitWidth + (loud ? 12 : 0)
    implicitHeight: label.implicitHeight + 2
    width: implicitWidth
    height: implicitHeight

    Rectangle {
        anchors.fill: parent
        visible: tag.loud
        color: Theme.accent
        SequentialAnimation on opacity {
            running: tag.state_ === "critical" && Prefs.motionOn
            loops: Animation.Infinite
            NumberAnimation { to: 0.55; duration: 700 }
            NumberAnimation { to: 1.0;  duration: 700 }
        }
    }
    Text {
        id: label
        anchors.centerIn: parent
        text: tag.text
        color: tag.loud ? Theme.paper : tag.state_ === "idle" ? Theme.textMuted : Theme.textBody
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
    }
}
