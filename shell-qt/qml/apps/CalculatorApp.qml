import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Decimal, as on any calculator, and whole numbers as in a register. */
AppWindow {
    id: win
    width: bits ? 460 : 390
    height: 560
    minimumWidth: 390
    minimumHeight: 480

    property bool bits: Desk.recall("calculator/bits", false)
    property int wide: Desk.recall("calculator/width", 64)
    property bool degrees: Desk.recall("calculator/degrees", true)
    onBitsChanged: { Desk.remember("calculator/bits", bits); ans = "0" }
    onWideChanged: Desk.remember("calculator/width", wide)
    onDegreesChanged: Desk.remember("calculator/degrees", degrees)

    property string ans: "0"
    property var past: []
    readonly property var now: bits ? sums.bits(line.text, ans, wide) : sums.decimal(line.text, ans, degrees)

    Parts.Sums { id: sums }

    function type(t) {
        // After an answer a sign goes on from it, and a number begins again.
        if (line.fresh) {
            line.fresh = false
            line.text = /^[-+*\/×÷−%^!&|<>)]/.test(t) || t === " mod " || t === " xor " ? "ans" : ""
            line.cursorPosition = line.text.length
        }
        line.remove(line.selectionStart, line.selectionEnd)
        line.insert(line.cursorPosition, t)
        line.forceActiveFocus()
    }
    function equals() {
        if (!now.ok) { if (line.text) nope.restart(); return }
        var h = past.slice(-49)
        h.push({ q: line.text, a: now.text, exact: now.exact })
        past = h
        var exact = now.exact, text = now.text
        ans = exact
        line.text = text
        line.fresh = true
        history.positionViewAtEnd()
    }
    function press(k) {
        switch (k) {
        case "=": return equals()
        case "C": line.text = ""; line.fresh = false; return line.forceActiveFocus()
        case "⌫":
            line.fresh = false
            if (line.selectedText) line.remove(line.selectionStart, line.selectionEnd)
            else if (line.cursorPosition > 0) line.remove(line.cursorPosition - 1, line.cursorPosition)
            return line.forceActiveFocus()
        case "sin": case "cos": case "tan": case "ln": case "log": return type(k + "(")
        case "√": return type("√(")
        case "x²": return type("^2")
        case "xʸ": return type("^")
        case "π": return type("pi")
        case "XOR": return type(bits ? " ^ " : " xor ")
        case "AND": return type(" & ")
        case "OR": return type(" | ")
        case "NOT": return type("~")
        case "mod": return type(" % ")
        case "0x": return type("0x")
        }
        type(k)
    }

    ListView {
        id: history
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: line.top
                  margins: 16; topMargin: win.top; bottomMargin: 6 }
        clip: true
        verticalLayoutDirection: ListView.TopToBottom
        boundsBehavior: Flickable.StopAtBounds
        model: win.past
        topMargin: Math.max(0, height - contentHeight)
        delegate: Text {
            id: old
            required property var modelData
            width: history.width
            height: 21
            horizontalAlignment: Text.AlignRight
            elide: Text.ElideLeft
            textFormat: Text.PlainText
            text: modelData.q + " = " + modelData.a
            color: over.hovered ? Theme.accent : Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeSm
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: { line.text = old.modelData.q; line.fresh = false; line.forceActiveFocus() } }
        }
    }

    TextInput {
        id: line
        property bool fresh: false
        anchors { left: parent.left; right: parent.right; bottom: answer.top; leftMargin: 16; rightMargin: 16 }
        height: 44
        horizontalAlignment: TextInput.AlignRight
        verticalAlignment: TextInput.AlignVCenter
        focus: true
        clip: true
        maximumLength: 2000
        color: Theme.accent
        selectionColor: Theme.accent
        selectedTextColor: Theme.paper
        font.family: Theme.face
        font.weight: Theme.weightLarge
        font.pixelSize: text.length > 26 ? 18 : text.length > 16 ? 24 : 32
        Keys.onPressed: function (e) {
            if (e.key === Qt.Key_Escape) { win.press("C"); e.accepted = true }
            else if (e.text === "=" ) { win.equals(); e.accepted = true }
            else if (fresh && e.text && e.text.charCodeAt(0) > 32 && !(e.modifiers & Qt.ControlModifier)) {
                win.type(e.text); e.accepted = true
            } else if (e.key === Qt.Key_Backspace || e.key === Qt.Key_Left || e.key === Qt.Key_Delete) fresh = false
        }
        onAccepted: win.equals()
        transform: Translate { id: shake }
        SequentialAnimation {
            id: nope
            NumberAnimation { target: shake; property: "x"; to: 6; duration: Prefs.motionMoves ? 45 : 0 }
            NumberAnimation { target: shake; property: "x"; to: -6; duration: Prefs.motionMoves ? 70 : 0 }
            NumberAnimation { target: shake; property: "x"; to: 0; duration: Prefs.motionMoves ? 45 : 0 }
        }
    }
    Text {
        id: answer
        anchors { left: parent.left; right: parent.right; bottom: forms.top; leftMargin: 16; rightMargin: 16; bottomMargin: 10 }
        height: 18
        horizontalAlignment: Text.AlignRight
        elide: Text.ElideLeft
        textFormat: Text.PlainText
        text: line.fresh ? "" : win.now.ok ? (win.now.text === line.text ? "" : "= " + win.now.text)
              : win.now.unfinished ? "" : win.now.error
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.sizeMd
    }

    // The same number, every way it is written. Press one to copy it.
    Column {
        id: forms
        anchors { left: parent.left; right: parent.right; bottom: pad.top; leftMargin: 16; rightMargin: 16; bottomMargin: win.bits ? 10 : 0 }
        visible: win.bits
        height: visible ? implicitHeight : 0
        Repeater {
            model: win.bits ? [["Hex", "hex"], ["Dec", "text"], ["Signed", "signed"], ["Oct", "oct"], ["Bin", "bin"], ["IPv4", "ip"], ["Text", "chars"]] : []
            Item {
                id: form
                required property var modelData
                readonly property string v: win.now.ok ? win.now[modelData[1]] || "" : ""
                width: forms.width
                height: Math.max(21, value.implicitHeight + 6)
                Rectangle { anchors { fill: parent; leftMargin: -6; rightMargin: -6 } radius: 6; color: Theme.tint(on.hovered && form.v ? 0.07 : 0) }
                Text { text: form.modelData[0]; y: 4; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                Text {
                    id: value
                    x: 52; y: 3
                    width: parent.width - x
                    horizontalAlignment: Text.AlignRight
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: form.v || "–"
                    color: form.v ? Theme.accent : Theme.textMuted
                    font.family: "monospace"; font.pixelSize: Theme.sizeXs
                }
                HoverHandler { id: on; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    enabled: form.v !== ""
                    onTapped: { Desk.putText(form.modelData[1] === "chars" ? form.v : form.v.replace(/ /g, "")); win.say(form.modelData[0] + " copied") }
                }
            }
        }
    }

    Grid {
        id: pad
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 }
        columns: win.bits ? 6 : 5
        spacing: 6
        readonly property real cell: (width - spacing * (columns - 1)) / columns
        Repeater {
            model: win.bits
                ? ["A", "B", "(", ")", "C", "⌫",  "C ", "D", "7", "8", "9", "÷",  "E", "F", "4", "5", "6", "×",
                   "AND", "OR", "1", "2", "3", "−",  "XOR", "NOT", "0x", "0", "mod", "+",  "<<", ">>", ".", "ans", "'", "="]
                : ["sin", "cos", "tan", "C", "⌫",  "ln", "log", "(", ")", "÷",  "√", "7", "8", "9", "×",
                   "x²", "4", "5", "6", "−",  "xʸ", "1", "2", "3", "+",  "π", "0", ".", "%", "="]
            Item {
                id: key
                required property string modelData
                readonly property bool digit: /^[0-9A-F. ]+$/.test(modelData) && modelData !== "C"
                width: pad.cell
                height: 34
                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: tap.pressed ? Theme.accent : Theme.sheet(key.digit ? 0.95 : 0.4)
                    border.width: 1
                    border.color: over.hovered ? Theme.accent : Theme.line
                }
                ScanFill { radius: height / 2; level: hint; opacity: hintOpacity; visible: over.hovered && !tap.pressed && key.modelData !== "=" }
                ScanFill { radius: height / 2; visible: key.modelData === "="; level: 1 }
                Text {
                    anchors.centerIn: parent
                    text: key.modelData.trim()
                    color: tap.pressed || key.modelData === "=" ? Theme.paper : Theme.accent
                    font.family: Theme.face
                    font.pixelSize: key.modelData.length > 2 ? Theme.sizeXs : Theme.sizeMd
                }
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { id: tap; onTapped: key.modelData === "C " ? win.type("C") : win.press(key.modelData) }
            }
        }
    }

    chrome: Item {
        anchors.fill: parent
        Row {
            id: modes
            x: 12; y: 14
            spacing: 8
            HudSegmented {
                options: [{ v: "dec", t: "Decimal" }, { v: "bits", t: "Bits" }]
                current: win.bits ? "bits" : "dec"
                onPicked: function (v) { win.bits = v === "bits" }
            }
            HudSegmented {
                visible: !win.bits
                options: [{ v: "deg", t: "Deg" }, { v: "rad", t: "Rad" }]
                current: win.degrees ? "deg" : "rad"
                onPicked: function (v) { win.degrees = v === "deg" }
            }
            HudSegmented {
                visible: win.bits
                options: [{ v: "8", t: "8" }, { v: "16", t: "16" }, { v: "32", t: "32" }, { v: "64", t: "64" }]
                current: String(win.wide)
                onPicked: function (v) { win.wide = Number(v) }
            }
        }
    }
}
