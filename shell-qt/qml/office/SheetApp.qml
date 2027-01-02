import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* A spreadsheet. The sums are done in src/office/SheetCore.cpp, the cells are
   drawn by SheetGrid.cpp; here is what floats above them. */
AppWindow {
    id: win
    width: 1080
    height: 700
    title: (file.modified ? "• " : "") + (file.name || "Sheet")
    extra: picker.visible || filter.visible || keys.visible || choices.visible

    property alias cells: grid
    property alias book: file
    property bool side: Desk.recall("sheet/side", false)
    onSideChanged: Desk.remember("sheet/side", side)
    property bool agreed: false           // to losing what the format cannot hold

    Parts.Book {
        id: file
        onReplaced: { win.agreed = false; grid.forceActiveFocus() }
    }
    Component.onCompleted: {
        if (Host.args.length) {
            load(Desk.toPath(Host.args[0]))
            for (var i = 1; i < Math.min(Host.args.length, 12); i++) Desk.app("sheet", [Desk.toPath(Host.args[i])])
        } else {
            file.start()
        }
        if (Host.draft) file.takeDraft(Host.draft)
        grid.forceActiveFocus()
    }

    // ── files ───────────────────────────────────────────────────
    function load(path) {
        var no = file.load(path)
        if (no) return say(no)
        agreed = false
        if (text(path)) grid.fitAll()
        grid.forceActiveFocus()
    }
    /** Kinds that are opened here and not written: what is saved is an .xlsx next to them. */
    function older(path) { return /\.(ods|ots|xls|xlt|numbers)$/i.test(path) }
    function text(path) { return /\.(csv|tsv|tab|txt)$/i.test(path) }
    /** Then `next`, if it was saved. */
    function save(next, anyway) {
        if (grid.typing && !grid.commit(0, 0)) return
        if (!file.path || older(file.path)) return saveAs(next)
        // What cannot be written is said before it is gone.
        var gone = text(file.path) ? file.lostAsText() : file.losses
        if (gone.length && !agreed)
            return ask({ title: text(file.path) ? "A text file only holds values" : "Not all of this file can be kept",
                         text: "Saving over it would leave out:\n" + gone.slice(0, 8).join("\n") + (gone.length > 8 ? "\nand " + (gone.length - 8) + " more" : ""),
                         buttons: [{ t: "Save a new file…", a: "as", solid: true }, { t: "Save over it", a: "over" }],
                         then: function (a) { if (a === "over") { win.agreed = true; win.save(next) } else if (a === "as") win.saveAs(next, true) } })
        var no = file.save("", anyway === true)
        if (no === "changed")
            return ask({ title: "Somebody else has changed this file", text: "Since it was opened here. Saving replaces what they wrote with what you see.",
                         buttons: [{ t: "Save as…", a: "as" }, { t: "Save mine", a: "save", solid: true }],
                         then: function (a) { if (a === "save") win.save(next, true); else if (a === "as") win.saveAs(next) } })
        if (no) return ask({ title: "It was not saved", text: no + "\nWhat you did is still here, and "
                          + (file.keepDraft() ? "a copy is kept aside." : "there is no room for a copy: leave this open."),
                             buttons: [{ t: "Save as…", a: "as", solid: true }], then: function (a) { if (a) win.saveAs(next) } })
        if (next) next(); else say("Saved")
    }
    function saveAs(next, other) {
        var name = file.path ? file.name : "Untitled.xlsx"
        if (other || !/\.(xlsx|csv|tsv)$/i.test(name)) name = name.replace(/\.[^.]*$/, "") + (other ? " (Sheet)" : "") + ".xlsx"
        picker.pick({ title: "Save as", save: true, name: name, folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) {
                          if (!/\.(xlsx|csv|tsv)$/i.test(p)) p += ".xlsx"
                          var no = file.save(p, true)
                          if (no) win.say(no); else { win.agreed = !win.text(p) ? true : win.agreed; if (next) next(); else win.say("Saved as " + file.name) }
                          grid.forceActiveFocus()
                      } })
    }
    function exportAs(ending) {
        if (grid.typing && !grid.commit(0, 0)) return
        picker.pick({ title: "Export as " + ending.toUpperCase(), save: true, name: (file.name || "Untitled").replace(/\.[^.]*$/, "") + "." + ending, folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) {
                          if (p.toLowerCase().slice(-ending.length - 1) !== "." + ending) p += "." + ending
                          var no = file.exportTo(p)
                          win.say(no || "Written to " + p.replace(/.*\//, ""))
                          grid.forceActiveFocus()
                      } })
    }
    function putOnPaper() {
        if (grid.typing && !grid.commit(0, 0)) return
        toPaper({ title: file.name || "Untitled", pdf: function () { win.exportAs("pdf") }, send: function (how) { return file.print(how) } })
    }
    function leaving(next) {
        if (grid.typing && !grid.commit(0, 0)) return
        if (!file.modified) return next()
        ask({ title: "Save “" + (file.name || "this book") + "” first?", text: "It has changes that are not on the disk.",
              buttons: [{ t: "Don't save", a: "no" }, { t: "Save", a: "yes", solid: true }],
              then: function (a) { if (a === "yes") win.save(next); else if (a === "no") { file.forget(); next() } } })
    }
    property bool sure: false
    onClosing: function (e) {
        if (sure || (!file.modified && !grid.typing)) return
        e.accepted = false
        leaving(function () { win.sure = true; win.close() })
    }
    function open() {
        picker.pick({ title: "Open", only: ["xlsx", "xlsm", "ods", "xls", "numbers", "csv", "tsv", "txt"], folder: file.path ? Desk.parentOf(file.path) : Desk.home,
                      then: function (p) { win.take(p); grid.forceActiveFocus() } })
    }
    // A window that is in use is left alone.
    function take(p) { if (file.path || !file.untouched) Desk.app("sheet", [p]); else load(p) }

    // ── keys that are not the grid's own ────────────────────────
    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Ctrl+S"]; onActivated: win.save() }
    Key { sequences: ["Ctrl+Shift+S"]; onActivated: win.saveAs() }
    Key { sequences: ["Ctrl+O"]; onActivated: win.open() }
    Key { sequences: ["Ctrl+N"]; onActivated: Desk.app("sheet", []) }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+P"]; onActivated: win.putOnPaper() }
    Key { sequences: ["Ctrl+F"]; onActivated: finder.begin(false) }
    Key { sequences: ["Ctrl+H"]; onActivated: finder.begin(true) }
    Key { sequences: ["F3"]; onActivated: finder.go(false) }
    Key { sequences: ["Shift+F3"]; onActivated: finder.go(true) }
    Key { sequences: ["Ctrl+G", "F5"]; onActivated: place.begin() }
    Key { sequences: ["Ctrl+1"]; onActivated: win.side = !win.side }
    Key { sequences: ["Ctrl+K"]; onActivated: win.link() }
    Key { sequences: ["Ctrl+/"]; onActivated: keys.visible = true }
    Key { sequences: ["Shift+F11"]; onActivated: file.addSheet() }
    Key { sequences: ["F11"]; onActivated: win.chartMenu(chartButton) }

    function link() {
        ask({ title: "Link", text: "Where Ctrl and a click on this cell lead: an address, or a cell like Sheet1!A1.", field: "https://…", value: grid.link(),
              buttons: (grid.link() ? [{ t: "Forget it", a: "no" }] : []).concat([{ t: "Link", a: "yes", solid: true }]),
              then: function (a, t) { if (a) grid.setLink(a === "no" ? "" : t); grid.forceActiveFocus(); return "" } })
    }
    function size(rows) {
        ask({ title: rows ? "Row height" : "Column width", field: "In points of the screen", value: rows ? "20" : "72", buttons: [{ t: "Set", a: "y", solid: true }],
              then: function (a, t) { if (a) { if (!(parseFloat(t) >= 0)) return "A number, please"; grid.resizeCells(rows, parseFloat(t)) } grid.forceActiveFocus(); return "" } })
    }
    function choicesFor() {
        ask({ title: "Choices for these cells", text: "What may be typed there, with commas between, or the cells that have them, like =A1:A9.", field: "Open, Fixed, Accepted", buttons: [{ t: "No choices", a: "no" }, { t: "Use them", a: "y", solid: true }],
              then: function (a, t) { if (a) grid.setChoices(a === "no" ? "" : t); grid.forceActiveFocus(); return "" } })
    }
    function chartMenu(item) {
        popup(item, 0, item.height + 6, grid.chartKinds().map(function (k) { return { label: k.t, action: "chart:" + k.v } }))
    }
    function rename(i) {
        ask({ title: "Name of the sheet", field: "Name", value: file.tabs[i].name, buttons: [{ t: "Rename", a: "y", solid: true }],
              then: function (a, t) { var no = a ? file.renameSheet(i, t) : ""; if (!no) grid.forceActiveFocus(); return no } })
    }
    function names() {
        var all = file.names()
        ask({ title: "Names", text: all.length ? all.slice(0, 12).map(function (n) { return n.name + "   " + n.means }).join("\n") + (all.length > 12 ? "\nand " + (all.length - 12) + " more" : "")
                                              : "A name can stand in a formula instead of cells, like =SUM(Rent).",
              field: "A name for " + grid.chosenRef(), buttons: (all.length ? [{ t: "Forget this name", a: "no" }] : []).concat([{ t: "Name them", a: "y", solid: true }]),
              then: function (a, t) { var no = !a ? "" : file.setName(t, a === "no" ? "" : win.absolute()); if (!no) grid.forceActiveFocus(); return no } })
    }
    function absolute() {
        var n = file.tabs[file.sheet].name
        return "'" + n.replace(/'/g, "''") + "'!" + grid.chosenRef().replace(/([A-Z]+)/g, "$$$1").replace(/(\d+)/g, "$$$1")
    }
    onPicked: function (a) {
        var p = a.split(":"), i = parseInt(p[1])
        switch (p[0]) {
        case "cut": grid.copy(true); break
        case "copy": grid.copy(false); break
        case "paste": grid.paste(p[1] || ""); break
        case "clear": grid.clearCells(false, true); break
        case "plain": grid.clearCells(true, false); break
        case "insert": grid.insertCells(p[1] === "rows", p[2] === "after"); break
        case "delete": grid.deleteCells(p[1] === "rows"); break
        case "hide": grid.hideCells(p[1] === "rows", true); break
        case "show": grid.hideCells(p[1] === "rows", false); break
        case "fit": grid.fitCells(p[1] === "rows"); break
        case "size": return size(p[1] === "rows")
        case "sort": grid.sort(p[1] === "down"); break
        case "filter": grid.toggleFilter(); break
        case "merge": grid.merge(p[1] === "on"); break
        case "freeze": grid.freeze(i); break
        case "lines": grid.toggleLines(); break
        case "colours": Desk.remember("sheet/colours", !grid.colours); grid.colours = !grid.colours; break
        case "sum": grid.sum(p[1]); return
        case "chart": grid.addChart(i); if (grid.chart >= 0) win.side = true; break
        case "unchart": grid.removeChart(); break
        case "look": win.side = true; break
        case "link": return link()
        case "choices": return choicesFor()
        case "names": return names()
        case "saveas": return saveAs()
        case "pdf": return exportAs("pdf")
        case "print": return putOnPaper()
        case "csv": return exportAs("csv")
        case "files": Desk.app("files", ["--select", file.path]); break
        case "keys": keys.visible = true; return
        case "zoom": grid.zoom = i / 100; break
        case "tab-name": return rename(i)
        case "tab-copy": file.copySheet(i); break
        case "tab-left": file.moveSheet(i, i - 1); break
        case "tab-right": file.moveSheet(i, i + 1); break
        case "tab-hide": file.hideSheet(i, true); break
        case "tab-show": file.hideSheet(i, false); file.sheet = i; break
        case "tab-shade": file.shadeTab(i, p[2] ? p[2] : "transparent"); break
        case "tab-delete": var n = file.tabs[i].name; file.removeSheet(i); say("“" + n + "” is gone", "Undo", function () { file.undo() }); break
        case "copystat": break
        }
        grid.forceActiveFocus()
    }

    // ── the cells ───────────────────────────────────────────────
    thins: false                          // nothing goes up under the bar
    Rectangle { anchors { fill: parent; margins: 1 } radius: win.filling ? 0 : 15; color: Theme.paper }
    Parts.SheetGrid {
        id: grid
        anchors.fill: parent
        anchors.topMargin: notices.height ? notices.height + 4 : 0
        focus: true
        book: file
        ink: Theme.accent
        paper: Theme.paper
        muted: Theme.textMuted
        colours: Desk.recall("sheet/colours", false)
        foot: 46
        onSaid: function (t) { win.say(t) }
        onFilterWanted: function (c, x, y) { filter.open(c, x, y + grid.y) }
        onLinkWanted: function (to) {
            if (/^https?:\/\//i.test(to)) win.ask({ title: "Open this address?", text: to, buttons: [{ t: "Open", a: "y", solid: true }], then: function (a) { if (a) Desk.app("browser", [to]) } })
            else { var no = grid.goTo(to); if (no) win.say(no) }
        }
        onChoicesWanted: function (x, y, w) {
            var all = grid.choices()
            if (!all.length) return win.say("There is nothing to choose from yet")
            choices.open(all, x, y + grid.y, w)
        }
        onMenuWanted: function (what, x, y) {
            var m = []
            var clip = [{ label: "Cut", action: "cut" }, { label: "Copy", action: "copy" }, { label: "Paste", action: "paste" }]
            if (what === "cell") m = clip.concat([{ label: "Paste only the values", action: "paste:values" }, { label: "Paste only the look", action: "paste:looks" }, { separator: true },
                { label: "Insert rows", action: "insert:rows" }, { label: "Insert columns", action: "insert:columns" }, { label: "Delete rows", action: "delete:rows" }, { label: "Delete columns", action: "delete:columns" }, { separator: true },
                { label: "Sort, smallest first", action: "sort:up" }, { label: "Sort, largest first", action: "sort:down" }, { label: grid.look.merged ? "Split the merged cell" : "Merge", action: grid.look.merged ? "merge:off" : "merge:on" },
                { label: "Link…", action: "link" }, { label: "Choices…", action: "choices" }, { label: "Clear", action: "clear" }, { label: "Clear the look", action: "plain" }])
            else if (what === "column") m = clip.concat([{ separator: true }, { label: "Insert before", action: "insert:columns" }, { label: "Insert after", action: "insert:columns:after" }, { label: "Delete", action: "delete:columns" }, { label: "Clear", action: "clear" }, { separator: true },
                { label: "Fit to what is in it", action: "fit:columns" }, { label: "Width…", action: "size:columns" }, { label: "Hide", action: "hide:columns" }, { label: "Show hidden ones", action: "show:columns" }])
            else if (what === "row") m = clip.concat([{ separator: true }, { label: "Insert above", action: "insert:rows" }, { label: "Insert below", action: "insert:rows:after" }, { label: "Delete", action: "delete:rows" }, { label: "Clear", action: "clear" }, { separator: true },
                { label: "Fit to what is in it", action: "fit:rows" }, { label: "Height…", action: "size:rows" }, { label: "Hide", action: "hide:rows" }, { label: "Show hidden ones", action: "show:rows" }])
            else if (what === "chart") m = [{ label: "How it looks", action: "look" }, { label: "Delete", action: "unchart" }]
            else m = [{ label: what === "insert" ? "Insert rows" : "Delete rows", action: what + ":rows" }, { label: what === "insert" ? "Insert columns" : "Delete columns", action: what + ":columns" }]
            win.popup(grid, x, y, m)
        }
        onDraftSet: function (t, c) { inCell.put(t, c); above.put(t, c) }
        onDraftChanged: { if (typing) { if (inCell.text !== draft) inCell.put(draft, caret); if (above.text !== draft) above.put(draft, caret) } }
        onTypingChanged: {
            if (typing) { if (!above.activeFocus) inCell.forceActiveFocus() }
            else above.put(typed, 0)
        }
        onChosen: if (!typing) above.put(typed, 0)

        // Dragging in from elsewhere.
        DropArea {
            anchors.fill: parent
            keys: ["text/uri-list"]
            onDropped: function (d) {
                var p = Desk.toPaths(d.urls)
                d.accept(Qt.CopyAction)
                for (var i = 0; i < Math.min(p.length, 8); i++) win.take(p[i])
            }
        }

        // ── typing in the cell ──────────────────────────────────
        Item {
            anchors { fill: parent; leftMargin: grid.headLeft; topMargin: grid.headTop }
            clip: true
            Rectangle {
                id: well
                visible: grid.typing
                x: grid.editRect.x - parent.x - 1
                y: grid.editRect.y - parent.y - 1
                width: grid.editRect.width + 1
                height: grid.editRect.height + 1
                color: grid.editFill
                border.width: 2
                border.color: Theme.accent
                radius: 2
                Draft {
                    id: inCell
                    anchors { fill: parent; leftMargin: 4; rightMargin: 3; topMargin: 2; bottomMargin: 1 }
                    font: grid.editFont
                    color: grid.editInk
                    wrapMode: TextEdit.Wrap
                    verticalAlignment: lineCount > 1 ? TextEdit.AlignTop : TextEdit.AlignVCenter
                }
            }
        }
    }

    /** Both places a cell is typed in: they show the same, and know the same keys. */
    component Draft: TextEdit {
        id: ed
        property bool quiet: false
        function put(t, c) {
            quiet = true
            if (text !== t) text = t
            cursorPosition = Math.min(c, length)
            quiet = false
        }
        function tell() { if (!quiet && activeFocus && win.cells.typing) win.cells.setDraft(text, cursorPosition) }
        textFormat: TextEdit.PlainText
        selectByMouse: true
        selectionColor: Theme.accent
        selectedTextColor: Theme.paper
        onTextChanged: tell()
        onCursorPositionChanged: tell()
        Component.onCompleted: win.cells.dress(textDocument)
        Keys.priority: Keys.BeforeItem
        Keys.onPressed: function (e) {
            var g = win.cells, ctrl = e.modifiers & Qt.ControlModifier, shift = !!(e.modifiers & Qt.ShiftModifier), alt = e.modifiers & Qt.AltModifier
            var picking = offers.visible
            e.accepted = true
            switch (e.key) {
            case Qt.Key_Escape: g.cancel(); g.forceActiveFocus(); return
            case Qt.Key_Return: case Qt.Key_Enter:
                if (alt) { insert(cursorPosition, "\n"); return }
                if (ctrl) { g.commit(0, 0, true); return }
                if (picking && offers.moved) { g.takeOffer(offers.at); return }
                g.commit(shift ? -1 : 1, 0); return
            case Qt.Key_Tab: if (picking) g.takeOffer(offers.at); else g.commit(0, 1); return
            case Qt.Key_Backtab: g.commit(0, -1); return
            case Qt.Key_F4: g.turnRef(); return
            case Qt.Key_Up: case Qt.Key_Down:
                if (picking) { offers.shift(e.key === Qt.Key_Up ? -1 : 1); offers.moved = true; return }
                if (g.pointBy(e.key === Qt.Key_Up ? -1 : 1, 0, shift)) return
                break
            case Qt.Key_Left: case Qt.Key_Right: if (g.pointBy(0, e.key === Qt.Key_Left ? -1 : 1, shift)) return; break
            }
            e.accepted = false
        }
    }

    // A view the bars at the edges can hold on to.
    Flickable {
        id: flick
        anchors.fill: grid
        interactive: false
        property bool told: false
        function follow() {
            told = true
            contentWidth = grid.contentWidth; contentHeight = grid.contentHeight
            contentX = grid.contentX; contentY = grid.contentY
            told = false
        }
        onContentXChanged: if (!told) grid.contentX = contentX
        onContentYChanged: if (!told) grid.contentY = contentY
        Component.onCompleted: follow()
        Connections { target: grid; function onMoved() { flick.follow() } }
    }
    Scroller { flick: flick; anchors { right: parent.right; rightMargin: 3; top: grid.top; topMargin: grid.headTop + 2; bottom: parent.bottom; bottomMargin: 18 } }
    Scroller { flick: flick; across: true; anchors { bottom: parent.bottom; bottomMargin: 2; left: parent.left; leftMargin: grid.headLeft; right: parent.right; rightMargin: 14 } }

    // ── an empty sheet says how to begin ────────────────────────
    Column {
        visible: file.untouched && !file.path && !grid.typing && !file.hasDraft
        anchors { horizontalCenter: grid.horizontalCenter; verticalCenter: grid.verticalCenter; verticalCenterOffset: 40 }
        spacing: 14
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Type anywhere, or paste a table"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeLg }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: "A formula begins with ="; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            HudButton { text: "Open a file"; onClicked: win.open() }
            HudButton { text: "The keys"; variant: "ghost"; onClicked: keys.visible = true }
        }
    }

    chrome: Item {
        anchors.fill: parent
        Item {
            id: bar
            anchors { left: parent.left; leftMargin: 10; right: parent.right; rightMargin: win.controls + 10; top: parent.top; topMargin: 10 }
            height: 36
            Capsule {
                id: files
                ToolButton { glyph: "files"; tip: "Open   Ctrl+O"; onClicked: win.open() }
                ToolButton { glyph: "save"; tip: "Save   Ctrl+S"; enabled: file.modified || !file.path; onClicked: win.save() }
                ToolButton { glyph: "undo"; tip: file.canUndo ? "Undo: " + file.undoWords : "Undo"; enabled: file.canUndo; onClicked: { file.undo(); grid.forceActiveFocus() } }
                ToolButton { glyph: "redo"; tip: file.canRedo ? "Again: " + file.redoWords : "Again"; enabled: file.canRedo; onClicked: { file.redo(); grid.forceActiveFocus() } }
            }
            // Where, and what is in it.
            Item {
                id: line
                anchors { left: files.right; leftMargin: 8; right: tools.left; rightMargin: 8 }
                height: Math.max(36, Math.min(150, above.contentHeight + 18))
                Glass { radius: 18; clarity: 0.45; fixed: true }
                TextInput {
                    id: place
                    x: 16
                    height: 36
                    width: Math.max(56, Math.min(110, contentWidth + 6))
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    text: grid.where
                    color: Theme.accent
                    selectByMouse: true
                    selectionColor: Theme.accent; selectedTextColor: Theme.paper
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Medium
                    function begin() { forceActiveFocus(); selectAll() }
                    function end() { text = Qt.binding(function () { return grid.where }); grid.forceActiveFocus() }
                    onActiveFocusChanged: if (activeFocus) selectAll(); else text = Qt.binding(function () { return grid.where })
                    Keys.onEscapePressed: end()
                    onAccepted: {
                        var t = text, no = grid.goTo(t)
                        // A word nobody knows yet becomes the name of what is chosen.
                        if (no && /^[A-Za-z_][\w.]*$/.test(t) && !file.setName(t, win.absolute())) { win.say(grid.chosenRef() + " is now called " + t); no = "" }
                        if (no) return win.say(no)
                        end()
                    }
                }
                Rectangle { id: rule; anchors.left: place.right; anchors.leftMargin: 6; y: 10; width: 1; height: 16; color: Theme.line }
                Flickable {
                    id: aboveView
                    anchors { left: rule.right; leftMargin: 12; right: parent.right; rightMargin: grid.typing ? 66 : 14; top: parent.top; bottom: parent.bottom; topMargin: 9; bottomMargin: 9 }
                    clip: true
                    interactive: false
                    contentHeight: above.contentHeight
                    Draft {
                        id: above
                        width: aboveView.width
                        color: Theme.accent
                        wrapMode: TextEdit.WrapAnywhere
                        font.family: Theme.face; font.pixelSize: Theme.sizeSm
                        onActiveFocusChanged: if (activeFocus && !grid.typing) { var c = cursorPosition; grid.beginTyping(); if (grid.typing) { cursorPosition = c; tell() } else grid.forceActiveFocus() }
                        onCursorRectangleChanged: {
                            if (cursorRectangle.y < aboveView.contentY) aboveView.contentY = cursorRectangle.y
                            else if (cursorRectangle.y + cursorRectangle.height > aboveView.contentY + aboveView.height) aboveView.contentY = cursorRectangle.y + cursorRectangle.height - aboveView.height
                        }
                    }
                }
                Row {
                    visible: grid.typing
                    anchors { right: parent.right; rightMargin: 4 }
                    y: 3
                    ToolButton { glyph: "close"; tip: "Leave it   Esc"; onClicked: grid.cancel() }
                    ToolButton { glyph: "scan"; tip: "Into the cell   Enter"; onClicked: grid.commit(0, 0); visible: false }
                    ToolButton { glyph: "below"; tip: "Into the cell   Enter"; onClicked: grid.commit(1, 0) }
                }
            }
            Capsule {
                id: tools
                anchors.right: parent.right
                ToolButton { id: sumButton; glyph: "sum"; tip: "Sum   Alt+="; onClicked: win.popup(sumButton, 0, sumButton.height + 6, [{ label: "Sum", action: "sum:SUM" }, { label: "Average", action: "sum:AVERAGE" }, { label: "Count", action: "sum:COUNT" }, { label: "Largest", action: "sum:MAX" }, { label: "Smallest", action: "sum:MIN" }]) }
                ToolButton { id: chartButton; glyph: "chart"; tip: "Chart   F11"; onClicked: win.chartMenu(chartButton) }
                ToolButton { glyph: "search"; tip: "Find   Ctrl+F"; on: finder.visible; onClicked: finder.visible ? finder.end() : finder.begin(false) }
                ToolButton { glyph: "paint"; tip: "How it looks   Ctrl+1"; on: win.side; onClicked: win.side = !win.side }
                ToolButton { id: moreButton; glyph: "more"; tip: "More"; onClicked: win.popup(moreButton, 0, moreButton.height + 6, [
                    { label: grid.filtered ? "No filter" : "Filter", action: "filter" }, { label: "Sort, smallest first", action: "sort:up" }, { label: "Sort, largest first", action: "sort:down" }, { separator: true },
                    { label: grid.frozen ? "Let rows and columns go" : "Freeze up to this cell", action: grid.frozen ? "freeze:0" : "freeze:1" }, { label: "Freeze the first row", action: "freeze:2" }, { label: "Freeze the first column", action: "freeze:3" },
                    { label: grid.look.grid ? "Hide the thin lines" : "Show the thin lines", action: "lines" }, { label: grid.colours ? "References in shades" : "References in colours", action: "colours" }, { label: "Names…", action: "names" }, { separator: true },
                    { label: "Save as…", action: "saveas" }, { label: "Print…", action: "print" }, { label: "Export as PDF…", action: "pdf" }, { label: "This sheet as .csv…", action: "csv" }, { label: "Show in Files", action: "files", enabled: file.path !== "" }, { label: "The keys", action: "keys" }]) }
            }
        }

        // ── what there is to know ───────────────────────────────
        Column {
            id: notices
            anchors { top: parent.top; topMargin: 54; left: parent.left; right: parent.right; leftMargin: 10; rightMargin: 10 }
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
                words: "This was being edited when it was last closed, and not saved"
                HudButton { implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "Forget it"; onClicked: file.dropDraft() }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: "Bring it back"; onClicked: file.takeDraft() }
            }
            Item {
                id: finder
                visible: false
                width: parent.width
                height: visible ? 40 : 0
                property bool exact: false
                property bool here: true
                property bool swaps: false
                property var hits: ({ count: 0 })
                Glass { radius: 20; clarity: 0.4; fixed: true }
                function begin(both) { visible = true; swaps = swaps || both; what.focusInput(); what.selectRange(0, what.text.length) }
                function end() { visible = false; swaps = false; grid.forceActiveFocus() }
                function go(back) { if (!visible) return begin(false); hits = grid.find(what.text, back, exact, here, true) }
                Row {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    HudField { id: what; width: Math.min(220, win.width * 0.22); label: "Find"; onAccepted: finder.go(false); onEscaped: finder.end(); onEdited: finder.hits = ({ count: -1 }) }
                    Text { width: 64; anchors.verticalCenter: parent.verticalCenter; text: !what.text || finder.hits.count < 0 ? "" : finder.hits.count ? finder.hits.at + " of " + finder.hits.count : "Nothing"
                           color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                    ToolButton { implicitHeight: 27; glyph: "up"; tip: "Before   Shift+F3"; onClicked: finder.go(true) }
                    ToolButton { implicitHeight: 27; glyph: "below"; tip: "Next   F3"; onClicked: finder.go(false) }
                    HudButton { text: "Aa"; variant: finder.exact ? "solid" : "outline"; onClicked: finder.exact = !finder.exact }
                    HudButton { text: finder.here ? "This sheet" : "All sheets"; onClicked: finder.here = !finder.here }
                    HudField { id: instead; visible: finder.swaps; width: Math.min(180, win.width * 0.18); label: "With"; onAccepted: swap.fire(); onEscaped: finder.end() }
                    HudButton { id: swap; visible: finder.swaps; text: "Replace"; onClicked: { grid.replace(what.text, instead.text, finder.exact, false, true); finder.go(false) } }
                    HudButton { visible: finder.swaps; text: "All"; onClicked: { var n = grid.replace(what.text, instead.text, finder.exact, true, finder.here); win.say(n + (n === 1 ? " cell changed" : " cells changed"), n ? "Undo" : "", function () { file.undo() }) } }
                    HudButton { visible: !finder.swaps; variant: "ghost"; text: "Replace…"; onClicked: { finder.swaps = true; instead.focusInput() } }
                }
                ToolButton { anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } glyph: "close"; tip: "Close   Esc"; onClicked: finder.end() }
            }
        }

        // ── what the names of functions are, and what they want ─
        SheetList {
            id: offers
            property bool moved: false
            readonly property real under: above.activeFocus ? bar.y + line.height + 6 : grid.y + grid.editRect.y + grid.editRect.height + 6
            rows: grid.typing ? grid.offers : []
            onRowsChanged: { moved = false; at = 0 }
            x: Math.max(8, Math.min(parent.width - width - 8, above.activeFocus ? bar.x + line.x + 80 : grid.editRect.x))
            y: under + height > parent.height - 8 ? Math.max(8, grid.y + grid.editRect.y - height - 6) : under
            onTaken: function (i) { grid.takeOffer(i); if (!above.activeFocus) inCell.forceActiveFocus() }
        }
        Item {
            id: hint
            visible: grid.typing && !offers.visible && !!grid.hint.name
            width: Math.min(460, Math.max(takes.implicitWidth, does.implicitWidth) + 28)
            height: takes.height + does.height + 20
            x: Math.max(8, Math.min(parent.width - width - 8, above.activeFocus ? bar.x + line.x + 80 : grid.editRect.x))
            y: offers.under + height > parent.height - 8 ? Math.max(8, grid.y + grid.editRect.y - height - 6) : offers.under
            Glass { radius: 12; clarity: 0.3 }
            Text {
                id: takes
                x: 14; y: 9
                width: 432
                wrapMode: Text.Wrap
                textFormat: Text.StyledText
                color: Theme.accent
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
                text: {
                    var h = grid.hint
                    if (!h.name) return ""
                    var parts = String(h.takes || "").split(/[,;]\s*/), at = Math.min(h.arg, parts.length - 1)
                    return h.name + "(" + parts.map(function (p, i) { p = p.replace(/&/g, "&amp;").replace(/</g, "&lt;"); return i === at ? "<b>" + p + "</b>" : p }).join(", ") + ")"
                }
            }
            Text { id: does; anchors.top: takes.bottom; anchors.topMargin: 2; x: 14; width: 432; wrapMode: Text.Wrap; text: grid.hint.does || ""; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
        }

        SheetInspector {
            id: inspector
            grid: win.cells
            win: win
            onDone: win.cells.forceActiveFocus()
            readonly property bool wanted: win.side && !grid.typing && win.width > 640
            readonly property real room: parent.height - y - 52
            height: Math.min(room, wants)
            x: parent.width - (wanted ? width + 14 : 0)
            y: (notices.height ? notices.height + 4 : 0) + 92
            opacity: wanted ? 1 : 0
            visible: opacity > 0
            Behavior on x { enabled: Prefs.motionMoves; NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut } }
            Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
        }

        // ── the sheets ──────────────────────────────────────────
        Capsule {
            id: tabs
            anchors { left: parent.left; leftMargin: 12; bottom: parent.bottom; bottomMargin: 12 }
            implicitHeight: 32
            Flickable {
                id: tabView
                width: Math.min(tabRow.width, win.width - foot.width - 100)
                height: 26
                clip: true
                contentWidth: tabRow.width
                boundsBehavior: Flickable.StopAtBounds
                Row {
                    id: tabRow
                    spacing: 1
                    Repeater {
                        model: file.tabs
                        Item {
                            id: tab
                            required property var modelData
                            required property int index
                            readonly property bool here: file.sheet === index
                            visible: !modelData.hidden
                            width: visible ? tabName.implicitWidth + 26 : 0
                            height: 26
                            onHereChanged: if (here) show()
                            function show() { if (x < tabView.contentX) tabView.contentX = x; else if (x + width > tabView.contentX + tabView.width) tabView.contentX = x + width - tabView.width }
                            Rectangle { anchors.fill: parent; radius: 13; color: tab.here ? Theme.accent : over.hovered ? Theme.tint(0.08) : "transparent" }
                            Text { id: tabName; anchors.centerIn: parent; textFormat: Text.PlainText; text: tab.modelData.name; color: tab.here ? Theme.paper : Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                            Rectangle { visible: !!tab.modelData.shade; anchors { bottom: parent.bottom; bottomMargin: 2; horizontalCenter: parent.horizontalCenter } width: parent.width - 26; height: 2; radius: 1; color: tab.modelData.shade || "transparent" }
                            HoverHandler { id: over }
                            MouseArea {
                                anchors.fill: parent
                                acceptedButtons: Qt.LeftButton | Qt.RightButton
                                // Or the row under it takes the drag for scrolling.
                                preventStealing: true
                                onCanceled: mark.visible = false
                                property real from: 0
                                property int to: -1
                                onPressed: function (m) {
                                    from = m.x; to = -1
                                    // While a formula is typed, another sheet is only looked at.
                                    file.sheet = tab.index
                                    if (grid.typing) (above.activeFocus ? above : inCell).forceActiveFocus(); else grid.forceActiveFocus()
                                    if (m.button === Qt.RightButton) {
                                        var i = tab.index, hidden = []
                                        for (var k = 0; k < file.tabs.length; k++) if (file.tabs[k].hidden && hidden.length < 6) hidden.push({ label: "Show “" + file.tabs[k].name + "”", action: "tab-show:" + k })
                                        win.popup(tab, 0, -4, [{ label: "Rename…", action: "tab-name:" + i }, { label: "Duplicate", action: "tab-copy:" + i }, { label: "To the left", action: "tab-left:" + i, enabled: i > 0 }, { label: "To the right", action: "tab-right:" + i, enabled: i < file.tabs.length - 1 }, { separator: true },
                                            { label: "Mark it dark", action: "tab-shade:" + i + ":#333333" }, { label: "Mark it light", action: "tab-shade:" + i + ":#a8a8a8" }, { label: "No mark", action: "tab-shade:" + i }, { separator: true }, { label: "Hide", action: "tab-hide:" + i, enabled: file.tabs.length > 1 }]
                                            .concat(hidden, [{ label: "Delete", action: "tab-delete:" + i, danger: true, enabled: file.tabs.length > 1 }]))
                                    }
                                }
                                onPositionChanged: function (m) {
                                    if (!(m.buttons & Qt.LeftButton) || Math.abs(m.x - from) < 12) return
                                    var p = mapToItem(tabRow, m.x, 0), best = tab.index
                                    for (var k = 0; k < tabRow.children.length; k++) { var o = tabRow.children[k]; if (o.modelData && o.visible && p.x >= o.x) best = o.index }   // past the last one is the end
                                    to = best
                                    mark.x = best > tab.index ? tabRow.children[best].x + tabRow.children[best].width : tabRow.children[best] ? tabRow.children[best].x : 0
                                    mark.visible = best !== tab.index
                                }
                                onReleased: { mark.visible = false; if (to >= 0 && to !== tab.index) file.moveSheet(tab.index, to) }
                                onDoubleClicked: win.rename(tab.index)
                            }
                        }
                    }
                }
                Rectangle { id: mark; visible: false; width: 2; height: 26; radius: 1; color: Theme.accent }
            }
            ToolButton { implicitHeight: 26; implicitWidth: 28; glyph: "plus"; tip: ""; onClicked: { file.addSheet(); grid.forceActiveFocus() } }
        }

        // ── what the chosen cells come to ───────────────────────
        Capsule {
            id: foot
            anchors { right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 12 }
            implicitHeight: 32
            pad: 14
            spacing: 16
            component Stat: Row {
                property string name: ""
                property string value: ""
                visible: value !== ""
                spacing: 5
                Text { text: parent.name; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                Text { text: parent.value; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.size2xs; font.weight: Font.Medium }
            }
            Text { visible: grid.note !== "" && !grid.typing; width: Math.min(implicitWidth, win.width * 0.35); elide: Text.ElideRight; textFormat: Text.PlainText; text: grid.note; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.size2xs }
            Stat { name: "Sum"; value: grid.stats.numbers > 1 ? grid.stats.sum || "" : "" }
            Stat { name: "Average"; value: grid.stats.numbers > 1 ? grid.stats.average || "" : "" }
            Stat { visible: value !== "" && win.width > 860; name: "Least"; value: grid.stats.numbers > 1 ? grid.stats.least || "" : "" }
            Stat { visible: value !== "" && win.width > 860; name: "Most"; value: grid.stats.numbers > 1 ? grid.stats.most || "" : "" }
            Stat { name: "Count"; value: grid.stats.count > 1 ? String(grid.stats.count) : "" }
            Text {
                id: zoomText
                text: Math.round(grid.zoom * 100) + "%"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: win.popup(zoomText, -80, -6, [50, 75, 100, 125, 150, 200].map(function (z) { return { label: z + "%", action: "zoom:" + z } })) }
            }
        }
    }

    front: Item {
        anchors.fill: parent
        SheetFilter { id: filter; grid: win.cells; onDone: win.cells.forceActiveFocus() }
        Item {
            id: choices
            anchors.fill: parent
            visible: false
            function open(all, x, y, w) {
                pick.rows = all.map(function (t) { return { name: String(t) } })
                pick.at = 0
                pick.width = Math.max(150, Math.min(360, w))
                pick.x = Math.min(x, width - pick.width - 8)
                pick.y = y + pick.height > height - 8 ? Math.max(8, height - pick.height - 8) : y + 4
                visible = true
                forceActiveFocus()
            }
            function close() { visible = false; grid.forceActiveFocus() }
            function take(i) { var t = pick.rows[i].name; close(); grid.beginTyping(t, true); grid.commit(0, 0) }
            Keys.onUpPressed: pick.shift(-1)
            Keys.onDownPressed: pick.shift(1)
            Keys.onEscapePressed: close()
            Keys.onReturnPressed: take(pick.at)
            Keys.onEnterPressed: take(pick.at)
            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: choices.close() }
            SheetList { id: pick; onTaken: function (i) { choices.take(i) } }
        }
        Item {
            id: keys
            anchors.fill: parent
            visible: false
            onVisibleChanged: if (visible) forceActiveFocus(); else grid.forceActiveFocus()
            Keys.onPressed: function (e) { visible = false; e.accepted = true }
            Rectangle { anchors.fill: parent; color: Theme.sheet(0.5) }
            MouseArea { anchors.fill: parent; onPressed: keys.visible = false; onWheel: {} }
            Item {
                anchors.centerIn: parent
                width: Math.min(700, parent.width - 40)
                height: keyGrid.height + 48
                Glass { radius: 20; clarity: 0.2 }
                Grid {
                    id: keyGrid
                    x: 26; y: 24
                    columns: 2
                    columnSpacing: 36
                    rowSpacing: 7
                    readonly property real half: (parent.width - 52 - 36) / 2
                    Repeater {
                        model: [["Edit the cell", "F2"], ["Into all chosen cells", "Ctrl+Enter"], ["New line in a cell", "Alt+Enter"], ["Fix a reference with $", "F4"],
                                ["To the edge of the numbers", "Ctrl+arrows"], ["Choose further", "Shift+arrows"], ["Choose what belongs together", "Ctrl+A"], ["Whole row, whole column", "Shift+Space, Ctrl+Space"],
                                ["Go to a cell or a name", "Ctrl+G"], ["Find, replace", "Ctrl+F, Ctrl+H"], ["Fill down, to the right", "Ctrl+D, Ctrl+R"], ["Sum", "Alt+="],
                                ["Today, now", "Ctrl+;  Ctrl+Shift+;"], ["Insert, delete", "Ctrl++  Ctrl+−"], ["Hide rows, columns", "Ctrl+9, Ctrl+0"], ["Paste only the values", "Ctrl+Shift+V"],
                                ["Choose from a list", "Alt+Down"], ["Filter", "Ctrl+Shift+L"], ["Link", "Ctrl+K"], ["Chart", "F11"],
                                ["How it looks", "Ctrl+1"], ["Next, last sheet", "Ctrl+Page Down, Up"], ["New sheet", "Shift+F11"], ["Print", "Ctrl+P"]]
                        Item {
                            required property var modelData
                            width: keyGrid.half; height: 20
                            Text { anchors.verticalCenter: parent.verticalCenter; text: parent.modelData[0]; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                            Text { anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: parent.modelData[1]; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                        }
                    }
                }
            }
        }
        FilePicker { id: picker; anchors.fill: parent; onVisibleChanged: if (!visible) grid.forceActiveFocus() }
    }
}
