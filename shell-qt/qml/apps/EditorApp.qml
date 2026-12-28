import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* A text editor. What keeps a file from coming to harm is in
   src/apps/Document.cpp. */
AppWindow {
    id: win
    width: 860
    height: 640
    title: (doc.modified ? "• " : "") + doc.name
    extra: picker.visible

    // `text` is also a property of half of what is in here.
    property alias page: text
    property bool wrap: Desk.recall("editor/wrap", true)
    property int size: Desk.recall("editor/size", 13)
    onWrapChanged: Desk.remember("editor/wrap", wrap)
    onSizeChanged: Desk.remember("editor/size", size)
    readonly property bool locked: doc.readOnly !== ""

    Parts.Document {
        id: doc
        target: text.textDocument
        onTrouble: function (why) { win.say(why) }
    }
    Connections { target: Theme; function onAccentChanged() { doc.ink(Theme.accent, Theme.textMuted) } }
    Component.onCompleted: {
        doc.ink(Theme.accent, Theme.textMuted)
        if (Host.args.length) {
            load(Desk.toPath(Host.args[0]))
            for (var i = 1; i < Math.min(Host.args.length, 12); i++) Desk.app("editor", [Desk.toPath(Host.args[i])])
        }
        if (Host.draft) doc.takeDraft(Host.draft)
        text.forceActiveFocus()
    }

    function load(path) {
        var no = doc.load(path)
        if (no) return say(no)
        text.cursorPosition = 0
        flick.contentY = 0; flick.contentX = 0
    }
    /** Then `next`, if it was saved. */
    function save(next, anyway) {
        if (!doc.path) return saveAs(next)
        var no = doc.save("", anyway === true)
        if (no === "changed")
            return ask({ title: doc.outside === "gone" ? "The file has gone from the disk" : "Somebody else has changed this file",
                         text: doc.outside === "gone" ? "Saving puts it back." : "Since it was opened here. Saving replaces what they wrote with what you see.",
                         buttons: (doc.outside === "gone" ? [] : [{ t: "Take theirs", a: "load" }]).concat([{ t: "Save as…", a: "as" }, { t: "Save mine", a: "save", solid: true }]),
                         then: function (a) {
                             if (a === "save") win.save(next, true)
                             else if (a === "as") win.saveAs(next)
                             else if (a === "load") win.load(doc.path)
                         } })
        if (no) return ask({ title: "It was not saved", text: no + "\nWhat you wrote is still here, and "
                          + (doc.keepDraft() ? "a copy is kept aside." : "there is no room for a copy: leave this open."),
                             buttons: [{ t: "Save as…", a: "as", solid: true }], then: function (a) { if (a) win.saveAs(next) } })
        if (next) next(); else say("Saved")
    }
    function saveAs(next) {
        picker.pick({ title: "Save as", save: true, name: doc.path ? doc.name : "untitled.txt",
                      folder: doc.path ? Desk.parentOf(doc.path) : Desk.home,
                      then: function (p) {
                          var no = doc.save(p, true)
                          if (no) win.say(no); else if (next) next(); else win.say("Saved as " + doc.name)
                          text.forceActiveFocus()
                      } })
    }
    /** What is not saved is asked about before it is let go. */
    function leaving(next) {
        if (!doc.modified) return next()
        ask({ title: "Save “" + doc.name + "” first?", text: "It has changes that are not on the disk.",
              buttons: [{ t: "Don't save", a: "no" }, { t: "Save", a: "yes", solid: true }],
              then: function (a) { if (a === "yes") win.save(next); else if (a === "no") { doc.forget(); next() } } })
    }
    property bool sure: false
    onClosing: function (e) {
        if (sure || !doc.modified) return
        e.accepted = false
        leaving(function () { win.sure = true; win.close() })
    }
    function open() {
        picker.pick({ title: "Open", folder: doc.path ? Desk.parentOf(doc.path) : Desk.home,
                      then: function (p) {
                          // A window that is in use is left alone.
                          if (doc.path || doc.modified) Desk.app("editor", [p]); else win.load(p)
                          text.forceActiveFocus()
                      } })
    }
    function seek(back, from) {
        if (!finder.visible || !what.text) return
        var m = doc.find(what.text, from !== undefined ? from : back ? text.selectionStart : text.selectionEnd, back, finder.matchCase)
        if (m.at < 0) return
        text.select(m.at, m.end)
        flick.follow()
    }
    function replaceOne() {
        var same = finder.matchCase ? text.selectedText === what.text : text.selectedText.toLowerCase() === what.text.toLowerCase()
        if (same && what.text) doc.replaceAt(text.selectionStart, text.selectionEnd, instead.text)
        seek(false)
    }
    function goTo() {
        var w = doc.where(text.cursorPosition)
        ask({ title: "Go to line", field: "1 to " + w.lines, value: String(w.line), buttons: [{ t: "Go", a: "go", solid: true }],
              then: function (a, t) {
                  if (a) { if (!(parseInt(t) > 0)) return "A number, from 1 to " + w.lines
                           text.cursorPosition = doc.startOfLine(parseInt(t)); flick.follow() }
                  text.forceActiveFocus()
                  return ""
              } })
    }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Ctrl+S"]; onActivated: win.save() }
    Key { sequences: ["Ctrl+Shift+S"]; onActivated: win.saveAs() }
    Key { sequences: ["Ctrl+O"]; onActivated: win.open() }
    Key { sequences: ["Ctrl+N"]; onActivated: Desk.app("editor", []) }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+F"]; onActivated: finder.begin() }
    Key { sequences: ["Ctrl+H"]; onActivated: finder.begin() }
    Key { sequences: ["Ctrl+G"]; onActivated: win.goTo() }
    Key { sequences: ["F3"]; onActivated: win.seek(false) }
    Key { sequences: ["Shift+F3"]; onActivated: win.seek(true) }
    Key { sequences: ["Ctrl++", "Ctrl+="]; onActivated: win.size = Math.min(32, win.size + 1) }
    Key { sequences: ["Ctrl+-"]; onActivated: win.size = Math.max(8, win.size - 1) }
    Key { sequences: ["Ctrl+0"]; onActivated: win.size = 13 }
    Key { sequences: ["Alt+Z"]; onActivated: win.wrap = !win.wrap }

    // ── the page ───────────────────────────────────────────────
    Item {
        id: margin
        anchors { left: parent.left; leftMargin: 4; top: parent.top; bottom: parent.bottom; topMargin: 1; bottomMargin: 1 }
        width: doc.binary ? 0 : Math.max(38, String(text.lineCount).length * win.size * 0.62 + 24)
        clip: true
        // Which lines are in sight. Asked again when anything that moves them has.
        property var shown: (flick.contentY, flick.height, text.contentHeight, text.contentWidth, win.size, text.length, width)
                            ? doc.lines(flick.contentY - text.topPadding - 30, flick.contentY + flick.height - text.topPadding) : []
        readonly property int here: (text.cursorPosition, text.length, doc.where(text.cursorPosition).line || 0)
        Repeater {
            model: margin.shown
            Text {
                required property var modelData
                x: 0
                y: modelData.y - flick.contentY + win.page.topPadding
                width: margin.width - 12
                horizontalAlignment: Text.AlignRight
                text: modelData.n
                color: modelData.n === margin.here ? Theme.accent : Theme.textMuted
                opacity: modelData.n === margin.here ? 1 : 0.6
                font.family: "JetBrains Mono"; font.pixelSize: win.size
            }
        }
    }
    Flickable {
        id: flick
        anchors { left: margin.right; right: parent.right; top: parent.top; bottom: parent.bottom; leftMargin: 4; margins: 1 }
        clip: true
        interactive: false           // dragging selects
        contentWidth: win.wrap ? width : Math.max(width, text.contentWidth + 40)
        contentHeight: Math.max(height, text.contentHeight + text.topPadding + height * 0.4)
        function clampY(v) { return Math.max(0, Math.min(contentHeight - height, v)) }
        function follow() {
            var r = text.cursorRectangle
            if (r.y < contentY + text.topPadding) contentY = clampY(r.y - text.topPadding)
            else if (r.y + r.height > contentY + height - 46) contentY = clampY(r.y + r.height - height + 46)
            if (win.wrap) { contentX = 0; return }
            if (r.x < contentX + 10) contentX = Math.max(0, r.x - 30)
            else if (r.x > contentX + width - 30) contentX = Math.min(contentWidth - width, r.x - width + 60)
        }
        WheelHandler {
            acceptedModifiers: Qt.NoModifier
            onWheel: function (e) {
                flick.contentY = flick.clampY(flick.contentY - (e.pixelDelta.y || e.angleDelta.y * 0.6))
                if (!win.wrap) flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - (e.pixelDelta.x || e.angleDelta.x * 0.6)))
            }
        }
        WheelHandler {
            acceptedModifiers: Qt.ControlModifier
            onWheel: function (e) { win.size = Math.max(8, Math.min(32, win.size + (e.angleDelta.y > 0 ? 1 : -1))) }
        }
        TextEdit {
            id: text
            width: flick.contentWidth
            height: flick.contentHeight
            topPadding: win.top + 8 + (notices.height ? notices.height + 8 : 0); leftPadding: 8; rightPadding: 22
            focus: true
            readOnly: win.locked
            selectByMouse: true
            persistentSelection: true
            textFormat: TextEdit.PlainText
            wrapMode: win.wrap && !doc.binary ? TextEdit.Wrap : TextEdit.NoWrap
            color: Theme.accent
            selectionColor: Theme.accent
            selectedTextColor: Theme.paper
            font.family: "JetBrains Mono"
            font.pixelSize: win.size
            tabStopDistance: metrics.advanceWidth * 4
            onCursorRectangleChanged: flick.follow()
            Keys.onPressed: function (e) {
                if (win.locked || e.modifiers & Qt.ControlModifier) return
                if (e.key === Qt.Key_Tab) { doc.indent(selectionStart, selectionEnd, false); e.accepted = true }
                else if (e.key === Qt.Key_Backtab) { doc.indent(selectionStart, selectionEnd, true); e.accepted = true }
                else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { doc.newLine(selectionStart, selectionEnd); e.accepted = true }
            }
            Keys.onEscapePressed: if (finder.visible) finder.end(); else deselect()
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                cursorShape: Qt.IBeamCursor
                onPressed: function (m) {
                    win.popup(this, m.x, m.y, [
                        { label: "Cut", action: "cut", enabled: !win.locked && text.selectedText !== "" },
                        { label: "Copy", action: "copy", enabled: text.selectedText !== "" },
                        { label: "Paste", action: "paste", enabled: !win.locked && text.canPaste }, { separator: true },
                        { label: "Undo", action: "undo", enabled: text.canUndo }, { label: "Redo", action: "redo", enabled: text.canRedo },
                        { separator: true }, { label: "Select all", action: "all" }, { label: "Go to line…", action: "line" },
                        { label: "Show in Files", action: "files", enabled: doc.path !== "" }])
                }
            }
        }
    }
    onPicked: function (a) {
        switch (a) {
        case "cut": text.cut(); break
        case "copy": text.copy(); break
        case "paste": text.paste(); break
        case "undo": text.undo(); break
        case "redo": text.redo(); break
        case "all": text.selectAll(); break
        case "line": return goTo()
        case "files": Desk.app("files", ["--select", doc.path]); break
        }
        text.forceActiveFocus()
    }
    FontMetrics { id: fm; font: text.font }
    QtObject { id: metrics; readonly property real advanceWidth: fm.advanceWidth(" ") }
    Scroller { flick: flick; anchors { right: parent.right; rightMargin: 3; top: flick.top; topMargin: win.top; bottom: flick.bottom; bottomMargin: 18 } }
    Scroller { flick: flick; across: true; visible: !win.wrap && flick.contentWidth > flick.width + 1
               anchors { bottom: flick.bottom; left: flick.left; right: flick.right; rightMargin: 14 } }

    DropArea {
        anchors.fill: flick
        keys: ["text/uri-list"]
        onDropped: function (d) {
            var p = Desk.toPaths(d.urls)
            d.accept(Qt.CopyAction)
            if (!p.length) return
            if (doc.path || doc.modified) Desk.app("editor", p); else win.load(p[0])
        }
    }


    chrome: Item {
        anchors.fill: parent
        Item {
            id: bar
            anchors { left: parent.left; leftMargin: 10; right: parent.right; rightMargin: win.controls + 10; top: parent.top; topMargin: 10 }
            height: 36
            Capsule {
                id: file
                ToolButton { glyph: "plus"; tip: "New"; onClicked: Desk.app("editor", []) }
                ToolButton { glyph: "files"; tip: "Open"; onClicked: win.open() }
                ToolButton { glyph: "save"; tip: "Save"; enabled: !win.locked && (doc.modified || !doc.path); onClicked: win.save() }
            }
            Capsule {
                id: change
                anchors { left: file.right; leftMargin: 8 }
                ToolButton { glyph: "undo"; tip: "Undo"; enabled: win.page.canUndo && !win.locked; onClicked: win.page.undo() }
                ToolButton { glyph: "search"; tip: "Find"; on: finder.visible; onClicked: finder.visible ? finder.end() : finder.begin() }
            }
            // What this is, in the middle of what is left.
            Item {
                anchors { left: change.right; leftMargin: 8; right: look.left; rightMargin: 8 }
                height: 36
                Capsule {
                    visible: doc.name !== ""
                    anchors.centerIn: parent
                    pad: 16
                    Text {
                        width: Math.min(implicitWidth, bar.width - 330)
                        elide: Text.ElideLeft
                        textFormat: Text.PlainText
                        text: (doc.modified ? "• " : "") + (doc.path ? doc.path.replace(Desk.home + "/", "~/") : "Not saved yet")
                        color: doc.modified ? Theme.accent : Theme.textMuted
                        font.family: Theme.face; font.pixelSize: Theme.sizeXs
                    }
                }
            }
            Capsule {
                id: look
                anchors.right: parent.right
                ToolButton { glyph: "minus"; tip: "Smaller"; onClicked: win.size = Math.max(8, win.size - 1) }
                ToolButton { glyph: "plus"; tip: "Larger"; onClicked: win.size = Math.min(32, win.size + 1) }
                ToolButton { glyph: "rows"; tip: win.wrap ? "Long lines are wrapped" : "Long lines run on"; on: win.wrap; onClicked: win.wrap = !win.wrap }
            }
        }

        // ── what there is to know about this file ──────────────────
        Column {
            id: notices
            anchors { top: bar.bottom; topMargin: 8; left: parent.left; right: parent.right; leftMargin: 10; rightMargin: 10 }
            spacing: 6
            component Notice: Item {
                id: n
                property string words: ""
                default property alias acts: acts.data
                width: parent.width
                height: visible ? 36 : 0
                Glass { radius: 18; clarity: 0.4; fixed: true }
                Text {
                    anchors { left: parent.left; leftMargin: 18; right: acts.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    elide: Text.ElideRight
                    text: n.words
                    color: Theme.accent
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Normal
                }
                Row { id: acts; spacing: 6; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } }
            }
            Notice { visible: win.locked; words: doc.readOnly }
            Notice {
                visible: doc.hasDraft
                words: "This was being edited when it was last closed, and not saved"
                HudButton { implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "Forget it"; onClicked: doc.dropDraft() }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: "Bring it back"; onClicked: doc.takeDraft() }
            }
            Notice {
                visible: doc.outside !== ""
                words: doc.outside === "gone" ? "The file has gone from the disk. What you see is the only copy" : "Somebody else has changed this file since it was opened"
                HudButton { visible: doc.outside !== "gone"; implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "Take theirs"
                            onClicked: win.ask({ title: "Take what is on the disk?", text: "What you changed here since is lost.",
                                                 buttons: [{ t: "Hold to take it", a: "y", hold: true }], then: function (a) { if (a) { doc.forget(); win.load(doc.path) } } }) }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: "Save mine"; onClicked: win.save(null, true) }
            }
            Item {
                id: finder
                visible: false
                width: parent.width
                height: visible ? 40 : 0
                Glass { radius: 20; clarity: 0.4; fixed: true }
                property bool matchCase: false
                readonly property int hits: visible ? (text.length, doc.countOf(what.text, matchCase)) : 0
                function begin() {
                    visible = true
                    if (text.selectedText && text.selectedText.indexOf("\u2029") < 0) what.text = text.selectedText
                    what.focusInput(); what.selectRange(0, what.text.length)
                }
                function end() { visible = false; text.forceActiveFocus() }
                Row {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    HudField { id: what; width: Math.min(220, win.width * 0.26); label: "Find"; onAccepted: win.seek(false); onEscaped: finder.end()
                               onEdited: function () { if (finder.visible) win.seek(false, win.page.selectionStart) } }
                    Text { width: 52; anchors.verticalCenter: parent.verticalCenter; text: what.text ? finder.hits + (finder.hits === 1 ? " hit" : " hits") : ""
                           color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                    ToolButton { implicitHeight: 27; glyph: "up"; onClicked: win.seek(true) }
                    ToolButton { implicitHeight: 27; glyph: "below"; onClicked: win.seek(false) }
                    HudButton { text: "Aa"; variant: finder.matchCase ? "solid" : "outline"; onClicked: finder.matchCase = !finder.matchCase }
                    HudField { id: instead; visible: !win.locked && win.width > 640; width: Math.min(200, win.width * 0.22); label: "With"; onAccepted: win.replaceOne(); onEscaped: finder.end() }
                    HudButton { visible: instead.visible; text: "Replace"; enabled: finder.hits > 0; onClicked: win.replaceOne() }
                    HudButton { visible: instead.visible && win.width > 760; text: "All"; enabled: finder.hits > 0
                                onClicked: win.say(doc.replaceAll(what.text, instead.text, finder.matchCase) + " replaced", "Undo", function () { text.undo() }) }
                }
            }
        }

        Capsule {
            id: foot
            anchors { right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 10 }
            implicitHeight: 28
            pad: 14
            spacing: 14
            Text {
                readonly property var w: (win.page.length, doc.where(win.page.cursorPosition))
                text: "Line " + (w.line || 1) + ", column " + (w.column || 1)
                      + (win.page.selectedText ? "   " + win.page.selectedText.length + " selected" : "")
                color: Theme.accent
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
            Text {
                text: doc.about
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
        }
    }
    front: FilePicker { id: picker; anchors.fill: parent
                 onVisibleChanged: if (!visible) text.forceActiveFocus() }
}
