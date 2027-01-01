import QtQuick
import Symbiote

/* Who one is on another computer. What is typed goes to GVfs and nowhere else;
 * to be remembered it is put in the keyring. */
FocusScope {
    id: root
    property var it: ({})
    property string why: ""
    visible: false

    function ask(what) {
        it = what
        why = what.again ? "That is not it. Try again." : ""
        if (!what.again) { who.text = what.user === "guest" ? "" : what.user; keep.on = false }
        word.clear()
        if (!visible) Host.photograph(root.Window.window)
        visible = true
        if (it.needsUser && who.text === "") who.focusInput()
        else word.focusInput()
    }
    function shut() { visible = false; word.clear() }
    function no() { if (!visible) return; shut(); Elsewhere.cancel() }
    function go() {
        if (!visible) return
        var n = who.text.trim(), cut = n.indexOf("\\")
        if (it.needsUser && !n && word.text) { why = "And your name on it?"; return who.focusInput() }
        if ((n || !it.needsUser) && it.needsPassword && !word.text) { why = "And the password?"; return word.focusInput() }
        // HOME\me is how Windows writes both in one.
        var w = word.text
        shut()
        Elsewhere.answer(cut > 0 ? n.slice(cut + 1) : n, cut > 0 ? n.slice(0, cut) : it.domain || "", w, keep.on)
    }

    Keys.onEscapePressed: no()
    Rectangle { anchors.fill: parent; color: Theme.veil; MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: function (e) { e.accepted = true } onClicked: root.no() } }
    Item {
        width: Math.min(parent.width - 32, 380)
        height: body.height + 44
        anchors.centerIn: parent
        Glass { radius: 20; clarity: 0.3 }
        MouseArea { anchors.fill: parent }
        Column {
            id: body
            x: 22; y: 22
            width: parent.width - 44
            spacing: 14
            Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: "Who are you on " + (root.it.host || "it") + "?"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeLg }
            Text { width: parent.width; wrapMode: Text.Wrap; text: root.it.needsUser ? "The name and the password you have on that computer, not on this one. With both empty you go in as a guest." : "The password you have on that computer, not on this one."
                   color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            HudField { id: who; visible: !!root.it.needsUser; width: parent.width; label: "Name"; onEdited: root.why = ""; onAccepted: word.focusInput(); onEscaped: root.no() }
            HudField { id: word; width: parent.width; password: true; label: "Password"; onEdited: root.why = ""; onAccepted: root.go(); onEscaped: root.no() }
            Item {
                visible: !!root.it.canKeep
                width: parent.width; height: 28
                Text { anchors.verticalCenter: parent.verticalCenter; text: "Remember it"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                HudToggle { id: keep; anchors { right: parent.right; verticalCenter: parent.verticalCenter } onToggled: on = !on }
            }
            Text { visible: root.why !== ""; width: parent.width; wrapMode: Text.Wrap; text: root.why; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.DemiBold }
            Row {
                anchors.right: parent.right
                spacing: 8
                HudButton { text: "Cancel"; variant: "ghost"; onClicked: root.no() }
                HudButton { text: "Connect"; variant: "solid"; onClicked: root.go() }
            }
        }
    }
}
