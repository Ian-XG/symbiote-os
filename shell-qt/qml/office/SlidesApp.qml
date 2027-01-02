import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Slides. What a deck is, how it is drawn and how it is read and written is in
   src/office/Deck*.cpp; here are the window and the hands. */
AppWindow {
    id: win
    width: 1180
    height: 760
    title: (file.modified ? "• " : "") + (file.name || "Slides")
    extra: picker.visible || chooser.visible

    property bool side: Desk.recall("slides/side", true)
    property bool noted: Desk.recall("slides/notes", false)
    onSideChanged: Desk.remember("slides/side", side)
    onNotedChanged: Desk.remember("slides/notes", noted)
    readonly property int stripWide: 176
    readonly property int sideWide: side ? 250 : 0
    property int into: 0             // the place a picture is chosen for

    Parts.Deck { id: file }
    Component.onCompleted: {
        if (Host.args.length) {
            load(Desk.toPath(Host.args[0]))
            for (var i = 1; i < Math.min(Host.args.length, 8); i++) Desk.app("slides", [Desk.toPath(Host.args[i])])
        } else if (!file.hasDraft && !Host.draft) chooser.mode = "start"
        if (Host.draft) file.takeDraft(Host.draft)
        canvas.forceActiveFocus()
    }

    // ── the file ───────────────────────────────────────────────
    function load(path) {
        var no = file.load(path)
        if (no) return ask({ title: "It could not be opened", text: no })
        chooser.mode = ""
        canvas.zoom = 0
        canvas.forceActiveFocus()
        return ""
    }
    function save(next, anyway, known) {
        if (!file.path || older(file.path)) return saveAs(next)
        if (file.losses.length && !known)
            return ask({ title: "Some of it would be lost", text: "This is in the file, but Slides cannot write it:\n– " + file.losses.join("\n– ") + "\nA copy leaves the file as it is.",
                         buttons: [{ t: "Save anyway", a: "save" }, { t: "Save a copy…", a: "as", solid: true }],
                         then: function (a) { if (a === "save") win.save(next, anyway, true); else if (a === "as") win.saveAs(next) } })
        var no = file.save("", anyway === true)
        if (no === "changed")
            return ask({ title: "Somebody else has changed this file", text: "Since it was opened here. Saving replaces what they made with what you see.",
                         buttons: [{ t: "Save a copy…", a: "as" }, { t: "Save mine", a: "save", solid: true }],
                         then: function (a) { if (a === "save") win.save(next, true, true); else if (a === "as") win.saveAs(next) } })
        if (no) return ask({ title: "It was not saved", text: no + "\nWhat you made is still here, and "
                          + (file.keepDraft() ? "a copy is kept aside." : "there is no room for a copy: leave this open."), buttons: [{ t: "Save as…", a: "as", solid: true }], then: function (a) { if (a) win.saveAs(next) } })
        if (next) next(); else say("Saved")
    }
    /** Kinds that are opened here and not written: what is saved is a .pptx next to them. */
    function older(path) { return /\.(odp|otp|ppt|pps|pot|key)$/i.test(path) }
    function plainName() { return file.name ? file.name.replace(/\.[^.]*$/, "") : (file.titleOf(0) || "Presentation").replace(/[\/\\:*?"<>|\n]/g, " ").slice(0, 60).trim() }
    function saveAs(next) {
        picker.pick({ title: "Save as", save: true, name: plainName() + ".pptx", folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) {
                          if (!/\.(pptx|ppsx|potx)$/i.test(p)) p += ".pptx"
                          var no = file.save(p, true)
                          if (no) win.say(no); else if (next) next(); else win.say("Saved as " + file.name)
                          canvas.forceActiveFocus()
                      } })
    }
    function exportAs(kind) {
        if (kind === "pngs")
            return picker.pick({ title: "A picture of each slide, into the folder of this name", save: true, name: plainName() + ".png", folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                                 then: function (p) { win.say(file.exportPictures(Desk.parentOf(p), 1920) || file.count + (file.count === 1 ? " picture" : " pictures") + " written") } })
        picker.pick({ title: kind === "pdf" ? "Export as PDF" : "This slide as a picture", save: true, name: plainName() + (kind === "pdf" ? ".pdf" : " " + (file.current + 1) + ".png"), folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) { if (!/\.(pdf|png|jpe?g)$/i.test(p)) p += "." + kind; win.say(file.exportTo(p) || "Written", "Show", function () { Desk.app("files", ["--select", p]) }) } })
    }
    function leaving(next) {
        if (!file.modified) return next()
        ask({ title: "Save “" + (file.name || "this presentation") + "” first?", text: "It has changes that are not on the disk.",
              buttons: [{ t: "Don't save", a: "no" }, { t: "Save", a: "yes", solid: true }],
              then: function (a) { if (a === "yes") win.save(next); else if (a === "no") { file.forget(); next() } } })
    }
    function putOnPaper() { toPaper({ title: file.name || "Untitled", landscape: true, pdf: function () { win.exportAs("pdf") }, send: function (how) { return file.print(how) } }) }
    property bool sure: false
    onClosing: function (e) {
        if (sure || !file.modified) return
        e.accepted = false
        leaving(function () { win.sure = true; win.close() })
    }
    function open() {
        picker.pick({ title: "Open", only: ["pptx", "ppsx", "potx", "pptm", "odp", "ppt", "pps", "key"], folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) { if (file.untouched) win.load(p); else Desk.app("slides", [p]); canvas.forceActiveFocus() } })
    }
    function picture(to) {
        picker.pick({ title: "A picture", only: ["png", "jpg", "jpeg", "svg", "gif", "webp", "bmp", "tif", "tiff"], folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) {
                          if (to === "ground") file.groundPicture(p); else win.say(file.addPicture(p))
                          canvas.forceActiveFocus()
                      } })
    }
    function present(from, notes) { file.stopWriting(); say(show.begin(from, notes)) }

    // ── keys that are the window's, whatever is in hand ────────
    component Key: Shortcut { enabled: !win.modal && !show.running }
    Key { sequences: ["Ctrl+S"]; onActivated: win.save() }
    Key { sequences: ["Ctrl+Shift+S"]; onActivated: win.saveAs() }
    Key { sequences: ["Ctrl+O"]; onActivated: win.open() }
    Key { sequences: ["Ctrl+N"]; onActivated: Desk.app("slides", []) }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+P"]; onActivated: win.putOnPaper() }
    Key { sequences: ["Ctrl+Shift+E"]; onActivated: win.exportAs("pdf") }
    Key { sequences: ["Ctrl+M", "Ctrl+Shift+N"]; onActivated: file.addSlide() }
    Key { sequences: ["F5"]; onActivated: win.present(0, false) }
    Key { sequences: ["Shift+F5"]; onActivated: win.present(file.current, false) }
    Key { sequences: ["Ctrl+F5"]; onActivated: win.present(file.current, true) }
    Key { sequences: ["Ctrl+F"]; onActivated: finder.begin() }
    Key { sequences: ["Ctrl++", "Ctrl+="]; onActivated: canvas.zoom = Math.min(8, canvas.shownZoom * 1.25) }
    Key { sequences: ["Ctrl+-"]; onActivated: canvas.zoom = Math.max(0.1, canvas.shownZoom / 1.25) }
    Key { sequences: ["Ctrl+0"]; onActivated: canvas.zoom = 0 }
    Key { sequences: ["Ctrl+K"]; onActivated: if (file.sel.n) panel.link(file.writing) }
    Key { sequences: ["F9"]; onActivated: win.noted = !win.noted }
    Shortcut { enabled: chooser.visible; sequences: ["Escape"]; onActivated: { chooser.mode = ""; canvas.forceActiveFocus() } }

    // ── the slide being worked on ──────────────────────────────
    Rectangle { anchors { fill: parent; margins: 1 } radius: 12; color: Theme.tint(Theme.dark ? 0.03 : 0.045) }
    Item {
        anchors.fill: parent
        clip: true
        // Paper on a desk.
        Rectangle {
            x: canvas.slideRect.x - 1; y: canvas.slideRect.y - 1
            width: canvas.slideRect.width + 2; height: canvas.slideRect.height + 2
            color: "transparent"
            border.width: 1; border.color: Theme.tint(0.18)
            Repeater {
                model: Theme.dark ? 0 : 5
                Rectangle { required property int index; anchors { fill: parent; margins: -(index + 1) * 2; topMargin: -index; bottomMargin: -(index + 1) * 3 } radius: 3 + index * 2; color: "transparent"; border.width: 2 + index; border.color: Qt.rgba(0, 0, 0, 0.022) }
            }
        }
        Parts.DeckCanvas {
            id: canvas
            anchors.fill: parent
            focus: true
            deck: file
            readonly property int left_: win.stripWide + 26
            room: Qt.rect(left_, win.top + 14 + notices.height, Math.max(60, width - left_ - win.sideWide - (win.side ? 34 : 24)), Math.max(60, height - win.top - notices.height - (win.noted ? 170 : 68)))
            onMenuWanted: function (x, y) { win.menu(this, x, y) }
            onPictureWanted: function (into) { win.picture("") }
            onChartWanted: numbers.begin()
        }
        WheelHandler {                      // nothing to scroll: the wheel turns the slides
            property double last: 0
            onWheel: function (e) {
                var now = Date.now()
                if (now - last < 140 || Math.abs(e.angleDelta.y) < 30) return
                last = now
                file.current += e.angleDelta.y < 0 ? 1 : -1
            }
        }
        DropArea {
            anchors.fill: parent
            onDropped: function (d) {
                var p = d.hasUrls ? Desk.toPaths(d.urls) : [], at = canvas.toSlide(d.x, d.y)
                d.accept(Qt.CopyAction)
                if (!p.length) { if (d.hasText) file.dropText(d.text, at.x, at.y); return }
                if (/\.(pptx|ppsx|potx|pptm|odp|ppt|pps|key)$/i.test(p[0])) { if (file.untouched) win.load(p[0]); else Desk.app("slides", p); return }
                chooser.mode = ""
                for (var i = 0; i < Math.min(p.length, 30); i++) { var no = file.addPicture(p[i], at.x + i * 14, at.y + i * 14); if (no) win.say(no) }
            }
        }
    }

    // ── the slides ─────────────────────────────────────────────
    Item {
        id: strip
        x: 10
        anchors { top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 10 }
        width: win.stripWide
        Glass { radius: 18; clarity: 0.4; fixed: true }
        ListView {
            id: list
            anchors { fill: parent; margins: 1; bottomMargin: 46 }
            topMargin: 10; bottomMargin: 6
            clip: true
            model: file.strip
            spacing: 8
            cacheBuffer: 200
            boundsBehavior: Flickable.StopAtBounds
            interactive: drag.from < 0
            currentIndex: file.current
            highlightFollowsCurrentItem: false
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: Item {
                id: one
                required property int index
                required property bool hidden
                required property bool picked
                required property bool noted
                required property bool moves
                readonly property bool now: file.current === index
                width: list.width
                height: small.height
                Text {
                    x: 0; width: 28; y: 2
                    horizontalAlignment: Text.AlignRight
                    text: one.index + 1
                    color: one.now ? Theme.accent : Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.size2xs; font.strikeout: one.hidden
                }
                Column {
                    x: 14; y: 18; spacing: 4; width: 14
                    GlyphIcon { visible: one.moves; width: 11; height: 11; glyph: "transit"; stroke: Theme.textMuted; opacity: 0.7 }
                    GlyphIcon { visible: one.noted; width: 11; height: 11; glyph: "notes"; stroke: Theme.textMuted; opacity: 0.7 }
                }
                Rectangle {
                    anchors { fill: small; margins: -4 }
                    radius: 7
                    color: "transparent"
                    border.width: one.now ? 2 : 1.5
                    border.color: one.now ? Theme.accent : one.picked ? Theme.tint(0.5) : touch.containsMouse ? Theme.tint(0.2) : "transparent"
                }
                Parts.DeckSlide {
                    id: small
                    x: 36
                    width: list.width - 52; height: Math.round(width / file.ratio)
                    deck: file
                    index: one.index
                    opacity: one.hidden ? 0.35 : 1
                }
                Rectangle { anchors.fill: small; color: "transparent"; border.width: 1; border.color: Theme.tint(0.14) }
                MouseArea {
                    id: touch
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    preventStealing: true
                    property real py: 0
                    onPressed: function (m) {
                        strip.forceActiveFocus()
                        py = m.y
                        if (m.button === Qt.RightButton) { if (!one.picked) file.pick(one.index, 0); return win.slideMenu(this, m.x, m.y) }
                        if (m.modifiers & Qt.ControlModifier) file.pick(one.index, 1)
                        else if (m.modifiers & Qt.ShiftModifier) file.pick(one.index, 2)
                        else if (!one.picked) file.pick(one.index, 0)
                    }
                    onPositionChanged: function (m) {
                        if (!pressed || !(m.buttons & Qt.LeftButton)) return
                        if (drag.from < 0 && Math.abs(m.y - py) > 8) drag.from = one.index
                        if (drag.from >= 0) drag.over(mapToItem(list, m.x, m.y).y)
                    }
                    onReleased: function (m) {
                        if (drag.from >= 0) { var to = drag.to; drag.from = -1; if (to >= 0) file.moveSlides(to) }
                        else if (m.button === Qt.LeftButton && !(m.modifiers & (Qt.ControlModifier | Qt.ShiftModifier))) file.pick(one.index, 0)
                    }
                    onCanceled: drag.from = -1
                    onDoubleClicked: canvas.forceActiveFocus()
                }
            }
            QtObject {
                id: drag
                property int from: -1
                property int to: -1
                property real y: 0
                function over(at) {
                    var step = Math.round((list.width - 52) / file.ratio) + list.spacing
                    if (at < 30) list.contentY = Math.max(list.originY - list.topMargin, list.contentY - 14)
                    else if (at > list.height - 30) list.contentY = Math.max(list.originY - list.topMargin, Math.min(list.contentHeight - list.height + list.bottomMargin, list.contentY + 14))
                    to = Math.max(0, Math.min(file.count, Math.round((at + list.contentY - list.originY) / step)))
                    y = to * step - list.spacing / 2 - list.contentY + list.originY
                }
            }
        }
        Rectangle { visible: drag.from >= 0; x: 32; width: strip.width - 44; height: 3; radius: 1.5; y: list.y + drag.y - 1; color: Theme.accent }
        Scroller { flick: list; anchors { right: parent.right; rightMargin: 3; top: list.top; topMargin: 10; bottom: list.bottom } }
        Row {
            anchors { bottom: parent.bottom; bottomMargin: 8; horizontalCenter: parent.horizontalCenter }
            spacing: 4
            HudButton { text: "New slide"; implicitHeight: Theme.ctrlHeightSm; onClicked: { file.addSlide(); canvas.forceActiveFocus() } }
            ToolButton { implicitHeight: 26; glyph: "layout"; tip: "New slide of another kind"; onClicked: chooser.mode = "new" }
        }
        Keys.onPressed: function (e) {
            e.accepted = true
            var ctrl = e.modifiers & Qt.ControlModifier
            if (e.key === Qt.Key_Delete || e.key === Qt.Key_Backspace) file.removeSlides()
            else if (e.key === Qt.Key_Up || e.key === Qt.Key_PageUp) { if (ctrl || e.modifiers & Qt.AltModifier) file.moveSlides(Math.max(0, file.current - 1)); else file.current-- }
            else if (e.key === Qt.Key_Down || e.key === Qt.Key_PageDown) { if (ctrl || e.modifiers & Qt.AltModifier) file.moveSlides(file.current + 2); else file.current++ }
            else if (e.key === Qt.Key_Home) file.current = 0
            else if (e.key === Qt.Key_End) file.current = file.count - 1
            else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) file.addSlide()
            else if (ctrl && e.key === Qt.Key_D) file.duplicateSlides()
            else if (ctrl && e.key === Qt.Key_C) file.copySlides()
            else if (ctrl && e.key === Qt.Key_X) { file.copySlides(); file.removeSlides() }
            else if (ctrl && e.key === Qt.Key_V) file.paste()
            else if (ctrl && e.key === Qt.Key_Z) { if (e.modifiers & Qt.ShiftModifier) file.redo(); else file.undo() }
            else if (ctrl && e.key === Qt.Key_Y) file.redo()
            else if (ctrl && e.key === Qt.Key_A) { file.pick(0, 0); file.pick(file.count - 1, 2) }
            else e.accepted = false
        }
    }

    SlidesPanel {
        id: panel
        visible: win.side
        deck: file; win: win; canvas: canvas
        anchors { right: parent.right; rightMargin: 10; top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 10 }
        width: 250
        onThemes: chooser.mode = "theme"
        onLayouts: chooser.mode = "layout"
        onNumbers: numbers.begin()
        onGroundWanted: win.picture("ground")
    }

    // ── what may be done to it ─────────────────────────────────
    function slideMenu(item, x, y) {
        popup(item, x, y, [
            { label: "New slide", action: "new" }, { label: "Duplicate", action: "twice" }, { separator: true },
            { label: "Cut", action: "cutSlides" }, { label: "Copy", action: "copySlides" }, { label: "Paste", action: "paste" }, { separator: true },
            { label: "Layout…", action: "layout" }, { label: file.slide.hidden ? "Show it in the show" : "Hide it from the show", action: "hide" },
            { label: "Show from here", action: "show" }, { separator: true }, { label: "Delete", action: "dropSlides", danger: true }])
    }
    function menu(item, x, y) {
        var s = file.sel, e = []
        if (s.writing && s.kind === "table")
            e = [{ label: "Row above", action: "t:rowAbove" }, { label: "Row below", action: "t:rowBelow" }, { label: "Column to the left", action: "t:colLeft" }, { label: "Column to the right", action: "t:colRight" }, { separator: true },
                 { label: "Merge cells", action: "t:merge", enabled: s.oneCell === false }, { label: "Split cells", action: "t:split", enabled: s.merged === true }, { label: "Columns of one width", action: "t:evenCols" }, { separator: true },
                 { label: "Delete row", action: "t:dropRow", enabled: s.rows > 1 }, { label: "Delete column", action: "t:dropCol", enabled: s.cols > 1 }, { separator: true }]
        if (!s.n)
            e = [{ label: "Paste", action: "paste" }, { label: "Select all", action: "all" }, { separator: true }, { label: "Layout…", action: "layout" }, { label: "Theme…", action: "theme" }, { label: "Slide size…", action: "size" }, { separator: true }, { label: "Show from here", action: "show" }]
        else if (s.writing)
            e = e.concat([{ label: "Cut", action: "cut", enabled: s.marked === true }, { label: "Copy", action: "copy", enabled: s.marked === true }, { label: "Paste", action: "paste" }, { separator: true }, { label: "Link…", action: "link" }, { label: "Plain letters", action: "plain" }])
        else {
            e = [{ label: "Cut", action: "cut" }, { label: "Copy", action: "copy" }, { label: "Paste", action: "paste" }, { label: "Duplicate", action: "dup" }, { separator: true },
                 { label: "To the front", action: "front" }, { label: "Forward", action: "up" }, { label: "Backward", action: "down" }, { label: "To the back", action: "back" }, { separator: true }]
            if (s.n > 1) e.push({ label: "Group", action: "group" })
            if (s.group) e.push({ label: "Ungroup", action: "ungroup" })
            if (s.kind === "picture") e.push({ label: "Crop", action: "crop" })
            if (s.kind === "chart") e.push({ label: "Edit the numbers…", action: "numbers" })
            e = e.concat([{ label: s.locked ? "Unlock" : "Lock", action: "lock" }, { label: "Link…", action: "linkAll" }, { separator: true }, { label: "Delete", action: "drop", danger: true, enabled: !s.locked }])
        }
        popup(item, x, y, e)
    }
    onPicked: function (a) {
        if (a.indexOf("t:") === 0) file.table(a.slice(2))
        else if (a.indexOf("tool:") === 0) canvas.tool = a.slice(5)
        else if (a.indexOf("chart:") === 0) { file.addChart(a.slice(6)); numbers.begin() }
        else if (a.indexOf("export:") === 0) return exportAs(a.slice(7))
        else if (a.indexOf("table:") === 0) { var n = a.slice(6).split("x"); file.addTable(parseInt(n[0]), parseInt(n[1])) }
        else switch (a) {
        case "new": file.addSlide(); break
        case "twice": file.duplicateSlides(); break
        case "cutSlides": file.copySlides(); file.removeSlides(); break
        case "copySlides": file.copySlides(); break
        case "dropSlides": file.removeSlides(); break
        case "hide": file.hideSlides(!file.slide.hidden); break
        case "layout": case "theme": chooser.mode = a; return
        case "show": return present(file.current, false)
        case "shownotes": return present(file.current, true)
        case "showall": return present(0, false)
        case "cut": file.cut(); break
        case "copy": file.copy(); break
        case "paste": say(file.paste()); break
        case "all": file.selectAll(); break
        case "dup": file.duplicate(); break
        case "front": file.order(2); break
        case "up": file.order(1); break
        case "down": file.order(-1); break
        case "back": file.order(-2); break
        case "group": file.group(); break
        case "ungroup": file.ungroup(); break
        case "crop": canvas.cropping = true; break
        case "numbers": numbers.begin(); return
        case "lock": file.lock(!file.sel.locked); break
        case "link": return panel.link(true)
        case "linkAll": return panel.link(false)
        case "plain": file.set("plain", 1); break
        case "drop": file.removeSelected(); break
        case "saveas": return saveAs()
        case "size": return sizes()
        }
        canvas.forceActiveFocus()
    }
    function sizes() {
        ask({ title: "Slide size", text: "Now " + Math.round(file.slideWidth) + " × " + Math.round(file.slideHeight) + " points. What is on the slides is made to fit.",
              buttons: [{ t: "4 : 3", a: "720x540" }, { t: "Square", a: "720x720" }, { t: "Tall 9 : 16", a: "540x960" }, { t: "Wide 16 : 9", a: "960x540", solid: true }],
              then: function (a) { if (a) { var n = a.split("x"); file.setSlideSize(parseFloat(n[0]), parseFloat(n[1])) } canvas.forceActiveFocus() } })
    }

    chrome: Item {
        anchors.fill: parent
        Item {
            id: bar
            anchors { left: parent.left; leftMargin: 10; right: parent.right; rightMargin: win.controls + 10; top: parent.top; topMargin: 10 }
            height: 36
            Capsule {
                id: files
                ToolButton { glyph: "plus"; tip: "New"; onClicked: Desk.app("slides", []) }
                ToolButton { glyph: "files"; tip: "Open  Ctrl+O"; onClicked: win.open() }
                ToolButton { glyph: "save"; tip: "Save  Ctrl+S"; enabled: file.modified || !file.path; onClicked: win.save() }
                ToolButton { id: sendOut; glyph: "up"; tip: "Export"
                             onClicked: win.popup(sendOut, 0, 36, [{ label: "Print…", action: "print" }, { label: "PDF…", action: "export:pdf" }, { label: "This slide as a picture…", action: "export:png" }, { label: "All slides as pictures…", action: "export:pngs" }, { separator: true }, { label: "Save as…", action: "saveas" }]) }
            }
            Capsule {
                id: change
                anchors { left: files.right; leftMargin: 8 }
                ToolButton { glyph: "undo"; tip: "Undo"; enabled: file.canUndo; onClicked: file.undo() }
                ToolButton { glyph: "redo"; tip: "Redo"; enabled: file.canRedo; onClicked: file.redo() }
            }
            Capsule {
                id: insert
                anchors { left: change.right; leftMargin: 8 }
                ToolButton { glyph: "text"; tip: "Text"; on: canvas.tool === "text"; onClicked: canvas.tool = canvas.tool === "text" ? "" : "text" }
                ToolButton { id: shapes; glyph: "shapes"; tip: "Shapes"; on: palette.visible || (canvas.tool !== "" && canvas.tool !== "text" && canvas.tool !== "pen"); onClicked: palette.visible = !palette.visible }
                ToolButton { glyph: "picture"; tip: "Picture"; onClicked: win.picture("") }
                ToolButton { id: tables; glyph: "table"; tip: "Table"; onClicked: win.popup(tables, 0, 36, [{ label: "2 columns, 3 rows", action: "table:3x2" }, { label: "3 columns, 4 rows", action: "table:4x3" }, { label: "4 columns, 5 rows", action: "table:5x4" }, { label: "5 columns, 8 rows", action: "table:8x5" }]) }
                ToolButton { id: charts; glyph: "chart"; tip: "Chart"
                             onClicked: win.popup(charts, 0, 36, [{ label: "Columns", action: "chart:columns" }, { label: "Bars", action: "chart:bars" }, { label: "Lines", action: "chart:lines" }, { label: "Area", action: "chart:area" }, { label: "Pie", action: "chart:pie" }, { label: "Ring", action: "chart:ring" }, { label: "Points", action: "chart:scatter" }]) }
                ToolButton { glyph: "pen"; tip: "Draw by hand"; on: canvas.tool === "pen"; onClicked: canvas.tool = canvas.tool === "pen" ? "" : "pen" }
            }
            Item {
                id: middle
                anchors { left: insert.right; leftMargin: 8; right: looks.left; rightMargin: 8 }
                height: 36
                Capsule {
                    id: called
                    visible: middle.width > 90
                    anchors.centerIn: parent
                    pad: 16
                    Text {
                        width: Math.min(implicitWidth, middle.width - 40)
                        elide: Text.ElideMiddle
                        textFormat: Text.PlainText
                        text: (file.modified ? "• " : "") + (file.name || "Not saved yet")
                        color: file.modified ? Theme.accent : Theme.textMuted
                        font.family: Theme.face; font.pixelSize: Theme.sizeXs
                    }
                    HoverHandler { id: asks }
                }
                Timer { id: asked; property bool done: false; interval: 550; running: asks.hovered; onTriggered: done = true; onRunningChanged: if (!asks.hovered) done = false }
                Rectangle {                 // where it is
                    visible: asks.hovered && asked.done && file.path !== ""
                    z: 99
                    anchors.horizontalCenter: called.horizontalCenter
                    y: 41
                    width: where.width + 16; height: 21; radius: 7
                    color: Theme.accent
                    Text {
                        id: where
                        anchors.centerIn: parent
                        width: Math.min(implicitWidth, win.width / 2)
                        elide: Text.ElideMiddle
                        textFormat: Text.PlainText
                        text: file.path.indexOf(Desk.home + "/") === 0 ? "~" + file.path.slice(Desk.home.length) : file.path
                        color: Theme.paper
                        font.family: Theme.face; font.pixelSize: Theme.size2xs
                    }
                }
            }
            Capsule {
                id: looks
                anchors.right: parent.right
                ToolButton { glyph: "play"; tip: "Show from here  Shift+F5"; onClicked: win.present(file.current, false) }
                ToolButton { id: ways; glyph: "below"; implicitWidth: 20; tip: "Other ways to show"; onClicked: win.popup(ways, 0, 36, [{ label: "From the first slide", action: "showall" }, { label: "From this slide", action: "show" }, { label: "With notes in a second window", action: "shownotes" }]) }
                ToolButton { glyph: "layout"; tip: "Theme"; onClicked: chooser.mode = "theme" }
                ToolButton { glyph: "panel"; tip: win.side ? "Hide the panel" : "Show the panel"; on: win.side; onClicked: win.side = !win.side }
            }
        }
        // Shapes to draw.
        Item {
            id: palette
            visible: false
            x: Math.min(bar.x + insert.x, parent.width - width - 10)
            y: 54
            width: kinds.width + 20; height: kinds.height + 20
            z: 5
            Glass { radius: 18; clarity: 0.25; fixed: true }
            Grid {
                id: kinds
                x: 10; y: 10
                columns: 7
                spacing: 2
                Repeater {
                    model: ["rect", "roundRect", "ellipse", "triangle", "diamond", "hexagon", "star5", "line", "arrow", "rightArrow", "leftRightArrow", "chevron", "homePlate", "wedgeRoundRectCallout",
                            "plus", "donut", "arc", "blockArc", "pie", "teardrop", "heart", "cloud", "can", "cube", "bracePair", "parallelogram", "trapezoid", "octagon"]
                    Item {
                        id: kind
                        required property string modelData
                        width: 32; height: 32
                        Rectangle { anchors.fill: parent; radius: 9; color: canvas.tool === kind.modelData ? Theme.tint(0.16) : over.hovered ? Theme.tint(0.09) : "transparent" }
                        Parts.DeckShape { anchors { fill: parent; margins: 8 } shape: kind.modelData; ink: Theme.accent }
                        HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: { canvas.tool = kind.modelData; palette.visible = false; canvas.forceActiveFocus() } }
                    }
                }
            }
        }

        Column {
            id: notices
            anchors { top: bar.bottom; left: parent.left; right: parent.right; leftMargin: win.stripWide + 22; rightMargin: win.sideWide + 22 }
            topPadding: height ? 8 : 0
            spacing: 6
            component Notice: Item {
                id: n
                property string words: ""
                default property alias acts: acts.data
                width: parent.width
                height: visible ? 36 : 0
                Glass { radius: 18; clarity: 0.4; fixed: true }
                Text { anchors { left: parent.left; leftMargin: 18; right: acts.left; rightMargin: 10; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: n.words; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                Row { id: acts; spacing: 6; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } }
            }
            Notice {
                visible: file.hasDraft
                words: "This was being worked on when it was last closed, and not saved"
                HudButton { implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "Forget it"; onClicked: file.dropDraft() }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: "Bring it back"; onClicked: { file.takeDraft(); chooser.mode = "" } }
            }
            Notice {
                id: lost
                property string dropped: ""
                visible: file.losses.length > 0 && dropped !== file.path
                words: (win.older(file.path) ? "Not all of it came over. Here it is without: " : "Slides shows this file, but cannot keep all of it: ") + file.losses.join("; ").toLowerCase()
                HudButton { implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "All right"; onClicked: lost.dropped = file.path }
            }
            Item {
                id: finder
                visible: false
                width: parent.width
                height: visible ? 40 : 0
                property int hits: -1
                Glass { radius: 20; clarity: 0.4; fixed: true }
                function begin() { visible = true; what.focusInput(); what.selectRange(0, what.text.length) }
                function end() { visible = false; canvas.forceActiveFocus() }
                Row {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    HudField { id: what; width: 170; label: "Find"; onAccepted: finder.hits = file.findNext(text, false); onEdited: finder.hits = -1; onEscaped: finder.end() }
                    ToolButton { implicitHeight: 27; glyph: "up"; onClicked: finder.hits = file.findNext(what.text, true) }
                    ToolButton { implicitHeight: 27; glyph: "below"; onClicked: finder.hits = file.findNext(what.text, false) }
                    HudField { id: instead; width: 150; label: "With"; onEscaped: finder.end() }
                    HudButton { text: "Replace all"; enabled: what.text !== ""; onClicked: { finder.hits = 0; win.say(file.replaceAll(what.text, instead.text) + " replaced", "Undo", function () { file.undo() }) } }
                    Text { visible: finder.hits >= 0; anchors.verticalCenter: parent.verticalCenter; text: finder.hits + (finder.hits === 1 ? " hit" : " hits"); color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                }
            }
        }

        // ── what to say, and how near it is looked at ──────────
        Item {
            visible: win.noted
            anchors { left: parent.left; leftMargin: win.stripWide + 26; right: parent.right; rightMargin: win.sideWide + (win.side ? 22 : 12); bottom: foot.top; bottomMargin: 8 }
            height: 96
            Glass { radius: 16; clarity: 0.4; fixed: true }
            Flickable {
                id: saying
                anchors { fill: parent; margins: 12 }
                contentHeight: Math.max(height, say_.height)
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                function follow(r) { if (r.y < contentY) contentY = r.y; else if (r.y + r.height > contentY + height) contentY = r.y + r.height - height }
                TextEdit {
                    id: say_
                    width: saying.width
                    height: Math.max(saying.height, implicitHeight)
                    wrapMode: TextEdit.Wrap
                    textFormat: TextEdit.PlainText
                    selectByMouse: true
                    color: Theme.accent; selectionColor: Theme.accent; selectedTextColor: Theme.paper
                    font.family: Theme.face; font.pixelSize: Theme.sizeSm
                    property string is: file.notes
                    onIsChanged: if (text !== is) text = is
                    onTextChanged: if (activeFocus) file.setNotes(text)
                    onCursorRectangleChanged: saying.follow(cursorRectangle)
                    Keys.onEscapePressed: canvas.forceActiveFocus()
                    Text { visible: !parent.text; text: "Notes: what to say with this slide"; color: Theme.textMuted; font: parent.font }
                }
            }
        }
        Capsule {
            id: foot
            anchors { right: parent.right; rightMargin: win.sideWide + (win.side ? 22 : 14); bottom: parent.bottom; bottomMargin: 10 }
            implicitHeight: 28
            pad: 6
            spacing: 4
            Text { leftPadding: 8; rightPadding: 6; anchors.verticalCenter: parent.verticalCenter; text: (file.current + 1) + " of " + file.count; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
            ToolButton { implicitHeight: 22; implicitWidth: 26; glyph: "notes"; tip: "Notes  F9"; on: win.noted; onClicked: { win.noted = !win.noted; if (win.noted) say_.forceActiveFocus() } }
            ToolButton { implicitHeight: 22; implicitWidth: 26; glyph: "minus"; tip: "Further away"; onClicked: canvas.zoom = Math.max(0.1, canvas.shownZoom / 1.25) }
            Text {
                width: 40; horizontalAlignment: Text.AlignHCenter
                anchors.verticalCenter: parent.verticalCenter
                text: Math.round(canvas.shownZoom * 100) + " %"
                color: canvas.zoom ? Theme.accent : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
                TapHandler { onTapped: canvas.zoom = canvas.zoom ? 0 : 1 }
            }
            ToolButton { implicitHeight: 22; implicitWidth: 26; glyph: "plus"; tip: "Nearer"; onClicked: canvas.zoom = Math.min(8, canvas.shownZoom * 1.25) }
        }
        SlidesNumbers {
            id: numbers
            deck: file
            anchors { left: parent.left; leftMargin: win.stripWide + 40; bottom: foot.top; bottomMargin: 12 }
            width: Math.min(560, parent.width - win.stripWide - win.sideWide - 80); height: 260
            onDone: canvas.forceActiveFocus()
        }
    }
    front: Item {
        anchors.fill: parent
        SlidesChooser {
            id: chooser
            anchors.fill: parent
            deck: file
            onOpened: win.open()
            onChosen: function (a) {
                var k = a.split(":")
                if (k[0] === "start") file.start(k[1])
                else if (k[0] === "theme") file.setTheme(k[1])
                else if (k[0] === "layout") file.setLayout(parseInt(k[1]))
                else file.addSlide(parseInt(k[1]))
                canvas.forceActiveFocus()
            }
        }
        FilePicker { id: picker; anchors.fill: parent; onVisibleChanged: if (!visible) canvas.forceActiveFocus() }
    }
    SlidesShow { id: show; deck: file; onOver: function (i) { file.current = i; win.requestActivate(); canvas.forceActiveFocus() } }
}
