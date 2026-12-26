import QtQuick
import Symbiote

/* The tray's Bluetooth sheet: the panel that Settings has too, in a window as
   tall as what there is to show. */
Item {
    id: root
    signal dismissed()

    property string edge: "bottom"
    property real inset: 0

    // Click-away.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: root.dismissed()
    }

    TraySheet {
        width: 340
        height: Math.min(Math.max(130, panel.wanted + 28), 560, root.height - root.inset - 40)
        Behavior on height { NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut } }
        edge: root.edge
        inset: root.inset
        shown: root.visible

        BluetoothPanel {
            id: panel
            anchors { fill: parent; leftMargin: 20; rightMargin: 20; topMargin: 10; bottomMargin: 12 }
        }
    }
}
