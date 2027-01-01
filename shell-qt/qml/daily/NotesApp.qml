import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Notes: what there is on the left, the one that is open on the right. They
 * save themselves; see src/daily/Notes.h for what they are on the disk. */
AppWindow {
    id: win
    width: 860
    height: 600
    minimumWidth: 560
    thins: false
    property alias page: text

    Parts.Notes {
        id: notes
        target: text.textDocument
        // The rows stay where they are while the words in them change.
        onChanged: rows.sync(notes.notes.map(function (n) { n.key = n.name; return n }))
        onSaid: function (t) { win.say(t) }
        onCurrentChanged: if (!text.activeFocus) text.cursorPosition = 0
    }
    Connections { target: Theme; function onAccentChanged() { notes.ink(Theme.accent, Theme.textMuted) } }
    Component.onCompleted: {
        notes.ink(Theme.accent, Theme.textMuted)
        notes.changed()
        if (Host.args[0] === "--new") fresh()
        else if (Host.args.length) notes.bring(Desk.toPath(Host.args[0]))
        else if (notes.notes.length) go(notes.notes[0].name)
        text.forceActiveFocus()
    }
    onClosing: function (e) {
        // Opening nothing saves what is open, and gives the file its name.
        if (!notes.open("")) { e.accepted = false; win.say("It could not be saved, so it stays open") }
    }
    function go(name) {
        if (!notes.open(name)) return
        text.cursorPosition = 0
        flick.contentY = 0
    }
    function fresh() { looker.clear(); notes.search = ""; go(""); text.forceActiveFocus() }
    function away(name) { notes.drop(name); win.say("In the trash", "Undo", function () { notes.back() }) }
    function sign(s) { notes.mark(text.selectionStart, text.selectionEnd, s); text.forceActiveFocus() }
    function step(by) {
        var l = notes.notes, i = l.findIndex(function (n) { return n.name === notes.current })
        var n = l[Math.max(0, Math.min(l.length - 1, i + by))]
        if (n && n.name !== notes.current) go(n.name)
    }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Ctrl+N"]; onActivated: win.fresh() }
    Key { sequences: ["Ctrl+F"]; onActivated: looker.focusInput() }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+S"]; onActivated: { notes.save(); win.say("Notes save themselves") } }
    Key { sequences: ["Ctrl+L"]; onActivated: win.sign("□") }
    Key { sequences: ["Ctrl+Shift+L"]; onActivated: win.sign("•") }
    Key { sequences: ["Ctrl+PgDown", "Alt+Down"]; onActivated: win.step(1) }
    Key { sequences: ["Ctrl+PgUp", "Alt+Up"]; onActivated: win.step(-1) }

    // ── the list ───────────────────────────────────────────────
    Item {
        id: side
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 10 }
        width: Math.round(Math.min(280, win.width * 0.36))
        Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        HudField {
            id: looker
            anchors { left: parent.left; right: maker.left; top: parent.top; margins: 10; rightMargin: 6 }
            placeholder: notes.count ? "Search " + notes.count + (notes.count === 1 ? " note" : " notes") : "Search"
            onEdited: function (t) { notes.search = t }
            onAccepted: { if (notes.notes.length) win.go(notes.notes[0].name); text.forceActiveFocus() }
            onEscaped: { clear(); notes.search = ""; text.forceActiveFocus() }
        }
        ToolButton { id: maker; anchors { right: parent.right; rightMargin: 8; verticalCenter: looker.verticalCenter } glyph: "plus"; tip: "New note"; onClicked: win.fresh() }
        ListView {
            id: list
            anchors { left: parent.left; right: parent.right; top: looker.bottom; bottom: parent.bottom; margins: 6; topMargin: 10 }
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: KeyedModel { id: rows }
            delegate: Item {
                id: one
                required property var model
                readonly property var it: model
                readonly property bool on: it.name === notes.current
                readonly property color pen: on ? Theme.paper : Theme.accent
                width: list.width
                height: 58
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { win.go(one.it.name); text.forceActiveFocus() } }
                TapHandler {
                    acceptedButtons: Qt.RightButton
                    onTapped: function (e) {
                        win.about = one.it.name
                        win.popup(one, e.position.x, e.position.y, [
                            { label: one.it.pinned ? "Unpin" : "Keep at the top", action: "pin" },
                            { label: "Show in Files", action: "files" }, { separator: true },
                            { label: "Move to trash", action: "trash" }])
                    }
                }
                Rectangle { anchors.fill: parent; radius: 10; color: one.on ? Theme.accent : over.hovered ? Theme.tint(0.06) : "transparent" }
                Text {
                    id: head
                    anchors { left: parent.left; leftMargin: 12; right: mark.visible ? mark.left : parent.right; rightMargin: 10; top: parent.top; topMargin: 11 }
                    text: one.it.title
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: one.pen
                    font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Medium
                }
                GlyphIcon { id: mark; visible: !!one.it.pinned; anchors { right: parent.right; rightMargin: 12; verticalCenter: head.verticalCenter } width: 11; height: 11; glyph: "pin"; stroke: one.pen }
                Text {
                    anchors { left: head.left; right: parent.right; rightMargin: 10; top: head.bottom; topMargin: 4 }
                    text: Desk.when(one.it.when) + (one.it.todo ? "  ·  " + one.it.done + " of " + one.it.todo : "") + (one.it.line ? "  ·  " + one.it.line : "")
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    color: one.pen
                    opacity: 0.62
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs
                }
            }
        }
        Scroller { flick: list; anchors { right: parent.right; rightMargin: 2; top: list.top; bottom: list.bottom } }
        Text {
            visible: !notes.notes.length
            anchors.centerIn: list
            text: notes.search ? "Nothing has that" : "No notes yet"
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeSm
        }
    }
    property string about: ""
    onPicked: function (a) {
        switch (a) {
        case "pin": return notes.pin(about)
        case "files": return Desk.app("files", ["--select", notes.path(about)])
        case "trash": return away(about)
        case "cut": text.cut(); break
        case "copy": text.copy(); break
        case "paste": text.paste(); break
        case "undo": text.undo(); break
        case "redo": text.redo(); break
        case "all": text.selectAll(); break
        }
        text.forceActiveFocus()
    }

    // ── the page ───────────────────────────────────────────────
    Flickable {
        id: flick
        anchors { left: side.right; right: parent.right; top: parent.top; bottom: parent.bottom; margins: 1; leftMargin: 10 }
        clip: true
        interactive: false           // dragging selects
        contentWidth: width
        contentHeight: Math.max(height, text.contentHeight + text.topPadding + 60)
        function clampY(v) { return Math.max(0, Math.min(contentHeight - height, v)) }
        function follow() {
            var r = text.cursorRectangle
            if (r.y < contentY + text.topPadding) contentY = clampY(r.y - text.topPadding)
            else if (r.y + r.height > contentY + height - 30) contentY = clampY(r.y + r.height - height + 30)
        }
        WheelHandler { onWheel: function (e) { flick.contentY = flick.clampY(flick.contentY - (e.pixelDelta.y || e.angleDelta.y * 0.6)) } }
        TextEdit {
            id: text
            width: flick.width
            height: flick.contentHeight
            topPadding: win.top + 20; leftPadding: 30; rightPadding: 34
            focus: true
            selectByMouse: true
            persistentSelection: true
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.Wrap
            color: Theme.accent
            selectionColor: Theme.accent
            selectedTextColor: Theme.paper
            font.family: Theme.face
            font.pixelSize: 15
            onCursorRectangleChanged: flick.follow()
            Keys.onPressed: function (e) {
                if (e.modifiers & (Qt.ControlModifier | Qt.AltModifier) || selectionStart !== selectionEnd) return
                var at = -1
                if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) at = notes.enter(cursorPosition)
                else if (e.key === Qt.Key_Space) at = notes.space(cursorPosition)
                if (at < 0) return
                cursorPosition = at
                e.accepted = true
            }
            Keys.onEscapePressed: deselect()
            Text {
                visible: text.length === 0
                x: text.leftPadding; y: text.topPadding
                text: "A new note"
                color: Theme.textMuted
                opacity: 0.55
                font.family: Theme.face; font.pixelSize: 24; font.weight: Font.Medium
            }
            // A square is pressed like a button; everything else goes to the page.
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled: true
                function square(m) {
                    for (var d = 0; d < 2; d++) {
                        var p = win.page.positionAt(m.x, m.y) - d
                        if (p < 0) continue
                        var c = win.page.getText(p, p + 1)
                        if (c !== "□" && c !== "■") continue
                        var r = win.page.positionToRectangle(p)
                        if (m.x >= r.x - 5 && m.x <= r.x + 20 && m.y >= r.y && m.y <= r.y + r.height) return p
                    }
                    return -1
                }
                cursorShape: Qt.IBeamCursor
                onPositionChanged: function (m) { cursorShape = square(m) >= 0 ? Qt.PointingHandCursor : Qt.IBeamCursor }
                onPressed: function (m) {
                    if (m.button === Qt.RightButton)
                        return win.popup(this, m.x, m.y, [
                            { label: "Cut", action: "cut", enabled: win.page.selectedText !== "" },
                            { label: "Copy", action: "copy", enabled: win.page.selectedText !== "" },
                            { label: "Paste", action: "paste", enabled: win.page.canPaste }, { separator: true },
                            { label: "Undo", action: "undo", enabled: win.page.canUndo }, { label: "Redo", action: "redo", enabled: win.page.canRedo },
                            { separator: true }, { label: "Select all", action: "all" }])
                    var p = square(m)
                    if (p < 0) { m.accepted = false; return }
                    var was = win.page.cursorPosition
                    if (notes.tick(p) >= 0) { win.page.cursorPosition = was; notes.save() }
                }
            }
        }
    }
    // What goes up under the buttons thins out; the list has its own field there.
    Rectangle {
        anchors { left: side.right; leftMargin: 4; right: parent.right; top: parent.top; margins: 1 }
        height: win.top + 8
        radius: win.filling ? 0 : 15
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.sheet(0.96) }
            GradientStop { position: 0.45; color: Theme.sheet(0.7) }
            GradientStop { position: 1; color: Theme.sheet(0) }
        }
    }
    Scroller { flick: flick; anchors { right: parent.right; rightMargin: 3; top: flick.top; topMargin: win.top; bottom: flick.bottom; bottomMargin: 18 } }

    chrome: Item {
        anchors.fill: parent
        Capsule {
            anchors { right: parent.right; rightMargin: win.controls + 14; top: parent.top; topMargin: 10 }
            ToolButton { glyph: "check"; tip: "Things to do  Ctrl L"; onClicked: win.sign("□") }
            ToolButton { glyph: "list"; tip: "List  Ctrl Shift L"; onClicked: win.sign("•") }
            ToolButton { glyph: "pin"; tip: "Keep at the top"; enabled: notes.current !== ""
                         on: notes.notes.some(function (n) { return n.name === notes.current && n.pinned }); onClicked: notes.pin(notes.current) }
            ToolButton { glyph: "trash"; tip: "Move to trash"; enabled: notes.current !== ""; onClicked: win.away(notes.current) }
        }
    }
}
