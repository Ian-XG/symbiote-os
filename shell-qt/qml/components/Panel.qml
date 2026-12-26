import QtQuick
import Symbiote

/* The pane every readout sits in: a sheet of glass, a title and a quiet note
   opposite it. */
Item {
    id: root

    property string title: ""
    property string code: ""
    /** Something in here wants looking at. A mark appears beside the title. */
    property bool active: false
    /** Stretch the body to the panel's height instead of hugging its content. */
    property bool stretch: false
    default property alias content: body.data

    // childrenRect, not implicitHeight: a plain Item's implicitHeight is always
    // 0 regardless of what it contains, so every panel collapsed to its header.
    // A stretched panel is given its height by the parent, so asking the body
    // how tall it wants to be would close the loop: body height <- panel
    // height <- body childrenRect.
    implicitHeight: header.height + (stretch ? 0 : body.childrenRect.height)
        + Theme.space5 * 2 + (title || code ? Theme.space4 : 0)

    Glass {}

    Item {
        id: header
        visible: root.title !== "" || root.code !== ""
        height: visible ? label.implicitHeight : 0
        anchors {
            top: parent.top; topMargin: Theme.space5
            left: parent.left; leftMargin: Theme.space5
            right: parent.right; rightMargin: Theme.space5
        }

        Rectangle {
            id: mark
            visible: root.active
            width: 5; height: 5
            color: Theme.accent
            anchors.verticalCenter: label.verticalCenter
        }
        Text {
            id: label
            text: root.title
            color: Theme.accent
            font.family: Theme.face
            font.pixelSize: Theme.sizeSm
            anchors { left: parent.left; leftMargin: root.active ? 11 : 0 }
        }
        Text {
            text: root.code
            color: Theme.textMuted
            font.family: Theme.face
            font.pixelSize: Theme.size2xs
            anchors.right: parent.right
            anchors.baseline: label.baseline
        }
    }

    Item {
        id: body
        anchors {
            top: header.visible ? header.bottom : parent.top
            topMargin: header.visible ? Theme.space4 : Theme.space5
            left: parent.left; leftMargin: Theme.space5
            right: parent.right; rightMargin: Theme.space5
            bottom: root.stretch ? parent.bottom : undefined
            bottomMargin: Theme.space5
        }
        height: root.stretch ? undefined : childrenRect.height
        clip: true
    }
}
