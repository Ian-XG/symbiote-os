import QtQuick
import QtQuick.Window
import Symbiote
import Symbiote.Parts as Parts

/* The file manager. What it does to files is in src/apps/FileJob.cpp. */
AppWindow {
    id: win
    width: 980
    height: 620
    minimumWidth: 560
    title: trash ? "Trash" : folder.path === Desk.home ? "Home" : root && folder.path === root.path ? root.t : Desk.nameOf(folder.path) || "Computer"
    extra: look.visible || letIn.visible

    readonly property bool trash: folder.path === "trash:"
    readonly property bool searching: folder.search !== ""
    readonly property bool canWrite: !trash && !searching && (folder.count, Desk.writable(folder.path))
    /** The phone or the other computer this is in, if it is in one. */
    readonly property var far: {
        var l = Elsewhere.list
        for (var i = 0; i < l.length; i++)
            if (l[i].path && (folder.path === l[i].path || folder.path.indexOf(l[i].path + "/") === 0)) return l[i]
        return null
    }
    /** That, or the stick this is in: where its path begins, for a person. */
    readonly property var root: {
        if (far) return far
        var l = Desk.drives, best = null
        for (var i = 0; i < l.length; i++) {
            var p = l[i].path
            if (!p || p === "/" || Desk.home.indexOf(p + "/") === 0) continue
            if ((folder.path === p || folder.path.indexOf(p + "/") === 0) && (!best || p.length > best.path.length)) best = l[i]
        }
        return best
    }
    property bool grid: Desk.recall("files/grid", false)
    onGridChanged: Desk.remember("files/grid", grid)
    readonly property Flickable view: grid ? cells : rows
    property int at: -1              // where the keyboard is
    property var back: []
    property var ahead: []
    property bool dragging: false

    Parts.Folder {
        id: folder
        onAboutToFill: win.keep = win.view.contentY
        onFilled: function (another) {
            if (another) { win.view.contentY = win.view.originY - win.view.topMargin; win.at = -1 }
            else win.view.contentY = Math.max(win.view.originY - win.view.topMargin, Math.min(win.keep, win.view.contentHeight + win.view.bottomMargin - win.view.height + win.view.originY))
            win.arrive()
        }
    }
    property real keep: 0
    property var arrivals: []        // to be selected once they are there
    /** Where a small picture of what is in it comes from; "" for what has none. */
    function face(glyph, name, when, path) {
        const rest = when + "/" + encodeURIComponent(path || "")
        if (glyph === "picture") return "image://thumb/" + rest
        if (glyph === "film" || glyph === "music") return "image://look/" + glyph + "/" + rest
        return /\.pdf$/i.test(name || "") && glyph === "doc" ? "image://look/pdf/" + rest : ""
    }
    function arrive() {
        if (!arrivals.length) return
        folder.selectPaths(arrivals)
        var r = folder.rowOf(arrivals[0])
        if (r < 0) return
        arrivals = []
        at = r
        show(r)
    }

    Component.onCompleted: {
        folder.hidden = Desk.recall("files/hidden", false)
        folder.sortBy(Desk.recall("files/sort", "name"), Desk.recall("files/down", false))
        Desk.watchDrives()
        // files [--select] [path]
        var a = Host.args.slice(), pick = a[0] === "--select"
        if (pick) a.shift()
        var p = a.length ? Desk.toPath(a[0]) : Desk.home
        if (p !== "trash:" && (pick || !Desk.isFolder(p))) {
            if (Desk.exists(p)) arrivals = a.map(function (x) { return Desk.toPath(x) })
            p = Desk.parentOf(p)
        }
        folder.path = p === "trash:" || Desk.isFolder(p) ? p : Desk.home
        view.forceActiveFocus()
    }

    // ── going about ────────────────────────────────────────────
    function go(path) {
        if (!path || (path === folder.path && !searching)) return
        back = back.concat([folder.path])
        ahead = []
        settle(path)
    }
    function settle(path) {
        search.text = ""
        folder.path = path
        view.forceActiveFocus()
    }
    /** A drive that was taken out, or a folder that somebody deleted. */
    Connections {
        target: folder
        function onStateChanged() { if (!folder.loading && !folder.count) Qt.callLater(win.follow) }
    }
    function follow() {
        if (folder.loading || folder.count || trash || !folder.path || Desk.isFolder(folder.path)) return
        win.leave()
    }
    /** Out of a place that is no more, to the nearest one that is. */
    function leave() {
        var gone = folder.path
        var p = gone
        while (p !== "/" && !Desk.isFolder(p)) p = Desk.parentOf(p)
        // Where drives are put there is nothing else to see.
        settle(p === gone || p === "/" || /^\/(run\/)?media(\/|$)/.test(p) || /\/gvfs$/.test(p) ? Desk.home : p)
        back = back.filter(function (b) { return b !== gone })
        say("“" + Desk.nameOf(gone).replace(/^[a-z-]+:.*$/, "What was open") + "” is no longer there")
    }
    function goBack() {
        if (searching) { search.text = ""; folder.search = ""; return }
        if (!back.length) return
        var b = back.slice(), p = b.pop(), from = folder.path
        ahead = ahead.concat([from]); back = b
        arrivals = [from]
        settle(p)
    }
    function goAhead() {
        if (!ahead.length) return
        var f = ahead.slice(), p = f.pop()
        back = back.concat([folder.path]); ahead = f
        settle(p)
    }
    function up() {
        // Above a stick, a phone or a server there is only the place where they are put.
        if (trash || folder.path === "/" || (root && folder.path === root.path)) return
        var from = folder.path
        go(Desk.parentOf(from))
        arrivals = [from]
    }
    function open(row) {
        var it = folder.at(row)
        if (!it.path) return
        if (trash) return say("Put it back first to open it", "Put back", function () { Work.restore([it.path]) })
        if (it.dir && !Desk.bundle(it.path)) go(it.path)
        else Desk.open(it.path)
    }
    function openSelected() {
        var s = folder.selected()
        if (s.length === 1) return open(folder.rowOf(s[0]))
        if (s.length > 12) return say("That would be " + s.length + " windows. Open fewer at a time")
        for (var i = 0; i < s.length; i++) if (!Desk.isFolder(s[i]) || Desk.bundle(s[i])) Desk.open(s[i])
    }
    /** Into the part that nothing floats over. */
    function show(row) {
        var h = grid ? cells.cellHeight : 30
        var y = (grid ? Math.floor(row / Math.max(1, Math.floor(cells.width / cells.cellWidth))) : row) * h + view.originY
        if (y < view.contentY + view.topMargin) view.contentY = y - view.topMargin
        // The list is only as tall as what is in it; this is as tall as it can be.
        else if (y + h > view.contentY + view.parent.height - 46) view.contentY = y + h - view.parent.height + 46
    }

    // ── doing things ───────────────────────────────────────────
    function names(paths) {
        return paths.length === 1 ? "“" + (folder.at(folder.rowOf(paths[0])).name || Desk.nameOf(paths[0])) + "”" : paths.length + " items"
    }
    /** Bring files here; `cut` takes them from where they are. */
    function bring(paths, into, cut) {
        if (!paths.length) return
        if (into === "trash:") return Work.trash(paths)
        if (!Desk.writable(into)) return say("You are not allowed to put things in this folder")
        var taken = Work.clashes(paths, into)
        var act = function (how) { if (cut) Work.move(paths, into, how); else Work.copy(paths, into, how) }
        if (!taken.length) return act("both")
        ask({
            title: taken.length === 1 ? "“" + taken[0] + "” is in " + (Desk.nameOf(into) || "/") + " already"
                                      : taken.length + " of these names are in " + (Desk.nameOf(into) || "/") + " already",
            text: taken.length > 1 ? taken.slice(0, 6).join("\n") + (taken.length > 6 ? "\nand " + (taken.length - 6) + " more" : "")
                                   : "Folders of the same name are joined. Replacing a file cannot be undone.",
            buttons: [{ t: "Replace", a: "replace" }, { t: "Skip", a: "skip" }, { t: "Keep both", a: "both", solid: true }],
            then: function (a) { if (a) act(a) }
        })
    }
    function paste() {
        if (!canWrite) return say(trash ? "Things get in here by being deleted" : searching ? "Leave the search first" : "You are not allowed to put things in this folder")
        var c = Desk.clipFiles()
        if (!c.paths || !c.paths.length) return
        bring(c.paths, folder.path, c.cut)
        if (c.cut) Desk.clearClip()
    }
    function toTrash() {
        var s = folder.selected()
        if (!s.length) return
        if (trash || Desk.away(s[0])) return eraseForGood()
        Work.trash(s)
    }
    function eraseForGood() {
        var s = folder.selected()
        if (!s.length) return
        ask({ title: "Delete " + names(s) + " for good?", text: Desk.away(s[0]) ? "There is no trash there, and no way back from this." : "Not to the trash. There is no way back from this.",
              buttons: [{ t: "Hold to delete", a: "yes", hold: true }], then: function (a) { if (a) Work.erase(s) } })
    }
    function emptyTrash() {
        ask({ title: "Empty the trash?", text: folder.count + (folder.count === 1 ? " item is" : " items are") + " deleted for good.",
              buttons: [{ t: "Hold to empty", a: "yes", hold: true }], then: function (a) { if (a) Work.emptyTrash() } })
    }
    function rename() {
        var s = folder.selected()
        if (s.length !== 1 || trash) return
        var n = Desk.nameOf(s[0]), dot = n.lastIndexOf(".")
        ask({ title: "Rename", field: "New name", value: n, stem: dot > 0 && !Desk.isFolder(s[0]) ? dot : n.length,
              buttons: [{ t: "Rename", a: "ok", solid: true }],
              then: function (a, t) {
                  if (!a) return ""
                  var no = Work.rename(s[0], t)
                  if (no) return no
                  win.arrivals = [Desk.parentOf(s[0]) + "/" + t]
                  folder.refresh()
                  return ""
              } })
    }
    function make(isFolder) {
        if (!canWrite) return say("Nothing can be made here")
        ask({ title: isFolder ? "New folder" : "New file", field: "Name", value: isFolder ? "New folder" : "notes.txt", stem: isFolder ? undefined : 5,
              buttons: [{ t: "Make", a: "ok", solid: true }],
              then: function (a, t) {
                  if (!a) return ""
                  var no = isFolder ? Work.makeFolder(folder.path, t) : Work.makeFile(folder.path, t)
                  if (no) return no
                  win.arrivals = [(folder.path === "/" ? "" : folder.path) + "/" + t]
                  folder.refresh()
                  return ""
              } })
    }
    function facts() {
        var s = folder.selected()
        if (!s.length) s = trash ? [] : [folder.path]
        if (!s.length) return
        about = s
        aboutRows = s.length === 1 ? Desk.facts(s[0]) : [{ t: "Kind", v: s.length + " items" }]
        ask({ title: s.length === 1 ? Desk.nameOf(s[0]) || "/" : names(s), rows: aboutRows,
              buttons: s.length === 1 && !Desk.isFolder(s[0]) ? [{ t: "SHA-256", a: "sum" }] : [],
              then: function (a) {
                  if (a === "sum") { Desk.hash(s[0]); return "Working it out…" }
                  Desk.stopWork(); win.about = []
                  return ""
              } })
        Desk.weigh(s)
    }
    property var about: []
    property var aboutRows: []

    // The password goes to the disk service and nowhere else.
    function unlock(device, name, why) {
        var it = Desk.drives.find(function (d) { return d.device === device }) || {}
        var whose = it.fs === "BitLocker" ? "It is locked with BitLocker: its password opens it, or the recovery key that Windows gave."
                  : it.fs === "apfs" ? "It is locked as a Mac does it: the password there opens it." : "It is encrypted, and has a password of its own."
        win.ask({ title: "Unlock " + name, text: why || whose, field: "Password", secret: true,
            buttons: [{ t: "Unlock", a: "yes", solid: true }],
            then: function (a, text) {
                if (a === "") return ""
                if (text === "") return "It has one."
                win.say("Unlocking…")
                Desk.unlock(device, text)
                return ""
            } })
    }

    Connections {
        target: Elsewhere
        function onOpened(path) { win.go(path) }
        function onClosed(path) {
            win.back = win.back.filter(function (b) { return b.indexOf(path) !== 0 })
            win.ahead = win.ahead.filter(function (b) { return b.indexOf(path) !== 0 })
            if (folder.path === path || folder.path.indexOf(path + "/") === 0) { win.settle(Desk.home); win.say("It is no longer connected") }
        }
        function onFailed(why) { letIn.shut(); win.say(why) }
        function onAsked(what) { letIn.ask(what) }
        // A computer that was not seen before, or that is not the one it was.
        function onQuestioned(text, choices) {
            var given = false
            win.ask({ title: "Is it the one you mean?", text: text,
                buttons: [{ t: choices[0] || "Yes", a: "0", solid: true }],
                then: function (a) { if (given) return ""; given = true; if (a === "") Elsewhere.cancel(); else Elsewhere.choose(Number(a)); return "" } })
        }
        function onShares(server, which) {
            win.ask({ title: "Which folder of " + server + "?", picks: which.map(function (w) { return w.t }),
                then: function (a) { if (a !== "") Elsewhere.connectTo(which[Number(a)].uri); return "" } })
        }
    }
    function connect() {
        ask({ title: "Connect to a computer", field: "nas/photos",
            text: "A Windows or network folder: \\\\nas\\photos. A computer with SSH: me@host. Or an address that starts with sftp, ftp, https or smb.",
            buttons: [{ t: "Connect", a: "yes", solid: true }],
            then: function (a, t) {
                if (a === "") return ""
                if (!Elsewhere.fits(t)) return "That is not the address of a computer."
                win.say("Connecting…")
                Elsewhere.connectTo(t)
                return ""
            } })
    }

    Connections {
        target: Desk
        function onWeighed(bytes, items, finished) {
            if (!win.about.length) return
            var r = win.aboutRows.filter(function (x) { return x.t !== "Size" })
            r.splice(1, 0, { t: "Size", v: Desk.size(bytes) + " (" + bytes.toLocaleString(Qt.locale("C"), "f", 0) + " bytes)"
                             + (items ? ", " + items + " items inside" : "") + (finished ? "" : " …") })
            win.aboutRows = r
            win.tell(r)
        }
        function onHashed(path, sum) {
            if (win.about[0] !== path) return
            win.aboutRows = win.aboutRows.concat([{ t: "SHA-256", v: sum }])
            win.tell(win.aboutRows)
        }
        function onMounted(path) { win.go(path) }
        function onLocked(device, why) {
            var d = Desk.drives.filter(function (x) { return x.device === device })
            if (d.length) win.unlock(device, d[0].t, why)
        }
        function onTrouble(why) { win.say(why) }
        function onSaid(what) { win.say(what) }
        function onHandlers(path, apps) {
            if (!apps.length) return win.say("Nothing here opens this kind of file")
            win.openers = apps
            win.popup(win.contentItem, win.menuAt.x, win.menuAt.y, apps.map(function (a, i) {
                return { label: a.name, action: "with:" + i } }))
        }
    }
    property var openers: []
    property point menuAt: Qt.point(0, 0)

    Timer { id: late; interval: 1300; onTriggered: folder.refresh() }
    Connections {
        target: Work
        function onFinished(summary, errors, made) {
            if (made.length && Desk.parentOf(made[0]) === folder.path) win.arrivals = made
            folder.refresh()
            // What was put on a phone is seen a second later.
            if (win.far) late.restart()
            if (errors.length)
                win.ask({ title: summary || (errors.length === 1 ? "That did not work" : errors.length + " things did not work"),
                          text: errors.slice(0, 8).join("\n") + (errors.length > 8 ? "\nand more" : "") })
            else if (summary)
                win.say(summary, Work.undoText ? "Undo" : "", function () { Work.undo() })
        }
    }
    onClosing: function (e) {
        if (!Work.busy) return
        e.accepted = false
        ask({ title: "Still busy: " + (Work.now.title || ""), text: "Stopping leaves what is done, done, and nothing half written.",
              buttons: [{ t: "Stop and close", a: "stop" }, { t: "Let it finish", a: "wait", solid: true }],
              then: function (a) { if (a === "stop") { Work.stop(); leave.start() } } })
    }
    Timer { id: leave; interval: 100; repeat: true; onTriggered: if (!Work.busy) win.close() }

    // ── menus ──────────────────────────────────────────────────
    function menuFor(item, x, y) {
        var p = item.mapToItem(null, x, y)
        menuAt = Qt.point(p.x, p.y)
        var s = folder.selected(), one = s.length === 1 ? folder.at(folder.rowOf(s[0])) : null, e
        if (trash)
            e = s.length ? [{ label: "Put back", action: "restore" }, { separator: true },
                            { label: "Delete for good…", action: "erase", danger: true }]
                         : [{ label: "Empty the trash…", action: "empty", danger: true, enabled: folder.count > 0 }]
        else if (!s.length)
            e = [{ label: "New folder…", action: "folder", enabled: canWrite }, { label: "New file…", action: "file", enabled: canWrite },
                 { separator: true },
                 { label: "Paste", action: "paste", enabled: Desk.canPaste && canWrite },
                 { label: "Select all", action: "all" }, { separator: true },
                 { label: "Terminal here", action: "term" },
                 { label: folder.hidden ? "Conceal hidden files" : "Show hidden files", action: "hidden" },
                 { separator: true }, { label: "About this folder", action: "facts" }]
        else {
            e = [{ label: "Open", action: "open" }]
            if (one && !one.dir) e.push({ label: "Open with…", action: "with" })
            if (one && one.dir) e.push({ label: "Open in a new window", action: "window" }, { label: "Terminal here", action: "term" })
            if (searching) e.push({ label: "Go to where it is", action: "reveal" })
            e.push({ separator: true }, { label: "Cut", action: "cut" }, { label: "Copy", action: "copy" },
                   { label: "Copy path", action: "path" }, { separator: true })
            if (one) e.push({ label: "Rename…", action: "rename" })
            if (one && one.glyph === "archive") e.push({ label: "Extract here", action: "extract" })
            e.push({ label: "Compress…", action: "compress" }, { label: "Send with Drop…", action: "drop" }, { separator: true },
                   { label: far ? "Delete for good…" : "Move to trash", action: "trash", danger: true }, { separator: true }, { label: "About", action: "facts" })
        }
        popup(item, x, y, e)
    }
    onPicked: function (a) {
        var s = folder.selected()
        if (a.indexOf("with:") === 0) return Desk.openWith(openers[Number(a.slice(5))].file, s)
        switch (a) {
        case "open": return openSelected()
        case "with": return Desk.askHandlers(s[0])
        case "window": return Desk.app("files", [s[0]])
        case "term": return Desk.terminal(s.length === 1 && Desk.isFolder(s[0]) ? s[0] : folder.path)
        case "reveal": var to = Desk.parentOf(s[0]); go(to); arrivals = [s[0]]; return
        case "cut": return Desk.putFiles(s, true)
        case "copy": return Desk.putFiles(s, false)
        case "path": Desk.putText(s.join("\n")); return say("Path copied")
        case "paste": return paste()
        case "all": return folder.selectAll()
        case "rename": return rename()
        case "extract": return Desk.extract(s)
        case "compress": return Desk.archive(s)
        case "drop": return Desk.sendWithDrop(s)
        case "trash": return toTrash()
        case "restore": return Work.restore(s)
        case "erase": return eraseForGood()
        case "empty": return emptyTrash()
        case "folder": return make(true)
        case "file": return make(false)
        case "hidden": folder.hidden = !folder.hidden; return Desk.remember("files/hidden", folder.hidden)
        case "facts": return facts()
        }
    }

    // ── keys ───────────────────────────────────────────────────
    readonly property bool typing: search.focused || address.visible
    component Key: Shortcut { enabled: !win.modal && !win.typing }
    Key { sequences: ["Alt+Left"]; onActivated: win.goBack() }
    Key { sequences: ["Alt+Right"]; onActivated: win.goAhead() }
    Key { sequences: ["Alt+Up", "Backspace"]; onActivated: win.up() }
    Key { sequences: ["Ctrl+C"]; onActivated: if (folder.selectedCount) { Desk.putFiles(folder.selected(), false); win.say(win.names(folder.selected()) + " copied") } }
    Key { sequences: ["Ctrl+X"]; onActivated: if (folder.selectedCount && !win.trash) Desk.putFiles(folder.selected(), true) }
    Key { sequences: ["Ctrl+V"]; onActivated: win.paste() }
    Key { sequences: ["Ctrl+Z"]; onActivated: Work.undo() }
    Key { sequences: ["Ctrl+A"]; onActivated: folder.selectAll() }
    Key { sequences: ["Delete"]; onActivated: win.toTrash() }
    Key { sequences: ["Shift+Delete"]; onActivated: win.eraseForGood() }
    Key { sequences: ["F2"]; onActivated: win.rename() }
    Key { sequences: ["F5", "Ctrl+R"]; onActivated: folder.refresh() }
    Key { sequences: ["Ctrl+N"]; onActivated: Desk.app("files", [folder.path]) }
    Key { sequences: ["Ctrl+Shift+N"]; onActivated: win.make(true) }
    Key { sequences: ["Ctrl+H"]; onActivated: win.picked("hidden") }
    Key { sequences: ["Ctrl+I", "Alt+Return"]; onActivated: win.facts() }
    Key { sequences: ["Ctrl+1"]; onActivated: win.grid = false }
    Key { sequences: ["Ctrl+2"]; onActivated: win.grid = true }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+L"]; onActivated: address.begin() }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+F"]; onActivated: search.focusInput() }
    Shortcut { enabled: look.visible; sequences: ["Escape", "Space"]; onActivated: look.visible = false }

    property string typed: ""
    Timer { id: pause; interval: 900; onTriggered: win.typed = "" }
    function keys(e) {
        if (look.visible && (e.key < Qt.Key_Left || e.key > Qt.Key_Down)) return
        var across = grid ? Math.max(1, Math.floor(cells.width / cells.cellWidth)) : 1
        var page = Math.max(1, Math.floor(view.height / (grid ? cells.cellHeight : 30))) * across
        var to = -1, n = folder.count
        switch (e.key) {
        case Qt.Key_Down: to = at < 0 ? 0 : at + across; break
        case Qt.Key_Up: to = at < 0 ? n - 1 : at - across; break
        case Qt.Key_Right: if (!grid) return; to = at + 1; break
        case Qt.Key_Left: if (!grid) return; to = at < 0 ? 0 : at - 1; break
        case Qt.Key_Home: to = 0; break
        case Qt.Key_End: to = n - 1; break
        case Qt.Key_PageDown: to = Math.min(n - 1, at + page); break
        case Qt.Key_PageUp: to = Math.max(0, at - page); break
        case Qt.Key_Return: case Qt.Key_Enter: if (!(e.modifiers & Qt.AltModifier)) { openSelected(); e.accepted = true } return
        case Qt.Key_Escape: if (searching) { search.text = ""; folder.search = "" } else folder.clearSelection(); e.accepted = true; return
        case Qt.Key_Space: if (!typed) { look.begin(); e.accepted = true; return }
        }
        if (to >= 0 || e.key === Qt.Key_Up) {
            e.accepted = true
            if (to < 0 || to >= n) return
            at = to
            folder.select(to, false, (e.modifiers & Qt.ShiftModifier) !== 0)
            show(to)
            if (look.visible) look.fill()
            return
        }
        if (e.text && e.text.charCodeAt(0) >= 32 && !(e.modifiers & (Qt.ControlModifier | Qt.AltModifier))) {
            typed += e.text
            pause.restart()
            var r = folder.startingWith(typed, typed.length > 1 ? at : at + 1)
            if (r >= 0) { at = r; folder.select(r, false, false); show(r) }
            e.accepted = true
        }
    }

    // ── one thing in the list, however it is drawn ─────────────
    component Thing: MouseArea {
        id: thing
        property int row: -1
        property string path: ""
        property bool dir: false
        property bool chosen: false
        property point from: Qt.point(0, 0)
        property bool waits: false
        readonly property bool target: drop.containsDrag && dir
        hoverEnabled: true
        preventStealing: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.BackButton | Qt.ForwardButton
        onPressed: function (m) {
            win.view.forceActiveFocus()
            if (m.button === Qt.BackButton) return win.goBack()
            if (m.button === Qt.ForwardButton) return win.goAhead()
            from = Qt.point(m.x, m.y)
            win.at = row
            var add = (m.modifiers & Qt.ControlModifier) !== 0, range = (m.modifiers & Qt.ShiftModifier) !== 0
            // Of several selected, the press may be the start of moving them all.
            waits = chosen && !add && !range
            if (!waits) folder.select(row, add, range)
            if (m.button === Qt.RightButton) { waits = false; win.menuFor(thing, m.x, m.y) }
        }
        onReleased: function (m) { if (waits && m.button === Qt.LeftButton) folder.select(row, false, false); waits = false }
        onDoubleClicked: function (m) { if (m.button === Qt.LeftButton && !m.modifiers) win.open(row) }
        onPositionChanged: function (m) {
            if (!(m.buttons & Qt.LeftButton) || Math.abs(m.x - from.x) + Math.abs(m.y - from.y) < 9 || win.trash) return
            waits = false
            carrier.lift()
        }
        DropArea {
            id: drop
            anchors.fill: parent
            enabled: thing.dir && !(thing.chosen && win.dragging)
            keys: ["text/uri-list"]
            onDropped: function (d) { win.dropped(d, thing.path) }
        }
    }
    Item {
        id: carrier
        width: tag.width; height: 26
        x: -999
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: Qt.CopyAction | Qt.MoveAction
        Drag.hotSpot: Qt.point(-10, -10)
        Rectangle { anchors.fill: parent; radius: 9; color: Theme.accent }
        Text {
            id: tag
            leftPadding: 12; rightPadding: 12
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.paper
            font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Normal
        }
        function lift() {
            if (win.dragging) return
            win.dragging = true
            var s = folder.selected()
            tag.text = win.names(s)
            Drag.mimeData = { "text/uri-list": s.map(function (x) { return Desk.toUrl(x) }).join("\r\n"), "text/plain": s.join("\n") }
            carrier.grabToImage(function (shot) {
                carrier.Drag.imageSource = shot.url
                carrier.Drag.startDrag(Qt.CopyAction | Qt.MoveAction)
                win.dragging = false
            })
        }
    }
    function dropped(d, into) {
        var paths = Desk.toPaths(d.urls)
        if (!paths.length) return
        // Whoever dragged it must not delete it as well: moving is done here.
        d.accept(Qt.CopyAction)
        if (into !== "trash:" && paths.every(function (p) { return Desk.parentOf(p) === into || p === into })) return
        bring(paths, into, dragging && Desk.sameDrive(paths[0], into))
    }

    // ── what is here ───────────────────────────────────────────
    Item {
        id: here
        anchors { fill: parent; leftMargin: side.width + 20 }

        DropArea {
            anchors.fill: parent
            enabled: !win.trash && !win.searching
            keys: ["text/uri-list"]
            onDropped: function (d) { win.dropped(d, folder.path) }
        }
        // The empty part: lets go of what is selected, and draws a box round more.
        MouseArea {
            id: empty
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.BackButton | Qt.ForwardButton
            property point from
            property bool boxing: false
            onPressed: function (m) {
                win.view.forceActiveFocus()
                if (m.button === Qt.BackButton) return win.goBack()
                if (m.button === Qt.ForwardButton) return win.goAhead()
                if (!(m.modifiers & Qt.ControlModifier)) folder.clearSelection()
                from = Qt.point(m.x, m.y)
                if (m.button === Qt.RightButton) win.menuFor(empty, m.x, m.y)
            }
            onPositionChanged: function (m) {
                if (!(m.buttons & Qt.LeftButton)) return
                if (!boxing && Math.abs(m.x - from.x) + Math.abs(m.y - from.y) < 6) return
                boxing = true
                box.x = Math.min(m.x, from.x); box.y = Math.min(m.y, from.y)
                box.width = Math.abs(m.x - from.x); box.height = Math.abs(m.y - from.y)
                var hit = [], v = win.view, o = v.mapFromItem(here, box.x, box.y)
                var top = o.y + v.contentY - v.originY, left = o.x
                if (win.grid) {
                    var n = Math.max(1, Math.floor(v.width / cells.cellWidth))
                    for (var i = 0; i < folder.count; i++) {
                        var x = (i % n) * cells.cellWidth, y = Math.floor(i / n) * cells.cellHeight
                        if (x + 12 < left + box.width && x + cells.cellWidth - 12 > left && y + 8 < top + box.height && y + cells.cellHeight - 8 > top) hit.push(i)
                    }
                } else {
                    for (var r = Math.max(0, Math.floor(top / 30)); r < folder.count && r * 30 < top + box.height; r++) hit.push(r)
                }
                folder.selectRows(hit, false)
            }
            onReleased: boxing = false
            onCanceled: boxing = false
        }

        Item {
            id: head
            visible: !win.grid
            z: 5
            anchors { left: parent.left; right: parent.right; rightMargin: 14 }
            y: win.top
            height: 26
            Rectangle { anchors.fill: parent; radius: 13; color: Theme.sheet(0.92); border.width: 1; border.color: Theme.rule }
            component Head: Text {
                property string key: ""
                readonly property bool on: folder.sort === key
                anchors.verticalCenter: parent.verticalCenter
                color: on || hot.hovered ? Theme.accent : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs; font.weight: Font.Normal
                HoverHandler { id: hot; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    onTapped: {
                        // New and large first is what one looks for.
                        folder.sortBy(key, on ? !folder.down : key === "when" || key === "size")
                        Desk.remember("files/sort", folder.sort); Desk.remember("files/down", folder.down)
                    }
                }
            }
            Head { x: 34; key: "name"; text: "Name" + head.mark(this) }
            Head { anchors.right: parent.right; anchors.rightMargin: 8; key: "when"; text: (win.trash ? "Deleted" : "Changed") + head.mark(this) }
            Head { x: parent.width - rows.kindRight; visible: rows.wideKind; key: "kind"; text: "Kind" + head.mark(this) }
            Head { anchors.right: parent.right; anchors.rightMargin: rows.sizeRight; key: "size"; text: "Size" + head.mark(this) }
            function mark(h) { return h.on ? (folder.down ? " ↓" : " ↑") : "" }
        }

        ListView {
            id: rows
            readonly property bool wideKind: width > 620
            readonly property int kindWide: 150
            readonly property int kindRight: 118 + kindWide
            readonly property int sizeRight: wideKind ? 118 + kindWide + 24 : 118
            visible: !win.grid
            anchors { left: parent.left; right: parent.right; rightMargin: 14 }
            // It goes on under what floats over it.
            topMargin: win.top + 32
            bottomMargin: 54
            // Only as tall as it is full, so that what is under it can be pressed.
            height: Math.min(parent.height, contentHeight + topMargin)
            clip: true
            model: win.grid ? null : folder
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            focus: !win.grid
            Keys.onPressed: function (e) { win.keys(e) }
            delegate: Thing {
                id: line
                required property int index
                required property string name
                required property string kind
                required property string glyph
                required property string note
                required property real size
                required property real when
                required property bool link
                required property bool concealed
                required property bool broken
                required path
                required dir
                required chosen
                row: index
                width: rows.width
                height: 30
                readonly property color ink: chosen ? Theme.paper : Theme.accent
                readonly property bool faded: concealed || broken || Desk.cut.indexOf(path) >= 0

                Rectangle {
                    anchors { fill: parent; topMargin: 1; bottomMargin: 1 }
                    radius: 9
                    color: line.chosen ? Theme.accent : line.target ? Theme.tint(0.16) : line.containsMouse ? Theme.tint(0.05) : "transparent"
                    border.width: !line.chosen && win.at === line.index && rows.activeFocus ? 1 : 0
                    border.color: Theme.hairline
                }
                GlyphIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; width: 11; height: 11; glyph: line.glyph; stroke: line.ink; opacity: line.faded ? 0.45 : 1 }
                Text {
                    id: title
                    x: 34
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, line.width - x - rows.sizeRight - 74)
                    text: line.name + (line.link ? "  →" : "")
                    textFormat: Text.PlainText
                    elide: Text.ElideMiddle
                    color: line.ink
                    opacity: line.faded ? 0.5 : 1
                    font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
                }
                Text {
                    // Where it is, when they are not all in one place.
                    visible: line.note !== ""
                    anchors { left: title.right; leftMargin: 10; verticalCenter: parent.verticalCenter }
                    width: Math.max(0, line.width - title.x - title.width - rows.sizeRight - 90)
                    text: line.note.replace(Desk.home, "~")
                    textFormat: Text.PlainText
                    elide: Text.ElideLeft
                    color: line.chosen ? Theme.paper : Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.size2xs
                }
                Text {
                    anchors { right: parent.right; rightMargin: rows.sizeRight; verticalCenter: parent.verticalCenter }
                    text: line.dir || line.broken ? "" : Desk.size(line.size)
                    color: line.chosen ? Theme.paper : Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs
                }
                Text {
                    visible: rows.wideKind
                    anchors { right: parent.right; rightMargin: rows.kindRight - rows.kindWide; verticalCenter: parent.verticalCenter }
                    width: rows.kindWide
                    text: line.kind
                    elide: Text.ElideRight
                    color: line.chosen ? Theme.paper : Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs
                }
                Text {
                    anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: Desk.when(line.when)
                    color: line.chosen ? Theme.paper : Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs
                }
            }
        }

        GridView {
            id: cells
            visible: win.grid
            anchors { left: parent.left; right: parent.right; rightMargin: 14 }
            topMargin: win.top + 4
            bottomMargin: 54
            height: Math.min(parent.height, contentHeight + topMargin)
            clip: true
            model: win.grid ? folder : null
            // As many as fit, and the rest shared out between them.
            cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 112)))
            cellHeight: 108
            boundsBehavior: Flickable.StopAtBounds
            reuseItems: true
            focus: win.grid
            Keys.onPressed: function (e) { win.keys(e) }
            delegate: Thing {
                id: cell
                required property int index
                required property string name
                required property string glyph
                required property real when
                required property bool link
                required property bool concealed
                required property bool broken
                required path
                required dir
                required chosen
                row: index
                width: cells.cellWidth
                height: cells.cellHeight
                readonly property bool faded: concealed || broken || Desk.cut.indexOf(path) >= 0
                Rectangle {
                    anchors { fill: parent; margins: 3 }
                    radius: 12
                    color: cell.target ? Theme.tint(0.16) : cell.containsMouse || cell.chosen ? Theme.tint(cell.chosen ? 0.1 : 0.05) : "transparent"
                    border.width: !cell.chosen && win.at === cell.index && cells.activeFocus ? 1 : 0
                    border.color: Theme.hairline
                }
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 11
                    width: 76; height: 52
                    opacity: cell.faded ? 0.45 : 1
                    Image {
                        id: thumb
                        readonly property bool wanted: source != ""
                        anchors.centerIn: parent
                        asynchronous: true
                        source: win.face(cell.glyph, cell.name, cell.when, cell.path)
                        sourceSize: Qt.size(76 * Screen.devicePixelRatio, 52 * Screen.devicePixelRatio)
                        width: implicitWidth / Screen.devicePixelRatio; height: implicitHeight / Screen.devicePixelRatio
                        visible: wanted && status === Image.Ready && implicitWidth > 1
                        Rectangle { anchors.fill: parent; color: "transparent"; border.width: 1; border.color: Theme.line }
                    }
                    Rectangle {     // a film, and not a picture of one
                        visible: thumb.visible && cell.glyph === "film"
                        anchors.centerIn: parent
                        width: 20; height: 20; radius: 10
                        color: Theme.paper
                        GlyphIcon { anchors.centerIn: parent; width: 11; height: 11; glyph: "play"; stroke: Theme.accent }
                    }
                    GlyphIcon { anchors.centerIn: parent; visible: !thumb.visible; width: 44; height: 44; glyph: cell.glyph; stroke: Theme.accent }
                }
                Rectangle {
                    anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 67 }
                    width: word.width + 12; height: word.height + 4
                    radius: 7
                    color: cell.chosen ? Theme.accent : "transparent"
                    Text {
                        id: word
                        anchors.centerIn: parent
                        width: Math.min(implicitWidth, cell.width - 22)
                        horizontalAlignment: Text.AlignHCenter
                        text: cell.name + (cell.link ? " →" : "")
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                        maximumLineCount: 2
                        elide: Text.ElideRight
                        color: cell.chosen ? Theme.paper : Theme.accent
                        opacity: cell.faded ? 0.5 : 1
                        font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Normal
                    }
                }
            }
        }
        Rectangle {
            id: box
            visible: empty.boxing
            color: Theme.tint(0.06)
            border.width: 1
            border.color: Theme.hairline
        }
        Scroller { flick: win.view; anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: win.top + 4; bottom: parent.bottom; bottomMargin: 18 } }

        Column {
            anchors.centerIn: parent
            visible: folder.count === 0 && !folder.loading
            spacing: 14
            GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; opacity: 0.35
                        glyph: folder.error ? "lock" : win.trash ? "trash" : win.searching ? "search" : "files" }
            Text {
                text: folder.error ? folder.error : win.trash ? "The trash is empty" : win.searching ? "Nothing is called that in here" : "Nothing here yet"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeMd
            }
        }
    }

    // ── what floats over it ────────────────────────────────────
    chrome: Item {
        anchors.fill: parent
        // ── the bar at the top ─────────────────────────────────────
        Item {
            id: bar
            anchors { left: side.right; leftMargin: 10; right: parent.right; rightMargin: win.controls + 10; top: parent.top; topMargin: 10 }
            height: 36
            Capsule {
                id: ways
                ToolButton { glyph: "left"; tip: "Back"; enabled: win.back.length > 0 || win.searching; onClicked: win.goBack() }
                ToolButton { glyph: "right"; tip: "Forward"; enabled: win.ahead.length > 0; onClicked: win.goAhead() }
                ToolButton { glyph: "up"; tip: "Up"; enabled: !win.trash && folder.path !== "/" && !(win.root && folder.path === win.root.path); onClicked: win.up() }
            }

            // Where this is; each part goes there, and the empty end is to type in.
            Item {
                id: trail
                anchors { left: ways.right; leftMargin: 8; right: search.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                height: 36
                Glass { radius: 18; clarity: 0.45; fixed: true }
                Rectangle { anchors.fill: parent; radius: 18; color: "transparent"; visible: edge.hovered || address.visible; border.width: 1; border.color: Theme.hairline }
                HoverHandler { id: edge }
                TapHandler { onTapped: address.begin() }
                readonly property var parts: {
                    if (win.trash) return [{ t: "Trash", p: "trash:" }]
                    var out = [], p = folder.path
                    if (win.root) {
                        var d = win.root.path
                        out.push({ t: win.root.t, p: d })
                        p.slice(d.length).split("/").forEach(function (s) { if (s) { d += "/" + s; out.push({ t: s, p: d }) } })
                        return out
                    }
                    var inHome = p === Desk.home || p.indexOf(Desk.home + "/") === 0
                    var at = inHome ? Desk.home : ""
                    out.push(inHome ? { t: "Home", p: Desk.home } : { t: "Computer", p: "/" })
                    p.slice(at.length).split("/").forEach(function (s) { if (s) { at += "/" + s; out.push({ t: s, p: at }) } })
                    return out
                }
                Item {
                    anchors { fill: parent; leftMargin: 8; rightMargin: 8 }
                    clip: true
                    visible: !address.visible
                    Row {
                        id: crumbs
                        anchors.verticalCenter: parent.verticalCenter
                        // The end of the path is what tells one place from another.
                        x: Math.min(0, parent.width - width)
                        Repeater {
                            model: trail.parts
                            Row {
                                id: crumb
                                required property var modelData
                                required property int index
                                readonly property bool last: index === trail.parts.length - 1
                                Text { visible: crumb.index > 0; text: "/"; color: Theme.textMuted; anchors.verticalCenter: parent.verticalCenter
                                       font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                                Item {
                                    width: Math.min(180, label.implicitWidth + 14); height: 22
                                    Rectangle { anchors.fill: parent; radius: 7; color: on.hovered || into.containsDrag ? Theme.tint(0.1) : "transparent" }
                                    Text {
                                        id: label
                                        anchors.centerIn: parent
                                        width: Math.min(implicitWidth, 166)
                                        elide: Text.ElideMiddle
                                        text: crumb.modelData.t
                                        textFormat: Text.PlainText
                                        color: crumb.last ? Theme.accent : Theme.textMuted
                                        font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: crumb.last ? Font.Normal : Font.Light
                                    }
                                    HoverHandler { id: on; cursorShape: Qt.PointingHandCursor }
                                    TapHandler { gesturePolicy: TapHandler.ReleaseWithinBounds; onTapped: crumb.last ? address.begin() : win.go(crumb.modelData.p) }
                                    DropArea { id: into; anchors.fill: parent; keys: ["text/uri-list"]; onDropped: function (d) { win.dropped(d, crumb.modelData.p) } }
                                }
                            }
                        }
                    }
                }
                TextInput {
                    id: address
                    anchors { fill: parent; leftMargin: 14; rightMargin: 14 }
                    visible: false
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    selectByMouse: true
                    color: Theme.accent; selectionColor: Theme.accent; selectedTextColor: Theme.paper
                    font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
                    function begin() { text = folder.path; visible = true; forceActiveFocus(); selectAll() }
                    onActiveFocusChanged: if (!activeFocus) visible = false
                    Keys.onEscapePressed: win.view.forceActiveFocus()
                    onAccepted: {
                        var p = Desk.toPath(text)
                        if (p === "trash:" || Desk.isFolder(p)) win.go(p)
                        else if (Desk.exists(p)) { win.go(Desk.parentOf(p)); win.arrivals = [p]; folder.refresh() }
                        else return win.say("There is no " + p)
                        win.view.forceActiveFocus()
                    }
                }
            }
            HudField {
                id: search
                readonly property bool focused: !!win.activeFocusItem && win.activeFocusItem.parent === search
                anchors { right: tools.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                width: Math.max(110, Math.min(190, win.width * 0.18))
                height: 36
                glass: true
                placeholder: win.trash ? "Trash" : "Search in here"
                enabled: !win.trash
                onEdited: wait.restart()
                onAccepted: { wait.stop(); folder.search = text; win.view.forceActiveFocus() }
                onEscaped: { text = ""; folder.search = ""; win.view.forceActiveFocus() }
                Timer { id: wait; interval: 250; onTriggered: folder.search = search.text }
            }
            Capsule {
                id: tools
                anchors.right: parent.right
                ToolButton { glyph: "rows"; tip: "List"; on: !win.grid; onClicked: win.grid = false }
                ToolButton { glyph: "grid"; tip: "Icons"; on: win.grid; onClicked: win.grid = true }
                ToolButton { id: more; glyph: "more"; tip: "More"; onClicked: { folder.clearSelection(); win.menuFor(more, more.width, more.height + 4) } }
            }
        }

        // ── places ─────────────────────────────────────────────────
        Item {
            id: side
            anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 10 }
            width: win.width < 700 ? 52 : 176
            readonly property bool narrow: width < 100
            Glass { radius: 18; clarity: 0.4; fixed: true }

            component Place: Item {
                id: place
                property var it: ({})
                property bool drive: false
                readonly property bool here: it.path !== "" && folder.path === it.path
                width: side.width - 16
                height: 30
                Rectangle {
                    anchors.fill: parent; radius: 10
                    color: place.here ? Theme.accent : on.hovered || over.containsDrag ? Theme.tint(0.08) : "transparent"
                }
                GlyphIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; width: 11; height: 11
                            glyph: place.it.glyph || "drive"; stroke: place.here ? Theme.paper : Theme.accent }
                Text {
                    visible: !side.narrow
                    anchors { left: parent.left; leftMargin: 33; right: out.visible ? out.left : parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: place.it.t || ""
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    opacity: (place.drive || place.it.kind) && !place.it.path && !place.here ? 0.6 : 1
                    color: place.here ? Theme.paper : Theme.accent
                    font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
                }
                HoverHandler { id: on; cursorShape: Qt.PointingHandCursor }
                TapHandler {
                    onTapped: {
                        if (place.it.act) win.connect()
                        else if (place.it.kind) { if (!place.it.open) win.say("Opening “" + place.it.t + "”…"); Elsewhere.open(place.it.id) }
                        else if (place.it.path) win.go(place.it.path)
                        else if (place.it.locked) win.unlock(place.it.device, place.it.t, "")
                        else Desk.mount(place.it.device)
                    }
                }
                DropArea { id: over; anchors.fill: parent; enabled: !!place.it.path; keys: ["text/uri-list"]
                           onDropped: function (d) { win.dropped(d, place.it.path) } }
                Item {
                    id: out
                    readonly property bool old: place.it.kind === "server" && !place.it.open
                    visible: !side.narrow && (place.drive ? place.it.path !== "" && place.it.device !== "" : !!place.it.kind && (place.it.open || (old && on.hovered)))
                    anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                    width: 24; height: 24
                    Rectangle { anchors.fill: parent; radius: 8; color: press.hovered ? (place.here ? Qt.rgba(Theme.paper.r, Theme.paper.g, Theme.paper.b, 0.25) : Theme.tint(0.12)) : "transparent" }
                    GlyphIcon { anchors.centerIn: parent; width: 11; height: 11; glyph: out.old ? "close" : "eject"; stroke: place.here ? Theme.paper : Theme.accent }
                    HoverHandler { id: press }
                    TapHandler {
                        gesturePolicy: TapHandler.ReleaseWithinBounds
                        onTapped: {
                            // It cannot be let go of from inside.
                            if (place.it.path && folder.path.indexOf(place.it.path) === 0) win.go(Desk.home)
                            if (out.old) Elsewhere.forget(place.it.id)
                            else if (place.it.kind) Elsewhere.close(place.it.id)
                            else Desk.eject(place.it.device)
                        }
                    }
                }
            }
            Flickable {
                anchors { fill: parent; margins: 8; topMargin: 12 }
                contentHeight: list.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: list
                    spacing: 1
                    Repeater { model: Desk.places; Place { required property var modelData; it: modelData } }
                    Item { width: 1; height: 10 }
                    Text { visible: !side.narrow; leftPadding: 12; bottomPadding: 4; text: "Drives"; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                    Repeater { model: Desk.drives; Place { required property var modelData; it: modelData; drive: true } }
                    Repeater { model: Elsewhere.list.filter(function (e) { return e.kind !== "server" }); Place { required property var modelData; it: modelData } }
                    Item { width: 1; height: 10 }
                    Text { visible: !side.narrow; leftPadding: 12; bottomPadding: 4; text: "Network"; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                    Repeater { model: Elsewhere.list.filter(function (e) { return e.kind === "server" }); Place { required property var modelData; it: modelData } }
                    Place { it: ({ t: "Connect…", glyph: "plus", path: "", act: true }) }
                }
            }
        }

        // ── the foot ───────────────────────────────────────────────
        Item {
            id: foot
            anchors { right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 10 }
            width: line.width + (progress.visible || emptying.visible ? 26 : 30)
            height: 30
            Glass { radius: 15; clarity: 0.45; fixed: true }
            Row {
                id: line
                x: 15
                anchors.verticalCenter: parent.verticalCenter
                spacing: 12
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: folder.loading ? "Looking…"
                        : folder.selectedCount ? folder.selectedCount + " selected" + (folder.selectedSize ? ", " + Desk.size(folder.selectedSize) : "")
                        : folder.count + (folder.count === 1 ? " item" : " items") + (win.searching && folder.error ? ". " + folder.error : "")
                    color: Theme.accent
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs
                }
                Text {
                    visible: !progress.visible && !emptying.visible
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property real room: (folder.count, Desk.freeSpace(folder.path))
                    text: win.far && room < 0 ? "On another device" : Desk.size(Math.max(0, room)) + " free"
                    color: Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs
                }
                HudButton {
                    id: emptying
                    visible: win.trash && folder.count > 0 && !progress.visible
                    anchors.verticalCenter: parent.verticalCenter
                    implicitHeight: Theme.ctrlHeightSm
                    text: "Empty the trash…"
                    onClicked: win.emptyTrash()
                }
                Row {
                    id: progress
                    visible: Work.busy && slowly.done
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12
                    // Most things are over before they could be read about.
                    Timer { id: slowly; property bool done: false; interval: 350; running: Work.busy; onTriggered: done = true; onRunningChanged: if (!Work.busy) done = false }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, 260)
                        elide: Text.ElideMiddle
                        textFormat: Text.PlainText
                        text: (Work.now.title || "") + "  " + (Work.now.name || "")
                        color: Theme.accent
                        font.family: Theme.face; font.pixelSize: Theme.sizeXs
                    }
                    Item {
                        visible: (Work.now.portion || 0) >= 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: 130; height: 9
                        Rectangle { anchors.fill: parent; radius: 5; color: "transparent"; border.width: 1; border.color: Theme.hairline }
                        ScanFill { level: 1; portion: Math.max(0, Work.now.portion || 0) }
                    }
                    ToolButton { anchors.verticalCenter: parent.verticalCenter; implicitWidth: 24; implicitHeight: 24; glyph: "close"; onClicked: Work.stop() }
                }
            }
        }
    }

    // ── a closer look, without opening it ──────────────────────
    front: Item {
      anchors.fill: parent
      ConnectForm { id: letIn; anchors.fill: parent }
      Item {
        id: look
        visible: false
        anchors.fill: parent
        property var it: ({})
        property string text: ""
        function begin() { if (folder.selectedCount !== 1) return; Host.photograph(win); fill(); visible = true }
        function fill() {
            it = folder.at(folder.rowOf(folder.selected()[0] || ""))
            text = it.dir || win.face(it.glyph, it.name, 0, it.path) ? "" : Desk.peek(it.path || "")
        }
        Rectangle { anchors.fill: parent; color: Theme.veil; MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: look.visible = false
                    onWheel: function (e) { e.accepted = true } } }
        Item {
            width: Math.min(win.width - 60, 620)
            height: Math.min(win.height - 60, 460)
            anchors.centerIn: parent
            Glass { radius: 22; clarity: 0.12 }
            MouseArea { anchors.fill: parent }
            Image {
                id: big
                anchors { fill: parent; margins: 18; bottomMargin: 50 }
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                source: look.visible && look.it.path && !look.it.dir ? win.face(look.it.glyph, look.it.name, look.it.when, look.it.path) : ""
                sourceSize: Qt.size(1200, 900)
            }
            Text {
                anchors { fill: parent; margins: 20; bottomMargin: 50 }
                visible: look.text !== ""
                clip: true
                text: look.text
                textFormat: Text.PlainText
                color: Theme.accent
                wrapMode: Text.WrapAnywhere
                font.family: "JetBrains Mono"; font.pixelSize: Theme.sizeXs
            }
            GlyphIcon { anchors.centerIn: parent; anchors.verticalCenterOffset: -20; width: 99; height: 99
                        visible: look.text === "" && look.it.glyph !== "picture" && big.implicitWidth <= 1; glyph: look.it.glyph || "doc" }
            Text {
                anchors { left: parent.left; right: bigOpen.left; bottom: parent.bottom; margins: 18; bottomMargin: 20 }
                elide: Text.ElideMiddle
                textFormat: Text.PlainText
                text: (look.it.name || "") + "   " + (look.it.dir ? "" : Desk.size(look.it.size || 0))
                color: Theme.accent
                font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
            }
            HudButton { id: bigOpen; anchors { right: parent.right; bottom: parent.bottom; margins: 14 } text: "Open"
                        onClicked: { look.visible = false; win.openSelected() } }
        }
      }
    }
}
