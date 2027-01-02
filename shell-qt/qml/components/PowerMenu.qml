import QtQuick
import Symbiote

/* Shutdown, restart, log out — each held down to act.
   These are one click away from losing whatever is open, and on a live image
   from losing everything, so none of them fire on a press. Holding rather than
   pressing twice: a second click in the same place is a reflex, and nobody
   holds a button for most of a second by accident. */
Item {
    id: root
    signal dismissed()

    /* Centred over a veil, not a sheet in the corner. These three actions end
       the session, and on a live image that means losing everything not
       written elsewhere — worth stopping the room for, rather than tucking
       into an edge like a tray menu. */
    Rectangle {
        anchors.fill: parent
        color: Theme.veil
        opacity: root.visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: root.dismissed()
    }

    Item {
        id: sheet
        width: 264
        height: col.height + 34
        anchors.centerIn: parent

        // Arrives with a small lift rather than blinking into place.
        transform: Scale {
            origin.x: sheet.width / 2; origin.y: sheet.height / 2
            xScale: root.visible ? 1 : 0.96
            yScale: root.visible ? 1 : 0.96
            Behavior on xScale { NumberAnimation { duration: Prefs.dur(Theme.durFast)
                                                   easing.type: Theme.easeOut } }
            Behavior on yScale { NumberAnimation { duration: Prefs.dur(Theme.durFast)
                                                   easing.type: Theme.easeOut } }
        }
        opacity: root.visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }

        MouseArea { anchors.fill: parent }

        Glass { moves: true; clarity: Math.min(0.5, Prefs.clarity); radius: 22 }

        Column {
            id: col
            anchors { left: parent.left; right: parent.right; top: parent.top
                      margins: 20 }
            spacing: 8

            Text {
                text: "Session"
                color: Theme.accent
                font.family: Theme.face
                font.pixelSize: Theme.sizeMd
            }
            Text {
                width: parent.width
                text: "Hold to log out, restart or shut down. What is not saved is asked about first."
                wrapMode: Text.Wrap
                color: Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
                bottomPadding: 8
            }

            // The system refuses to go down meanwhile; without this the buttons
            // would do nothing and not say why.
            Text {
                visible: Updates.state === "installing"
                width: parent.width
                wrapMode: Text.Wrap
                text: "Updates are being installed (" + Updates.percent
                      + "%). Restarting and shutting down wait until that is done."
                color: Theme.accent
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
                bottomPadding: 8
            }

            /* Lock is a plain press. It is the one entry here that costs
               nothing to get wrong, and making it slow would train people out
               of using it. */
            HudButton {
                fill: true
                text: "Lock screen"
                onClicked: { root.dismissed(); PowerActions.lockScreen() }
            }
            /* Nor does this, on a disk. A live system runs from a stick that may
               be gone when it wakes, so there it is not offered. */
            HudButton {
                visible: !Updates.live
                fill: true
                text: "Sleep"
                onClicked: { root.dismissed(); PowerActions.sleep() }
            }
            HudButton {
                fill: true; hold: true
                text: "Log out"
                onClicked: { root.dismissed(); Leaving.begin("out") }
            }
            HudButton {
                fill: true; hold: true
                text: "Restart"
                enabled: Updates.state !== "installing"
                onClicked: { root.dismissed(); Leaving.begin("restart") }
            }
            HudButton {
                fill: true; hold: true
                text: "Shut down"
                enabled: Updates.state !== "installing"
                onClicked: { root.dismissed(); Leaving.begin("off") }
            }
            HudButton {
                fill: true
                variant: "ghost"
                text: "Cancel"
                onClicked: root.dismissed()
            }
        }
    }
}
