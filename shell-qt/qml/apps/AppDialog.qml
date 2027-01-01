import QtQuick
import Symbiote

/* A question over an app's window.
 *
 * ask({ title, text, field, value, stem, rows, buttons, then })
 *   field    what the empty box says; leave out for no box
 *   secret   true when the box is for a password
 *   value    what is in the box, of which the first `stem` letters are selected
 *   rows     [{ t, v }] to read
 *   picks    words to choose one of: the answer is which, as "0", "1"…
 *   buttons  [{ t, a, solid, hold }], the last one being what Enter does
 *   then     function (a, text): called with "" when it was closed without an
 *            answer. Words it returns are why not, and it stays open. */
FocusScope {
    id: root
    visible: false
    property var q: ({})
    property string why: ""
    property alias rows: facts.model

    function ask(question) {
        q = question
        why = ""
        box.text = q.value || ""
        facts.model = q.rows || []
        visible = true
        forceActiveFocus()
        if (q.field !== undefined) {
            box.focusInput()
            box.selectRange(0, q.stem === undefined ? box.text.length : q.stem)
        } else {
            keys.forceActiveFocus()
        }
    }
    function answer(a) {
        if (!visible) return
        var was = q
        var no = was.then ? was.then(a, box.text) : ""
        if (a !== "" && typeof no === "string" && no !== "") { why = no; return }
        // The answer may have asked something else.
        if (q === was) visible = false
    }
    function enter() {
        var b = q.buttons || []
        if (!b.length) answer("")
        else if (!b[b.length - 1].hold) answer(b[b.length - 1].a)
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.veil
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true
                    onWheel: function (e) { e.accepted = true }
                    onClicked: root.answer("") }
    }
    Item {
        id: keys
        Keys.onReturnPressed: root.enter()
        Keys.onEnterPressed: root.enter()
        Keys.onEscapePressed: root.answer("")
    }

    Item {
        id: sheet
        width: Math.min(root.width - 32, 400)
        height: col.implicitHeight + 40
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round((parent.height - height) * 0.42)
        scale: root.visible || !Prefs.motionMoves ? 1 : 0.96
        Behavior on scale { NumberAnimation { duration: Prefs.dur(180); easing.type: Theme.easeOut } }
        Glass { radius: 20; clarity: 0.3 }
        MouseArea { anchors.fill: parent }

        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 12

            Text {
                width: parent.width
                text: root.q.title || ""
                textFormat: Text.PlainText
                color: Theme.accent
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                font.family: Theme.face; font.pixelSize: Theme.sizeLg
            }
            Text {
                visible: text !== ""
                width: parent.width
                text: root.q.text || ""
                textFormat: Text.PlainText
                color: Theme.textMuted
                wrapMode: Text.Wrap
                maximumLineCount: 9
                elide: Text.ElideRight
                lineHeight: 1.2
                font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
            }
            Column {
                width: parent.width
                visible: facts.count > 0
                Repeater {
                    id: facts
                    Item {
                        id: fact
                        required property var modelData
                        width: parent.width
                        height: Math.max(24, v.implicitHeight + 8)
                        Text {
                            y: 5
                            text: fact.modelData.t
                            color: Theme.textMuted
                            font.family: Theme.face; font.pixelSize: Theme.sizeXs
                        }
                        // Selectable: half of what is looked up here is to be pasted.
                        TextEdit {
                            id: v
                            x: 84; y: 4
                            width: parent.width - x
                            text: fact.modelData.v
                            textFormat: TextEdit.PlainText
                            readOnly: true
                            selectByMouse: true
                            wrapMode: TextEdit.WrapAnywhere
                            color: Theme.accent
                            selectionColor: Theme.accent
                            selectedTextColor: Theme.paper
                            font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Normal
                        }
                        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.rule }
                    }
                }
            }
            Flickable {
                visible: (root.q.picks || []).length > 0
                width: parent.width
                height: Math.min(list.height, 220)
                contentHeight: list.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: list
                    width: parent.width
                    Repeater {
                        model: root.q.picks || []
                        Rectangle {
                            id: pick
                            required property string modelData
                            required property int index
                            width: parent.width; height: 32; radius: 10
                            activeFocusOnTab: true
                            color: over.hovered || activeFocus ? Theme.tint(0.1) : "transparent"
                            Text { x: 12; width: parent.width - 24; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; textFormat: Text.PlainText
                                   text: pick.modelData; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: root.answer(String(pick.index)) }
                            Keys.onReturnPressed: root.answer(String(index))
                            Keys.onEnterPressed: root.answer(String(index))
                        }
                    }
                }
            }
            HudField {
                id: box
                visible: root.q.field !== undefined
                password: root.q.secret === true
                width: parent.width
                placeholder: root.q.field || ""
                onEdited: root.why = ""
                onAccepted: root.enter()
                onEscaped: root.answer("")
            }
            Text {
                visible: root.why !== ""
                width: parent.width
                text: root.why
                textFormat: Text.PlainText
                color: Theme.accent
                wrapMode: Text.Wrap
                font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Medium
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                HudButton {
                    text: (root.q.buttons || []).length ? "Cancel" : "Close"
                    variant: "ghost"
                    onClicked: root.answer("")
                }
                Repeater {
                    model: root.q.buttons || []
                    HudButton {
                        required property var modelData
                        text: modelData.t
                        variant: modelData.solid ? "solid" : "outline"
                        hold: modelData.hold === true
                        onClicked: root.answer(modelData.a)
                    }
                }
            }
        }
    }
}
