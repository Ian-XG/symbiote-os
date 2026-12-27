import QtQuick
import Symbiote

/* What a device asks before it is let in: whether a code is the same on both,
   whether it may connect at all, or a code to be typed on one or the other.
   It belongs to no panel, since the asking can start on the other side. */
Item {
    id: root

    readonly property var ask: Bluetooth.question
    /** The last one, so that the words stay while the card goes away. */
    property var kept: ({})
    onAskChanged: if (ask.kind !== undefined) {
        kept = ask
        code.text = ""
        if (typed) Qt.callLater(code.focusInput)
    }
    readonly property bool typed: kept.kind === "pin" || kept.kind === "passkey"
    readonly property bool shown: kept.kind === "show"

    // Nothing behind it is pressed by accident; a click there is not an answer.
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true }

    Item {
        width: 320
        height: body.height + 44
        anchors.centerIn: parent
        Glass { moves: true; clarity: Math.min(0.3, Prefs.clarity) }

        Column {
            id: body
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 22 }
            spacing: 12

            GlyphIcon { width: 22; height: 22; glyph: "bluetooth"; stroke: Theme.accent
                        anchors.horizontalCenter: parent.horizontalCenter }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                maximumLineCount: 3
                elide: Text.ElideRight
                text: root.kept.kind === "allow" ? "Allow “" + root.kept.name + "” to connect?"
                    : root.kept.kind === "compare" ? "Is this the code on “" + root.kept.name + "”?"
                    : root.shown ? "Type this on “" + root.kept.name + "”, then press Enter on it"
                    : "Type the code of “" + (root.kept.name || "") + "”"
                color: Theme.textBody
                font.family: Theme.face
                font.pixelSize: Theme.sizeSm
            }
            Text {
                visible: text !== ""
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.kept.code || ""
                textFormat: Text.PlainText
                color: Theme.accent
                font.family: Theme.face
                font.pixelSize: 30
                font.letterSpacing: 5
            }
            Text {
                visible: root.typed
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: root.kept.kind === "pin" ? "Often 0000 or 1234, or printed on its label."
                                               : "It is on the screen of the other device."
                color: Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
            }
            HudField {
                id: code
                visible: root.typed
                width: parent.width
                placeholder: "Code"
                numeric: root.kept.kind === "passkey"
                maximumLength: root.kept.kind === "passkey" ? 6 : 16
                onAccepted: if (text !== "") Bluetooth.answer(true, text)
                onEscaped: Bluetooth.answer(false)
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.space3
                topPadding: 4
                HudButton {
                    text: root.shown ? "Hide" : root.kept.kind === "compare" ? "No, cancel"
                        : root.kept.kind === "allow" ? "Refuse" : "Cancel"
                    onClicked: Bluetooth.answer(false)
                }
                HudButton {
                    visible: !root.shown
                    variant: "solid"
                    enabled: !root.typed || code.text !== ""
                    text: root.kept.kind === "compare" ? "Yes, pair"
                        : root.kept.kind === "allow" ? "Allow" : "Pair"
                    onClicked: Bluetooth.answer(true, root.typed ? code.text : "")
                }
            }
        }
    }
}
