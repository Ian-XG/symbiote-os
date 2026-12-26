import QtQuick
import Symbiote

/* Plain-language status rows. Anything needing attention is reversed out.
   The model is a list of { label, value, state } where state is one of
   ok / attention / critical / idle. Nothing here is decorative: every row is a
   fact read from the system. */
Column {
    id: root
    property var rows: []
    width: parent ? parent.width : 300
    spacing: 0

    Repeater {
        model: root.rows

        Item {
            required property var modelData
            required property int index

            width: root.width
            height: 25

            Text {
                text: modelData.label
                color: Theme.textBody
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
                anchors.verticalCenter: parent.verticalCenter
                anchors.left: parent.left
            }

            StateTag {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: modelData.value
                state_: modelData.state
            }

            Rectangle {
                visible: index < root.rows.length - 1
                anchors.bottom: parent.bottom
                width: parent.width
                height: 1
                color: Theme.rule
            }
        }
    }
}
