import QtQuick
import QtQuick.Window
import Symbiote

/* A program wants something that only an administrator may do. It is a window
   and not part of the desktop, since what asked is in front of the desktop. */
Window {
    id: win
    title: "Symbiote Password"
    width: 356
    height: Math.ceil(body.implicitHeight) + 46
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    readonly property var ask: Authority.question
    readonly property bool open: ask.message !== undefined
    /** Kept so that the words stay while it goes. */
    property var kept: ({})
    visible: false
    onAskChanged: if (open) {
        var another = ask.bad !== kept.bad || ask.prompt !== kept.prompt || ask.message !== kept.message
        kept = ask
        if (another) word.text = ""
        // Only once its words are in, or it opens the size it had without them.
        if (!visible) { visible = true; raise(); requestActivate() }
        if (!ask.busy) Qt.callLater(word.focusInput)
        if (ask.bad && another) shake.restart()
    }
    onOpenChanged: if (!open) { visible = false; word.text = ""; kept = ({}) }
    onClosing: function (e) { e.accepted = false; Authority.cancel() }

    Item {
        id: card
        anchors.fill: parent
        SequentialAnimation {
            id: shake
            loops: 2
            NumberAnimation { target: card; property: "x"; to: 7; duration: Prefs.dur(45) }
            NumberAnimation { target: card; property: "x"; to: -7; duration: Prefs.dur(90) }
            NumberAnimation { target: card; property: "x"; to: 0; duration: Prefs.dur(45) }
        }
        Rectangle { anchors { fill: parent; margins: 8 } radius: 20; color: Theme.paper; border { width: 1; color: Theme.hairline } }
        MouseArea { anchors.fill: parent; onPressed: win.startSystemMove() }

        Column {
            id: body
            anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 28; rightMargin: 28; topMargin: 26 }
            spacing: 12
            GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 26; height: 26; glyph: "key"; stroke: Theme.accent }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                maximumLineCount: 5
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: win.kept.message || ""
                color: Theme.textBody
                font.family: Theme.face; font.pixelSize: Theme.sizeMd
            }
            Text {
                visible: text !== ""
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 4
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: win.kept.command || (win.kept.program ? "Asked by " + win.kept.program : "")
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
            HudField {
                id: word
                width: parent.width
                password: win.kept.hidden !== false
                enabled: !win.kept.busy
                placeholder: (win.kept.prompt || "Password") + " of " + (win.kept.who || "")
                maximumLength: 500
                onAccepted: function (t) { Authority.answer(t) }
                onEscaped: Authority.cancel()
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                textFormat: Text.PlainText
                text: win.kept.said || (win.kept.busy ? "Checking" : win.kept.bad ? "That is not it. " + (3 - win.kept.bad) + (win.kept.bad === 2 ? " try left" : " tries left") : " ")
                color: win.kept.bad && !win.kept.busy ? Theme.accent : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: Theme.space3
                HudButton { text: "Cancel"; onClicked: Authority.cancel() }
                HudButton { variant: "solid"; text: "Allow"; enabled: !win.kept.busy; onClicked: Authority.answer(word.text) }
            }
        }
    }
    Shortcut { sequences: ["Escape"]; onActivated: Authority.cancel() }
}
