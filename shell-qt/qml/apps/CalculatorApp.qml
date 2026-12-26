import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Four calculators behind one line of text: plain, scientific, for bits and
 * bytes, and between units. The line can always be typed in, and what it comes
 * to is there before "=" is pressed. */
AppWindow {
    id: win
    width: sizes[mode][0]
    height: sizes[mode][1]
    minimumWidth: sizes[mode][0] - 10
    minimumHeight: sizes[mode][1] - 60

    readonly property var sizes: ({ basic: [284, 484], science: [600, 446], bits: [440, 676], convert: [284, 570] })
    property string mode: "basic"
    readonly property bool bits: mode === "bits"
    readonly property bool converts: mode === "convert"
    property int wide: Desk.recall("calculator/width", 64)
    property int base: Desk.recall("calculator/base", 10)
    property bool degrees: Desk.recall("calculator/degrees", true)
    property string kind: Desk.recall("calculator/kind", "data")
    property string from: "MB"
    property string to: "MiB"
    /** How many digits of an answer are shown. All of them are kept. */
    property int digits: Desk.recall("calculator/digits", 20)
    onDigitsChanged: Desk.remember("calculator/digits", digits)
    onWideChanged: Desk.remember("calculator/width", wide)
    onDegreesChanged: Desk.remember("calculator/degrees", degrees)

    /** The last answer to the last digit, and how it stands in the line. */
    property string ans: "0"
    property string stands: ""
    property string memory: ""
    property bool second: false
    property bool history: false
    onHistoryChanged: extra = history
    property var past: []
    readonly property var now: sum(line.text)
    readonly property var turned: converts && now.ok ? sums.convert(now.exact, kind, from, to, digits) : ({})

    Parts.Sums { id: sums }

    Component.onCompleted: {
        var m = Desk.recall("calculator/mode", "basic")
        if (sizes[m] && m !== mode) go(m)
        pickKind(kind)
    }

    function go(m) {
        if (m === mode) return
        var was = bits, value = now.ok ? now : null
        mode = m
        Desk.remember("calculator/mode", m)
        if (!filling) { width = sizes[m][0]; height = sizes[m][1] }
        // What was on the line means something else over there.
        if (was !== bits) {
            stands = ""
            ans = "0"
            line.text = was && value ? value.text : value && /^\d+$/.test(value.text) ? sums.inBase(value.text, base) : ""
            line.fresh = false
        }
        line.forceActiveFocus()
    }
    function pickKind(k) {
        var u = sums.units(k)
        if (!u.length) return
        var pairs = { data: ["MB", "MiB"], rate: ["Mbps", "MBps"], length: ["m", "ft"], mass: ["kg", "lb"], heat: ["C", "F"], time: ["h", "min"],
                      speed: ["kmh", "mph"], area: ["m2", "ft2"], volume: ["l", "gal"], pressure: ["bar", "psi"], energy: ["kWh", "kJ"], angle: ["deg", "rad"] }
        kind = k
        from = pairs[k][0]
        to = pairs[k][1]
        Desk.remember("calculator/kind", k)
    }

    function sum(t) {
        // An answer that is still on the line counts with all its digits.
        var a = ans
        if (stands && !bits && t.indexOf(stands) === 0 && !/^[\d.,e]/.test(t.slice(stands.length)))
            t = "ans" + t.slice(stands.length)
        return bits ? sums.bits(t, a, wide, base) : sums.decimal(t, a, degrees, digits)
    }
    /** An answer the way it goes on the line. */
    function written(v) { return bits ? sums.inBase(v.text, base) : v.grouped }

    function put(t) {
        line.remove(line.selectionStart, line.selectionEnd)
        line.insert(line.cursorPosition, t)
        line.forceActiveFocus()
    }
    function type(t) {
        var goesOn = /^[-+*\/×÷−%^!&|<>)²³]/.test(t) || /^ \w+ $/.test(t)
        if (line.fresh) {
            // After an answer a sign goes on from it, and a number begins again.
            line.fresh = false
            if (!goesOn) line.text = ""
            line.cursorPosition = line.text.length
        } else if (/^[+×÷−]$/.test(t) && line.cursorPosition === line.text.length) {
            // Another sign after a sign is a change of mind, but 5 × −3 is not.
            var end = line.text.slice(-1)
            if (/[+−]/.test(end) || (t !== "−" && /[×÷]/.test(end))) line.text = line.text.slice(0, -1)
            line.cursorPosition = line.text.length
        }
        put(t)
    }
    /** Turn the sign of the number at the end over. */
    function negate() {
        var t = line.text
        if (stands && t === stands && !bits) {
            ans = ans.charAt(0) === "-" ? ans.slice(1) : "-" + ans
            stands = t.charAt(0) === "-" ? t.slice(1) : "-" + t
            line.text = stands
            return
        }
        var m = /^(.*?)([0-9A-Fa-f.,xob]+)$/.exec(t)
        line.fresh = false
        if (!m) return put("−")
        var before = m[1]
        line.text = /(^|[-+*\/×÷−(^&|])[-−]$/.test(before) ? before.slice(0, -1) + m[2] : before + "−" + m[2]
        line.cursorPosition = line.text.length
    }
    function equals() {
        var q = line.text
        // Once more: what was done last is done again.
        if (line.fresh && again) q = stands + again
        var v = q === line.text ? now : sum(q)
        if (!v.ok) { if (line.text) nope.restart(); return }
        var last = /[+−×÷^]\s*[0-9A-F.,]+%?$/i.exec(q)
        again = last && last.index > 0 ? last[0] : ""
        var shown = written(v)
        if (q !== shown) {
            var h = past.slice(-99)
            h.push({ q: q, a: shown, ans: ans, stands: stands, bits: bits, base: base })
            past = h
        }
        worked = q
        ans = v.exact
        stands = shown
        line.text = shown
        line.fresh = true
        line.cursorPosition = shown.length
    }
    property string again: ""
    /** What the answer on the line is the answer to. */
    property string worked: ""
    function recall(e) {
        if (e.bits !== bits) go(e.bits ? "bits" : "basic")
        base = e.bits ? e.base : base
        ans = e.ans
        stands = e.stands
        line.text = e.q
        line.fresh = false
        line.forceActiveFocus()
    }
    function setBase(b) {
        var v = now.ok ? now.text : ""
        base = b
        Desk.remember("calculator/base", b)
        if (v) line.text = sums.inBase(v, b)
        stands = ""
        line.forceActiveFocus()
    }
    function flip(n) {
        line.text = sums.flipped(now.ok ? now.text : "0", n, base)
        stands = ""
        line.fresh = false
    }
    function copy(v, what) {
        if (!v) return
        Desk.putText(v)
        say((what || v) + " copied")
    }
    readonly property string result: converts ? turned.text || "" : now.ok ? (bits ? written(now) : now.text) : ""

    readonly property var types: ({
        "x²": "²", "x³": "³", "xʸ": "^", "x⁻¹": "^−1", "EE": "e", "√": "√(", "³√": "cbrt(", "ʸ√": "^(1÷", "ln": "ln(", "log": "log(",
        "log₂": "log2(", "1/x": "^−1", "²√": "√(", "sinh": "sinh(", "cosh": "cosh(", "tanh": "tanh(",
        "sinh⁻¹": "asinh(", "cosh⁻¹": "acosh(", "tanh⁻¹": "atanh(", "eˣ": "exp(", "10ˣ": "10^", "2ˣ": "2^", "x!": "!", "|x|": "abs(", "π": "π", "sin": "sin(", "cos": "cos(", "tan": "tan(",
        "sin⁻¹": "asin(", "cos⁻¹": "acos(", "tan⁻¹": "atan(", "mod": " mod ", "AND": " and ", "OR": " or ", "XOR": " xor ", "NOT": "not ",
        "RoL": " rol ", "RoR": " ror ", "swap": "swap "
    })
    function press(k) {
        switch (k) {
        case "=": return equals()
        case "AC": line.text = ""; line.fresh = false; stands = ""; return line.forceActiveFocus()
        case "⌫":
            line.fresh = false
            if (line.selectedText) line.remove(line.selectionStart, line.selectionEnd)
            else if (line.cursorPosition > 0) {
                // A function goes as it came, in one piece.
                var piece = /( \w+ |[a-z]+\d?\(|√\(|not |swap )$/.exec(line.text.slice(0, line.cursorPosition))
                line.remove(line.cursorPosition - (piece ? piece[0].length : 1), line.cursorPosition)
            }
            return line.forceActiveFocus()
        case "+/−": return negate()
        case "modes": return chooseMode()
        case "Rad": degrees = false; return
        case "Deg": degrees = true; return
        case "Rand": type(String(Math.random()).slice(0, 12)); second = false; return
        case "2nd": second = !second; return
        case "m+": case "m−":
            if (!now.ok) return
            memory = sums.decimal("(" + (memory || "0") + ")" + (k === "m+" ? "+" : "-") + "(" + now.exact + ")", "0", true).exact || memory
            return
        case "mr": if (memory) type(sums.decimal(memory, "0", true).text); return
        case "mc": memory = ""; return
        }
        var t = types[k] || k
        second = false
        // Pressed after an answer, or a number of bits, it is that which is meant.
        if (now.ok && (line.fresh ? /\($/.test(t) && t !== "(" && t.charAt(0) !== "^" : bits && /^[0-9A-Fa-fx.]+$/.test(line.text)) || (bits && line.fresh))
            if (/\($/.test(t) && t !== "(" || t === "not " || t === "swap ") {
                line.text = t + line.text + (/\($/.test(t) ? ")" : "")
                line.fresh = false
                line.cursorPosition = line.text.length
                return line.forceActiveFocus()
            }
        type(t)
    }
    /** What a key of the keyboard is called on the screen, to light it. */
    function named(e) {
        if (e.key === Qt.Key_Backspace) return "⌫"
        if (e.key === Qt.Key_Escape) return "AC"
        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) return "="
        var t = { "*": "×", "/": "÷", "-": "−" }[e.text] || e.text
        return bits ? t.toUpperCase() : t
    }
    property string lit: ""
    readonly property string clears: line.text && !line.fresh ? "⌫" : "AC"
    Timer { id: dark; interval: 110; onTriggered: win.lit = "" }

    function chooseMode() {
        var at = modesKey ? modesKey.mapToItem(win.contentItem, 0, -4) : Qt.point(14, 60)
        var names = { basic: "Basic", science: "Scientific", bits: "Programmer", convert: "Convert" }
        popup(win.contentItem, at.x, Math.max(8, at.y - 122), Object.keys(names).map(function (m) {
            return { label: (m === mode ? "✓  " : "     ") + names[m], action: "mode:" + m } }))
    }
    property Item modesKey: null
    function menuAt(x, y) {
        popup(win.contentItem, x, y, [
            { label: "Copy the result", action: "copy", enabled: result !== "" },
            { label: "Copy the line", action: "line", enabled: line.text !== "" },
            { label: "Paste", action: "paste", enabled: line.canPaste },
            { separator: true },
            { label: "Show 10 digits", action: "digits:10", enabled: digits !== 10 },
            { label: "Show 20 digits", action: "digits:20", enabled: digits !== 20 },
            { label: "Show 50 digits", action: "digits:50", enabled: digits !== 50 },
            { separator: true },
            { label: "Forget what was worked out", action: "forget", enabled: past.length > 0 }])
    }
    onPicked: function (a) {
        if (a.indexOf("mode:") === 0) go(a.slice(5))
        else if (a.indexOf("digits:") === 0) {
            digits = Number(a.slice(7))
            if (line.fresh && !bits) { stands = sums.decimal("ans", ans, degrees, digits).grouped; line.text = stands }
        } else if (a === "copy") copy(result)
        else if (a === "line") copy(line.text, "The line")
        else if (a === "paste") { if (line.fresh) press("AC"); line.paste() }
        else if (a === "forget") past = []
    }

    // ── the line ────────────────────────────────────────────────────────────
    TextMetrics { id: long_; text: line.text; font.family: Theme.face; font.weight: Theme.weightLarge; font.pixelSize: 40 }
    MouseArea {      // the menu, wherever there are no keys
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: pad.top }
        acceptedButtons: Qt.RightButton
        onClicked: function (e) { win.menuAt(e.x, e.y) }
    }
    TextInput {
        id: line
        property bool fresh: false
        x: win.converts ? 146 : 18
        width: parent.width - x - 18
        y: win.converts ? under.y + 6 : under.y - height
        height: win.converts ? 50 : 60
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
        font.pixelSize: Math.max(13, Math.min(win.converts ? 30 : 50, Math.floor(40 * (width - 6) / Math.max(1, long_.advanceWidth))))
        Keys.onPressed: function (e) {
            if (e.matches(StandardKey.Copy) && !selectedText) { win.copy(win.result); e.accepted = true; return }
            if (e.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) return
            win.lit = win.named(e)
            dark.restart()
            if (e.key === Qt.Key_Escape) { if (win.history) win.history = false; else win.press("AC") }
            else if (e.key === Qt.Key_Backspace) win.press("⌫")
            else if (e.text === "=") win.equals()
            else if (/^[*\/-]$/.test(e.text)) win.type(win.named(e))
            else if (e.text && e.text.charCodeAt(0) > 32 && e.text.charCodeAt(0) !== 127) win.type(e.text)
            else { if (e.key === Qt.Key_Left || e.key === Qt.Key_Home || e.key === Qt.Key_Delete) fresh = false; return }
            e.accepted = true
        }
        onAccepted: win.equals()
        transform: Translate { id: shake }
        SequentialAnimation {
            id: nope
            NumberAnimation { target: shake; property: "x"; to: 6; duration: Prefs.motionMoves ? 45 : 0 }
            NumberAnimation { target: shake; property: "x"; to: -6; duration: Prefs.motionMoves ? 70 : 0 }
            NumberAnimation { target: shake; property: "x"; to: 0; duration: Prefs.motionMoves ? 45 : 0 }
        }
        Text {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            visible: !line.text
            text: "0"
            color: Theme.accent
            font: line.font
        }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            onClicked: function (e) { var p = mapToItem(win.contentItem, e.x, e.y); win.menuAt(p.x, p.y) }
        }
    }
    Text {
        anchors { left: parent.left; leftMargin: 18; verticalCenter: answer.verticalCenter }
        visible: win.memory !== "" && !win.bits && !win.converts
        text: "M  " + sums.decimal(win.memory || "0", "0", true).grouped
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.sizeXs
    }
    Text {
        id: answer
        anchors { left: parent.left; right: parent.right; leftMargin: win.memory && !win.bits ? 120 : 18; rightMargin: 18 }
        y: line.y - height + 2
        height: win.converts ? 0 : 24
        visible: !win.converts
        horizontalAlignment: Text.AlignRight
        elide: Text.ElideLeft
        textFormat: Text.PlainText
        text: line.fresh ? win.worked : !line.text ? "" : win.now.ok ? (win.written(win.now) === line.text ? "" : "= " + win.written(win.now))
              : win.now.unfinished ? "" : win.now.error
        color: overAnswer.hovered && win.now.ok ? Theme.accent : Theme.textMuted
        font.family: Theme.face; font.pixelSize: win.now.ok ? Theme.sizeMd : Theme.sizeSm
        HoverHandler { id: overAnswer; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: win.copy(win.result) }
    }

    // Between the line and the keys: nothing, the bits, or the other unit.
    Item {
        id: under
        anchors { left: parent.left; right: parent.right; bottom: pad.top; leftMargin: 14; rightMargin: 14; bottomMargin: 10 }
        height: win.bits ? forms.implicitHeight : win.converts ? units.height : 0

        Column {
            id: forms
            visible: win.bits
            width: parent.width
            spacing: 1
            Repeater {
                model: win.bits ? [["Hex", "hex", 16], ["Dec", "grouped", 10], ["Oct", "oct", 8], ["Bin", "", 2]] : []
                Item {
                    id: form
                    required property var modelData
                    readonly property string v: !win.now.ok ? "" : modelData[1] === "grouped" ? win.now.text : win.now[modelData[1]] || ""
                    readonly property bool on: win.base === modelData[2]
                    width: forms.width
                    height: 23
                    Rectangle { anchors.fill: parent; radius: 8; color: Theme.tint(form.on ? 0.09 : overForm.hovered ? 0.05 : 0) }
                    Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 5; height: 5; color: Theme.accent; visible: form.on }
                    Text { x: 21; anchors.verticalCenter: parent.verticalCenter; text: form.modelData[0]
                           color: form.on ? Theme.accent : Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                    Text {
                        anchors { left: parent.left; leftMargin: 62; right: parent.right; rightMargin: form.v ? 32 : 10; verticalCenter: parent.verticalCenter }
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideLeft
                        textFormat: Text.PlainText
                        text: form.modelData[1] ? form.v || "–" : "press a bit to turn it over"
                        color: form.v ? Theme.accent : Theme.textMuted
                        font.family: form.modelData[1] ? "monospace" : Theme.face; font.pixelSize: Theme.sizeXs
                    }
                    HoverHandler { id: overForm; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: win.setBase(form.modelData[2]) }
                    ToolButton {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        width: 28; height: 23
                        visible: form.v !== ""
                        opacity: overForm.hovered ? 1 : 0.35
                        glyph: "copy"
                        onClicked: win.copy(form.v.replace(/ /g, ""), form.modelData[0])
                    }
                }
            }
            Item { width: 1; height: 5 }
            // A lamp for every bit, the highest first.
            Grid {
                id: lamps
                anchors.horizontalCenter: parent.horizontalCenter
                columns: Math.min(16, win.wide)
                readonly property string all: win.bits && win.now.ok ? win.now.bin.replace(/ /g, "") : ""
                Repeater {
                    model: win.bits ? win.wide : 0
                    Item {
                        id: lamp
                        required property int index
                        readonly property int bit: win.wide - 1 - index
                        readonly property bool on: lamps.all.charAt(index) === "1"
                        width: 23 + (index % 4 === 3 && index % lamps.columns !== lamps.columns - 1 ? 8 : 0)
                        height: 25
                        Rectangle {
                            width: 19; height: 14; radius: 4
                            color: lamp.on ? Theme.accent : Theme.tint(overLamp.hovered ? 0.14 : 0.04)
                            border.width: lamp.on ? 0 : 1
                            border.color: overLamp.hovered ? Theme.accent : Theme.line
                            Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
                        }
                        Text {
                            visible: lamp.bit % 4 === 0
                            x: 0; y: 14; width: 19
                            horizontalAlignment: Text.AlignHCenter
                            text: lamp.bit
                            color: Theme.textMuted
                            font.family: Theme.face; font.pixelSize: 8
                        }
                        HoverHandler { id: overLamp; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: win.flip(lamp.bit) }
                    }
                }
            }
            Row {
                width: parent.width
                Repeater {
                    model: win.bits ? [["Signed", "signed"], ["Address", "ip"], ["Text", "chars"]] : []
                    Item {
                        id: also
                        required property var modelData
                        readonly property string v: win.now.ok ? win.now[modelData[1]] || "" : ""
                        width: forms.width / 3
                        height: 34
                        Rectangle { anchors.fill: parent; radius: 8; color: Theme.tint(overAlso.hovered && also.v ? 0.07 : 0) }
                        Text { x: 8; y: 4; text: also.modelData[0]; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: 9 }
                        Text {
                            x: 8; y: 16; width: parent.width - 12
                            elide: Text.ElideMiddle
                            textFormat: Text.PlainText
                            text: also.v || "–"
                            color: also.v ? Theme.accent : Theme.textMuted
                            font.family: "monospace"; font.pixelSize: Theme.size2xs
                        }
                        HoverHandler { id: overAlso; enabled: also.v !== ""; cursorShape: Qt.PointingHandCursor }
                        TapHandler { enabled: also.v !== ""; onTapped: win.copy(also.v, also.modelData[0]) }
                    }
                }
            }
        }

        Item {
            id: units
            visible: win.converts
            width: parent.width
            height: 126
            HudDropdown { y: 18; width: 122; options: win.converts ? sums.units(win.kind) : []; current: win.from; onPicked: function (v) { win.from = v } }
            Rectangle { y: 62; width: parent.width; height: 1; color: Theme.line }
            ToolButton {
                y: 47; anchors.horizontalCenter: parent.horizontalCenter
                glyph: "swap"; tip: "The other way round"
                Rectangle { z: -1; anchors.fill: parent; radius: 15; color: Theme.sheet(1); border.width: 1; border.color: Theme.line }
                onClicked: { var f = win.from; win.from = win.to; win.to = f }
            }
            HudDropdown { y: 82; width: 122; options: win.converts ? sums.units(win.kind) : []; current: win.to; onPicked: function (v) { win.to = v } }
            Text {
                id: other
                anchors { left: parent.left; leftMargin: 132; right: parent.right; rightMargin: 4 }
                y: 72; height: 50
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
                // As many digits as there is room for. Copied, it has them all.
                readonly property var brief: win.converts && win.now.ok
                    ? sums.convert(win.now.exact, win.kind, win.from, win.to, Math.min(win.digits, Math.floor(width / 10))) : ({})
                text: win.turned.ok ? brief.grouped || "" : win.turned.error || (win.now.ok || win.now.unfinished ? "0" : win.now.error)
                wrapMode: win.turned.ok ? Text.NoWrap : Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                fontSizeMode: win.turned.ok ? Text.HorizontalFit : Text.FixedSize
                minimumPixelSize: 10
                color: win.turned.ok ? Theme.accent : Theme.textMuted
                font.family: Theme.face
                font.weight: win.turned.ok ? Theme.weightLarge : Font.Normal
                font.pixelSize: win.turned.ok || !text || text === "0" ? 30 : Theme.sizeXs
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: win.copy(win.result) }
            }
        }
    }

    // ── the keys ────────────────────────────────────────────────────────────
    Grid {
        id: pad
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 }
        columns: win.mode === "science" ? 10 : win.bits ? 6 : 4
        spacing: 8
        readonly property int lines: win.bits ? 6 : 5
        readonly property real cell: (width - spacing * (columns - 1)) / columns
        // They grow with the window, once there is room for what is above.
        readonly property real tall: Math.max(36, Math.min(90, (parent.height - win.top - (win.bits ? 341 : win.converts ? 184 : 98)) / lines - spacing))
        readonly property var plain: [[win.clears, "+/−", "%", "÷"], ["7", "8", "9", "×"], ["4", "5", "6", "−"], ["1", "2", "3", "+"], ["modes", "0", ".", "="]]
        readonly property var more: win.second
            ? [["(", ")", "mc", "m+", "m−", "mr"], ["2nd", "x²", "x³", "xʸ", "eˣ", "2ˣ"], ["1/x", "²√", "³√", "ʸ√", "ln", "log₂"],
               ["|x|", "sin⁻¹", "cos⁻¹", "tan⁻¹", "e", "EE"], ["mod", "sinh⁻¹", "cosh⁻¹", "tanh⁻¹", "π", win.degrees ? "Rad" : "Deg"]]
            : [["(", ")", "mc", "m+", "m−", "mr"], ["2nd", "x²", "x³", "xʸ", "eˣ", "10ˣ"], ["1/x", "²√", "³√", "ʸ√", "ln", "log"],
               ["x!", "sin", "cos", "tan", "e", "EE"], ["Rand", "sinh", "cosh", "tanh", "π", win.degrees ? "Rad" : "Deg"]]
        readonly property var coded: ["A", "B", "C", "D", "E", "F",  "AND", "OR", win.clears, "+/−", "mod", "÷",  "XOR", "NOT", "7", "8", "9", "×",
                                      "<<", ">>", "4", "5", "6", "−",  "RoL", "RoR", "1", "2", "3", "+",  "(", ")", "modes", "0", "swap", "="]
        readonly property var keys: {
            if (win.bits) return coded
            var out = []
            for (var r = 0; r < 5; r++) out = out.concat(win.mode === "science" ? more[r] : [], plain[r])
            return out
        }
        Repeater {
            model: pad.keys.length
            Item {
                id: key
                required property int index
                readonly property string label: pad.keys[index] || ""
                readonly property bool digit: /^[0-9A-F.]$/.test(label)
                readonly property bool sign: /^[÷×−+=]$/.test(label)
                /** The column of the plain calculator, which is lighter than the functions. */
                readonly property bool upper: /^(⌫|AC|\+\/−|%)$/.test(label)
                Component.onCompleted: if (label === "modes") win.modesKey = key
                onLabelChanged: if (label === "modes") win.modesKey = key
                readonly property bool usable: !win.bits || !/^[0-9A-F]$/.test(label) || parseInt(label, 16) < win.base
                readonly property bool down: usable && (tap.pressed || win.lit === label || (label === "AC" && win.lit === "⌫"))
                readonly property bool held: label === "2nd" && win.second
                width: pad.cell
                height: pad.tall
                opacity: usable ? 1 : 0.28
                scale: down && Prefs.motionMoves ? 0.94 : 1
                Behavior on scale { NumberAnimation { duration: Prefs.dur(Theme.durInstant) } }
                Rectangle {
                    anchors.fill: parent
                    radius: Math.min(width, height) / 2
                    color: key.sign ? (key.down ? Theme.tint(0.55) : Theme.accent) : key.held ? Theme.accent
                         : Theme.tint((key.digit || key.label === "modes" ? 0.075 : key.upper ? 0.2 : 0.13) * (Prefs.dark ? 1.35 : 1) + (key.down ? 0.2 : 0))
                    Behavior on color { ColorAnimation { duration: key.down ? 0 : Prefs.dur(Theme.durFast) } }
                }
                ScanFill {
                    radius: Math.min(width, height) / 2
                    color: key.sign ? Theme.paper : Theme.accent
                    level: hint; opacity: hintOpacity * 0.6
                    visible: overKey.hovered && !key.down && !key.held
                }
                GlyphIcon {
                    visible: key.label === "modes"
                    anchors.centerIn: parent
                    width: 22; height: 22
                    glyph: "calc"
                    stroke: Theme.accent
                }
                Text {
                    anchors.centerIn: parent
                    text: key.label === "modes" ? "" : key.label
                    color: key.sign || key.held ? Theme.paper : Theme.accent
                    font.family: Theme.face
                    font.weight: Font.Normal
                    font.pixelSize: key.sign ? 27 : key.digit ? 24 : key.upper ? 18 : key.label.length > 4 ? Theme.sizeXs : 15
                }
                HoverHandler { id: overKey; enabled: key.usable; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    id: tap
                    enabled: key.usable
                    onTapped: { if (key.label === "=") Fx.burst(key, 16); win.press(key.label) }
                    // Held, it takes all of it away.
                    onLongPressed: if (key.label === "⌫") win.press("AC")
                }
            }
        }
    }

    Shortcut { enabled: win.history; sequences: ["Escape"]; onActivated: win.history = false }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+1"]; onActivated: win.go("basic") }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+2"]; onActivated: win.go("science") }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+3"]; onActivated: win.go("bits") }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+4"]; onActivated: win.go("convert") }

    chrome: Item {
        anchors.fill: parent
        Capsule {
            x: 10; y: 10
            ToolButton { glyph: "rows"; tip: "What was worked out"; on: win.history; onClicked: win.history = !win.history }
        }
        // How large a number may get, in words: the bits alone say little.
        HudDropdown {
            visible: win.bits
            x: 58; y: 14
            width: 226
            options: [{ v: "8", t: "8 bits, up to 255" }, { v: "16", t: "16 bits, up to 65,535" },
                      { v: "32", t: "32 bits, up to 4,294,967,295" }, { v: "64", t: "64 bits, the largest" }]
            current: String(win.wide)
            onPicked: function (v) { win.wide = Number(v) }
        }
        Text {
            visible: win.mode === "science"
            x: 60; y: 20
            text: win.degrees ? "Deg" : "Rad"
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeXs
        }

        // Everything so far, at the side. One press brings a line back.
        MouseArea { anchors.fill: parent; enabled: win.history; onPressed: win.history = false }
        Item {
            id: panel
            width: Math.min(250, parent.width - 20)
            anchors { top: parent.top; topMargin: win.top - 2; bottom: parent.bottom; bottomMargin: 10 }
            x: win.history ? 10 : -width - 20
            visible: x > -width - 19
            Behavior on x { NumberAnimation { duration: Prefs.motionMoves ? Prefs.dur(Theme.durMed) : 0; easing.type: Theme.easeOut } }
            Glass { radius: 18; clarity: 0.25; fixed: true }
            Rectangle { anchors.fill: parent; radius: 18; color: Theme.sheet(0.7) }
            MouseArea { anchors.fill: parent }
            Text {
                visible: !win.past.length
                anchors.centerIn: parent
                text: "Nothing yet"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeSm
            }
            ListView {
                id: tape
                anchors { fill: parent; margins: 8; bottomMargin: win.past.length ? 46 : 8 }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: win.past.slice().reverse()
                delegate: Item {
                    id: old
                    required property var modelData
                    width: tape.width
                    height: 52
                    Rectangle { anchors.fill: parent; radius: 11; color: Theme.tint(overOld.hovered ? 0.08 : 0) }
                    Text {
                        anchors { left: parent.left; right: parent.right; margins: 10 }
                        y: 8
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideLeft
                        textFormat: Text.PlainText
                        text: old.modelData.q
                        color: Theme.textMuted
                        font.family: Theme.face; font.pixelSize: Theme.sizeXs
                    }
                    Text {
                        anchors { left: parent.left; right: parent.right; margins: 10 }
                        y: 24
                        horizontalAlignment: Text.AlignRight
                        elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: old.modelData.a
                        color: Theme.accent
                        font.family: Theme.face; font.pixelSize: Theme.sizeLg
                    }
                    HoverHandler { id: overOld; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { win.history = false; win.recall(old.modelData) } }
                }
            }
            HudButton {
                visible: win.past.length > 0
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 10 }
                text: "Clear"
                onClicked: win.past = []
            }
        }
    }
    HudDropdown {
        visible: win.converts
        anchors { left: parent.left; right: parent.right; margins: 14 }
        y: win.top + 6
        options: sums.kinds()
        current: win.kind
        onPicked: function (v) { win.pickKind(v) }
    }
}
