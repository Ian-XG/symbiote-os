import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* A word processor. The document is src/office/Paper, the sheets one sees
   are src/office/PaperView, and this is what floats over them. */
AppWindow {
    id: win
    width: 1060
    height: 760
    minimumWidth: 560
    title: (file.modified ? "• " : "") + file.name
    extra: picker.visible
    thins: false

    property alias paper: file
    property alias view: view
    property bool side: Desk.recall("writer/side", false)
    property bool contents: Desk.recall("writer/contents", false)
    /** On a dark desktop the paper is dark too, unless told otherwise. */
    property bool whitePaper: Desk.recall("writer/whitePaper", false)
    property bool still: false          // writing without sheets, and nothing else to see
    property real zoom: 1
    property bool fitted: true
    onSideChanged: Desk.remember("writer/side", side)
    onContentsChanged: Desk.remember("writer/contents", contents)
    onWhitePaperChanged: Desk.remember("writer/whitePaper", whitePaper)

    readonly property var h: file.here
    readonly property real leftRoom: contents && !still && width > 760 ? 226 : 0
    readonly property real rightRoom: side && !still && width > 760 ? 268 : 0
    readonly property color desk: Theme.dark ? "#0a0a0a" : "#f3f3f3"

    Parts.Paper { id: file; smart: Desk.recall("writer/smart", true); onSmartChanged: Desk.remember("writer/smart", smart) }
    Component.onCompleted: {
        if (Host.args.length) {
            load(Desk.toPath(Host.args[0]))
            for (var i = 1; i < Math.min(Host.args.length, 12); i++) Desk.app("writer", [Desk.toPath(Host.args[i])])
        }
        if (Host.draft) file.takeDraft(Host.draft)
        view.forceActiveFocus()
    }

    // ── files ──────────────────────────────────────────────────
    readonly property var kinds: ["docx", "txt", "md", "html", "htm", "odt", "rtf", "doc", "pages"]
    function load(path) {
        var no = file.load(path)
        if (no) return ask({ title: "It could not be opened", text: Desk.nameOf(path) + ": " + no + ".\nThe file has not been touched." })
        flick.contentY = 0
        view.forceActiveFocus()
    }
    /** Writer keeps everything in .docx only; the others are copies of the words. */
    function keeps(path) { return /\.docx$/i.test(path) }
    /** And these are only read: what is saved is a .docx next to them. */
    function older(path) { return /\.(odt|ott|rtf|doc|dot|pages)$/i.test(path) }
    function save(next, anyway, known) {
        if (!file.path || older(file.path)) return saveAs(next)
        if (!keeps(file.path)) return ask({ title: "Save as a Writer document?", text: "“" + file.name + "” can hold the words, but not the pages and all of how they look.",
            buttons: [{ t: "Keep the format", a: "plain" }, { t: "Save as .docx…", a: "as", solid: true }],
            then: function (a) { if (a === "as") win.saveAs(next); else if (a === "plain") win.write(next, anyway) } })
        if (file.losses.length && !known)
            return ask({ title: "Some of it cannot be kept", text: "“" + file.name + "” has things in it that Writer does not know. Saving over it leaves these out:\n\n• " + file.losses.slice(0, 7).join("\n• "),
                         buttons: [{ t: "Save over it", a: "over" }, { t: "Save a copy…", a: "as", solid: true }],
                         then: function (a) { if (a === "as") win.saveAs(next); else if (a === "over") win.write(next, anyway) } })
        write(next, anyway)
    }
    function write(next, anyway) {
        var no = file.save("", anyway === true)
        if (no === "changed")
            return ask({ title: "The file on the disk is not the one you opened", text: "Somebody else has changed it, or it has gone. Saving puts yours in its place.",
                         buttons: [{ t: "Save as…", a: "as" }, { t: "Save mine", a: "save", solid: true }],
                         then: function (a) { if (a === "save") win.write(next, true); else if (a === "as") win.saveAs(next) } })
        if (no) return ask({ title: "It was not saved", text: no + ".\nWhat you wrote is still here, and "
                          + (file.keepDraft() ? "a copy is kept aside." : "there is no room for a copy: leave this open."),
                             buttons: [{ t: "Save as…", a: "as", solid: true }], then: function (a) { if (a) win.saveAs(next) } })
        if (next) next(); else say("Saved")
    }
    function stem(name) { return name.replace(/\.[^.]*$/, "") }
    function saveAs(next) {
        picker.pick({ title: "Save as", save: true, name: file.path ? stem(file.name) + ".docx" : (file.outline.length ? file.outline[0].t.slice(0, 60).replace(/[\/\n]/g, " ") : "Untitled") + ".docx",
                      folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) {
                          if (!/\.(docx|txt|md|html?)$/i.test(p)) p += ".docx"
                          var no = file.save(p, true)
                          if (no) win.ask({ title: "It was not saved", text: no + ".\nWhat you wrote is still here." })
                          else if (next) next(); else win.say("Saved as " + file.name)
                          view.forceActiveFocus()
                      } })
    }
    function exportAs(kind) {
        picker.pick({ title: "Export", save: true, name: stem(file.name) + "." + kind, folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) {
                          if (!/\.(pdf|docx|txt|md|html?)$/i.test(p)) p += "." + kind
                          if (p === file.path) return win.say("That is the file being worked on. Give the copy another name")
                          var no = file.exportTo(p)
                          if (no) win.say(no); else win.say("Exported " + Desk.nameOf(p), "Open", function () { Desk.open(p) })
                          view.forceActiveFocus()
                      } })
    }
    function open() {
        picker.pick({ title: "Open", folder: file.path ? Desk.parentOf(file.path) : Desk.home, only: kinds,
                      then: function (p) { if (!file.blank) Desk.app("writer", [p]); else win.load(p); view.forceActiveFocus() } })
    }
    function putOnPaper() {
        toPaper({ title: file.name || "Untitled", pdf: function () { win.exportAs("pdf") }, send: function (how) { return file.print(how) } })
    }
    function leaving(next) {
        if (!file.modified) return next()
        ask({ title: "Save “" + file.name + "” first?", text: "It has changes that are not on the disk.",
              buttons: [{ t: "Don't save", a: "no" }, { t: "Save", a: "yes", solid: true }],
              then: function (a) { if (a === "yes") win.save(next); else if (a === "no") { file.forget(); next() } } })
    }
    property bool sure: false
    onClosing: function (e) {
        if (sure || !file.modified) return
        e.accepted = false
        leaving(function () { win.sure = true; win.close() })
    }
    function begin(which) {
        leaving(function () { file.fill(which); flick.contentY = 0; view.forceActiveFocus() })
    }

    // ── what is asked for ──────────────────────────────────────
    function picture() {
        picker.pick({ title: "A picture", folder: Desk.isFolder(Desk.home + "/Pictures") ? Desk.home + "/Pictures" : Desk.home,
                      only: ["png", "jpg", "jpeg", "webp", "gif", "bmp"],
                      then: function (p) { win.say(file.insertPicture(p)); view.forceActiveFocus() } })
    }
    function link() {
        ask({ title: h.link ? "Change the link" : "Link", field: "https://", value: h.link || "",
              buttons: (h.link ? [{ t: "Remove", a: "no" }] : []).concat([{ t: "Link", a: "yes", solid: true }]),
              then: function (a, t) {
                  if (a === "yes" && !t.trim()) return "Where to?"
                  if (a) file.act("link", a === "yes" ? t : "")
                  view.forceActiveFocus()
                  return ""
              } })
    }
    function remark() {
        if (!h.selection) return say("Select what the comment is about first")
        ask({ title: "Comment", field: "What do you want to say?", buttons: [{ t: "Add", a: "yes", solid: true }],
              then: function (a, t) { if (a) { file.act("remark", t); win.contents = true } view.forceActiveFocus(); return "" } })
    }
    function matchStyle() {
        ask({ title: "Change “" + h.styleName + "” to this?", text: "Every paragraph of that style will look like the one the caret is in.",
              buttons: [{ t: "Change it", a: "y", solid: true }],
              then: function (a) {
                  if (a) file.changeStyle(h.style, { font: h.font, size: h.size, bold: h.bold, italic: h.italic, color: h.color, before: h.before, after: h.after, line: h.line, align: h.align })
                  view.forceActiveFocus()
              } })
    }
    function shortcuts() {
        ask({ title: "Shortcuts", rows: [
            { t: "Styles", v: "Ctrl+Alt+1, 2, 3 headings, Ctrl+Alt+0 body" }, { t: "Letters", v: "Ctrl+B, I, U; Ctrl+[ and ] for size; Ctrl+Space plain" },
            { t: "Align", v: "Ctrl+L, E, R, J" }, { t: "Lists", v: "Ctrl+Shift+8 bullets, Ctrl+Shift+7 numbers" },
            { t: "Insert", v: "Ctrl+K link, Ctrl+Enter new page" }, { t: "Remarks", v: "Ctrl+Alt+F footnote, Ctrl+Alt+M comment" },
            { t: "Find", v: "Ctrl+F, F3; Ctrl+H with replace" }, { t: "Look", v: "F8 contents, F9 only words, F10 inspector" },
            { t: "While typing", v: "“# ” heading, “- ” list, “1. ” numbers, “> ” quote, “``` ” code, “---” line" }] })
    }
    function words() {
        var c = file.counts
        ask({ title: "Count", rows: [{ t: "Words", v: c.words }, { t: "Letters", v: c.letters }, { t: "Pages", v: c.pages }, { t: "Reading", v: c.words < 230 ? "Under a minute" : Math.round(c.words / 230) + " min" }] })
    }

    component Key: Shortcut { enabled: !win.modal && !finder.busy }
    Key { sequences: ["Ctrl+S"]; onActivated: win.save() }
    Key { sequences: ["Ctrl+Shift+S"]; onActivated: win.saveAs() }
    Key { sequences: ["Ctrl+O"]; onActivated: win.open() }
    Key { sequences: ["Ctrl+N"]; onActivated: Desk.app("writer", []) }
    Key { sequences: ["Ctrl+P"]; onActivated: win.putOnPaper() }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+F"]; onActivated: finder.begin(false) }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+H"]; onActivated: finder.begin(true) }
    Shortcut { enabled: !win.modal; sequences: ["F3"]; onActivated: file.seek(false) }
    Shortcut { enabled: !win.modal; sequences: ["Shift+F3"]; onActivated: file.seek(true) }
    Key { sequences: ["Ctrl++", "Ctrl+="]; onActivated: win.setZoom(win.zoom * 1.1) }
    Key { sequences: ["Ctrl+-"]; onActivated: win.setZoom(win.zoom / 1.1) }
    Key { sequences: ["Ctrl+0"]; onActivated: win.setZoom(1) }
    Key { sequences: ["F8"]; onActivated: win.contents = !win.contents }
    Key { sequences: ["F9"]; onActivated: win.calm() }
    Key { sequences: ["F10"]; onActivated: win.side = !win.side }
    Key { sequences: ["F1"]; onActivated: win.shortcuts() }
    Key { sequences: ["Ctrl+B"]; onActivated: file.act("bold") }
    Key { sequences: ["Ctrl+I"]; onActivated: file.act("italic") }
    Key { sequences: ["Ctrl+U"]; onActivated: file.act("underline") }
    Key { sequences: ["Ctrl+."]; onActivated: file.act("sup") }
    Key { sequences: ["Ctrl+,"]; onActivated: file.act("sub") }
    Key { sequences: ["Ctrl+Space"]; onActivated: file.act("plain") }
    Key { sequences: ["Ctrl+]"]; onActivated: file.act("larger") }
    Key { sequences: ["Ctrl+["]; onActivated: file.act("smaller") }
    Key { sequences: ["Ctrl+L"]; onActivated: file.act("align", "left") }
    Key { sequences: ["Ctrl+E"]; onActivated: file.act("align", "center") }
    Key { sequences: ["Ctrl+R"]; onActivated: file.act("align", "right") }
    Key { sequences: ["Ctrl+J"]; onActivated: file.act("align", "justify") }
    Key { sequences: ["Ctrl+Shift+8", "Ctrl+*"]; onActivated: file.act("bullets") }
    Key { sequences: ["Ctrl+Shift+7", "Ctrl+&"]; onActivated: file.act("numbers") }
    Key { sequences: ["Ctrl+Alt+0"]; onActivated: file.act("style", "Normal") }
    Key { sequences: ["Ctrl+Alt+1"]; onActivated: file.act("style", "Heading1") }
    Key { sequences: ["Ctrl+Alt+2"]; onActivated: file.act("style", "Heading2") }
    Key { sequences: ["Ctrl+Alt+3"]; onActivated: file.act("style", "Heading3") }
    Key { sequences: ["Ctrl+Alt+F"]; onActivated: file.act("note") }
    Key { sequences: ["Ctrl+Alt+M"]; onActivated: win.remark() }
    Key { sequences: ["Ctrl+K"]; onActivated: win.link() }

    function setZoom(z) { fitted = false; zoom = Math.max(0.3, Math.min(4, z)) }
    /** As large as fits, and no larger than on paper. */
    readonly property real fit: Math.max(0.3, Math.min(1.15, (view.width - 56) / Math.max(1, view.sheetWidth)))
    function calm() { still = !still; file.sheets = !still; view.forceActiveFocus(); if (still) say("Only the words. F9 brings the pages back") }

    // ── the sheets ─────────────────────────────────────────────
    Rectangle { anchors { fill: parent; margins: win.filling ? 0 : 1 } radius: win.filling ? 0 : 15; color: win.still ? Theme.paper : win.desk }
    Flickable {
        id: flick
        anchors { fill: parent; margins: 1; leftMargin: 1 + win.leftRoom; rightMargin: 1 + win.rightRoom }
        interactive: false
        contentHeight: view.contentHeight
        contentWidth: view.contentWidth
        clip: true
        function clampY(v) { return Math.max(0, Math.min(Math.max(0, contentHeight - height), v)) }
        function clampX(v) { return Math.max(0, Math.min(Math.max(0, contentWidth - width), v)) }
        onContentHeightChanged: if (contentY > clampY(contentY)) contentY = clampY(contentY)
        onContentWidthChanged: if (contentX > clampX(contentX)) contentX = clampX(contentX)
        Behavior on anchors.leftMargin { NumberAnimation { duration: Prefs.dur(180); easing.type: Theme.easeOut } }
        Behavior on anchors.rightMargin { NumberAnimation { duration: Prefs.dur(180); easing.type: Theme.easeOut } }
    }
    Parts.PaperView {
        id: view
        anchors.fill: flick
        paper: file
        focus: true
        clip: true
        zoom: win.fitted ? win.fit : win.zoom
        onZoomChanged: win.zoom = zoom
        roomAbove: win.still ? 70 : win.top + 14 + (notices.height ? notices.height + 8 : 0)
        scrollY: flick.contentY
        scrollX: flick.contentX
        dark: Theme.dark && (win.still || !win.whitePaper)
        onWants: function (y, x) { flick.contentY = flick.clampY(y); flick.contentX = flick.clampX(x) }
        onLinkPressed: function (href) {
            if (href[0] === "#") return file.goMark(href.slice(1))
            // Only the web and mail: a document has no business starting a program.
            if (!/^(https?:\/\/|mailto:)/i.test(href)) return win.say("This leads to neither the web nor mail, so it stays shut")
            win.ask({ title: "Open this link?", text: href, buttons: [{ t: "Open", a: "y", solid: true }], then: function (a) { if (a) Qt.openUrlExternally(href) } })
        }
        onMenuAsked: function (x, y) { win.context(x, y) }
        onEscaped: if (finder.visible) finder.end(); else if (win.still) win.calm()
        WheelHandler {
            acceptedModifiers: Qt.NoModifier
            onWheel: function (e) {
                flick.contentY = flick.clampY(flick.contentY - (e.pixelDelta.y || e.angleDelta.y * 0.7))
                flick.contentX = flick.clampX(flick.contentX - (e.pixelDelta.x || e.angleDelta.x * 0.7))
            }
        }
        WheelHandler { acceptedModifiers: Qt.ShiftModifier; onWheel: function (e) { flick.contentX = flick.clampX(flick.contentX - e.angleDelta.y * 0.7) } }
        WheelHandler { acceptedModifiers: Qt.ControlModifier; onWheel: function (e) { win.setZoom(win.zoom * (e.angleDelta.y > 0 ? 1.08 : 1 / 1.08)) } }
        Rectangle {
            id: caret
            property bool lit: true
            visible: view.caretShown && lit && !win.modal
            x: view.caret.x; y: view.caret.y; width: view.caret.width; height: view.caret.height
            color: view.dark ? "#ffffff" : "#000000"
            Timer { id: beat; interval: 530; repeat: true; running: view.caretShown; onTriggered: caret.lit = !caret.lit }
        }
        onCaretChanged: { caret.lit = true; if (beat.running) beat.restart() }
        DropArea {
            anchors.fill: parent
            keys: ["text/uri-list"]
            onDropped: function (d) {
                d.accept(Qt.CopyAction)
                view.placeAt(d.x, d.y)
                var p = Desk.toPaths(d.urls)
                for (var i = 0; i < Math.min(p.length, 20); i++) {
                    if (/\.(png|jpe?g|webp|gif|bmp)$/i.test(p[i])) win.say(file.insertPicture(p[i]))
                    else if (win.kinds.indexOf(p[i].split(".").pop().toLowerCase()) >= 0) { if (file.blank) win.load(p[i]); else Desk.app("writer", [p[i]]) }
                }
                view.forceActiveFocus()
            }
        }
    }
    Scroller { flick: flick; z: 2; anchors { right: flick.right; rightMargin: 3; top: flick.top; topMargin: win.top; bottom: flick.bottom; bottomMargin: 18 } }
    Scroller { flick: flick; across: true; anchors { bottom: flick.bottom; bottomMargin: 2; left: flick.left; right: flick.right; rightMargin: 14 } }
    // The sheets thin out under the bar.
    Rectangle {
        x: 1; y: 1
        width: parent.width - 2; height: win.top + 6
        radius: win.filling ? 0 : 15
        visible: !win.still
        gradient: Gradient {
            GradientStop { position: 0; color: Qt.rgba(win.desk.r, win.desk.g, win.desk.b, 0.97) }
            GradientStop { position: 0.55; color: Qt.rgba(win.desk.r, win.desk.g, win.desk.b, 0.72) }
            GradientStop { position: 1; color: Qt.rgba(win.desk.r, win.desk.g, win.desk.b, 0) }
        }
    }

    // ── menus ──────────────────────────────────────────────────
    function context(x, y) {
        var t = h.table === true
        var m = [{ label: "Cut", action: "cut", enabled: h.selection }, { label: "Copy", action: "copy", enabled: h.selection },
                 { label: "Paste", action: "paste", enabled: file.canPaste() }, { label: "Paste only the words", action: "pastePlain", enabled: file.canPaste() }, { separator: true }]
        if (t) m = m.concat([{ label: "Row above", action: "do:rowAbove" }, { label: "Row below", action: "do:rowBelow" },
                             { label: "Column left", action: "do:colLeft" }, { label: "Column right", action: "do:colRight" },
                             { label: "Join cells", action: "do:merge", enabled: h.cells === true }, { label: "Split cell", action: "do:split", enabled: h.spans === true },
                             { label: "Select the row", action: "do:selectRow" }, { label: "Select the column", action: "do:selectColumn" },
                             { label: "Remove row", action: "do:deleteRow" }, { label: "Remove column", action: "do:deleteColumn" },
                             { label: "Remove table", action: "do:deleteTable" }, { separator: true }])
        if (h.toc) m.push({ label: "Update the contents", action: "do:updateToc" }, { separator: true })
        if (h.list) m.push({ label: "Count from here", action: "do:restart", enabled: h.list === "numbers" }, { separator: true })
        if (file.changes) m.push({ label: "Accept this change", action: "do:accept" }, { label: "Reject this change", action: "do:reject" }, { separator: true })
        m.push({ label: h.link ? "Change the link…" : "Link…", action: "link" }, { label: "Comment…", action: "remark", enabled: h.selection },
               { separator: true }, { label: "Select all", action: "do:selectAll" })
        popup(view, x, y, m)
    }
    onPicked: function (a) {
        if (a.indexOf("do:") === 0) file.act(a.slice(3))
        else if (a.indexOf("style:") === 0) file.act("style", a.slice(6))
        else if (a.indexOf("new:") === 0) return begin(a.slice(4))
        else if (a.indexOf("export:") === 0) return exportAs(a.slice(7))
        else switch (a) {
        case "cut": file.copy(true); break
        case "copy": file.copy(false); break
        case "paste": file.paste(false); break
        case "pastePlain": file.paste(true); break
        case "link": return link()
        case "remark": return remark()
        case "picture": return picture()
        case "table": return grid.open(insert.mapToItem(null, 15, 0).x, 54)
        case "pageField": file.act("field", "PAGE"); break
        case "open": return open()
        case "new": return Desk.app("writer", [])
        case "save": return save()
        case "saveAs": return saveAs()
        case "print": return putOnPaper()
        case "calm": return calm()
        case "white": whitePaper = !whitePaper; break
        case "smart": file.smart = !file.smart; break
        case "words": return words()
        case "shortcuts": return shortcuts()
        case "files": Desk.app("files", ["--select", file.path]); break
        case "title": return ask({ title: "Title of the document", field: "What is it called?", value: file.titleOf(), buttons: [{ t: "Set", a: "y", solid: true }],
                                   then: function (b, t) { if (b) file.act("title", t); view.forceActiveFocus(); return "" } })
        }
        view.forceActiveFocus()
    }

    chrome: Item {
        anchors.fill: parent
        Item {
            id: bar
            anchors { left: parent.left; leftMargin: 10; right: parent.right; rightMargin: win.controls + 10; top: parent.top; topMargin: 10 }
            height: 36
            opacity: win.still && !near.hovered ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durMed) } }
            HoverHandler { id: near; margin: 20 }
            Capsule {
                id: fileCap
                ToolButton {
                    id: more
                    glyph: "more"; tip: "File and more"
                    onClicked: win.popup(more, 0, 36, [
                        { label: "New window", action: "new" }, { label: "Open…", action: "open" }, { separator: true },
                        { label: "Save", action: "save" }, { label: "Save as…", action: "saveAs" },
                        { label: "Export as PDF…", action: "export:pdf" }, { label: "Export as Markdown…", action: "export:md" },
                        { label: "Export as web page…", action: "export:html" }, { label: "Export only the words…", action: "export:txt" },
                        { label: "Print…", action: "print" }, { separator: true },
                        { label: "Only the words", action: "calm" },
                        { label: win.whitePaper ? "Dark paper" : "White paper", action: "white", enabled: Theme.dark },
                        { label: file.smart ? "Leave my typing alone" : "Help while typing", action: "smart" }, { separator: true },
                        { label: "Accept all changes", action: "do:acceptAll", enabled: file.changes > 0 }, { label: "Reject all changes", action: "do:rejectAll", enabled: file.changes > 0 },
                        { label: "Title…", action: "title" }, { label: "Count…", action: "words" }, { label: "Show in Files", action: "files", enabled: file.path !== "" },
                        { label: "Shortcuts…", action: "shortcuts" }])
                }
                ToolButton { glyph: "rows"; tip: "Contents  F8"; on: win.contents; onClicked: win.contents = !win.contents }
                ToolButton { glyph: "save"; tip: "Save  Ctrl+S"; enabled: file.modified || !file.path; onClicked: win.save() }
            }
            Capsule {
                id: change
                anchors { left: fileCap.right; leftMargin: 8 }
                ToolButton { glyph: "undo"; tip: "Undo  Ctrl+Z"; enabled: win.h.canUndo === true; onClicked: { file.undo(); view.forceActiveFocus() } }
                ToolButton { glyph: "redo"; tip: "Redo  Ctrl+Shift+Z"; enabled: win.h.canRedo === true; onClicked: { file.redo(); view.forceActiveFocus() } }
            }
            Item {
                anchors { left: change.right; leftMargin: 8; right: look.left; rightMargin: 8 }
                height: 36
                Capsule {
                    anchors.centerIn: parent
                    WriterPick {
                        id: stylePick
                        room: bar.width > 640 ? 78 : 56
                        text: win.h.styleName || "Body"
                        onClicked: {
                            var m = [], s = file.styles
                            for (var i = 0; i < s.length && i < 24; i++)
                                if (!/^(TOC|Header|FootnoteText)/.test(s[i].v)) m.push({ label: s[i].t, action: "style:" + s[i].v })
                            win.popup(stylePick, 0, 36, m)
                        }
                    }
                    ToolButton { glyph: "bold"; tip: "Bold  Ctrl+B"; on: win.h.bold === true; onClicked: { file.act("bold"); view.forceActiveFocus() } }
                    ToolButton { glyph: "italic"; tip: "Italic  Ctrl+I"; on: win.h.italic === true; onClicked: { file.act("italic"); view.forceActiveFocus() } }
                    ToolButton { visible: bar.width > 560; glyph: "underline"; tip: "Underline  Ctrl+U"; on: win.h.underline === true; onClicked: { file.act("underline"); view.forceActiveFocus() } }
                    ToolButton { visible: bar.width > 620; glyph: "bullets"; tip: "Bullets  Ctrl+Shift+8"; on: win.h.list === "bullets"; onClicked: { file.act("bullets"); view.forceActiveFocus() } }
                    ToolButton { visible: bar.width > 660; glyph: "numbers"; tip: "Numbers  Ctrl+Shift+7"; on: win.h.list === "numbers"; onClicked: { file.act("numbers"); view.forceActiveFocus() } }
                    ToolButton { visible: bar.width > 700; glyph: "link"; tip: "Link  Ctrl+K"; on: !!win.h.link; onClicked: win.link() }
                    ToolButton {
                        id: insert
                        glyph: "plus"; tip: "Insert"
                        onClicked: win.popup(insert, 0, 36, [
                            { label: "Table…", action: "table" }, { label: "Picture…", action: "picture" }, { label: "Link…", action: "link" },
                            { label: "Footnote", action: "do:note" }, { label: "Comment…", action: "remark", enabled: win.h.selection === true }, { separator: true },
                            { label: "New page", action: "do:pageBreak" }, { label: "New section", action: "do:section" }, { label: "Line", action: "do:rule" }, { separator: true },
                            { label: "Table of contents", action: "do:toc" }, { label: "Update the contents", action: "do:updateToc" },
                            { label: "Head of the page", action: "do:header" }, { label: "Foot of the page", action: "do:footer" }, { label: "Page number here", action: "pageField" }])
                    }
                }
            }
            Capsule {
                id: look
                anchors.right: parent.right
                ToolButton { glyph: "search"; tip: "Find  Ctrl+F"; on: finder.visible; onClicked: finder.visible ? finder.end() : finder.begin(false) }
                ToolButton { glyph: "panel"; tip: "Inspector  F10"; on: win.side; onClicked: win.side = !win.side }
            }
        }

        Column {
            id: notices
            anchors { top: bar.bottom; topMargin: 8; left: parent.left; right: parent.right; leftMargin: 10 + win.leftRoom; rightMargin: 10 + win.rightRoom }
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
            Notice {
                visible: file.hasDraft
                words: "This was being written when it was last closed, and not saved"
                HudButton { implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "Forget it"; onClicked: file.dropDraft() }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: "Bring it back"; onClicked: file.takeDraft() }
            }
            Notice {
                visible: file.losses.length > 0 && !hush
                property bool hush: false
                words: (win.older(file.path) ? "Not all of it came over. Here it is without: " : "Some of this file is not kept when it is saved: ") + file.losses.join(", ")
                HudButton { implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "All right"; onClicked: parent.parent.hush = true }
            }
            Notice {
                visible: win.h.where === "beside"
                words: "Writing beside the text"
                HudButton { implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "Page number"; onClicked: { file.act("field", "PAGE"); view.forceActiveFocus() } }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: "Back to the text"; onClicked: { file.act("text"); view.forceActiveFocus() } }
            }
            Item {
                id: finder
                visible: false
                property bool replaces: false
                property bool matchCase: false
                readonly property bool busy: visible && !view.activeFocus
                readonly property bool tight: replaces && width < 660   // Enter and F3 go on as well
                width: parent.width
                height: visible ? 40 : 0
                Glass { radius: 20; clarity: 0.4; fixed: true }
                function look() { file.find(what.text, matchCase, false) }
                function begin(r) {
                    visible = true
                    replaces = replaces || r
                    var s = file.selectedText()
                    if (s && s.indexOf("\n") < 0) what.text = s
                    finder.look()
                    what.focusInput(); what.selectRange(0, what.text.length)
                }
                function end() { visible = false; replaces = false; file.find("", false, false); view.forceActiveFocus() }
                Row {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    HudField { id: what; width: Math.min(200, finder.width * 0.3); label: "Find"; onAccepted: file.seek(false); onEscaped: finder.end()
                               onEdited: if (finder.visible) finder.look() }
                    Text { width: 58; visible: !finder.tight; anchors.verticalCenter: parent.verticalCenter
                           text: !what.text ? "" : !file.hits ? "None" : file.hit >= 0 ? (file.hit + 1) + " of " + file.hits : file.hits + (file.hits === 1 ? " hit" : " hits")
                           color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                    ToolButton { visible: !finder.tight; implicitHeight: 27; glyph: "up"; onClicked: file.seek(true) }
                    ToolButton { visible: !finder.tight; implicitHeight: 27; glyph: "below"; onClicked: file.seek(false) }
                    HudButton { text: "Aa"; variant: finder.matchCase ? "solid" : "outline"; onClicked: { finder.matchCase = !finder.matchCase; finder.look() } }
                    HudButton { visible: !finder.replaces && finder.width > 460; text: "Replace…"; variant: "ghost"; onClicked: { finder.replaces = true; instead.focusInput() } }
                    HudField { id: instead; visible: finder.replaces; width: Math.min(180, finder.width * 0.24); label: "With"; onAccepted: file.replaceOne(text); onEscaped: finder.end() }
                    HudButton { visible: finder.replaces && finder.width > 440; text: "Replace"; enabled: file.hits > 0; onClicked: file.replaceOne(instead.text) }
                    HudButton { visible: finder.replaces && finder.width > 490; text: "All"; enabled: file.hits > 0
                                onClicked: win.say(file.replaceAll(instead.text) + " replaced", "Undo", function () { file.undo() }) }
                }
            }
        }

        WriterOutline {
            visible: win.leftRoom > 0
            anchors { left: parent.left; leftMargin: 10; top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 10 }
            width: 212
            paper: file
            at: win.h, file.position()
            onWent: view.forceActiveFocus()
        }
        WriterInspector {
            visible: win.rightRoom > 0
            anchors { right: parent.right; rightMargin: 10; top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 10 }
            width: 254
            paper: file
            onAsked: function (w) { if (w === "matchStyle") win.matchStyle(); else view.forceActiveFocus() }
        }

        // ── to begin with ──────────────────────────────────────
        Item {
            id: start
            readonly property bool shown: file.blank && !win.still && !file.hasDraft && !win.modal && win.height > 520
            anchors { horizontalCenter: parent.horizontalCenter; horizontalCenterOffset: (win.leftRoom - win.rightRoom) / 2; bottom: parent.bottom; bottomMargin: 52 - (shown ? 0 : 12) }
            width: kinds.width + 40; height: 206
            opacity: shown ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durMed) } }
            Glass { radius: 22; clarity: 0.3; fixed: true }
            MouseArea { anchors.fill: parent }
            Text { x: 22; y: 15; text: "Start writing, or start from one of these"; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            Row {
                id: kinds
                x: 20; y: 42
                spacing: 16
                Repeater {
                    model: [{ v: "letter", t: "Letter" }, { v: "report", t: "Report" }, { v: "notes", t: "Notes" }]
                    Item {
                        id: kind
                        required property var modelData
                        width: 88; height: 148
                        Rectangle {
                            anchors { fill: paper; margins: -1 }
                            color: "transparent"
                            border.width: 1
                            border.color: over.hovered ? Theme.accent : Theme.hairline
                        }
                        Parts.PaperThumb { id: paper; width: 88; height: 124; kind: kind.modelData.v; dark: view.dark; scale: over.hovered && Prefs.motionMoves ? 1.03 : 1
                                           Behavior on scale { NumberAnimation { duration: Prefs.dur(Theme.durFast) } } }
                        Text { anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom }
                               text: kind.modelData.t; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                        HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: win.begin(kind.modelData.v) }
                    }
                }
            }
        }

        Capsule {
            id: name
            visible: !win.still
            anchors { left: parent.left; leftMargin: 14 + win.leftRoom; bottom: parent.bottom; bottomMargin: 10 }
            implicitHeight: 28
            pad: 14
            Text {
                width: Math.min(implicitWidth, win.width * 0.4)
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                text: (file.path ? file.name : "Not saved yet") + (file.modified && file.path ? "  ·  not saved" : "")
                color: file.modified ? Theme.accent : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
        }
        Capsule {
            id: foot
            anchors { right: parent.right; rightMargin: 14 + win.rightRoom; bottom: parent.bottom; bottomMargin: 10 }
            implicitHeight: 28
            pad: 14
            spacing: 14
            opacity: win.still ? 0.6 : 1
            component Fact: Text { color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs; anchors.verticalCenter: parent ? parent.verticalCenter : undefined }
            Fact { visible: !win.still; text: "Page " + view.page + " of " + (file.counts.pages || 1); color: Theme.accent }
            Fact { text: (file.counts.words || 0) + (file.counts.words === 1 ? " word" : " words")
                   TapHandler { onTapped: win.words() } HoverHandler { cursorShape: Qt.PointingHandCursor } }
            Fact { visible: !win.still; text: Math.round(view.zoom * 100) + " %"
                   TapHandler { onTapped: { if (win.fitted) win.setZoom(1); else win.fitted = true } } HoverHandler { cursorShape: Qt.PointingHandCursor } }
        }
    }
    front: Item {
        anchors.fill: parent
        FilePicker { id: picker; anchors.fill: parent; onVisibleChanged: if (!visible) view.forceActiveFocus() }
        WriterGrid { id: grid; onPicked: function (r, c) { file.insertTable(r, c); view.forceActiveFocus() } onClosed: view.forceActiveFocus() }
    }
}
