import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Archives: what is inside one, as if it were a folder, and making them.
 *
 *   archive FILE                     look inside
 *   archive --extract-here FILE...   take all of it out, and be gone
 *   archive --add PATH...            make one of these
 * The work is in src/daily/Archive.h. */
AppWindow {
    id: win
    readonly property string job: Host.args[0] === "--extract-here" ? "out" : Host.args[0] === "--add" ? "in" : ""
    width: job ? 440 : 780
    height: job === "out" ? 160 : job === "in" ? 380 : 540
    minimumWidth: job ? 400 : 480
    thins: !job
    readonly property bool here: core.state === "open"
    readonly property bool busy: core.doing !== ""
    property var todo: []
    property string made: ""

    Parts.Archive {
        id: core
        onChanged: win.came()
        onDone: function (what, where) { win.over(what, where) }
        onFailed: function (why, needs) { win.wrong(why, needs) }
        onReady: function (file) { Desk.open(file) }
    }
    Connections { target: Desk; function onTrouble(t) { win.say(t) } }
    Component.onCompleted: {
        list.forceActiveFocus()
        if (job) todo = Desk.toPaths(Host.args.slice(1).map(function (p) { return Desk.toUrl(Desk.toPath(p)) }))
        if (job === "out") next()
        else if (job === "in") { title.text = core.nameFor(todo); title.focusInput(); title.selectRange(0, title.text.length) }
        else if (Host.args.length) core.read(Desk.toPath(Host.args[0]))
    }
    onClosing: function (e) {
        if (!busy || core.doing === "Reading" || sure) { core.stop(); return }
        e.accepted = false
        ask({ title: "Stop it?", text: "It is not done yet. What there is of it will be taken away.",
              buttons: [{ t: "Stop", a: "y", solid: true }], then: function (a) { if (a) { win.sure = true; win.close() } } })
    }
    property bool sure: false

    // ── one after another, when asked from Files ───────────────
    property bool sent: false
    function next() {
        if (!todo.length) { win.sure = true; win.close(); return }
        sent = false
        core.read(todo[0])
    }
    property string asked: ""
    function came() {
        if (core.state === "password" && asked !== core.path + core.why) {
            asked = core.path + core.why
            password(function (t) { core.read(core.path, t); return "" })
        } else if (job === "out" && core.state === "open" && !sent) {
            sent = true
            // Once the reading is over, for one thing is done at a time.
            Qt.callLater(function () { core.extract([], win.beside()) })
        } else if (job === "out" && core.state === "failed" && !dialog2) {
            dialog2 = true
            ask({ title: core.name + " was not extracted", text: core.why + ".", buttons: [{ t: "All right", a: "y", solid: true }],
                  then: function () { win.dialog2 = false; win.todo = win.todo.slice(1); win.next() } })
        }
        if (core.folder !== at.folder || core.path !== at.path) { at = { folder: core.folder, path: core.path }; chosen = ({}); list.currentIndex = -1; list.positionViewAtBeginning() }
    }
    property bool dialog2: false
    property var at: ({ folder: "", path: "" })
    /** Beside it, or at home when nothing can be written there. */
    function beside() { var f = Desk.parentOf(core.path); return Desk.writable(f) ? f : Desk.home }
    property var again: null
    property string secret: ""
    function password(then) {
        ask({ title: "“" + core.name + "” is locked", text: core.why ? core.why + "." : "", field: "Password", secret: true,
              buttons: [{ t: "Open", a: "y", solid: true }],
              then: function (a, t) { if (a) return then(t); if (win.job === "out") { win.todo = win.todo.slice(1); win.next() } } })
    }
    function over(what, where) {
        made = where
        if (job === "out") {
            if (todo.length === 1) Host.say("Extracted to “" + Desk.nameOf(where) + "”")
            todo = todo.slice(1)
            return Qt.callLater(next)
        }
        if (job === "in") { Host.say("“" + Desk.nameOf(where) + "” is made"); sure = true; return win.close() }
        if (what === "Made") { core.read(where); return say("Made") }
        if (!where) { chosen = ({}); return say(what) }
        say("Extracted “" + Desk.nameOf(where) + "”", "Show", function () { Desk.app("files", ["--select", where]) })
    }
    function wrong(why, needs) {
        if (needs) { core.why = why; return password(function (t) { if (win.again) win.again(t); return "" }) }
        if (job === "out" && why.indexOf("The rest") < 0) {
            ask({ title: core.name + " was not extracted", text: why + ".", buttons: [{ t: "All right", a: "y", solid: true }],
                  then: function () { win.todo = win.todo.slice(1); win.next() } })
        } else if (job) Host.complain(why)
        else say(why)
    }

    // ── doing ──────────────────────────────────────────────────
    property var chosen: ({})
    readonly property var picked2: Object.keys(chosen)
    function choose(i, add, range) {
        var l = core.entries, c = add || range ? Object.assign({}, chosen) : ({})
        if (i < 0 || i >= l.length) return
        if (range) { var from = list.anchor < 0 ? i : list.anchor; for (var k = Math.min(from, i); k <= Math.max(from, i) && k < l.length; ++k) c[l[k].path] = true }
        else { if (c[l[i].path]) delete c[l[i].path]; else c[l[i].path] = true; list.anchor = i }
        list.currentIndex = i
        chosen = c
    }
    function open(i) {
        var e = core.entries[i]
        if (!e) return
        if (e.dir) { finder.clear(); return core.go(e.path) }
        again = function (t) { core.look(e.path, t) }
        again("")
    }
    function up() { if (core.search) { finder.clear(); core.search = "" } else if (core.folder) core.go(core.folder.indexOf("/") < 0 ? "" : core.folder.replace(/\/[^\/]*$/, "")) }
    function extract(into) {
        if (!here || busy) return
        var n = picked2.length ? picked2 : core.folder ? [core.folder] : []
        again = function (t) { core.extract(n, into, t) }
        again("")
    }
    function extractTo() { if (here) picker.pick({ title: "Extract to", where: true, yes: "Extract here", folder: Desk.recall("archive/to", beside()), then: function (p) { Desk.remember("archive/to", p); list.forceActiveFocus(); win.extract(p) } }) }
    function openOne() { picker.pick({ title: "Open", folder: core.path ? Desk.parentOf(core.path) : Desk.home, then: function (p) { list.forceActiveFocus(); core.read(p) } }) }
    function put(paths) {
        if (!paths.length) return
        if (here && core.open) { again = function (t) { core.read(core.path, t) }; return core.add(paths) }
        if (!here) return Desk.app("archive", ["--add"].concat(paths))
        say("Nothing can be added to this kind")
    }
    function addSome() { picker.pick({ title: "Put in", folder: Desk.home, yes: "Add", then: function (p) { list.forceActiveFocus(); win.put([p]) } }) }
    function takeAway() {
        var n = picked2
        if (!n.length || !core.open || busy) return
        ask({ title: n.length === 1 ? "Take “" + Desk.nameOf(n[0]) + "” out of the archive?" : "Take these " + n.length + " out of the archive?",
              text: "They are deleted from it, and do not go to the trash.", buttons: [{ t: "Delete", a: "y", solid: true }],
              then: function (a) { if (a) core.remove(n) } })
    }

    component Key: Shortcut { enabled: !win.modal && !win.job }
    Key { sequences: ["Ctrl+O"]; onActivated: win.openOne() }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+E"]; onActivated: win.extract(win.beside()) }
    Key { sequences: ["Ctrl+Shift+E"]; onActivated: win.extractTo() }
    Key { sequences: ["Ctrl+F"]; onActivated: finder.focusInput() }
    Key { sequences: ["Alt+Up", "Alt+Left"]; onActivated: win.up() }
    Key { sequences: ["Ctrl+A"]; onActivated: { var c = {}; core.entries.forEach(function (e) { c[e.path] = true }); win.chosen = c } }

    DropArea {
        anchors.fill: parent
        enabled: !win.job
        keys: ["text/uri-list"]
        onDropped: function (d) {
            var p = Desk.toPaths(d.urls)
            d.accept(Qt.CopyAction)
            if (!win.here && p.length === 1 && !Desk.isFolder(p[0])) core.read(p[0]); else win.put(p)
        }
    }

    // ── what is inside ─────────────────────────────────────────
    ListView {
        id: list
        property int anchor: -1
        visible: win.here && !win.job
        anchors { fill: parent; leftMargin: 10; rightMargin: 10 }
        topMargin: win.top + 4
        bottomMargin: 66
        clip: true
        model: visible ? core.entries : []
        boundsBehavior: Flickable.StopAtBounds
        highlightFollowsCurrentItem: false
        Keys.onPressed: function (e) {
            e.accepted = true
            var all = core.entries.length, to = -1
            if (e.key === Qt.Key_Down) to = Math.min(all - 1, currentIndex + 1)
            else if (e.key === Qt.Key_Up) to = Math.max(0, currentIndex - 1)
            else if (e.key === Qt.Key_Home) to = 0
            else if (e.key === Qt.Key_End) to = all - 1
            else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) return win.open(currentIndex)
            else if (e.key === Qt.Key_Backspace) return win.up()
            else if (e.key === Qt.Key_Delete) return win.takeAway()
            else if (e.key === Qt.Key_Escape) { win.chosen = ({}); return }
            else { e.accepted = false; return }
            win.choose(to, false, e.modifiers & Qt.ShiftModifier)
            positionViewAtIndex(to, ListView.Contain)
        }
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            readonly property bool on: !!win.chosen[modelData.path]
            readonly property color pen: on ? Theme.paper : Theme.accent
            width: list.width
            height: 30
            Rectangle { anchors { fill: parent; topMargin: 1; bottomMargin: 1 } radius: 9; color: row.on ? Theme.accent : over.containsMouse ? Theme.tint(0.05) : "transparent" }
            GlyphIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; width: 11; height: 11; glyph: row.modelData.glyph; stroke: row.pen }
            Text {
                id: word
                x: 34
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, side.x - x - (latch.visible ? 24 : 10))
                text: row.modelData.name + (row.modelData.link ? "  →  " + row.modelData.link : "") + (row.modelData.note ? "    " + row.modelData.note : "")
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                color: row.pen
                font.family: Theme.face; font.pixelSize: Theme.sizeSm
            }
            GlyphIcon { id: latch; visible: !!row.modelData.locked; anchors { left: word.right; leftMargin: 8; verticalCenter: parent.verticalCenter } width: 9; height: 9; glyph: "lock"; stroke: row.pen; opacity: 0.6 }
            Row {
                id: side
                anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                spacing: 18
                Repeater {
                    model: [row.modelData.dir ? (row.modelData.within ? row.modelData.within + (row.modelData.within === 1 ? " file" : " files") : "") : Desk.size(row.modelData.size),
                            win.width > 620 && row.modelData.when > 0 ? Desk.when(row.modelData.when) : ""]
                    Text {
                        required property string modelData
                        required property int index
                        width: index ? 108 : 76
                        visible: !index || win.width > 620
                        text: modelData
                        horizontalAlignment: Text.AlignRight
                        color: row.on ? Theme.paper : Theme.textMuted
                        font.family: Theme.face; font.pixelSize: Theme.sizeXs
                    }
                }
            }
            MouseArea {
                id: over
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: function (m) {
                    list.forceActiveFocus()
                    if (m.button === Qt.RightButton) {
                        if (!row.on) win.choose(row.index, false, false)
                        var e = [{ label: "Open", action: "open" }, { separator: true }, { label: "Extract", action: "out" }, { label: "Extract to…", action: "to" }]
                        if (core.open) e.push({ separator: true }, { label: "Delete from the archive…", action: "away", danger: true })
                        win.popup(row, m.x, m.y, e)
                    } else win.choose(row.index, m.modifiers & Qt.ControlModifier, m.modifiers & Qt.ShiftModifier)
                }
                onDoubleClicked: function (m) { if (m.button === Qt.LeftButton) win.open(row.index) }
            }
        }
    }
    Scroller { flick: list; visible: list.visible; anchors { right: parent.right; rightMargin: 2; top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 62 } }
    onPicked: function (a) {
        switch (a) {
        case "open": return win.open(list.currentIndex)
        case "out": return win.extract(beside())
        case "to": return win.extractTo()
        case "away": return win.takeAway()
        case "add": return win.addSome()
        case "test": return win.extract(beside())
        }
    }
    Column {
        anchors.centerIn: parent
        visible: !win.job && !list.visible && core.state !== "reading"
        spacing: 14
        GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: "archive"; stroke: Theme.accent }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: core.state === "failed" ? core.why : core.state === "password" ? "It is locked" : "Open an archive, or drop here what is to be one"
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeSm
        }
        HudButton { anchors.horizontalCenter: parent.horizontalCenter; text: "Open…"; onClicked: win.openOne() }
    }
    Text {
        anchors.centerIn: parent
        visible: list.visible && !core.entries.length
        text: core.search ? "Nothing has that name" : "It is empty"
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.sizeSm
    }

    // ── making one ─────────────────────────────────────────────
    Column {
        id: form
        visible: win.job === "in"
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 24; topMargin: 66 }
        spacing: 14
        opacity: win.busy ? 0.4 : 1
        enabled: !win.busy
        readonly property bool locks: kind.current === "zip" || kind.current === "7z"
        HudField { id: title; width: parent.width; label: "Name"; onAccepted: form.make() }
        HudSegmented {
            id: kind
            width: parent.width
            property string kept: Desk.recall("archive/kind", "zip")
            options: [{ v: "zip", t: "zip" }, { v: "7z", t: "7z" }, { v: "tar.gz", t: "tar.gz" }, { v: "tar.xz", t: "tar.xz" }, { v: "tar.zst", t: "tar.zst" }]
            current: kept
            onPicked: function (v) { kept = v; Desk.remember("archive/kind", v) }
        }
        Text {
            width: parent.width
            wrapMode: Text.WordWrap
            text: ({ zip: "Opens everywhere. With a password it needs a program such as 7-Zip, and the names can still be seen.", "7z": "The smallest. With a password not even the names can be seen.",
                     "tar.gz": "What Linux uses. It keeps who may do what with each file.", "tar.xz": "As tar.gz, smaller and slower.", "tar.zst": "As tar.gz, smaller and faster." })[kind.current]
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeXs
        }
        HudField { id: lockWord; width: parent.width; visible: form.locks; password: true; label: "Password"; placeholder: "None"; onAccepted: form.make() }
        HudField { id: lockAgain; width: parent.width; visible: form.locks && lockWord.text !== ""; password: true; label: "Once more"; onAccepted: form.make() }
        function make() {
            var n = title.text.trim(), into = Desk.parentOf(win.todo[0])
            if (!n || n.indexOf("/") >= 0) return win.say(n ? "A name cannot have a / in it" : "It needs a name")
            var pw = locks ? lockWord.text : ""
            if (pw && pw !== lockAgain.text) return win.say("The two passwords are not the same")
            if (!Desk.writable(into)) into = Desk.home
            var end = "." + kind.current, target = into + "/" + n + (n.endsWith(end) ? "" : end)
            var go = function () { core.pack(win.todo, target, kind.current, pw) }
            if (!Desk.exists(target)) return go()
            win.ask({ title: "There is a “" + Desk.nameOf(target) + "”", text: "Making this one takes its place.", buttons: [{ t: "Replace", a: "y", solid: true }], then: function (a) { if (a) go() } })
        }
    }

    chrome: [
        Capsule {
            id: first
            visible: !win.job
            anchors { left: parent.left; leftMargin: 10; top: parent.top; topMargin: 10 }
            ToolButton { glyph: "up"; tip: "Up  Backspace"; enabled: core.folder !== "" || core.search !== ""; onClicked: win.up() }
            ToolButton { glyph: "files"; tip: "Open  Ctrl O"; onClicked: win.openOne() }
        },
        Text {
            anchors { left: win.job ? parent.left : first.right; leftMargin: win.job ? 24 : 12; right: win.job ? parent.right : tools.left; rightMargin: win.job ? win.controls + 16 : 12; top: parent.top; topMargin: 27 - height / 2 }
            text: win.job === "in" ? (win.todo.length === 1 ? "Pack “" + Desk.nameOf(win.todo[0]) + "”" : "Pack " + win.todo.length + " things")
                : core.path ? core.name + (core.folder ? "  /  " + core.folder.replace(/\//g, "  /  ") : "") : "Archives"
            textFormat: Text.PlainText
            elide: win.job ? Text.ElideRight : Text.ElideMiddle
            color: Theme.accent
            font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Medium
        },
        Capsule {
            id: tools
            visible: win.here && !win.job
            anchors { right: parent.right; rightMargin: win.controls + 14; top: parent.top; topMargin: 10 }
            HudField {
                id: finder
                width: 150
                height: 30
                placeholder: "Search"
                onEdited: function (t) { core.search = t; win.chosen = ({}) }
                onEscaped: { clear(); core.search = ""; list.forceActiveFocus() }
                onAccepted: list.forceActiveFocus()
            }
            ToolButton { visible: core.open; glyph: "plus"; tip: "Put something in"; enabled: !win.busy; onClicked: win.addSome() }
            ToolButton { visible: core.open; glyph: "trash"; tip: "Delete from the archive  Del"; enabled: win.picked2.length > 0 && !win.busy; onClicked: win.takeAway() }
        },
        Capsule {
            id: acts
            visible: win.here && !win.job && !win.busy
            anchors { right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 14 }
            pad: 6
            spacing: 6
            HudButton { text: "Extract to…"; variant: "ghost"; onClicked: win.extractTo() }
            HudButton { text: win.picked2.length ? "Extract " + win.picked2.length : "Extract"; variant: "solid"; onClicked: win.extract(win.beside()) }
        },
        Capsule {
            visible: win.here && !win.job && !win.busy
            anchors { left: parent.left; leftMargin: 14; verticalCenter: acts.verticalCenter }
            pad: 6
            Item { width: 6; height: 20 }
            Text {
                height: 20
                verticalAlignment: Text.AlignVCenter
                text: core.count + (core.count === 1 ? " file" : " files") + "  ·  " + Desk.size(core.total) + (core.locked ? "  ·  locked" : "")
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
            Item { width: 6; height: 20 }
        },
        // How far it has got.
        Item {
            visible: win.busy || win.job === "out"
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: win.job ? 24 : 14 }
            height: win.job === "out" ? 84 : 54
            Glass { visible: !win.job; radius: 18; clarity: 0.2; fixed: !Fx.rich }
            Text {
                anchors { left: parent.left; leftMargin: win.job ? 0 : 18; right: stopper.left; rightMargin: 10; top: parent.top; topMargin: win.job ? 0 : 12 }
                text: (core.doing || " ") + (core.portion >= 0 ? "  ·  " + Math.round(core.portion * 100) + " %" : "")
                color: Theme.accent
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
            Rectangle {
                id: groove
                anchors { left: parent.left; leftMargin: win.job ? 0 : 18; right: stopper.left; rightMargin: 14; top: parent.top; topMargin: win.job ? 24 : 34 }
                height: 4; radius: 2
                color: Theme.tint(0.12)
                clip: true
                Rectangle {
                    id: fill
                    height: 4; radius: 2
                    color: Theme.accent
                    width: core.portion >= 0 ? Math.round(groove.width * core.portion) : groove.width * 0.25
                    Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
                    SequentialAnimation on x {
                        running: win.busy && core.portion < 0 && Prefs.motionMoves
                        loops: Animation.Infinite
                        onStopped: fill.x = 0
                        NumberAnimation { from: -groove.width * 0.25; to: groove.width; duration: 1100 }
                    }
                }
            }
            HudButton {
                id: stopper
                anchors { right: parent.right; rightMargin: win.job ? 0 : 12; verticalCenter: win.job ? undefined : parent.verticalCenter; bottom: win.job ? parent.bottom : undefined }
                text: "Stop"
                onClicked: { core.stop(); if (win.job === "out") { win.sure = true; win.close() } }
            }
        },
        HudButton {
            visible: win.job === "in" && !win.busy
            anchors { right: parent.right; rightMargin: 24; bottom: parent.bottom; bottomMargin: 22 }
            text: "Pack"
            variant: "solid"
            onClicked: form.make()
        }
    ]
    front: FilePicker { id: picker; anchors.fill: parent }
    extra: picker.visible
}
