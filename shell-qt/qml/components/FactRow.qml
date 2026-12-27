import QtQuick
import Symbiote

/** One line of what is known about something. Nothing known, no line. */
Item {
    id: root
    property string name: ""
    property string value: ""
    visible: value !== ""
    width: parent ? parent.width : 0
    height: visible ? 20 : 0
    Text {
        anchors.verticalCenter: parent.verticalCenter
        text: root.name
        color: Theme.textMuted
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
    }
    Text {
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        width: Math.min(implicitWidth, parent.width - 110)
        text: root.value
        textFormat: Text.PlainText
        elide: Text.ElideMiddle
        color: Theme.textBody
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
    }
}
