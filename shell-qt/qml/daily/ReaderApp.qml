import QtQuick
import QtQuick.Window
import Symbiote
import Symbiote.Parts as Parts

/* Documents: read, searched, marked, filled in and printed. The pages are drawn
 * by src/daily/PageView.cpp; here is how one moves about them. */
AppWindow {
    id: win
    width: 980
    height: 720
    minimumWidth: 560
    minimumHeight: 380
    title: core.name || "Reader"
    extra: picker.visible
    thins: !full
    foot: 48
    bare: full && !awake
    readonly property bool full: visibility === Window.FullScreen
    readonly property bool here: core.state === "open"
    property int was: Window.Windowed
    property bool awake: true
    property string side: Desk.recall("reader/side", "")       // "", "pages" or "contents"
    property bool dark: Desk.recall("reader/dark", false)
    /** "", "pen" or "text" */
    property string tool: ""
    property color ink: Desk.recall("reader/ink", "#1f4fd8")
    property real nib: Number(Desk.recall("reader/nib", 2))
    readonly property bool mayMark: here && core.may("mark")

    Parts.Reader {
        id: core
        onSaid: function (t) { win.say(t) }
        onStateChanged: win.came()
        onFoundChanged: if (hit >= 0 && hit !== win.hitWas) { win.hitWas = hit; win.go(view.showHit()) } else win.hitWas = hit
    }
    property int hitWas: -1
    property string shown: ""
    function came() {
        // `here` follows the same signal, and may not know yet.
        var open = core.state === "open"
        if (core.state === "password") {
            if (shown === "?") return
            shown = "?"
            ask({ title: "“" + core.name + "” is locked", field: "Password", secret: true, buttons: [{ t: "Open", a: "y", solid: true }],
                  then: function (a, t) { if (!a) return; core.unlock(t); if (core.state === "password") return core.why || "That is not it" } })
        } else if (open && shown !== core.path) {
            shown = core.path
            var p = core.place()
            trail = []
            view.turn = 0
            view.spread = !!p.spread
            view.fit = p.fit !== undefined ? p.fit : "width"
            if (!view.fit && p.zoom) { view.zoomTo(p.zoom, 0, 0) }
            at = { page: p.page || 0, top: p.top || 0 }
            settle()
            flick.forceActiveFocus()
            if (core.draft)
                ask({ title: "Bring back what was not saved?", text: "The last time this was open it ended before it was saved.",
                      buttons: [{ t: "Forget it", a: "no" }, { t: "Bring it back", a: "yes", solid: true }],
                      then: function (a) { if (a === "yes") core.takeDraft(""); else if (a === "no") core.dropDraft() } })
        } else if (open) settle()
    }
    Component.onCompleted: {
        flick.forceActiveFocus()            // before, for what opens may ask something
        if (Host.draft) core.takeDraft(Host.draft)
        else if (Host.args.length) core.open(Desk.toPath(Host.args[0]))
    }
    function open(path) {
        // A window that is in use is left alone.
        if (core.path && core.state !== "failed") return Desk.app("reader", [path])
        core.open(path)
    }
    function choose() {
        picker.pick({ title: "Open", only: core.endings(), folder: core.path ? Desk.parentOf(core.path) : Desk.recall("reader/folder", Desk.home),
                      then: function (p) { Desk.remember("reader/folder", Desk.parentOf(p)); flick.forceActiveFocus(); win.open(p) } })
    }

    // ── saving ─────────────────────────────────────────────────
    function save(then) {
        if (core.made()) return saveAs(then)
        var no = core.save()
        if (no) { ask({ title: "It was not saved", text: no + ".", buttons: [{ t: "Save as…", a: "as", solid: true }], then: function (a) { if (a) win.saveAs(then) } }); return }
        say("Saved")
        if (then) then()
    }
    function saveAs(then) {
        picker.pick({ title: "Save as", save: true, name: core.name.replace(/\.[^.]*$/, "") + ".pdf", folder: core.path ? Desk.parentOf(core.path) : Desk.home,
                      then: function (p) { var no = core.save(p); if (no) return win.say(no); win.shown = core.path; win.say("Saved"); if (then) then() } })
    }
    property bool sure: false
    onClosing: function (e) {
        filler.done(true)
        note()
        if (here) core.stay({ page: at.page, top: at.top, zoom: view.zoom, fit: view.fit, spread: view.spread })
        if (sure || !core.modified) return
        e.accepted = false
        ask({ title: "Save “" + core.name + "” first?", text: "What you marked or filled in is not on the disk.",
              buttons: [{ t: "Don't save", a: "no" }, { t: "Save", a: "yes", solid: true }],
              then: function (a) {
                  if (a === "yes") win.save(function () { win.sure = true; win.close() })
                  else if (a === "no") { core.forget(); win.sure = true; win.close() }
              } })
    }

    // ── moving about ───────────────────────────────────────────
    property var at: ({ page: 0, top: 0 })
    property var trail: []
    property bool laying: false
    function go(p) {
        flick.cancelFlick()
        flick.contentX = Math.max(0, Math.min(Math.max(0, view.wide - flick.width), p.x))
        flick.contentY = Math.max(0, Math.min(Math.max(0, view.tall - flick.height), p.y))
    }
    /** After it was laid out again, to the same place on the same page. */
    function settle() {
        laying = true
        var p = view.place(at.page, at.top)
        go(Qt.point(view.wide > flick.width ? (flick.contentX || (view.wide - flick.width) / 2) : 0, p.y))
        laying = false
    }
    function zoom(z, x, y) {
        laying = true
        var p = view.zoomTo(z, x === undefined ? flick.width / 2 : x, y === undefined ? flick.height / 2 : y)
        go(p)
        laying = false
        note()
    }
    /** Once all of it has its size: only then is where it is where one left it. */
    property bool moving: false
    function rest() { if (here) settle(); moving = false }
    function note() { if (!laying && !moving && here) at = { page: view.page, top: view.down() } }
    function fit(how) { view.fit = how; settle() }
    function toPage(n, top, remember) {
        if (remember) trail = trail.concat([{ page: at.page, top: at.top }])
        go(view.place(Math.max(0, Math.min(core.count - 1, n)), top || 0))
    }
    function back() { if (!trail.length) return; var t = trail[trail.length - 1]; trail = trail.slice(0, -1); toPage(t.page, t.top) }
    function turnPage(by) {
        if (view.spread && core.count > 2) by *= view.page === 0 && by > 0 ? 1 : 2
        toPage(view.page + by)
    }
    function screenful(by) {
        // A page that fits is turned; one that does not is gone down.
        var room = flick.height - win.top - win.foot
        glide.to = Math.max(0, Math.min(Math.max(0, view.tall - flick.height), flick.contentY + by * room * 0.92)); glide.restart()
    }
    NumberAnimation { id: glide; target: flick; property: "contentY"; duration: Prefs.dur(Theme.durMed); easing.type: Theme.easeOut }
    function fullScreen() {
        if (full) { if (was === Window.Maximized) showMaximized(); else showNormal() } else { was = visibility; showFullScreen() }
        wake()
    }
    function wake() { awake = true; sleepy.restart() }
    Timer { id: sleepy; interval: 2400; onTriggered: if (win.full && !win.modal && !finder.visible) win.awake = false }
    onFullChanged: wake()
    onModalChanged: wake()

    function find() { finder.visible = true; core.from(view.page); what.focusInput(); what.selectRange(0, what.text.length); wake() }
    function unfind() { finder.visible = false; what.text = ""; core.wanted = ""; flick.forceActiveFocus() }
    function copy() {
        if (!view.selected) return
        if (!core.may("copy")) return say("Whoever made it does not let it be copied")
        Desk.putText(view.text()); say("Copied")
    }
    function markIt(kind) {
        if (!mayMark) return say("Whoever made it does not let it be marked")
        view.markSelected(kind, kind === "highlight" ? "#ffe14d" : ink)
    }
    function undo() { var p = core.undo(); if (p >= 0 && Math.abs(p - view.page) > 1) toPage(p) }
    function putOnPaper() { if (here) toPaper({ title: core.name, pdf: function () { win.saveAs() }, send: function (how) { return core.print(how) } }) }
    function use(t) { filler.done(true); tool = tool === t ? "" : t; view.selectNone(); if (tool && !mayMark) { tool = ""; say("Whoever made it does not let it be marked") } }

    component Key: Shortcut { enabled: !win.modal && !filler.visible }
    component Far: Shortcut { enabled: !win.modal && !filler.visible && !what.activeFocus && !where.activeFocus }
    Key { sequences: ["Ctrl+O"]; onActivated: win.choose() }
    Key { sequences: ["Ctrl+S"]; onActivated: if (core.modified) win.save(); else win.say("There is nothing new to save") }
    Key { sequences: ["Ctrl+Shift+S"]; onActivated: if (win.here) win.saveAs() }
    Key { sequences: ["Ctrl+P"]; onActivated: win.putOnPaper() }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+F", "/"]; onActivated: win.find() }
    Key { sequences: ["F3", "Ctrl+G"]; onActivated: core.step(1) }
    Key { sequences: ["Shift+F3", "Ctrl+Shift+G"]; onActivated: core.step(-1) }
    Key { sequences: ["Ctrl++", "Ctrl+="]; onActivated: win.zoom(view.zoom * 1.2) }
    Key { sequences: ["Ctrl+-"]; onActivated: win.zoom(view.zoom / 1.2) }
    Key { sequences: ["Ctrl+0"]; onActivated: win.fit("width") }
    Key { sequences: ["Ctrl+1"]; onActivated: win.zoom(1) }
    Key { sequences: ["Ctrl+2"]; onActivated: win.fit("page") }
    Key { sequences: ["Ctrl+R"]; onActivated: { view.turn = (view.turn + 90) % 360; win.settle() } }
    Key { sequences: ["F9", "Ctrl+B"]; onActivated: win.side = win.side ? "" : core.outline.length ? "contents" : "pages" }
    Key { sequences: ["F11"]; onActivated: win.fullScreen() }
    Key { sequences: ["Alt+Left"]; onActivated: win.back() }
    Key { sequences: ["Ctrl+L"]; onActivated: { where.forceActiveFocus(); where.selectAll() } }
    Far { sequences: ["Ctrl+Z"]; onActivated: win.undo() }
    Far { sequences: ["Ctrl+C"]; onActivated: win.copy() }
    Far { sequences: ["Ctrl+A"]; onActivated: view.selectAll() }
    Far { sequences: ["Escape"]; onActivated: if (finder.visible) win.unfind(); else if (win.tool) win.tool = ""; else if (view.selected) view.selectNone(); else if (win.full) win.fullScreen() }
    Far { sequences: ["Space", "PgDown"]; onActivated: win.screenful(1) }
    Far { sequences: ["Shift+Space", "PgUp"]; onActivated: win.screenful(-1) }
    Far { sequences: ["Right", "Ctrl+PgDown"]; onActivated: win.turnPage(1) }
    Far { sequences: ["Left", "Ctrl+PgUp"]; onActivated: win.turnPage(-1) }
    Far { sequences: ["Down"]; onActivated: { glide.stop(); win.go(Qt.point(flick.contentX, flick.contentY + 64)) } }
    Far { sequences: ["Up"]; onActivated: { glide.stop(); win.go(Qt.point(flick.contentX, flick.contentY - 64)) } }
    Far { sequences: ["Home", "Ctrl+Home"]; onActivated: win.toPage(0) }
    Far { sequences: ["End", "Ctrl+End"]; onActivated: win.go(Qt.point(flick.contentX, 1e9)) }

    // ── menus ──────────────────────────────────────────────────
    property var about: ({})
    function viewMenu(item) {
        popup(item, 0, 38, [
            { label: "As wide as the window", action: "width", on: view.fit === "width" }, { label: "The whole page", action: "page", on: view.fit === "page" },
            { label: "Its own size", action: "own", on: !view.fit && Math.abs(view.zoom - 1) < 0.01 }, { separator: true },
            { label: "Two pages side by side", action: "spread", on: view.spread }, { label: "Turn", action: "turn" },
            { label: "Dark pages", action: "dark", on: win.dark }, { label: "Full screen", action: "full", on: win.full }])
    }
    function moreMenu(item) {
        popup(item, 0, 38, [
            { label: "Open…", action: "open" }, { label: "Save", action: "save", enabled: core.modified }, { label: "Save as…", action: "saveAs", enabled: win.here },
            { label: "Print…", action: "print", enabled: win.here }, { separator: true },
            { label: "Undo", action: "undo", enabled: core.canUndo }, { separator: true },
            { label: "Show in Files", action: "files", enabled: !!core.path }, { label: "Send with Drop…", action: "drop", enabled: !!core.path }, { label: "About this document", action: "about", enabled: win.here }])
    }
    onPicked: function (a) {
        if (a.indexOf("choice:") === 0) { core.fill(about.page, about.id, about.choices[Number(a.slice(7))]); return }
        switch (a) {
        case "width": return fit("width")
        case "page": return fit("page")
        case "own": return zoom(1)
        case "spread": view.spread = !view.spread; return settle()
        case "turn": view.turn = (view.turn + 90) % 360; return settle()
        case "dark": dark = !dark; Desk.remember("reader/dark", dark); return
        case "full": return fullScreen()
        case "open": return choose()
        case "save": return save()
        case "saveAs": return saveAs()
        case "print": return putOnPaper()
        case "undo": return undo()
        case "files": return Desk.app("files", ["--select", core.path])
        case "drop": return Desk.sendWithDrop([core.path])
        case "about": return ask({ title: core.name, rows: core.about().map(function (r) { return { t: r[0], v: r[1] } }), buttons: [{ t: "Done", a: "y", solid: true }] })
        case "copy": return copy()
        case "all": return view.selectAll()
        case "highlight": case "underline": case "strike": return markIt(a)
        case "off": return core.unmark(about.page, about.name)
        case "words": Desk.putText(about.text); return say("Copied")
        case "link": Desk.putText(about.url); return say("Copied")
        case "note": return noteAt(about.x, about.y)
        }
    }
    function noteAt(x, y) {
        ask({ title: "A note", field: "What to remember", buttons: [{ t: "Put it here", a: "y", solid: true }],
              then: function (a, t) { if (a && t.trim()) view.write(x, y, "note", t.trim(), "#ffe14d", 12) } })
    }
    DropArea { anchors.fill: parent; keys: ["text/uri-list"]; onDropped: function (d) { var p = Desk.toPaths(d.urls); d.accept(Qt.CopyAction); if (p.length) win.open(p[0]) } }

    // ── the side ───────────────────────────────────────────────
    Item {
        id: aside
        visible: win.side !== "" && win.here && !win.full
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 10; topMargin: 56 }
        width: visible ? Math.round(Math.min(230, win.width * 0.3)) : 0
        Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        HudSegmented {
            id: kinds
            visible: core.outline.length > 0
            anchors { top: parent.top; left: parent.left; right: parent.right; margins: 8 }
            options: [{ v: "contents", t: "Contents" }, { v: "pages", t: "Pages" }]
            current: win.side
            onPicked: function (v) { win.side = v }
        }
        ListView {
            id: thumbs
            visible: win.side === "pages" || !core.outline.length
            anchors { fill: parent; margins: 8; topMargin: kinds.visible ? 50 : 8 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: visible ? core.count : 0
            currentIndex: view.page
            highlightFollowsCurrentItem: false
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: Item {
                id: leaf
                required property int index
                readonly property bool on: index === view.page
                readonly property real wide: Math.min(120, thumbs.width - 60)
                width: thumbs.width; height: Math.round(wide * small.shape(core, index)) + 34
                Parts.PageThumb { id: small; reader: core; page: leaf.index; dark: win.dark; anchors.horizontalCenter: parent.horizontalCenter; y: 8; width: leaf.wide; height: parent.height - 34 }
                Rectangle { anchors { fill: small; margins: leaf.on ? -3 : -1 } color: "transparent"; border { width: leaf.on ? 2 : 1; color: leaf.on ? Theme.accent : Theme.line } }
                Text { anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 4 } text: core.label(leaf.index); color: leaf.on ? Theme.accent : Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: win.toPage(leaf.index) }
            }
        }
        ListView {
            id: chapters
            visible: !thumbs.visible
            anchors { fill: parent; margins: 6; topMargin: 50 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: core.outline
            readonly property int now: {
                var l = core.outline, n = -1
                for (var i = 0; i < l.length; i++) if (l[i].page >= 0 && l[i].page <= view.page) n = i; else if (l[i].page > view.page) break
                return n
            }
            delegate: Item {
                id: chapter
                required property var modelData
                required property int index
                readonly property bool on: index === chapters.now
                width: chapters.width; height: 28
                Rectangle { anchors.fill: parent; radius: 8; color: chapter.on ? Theme.accent : over.hovered ? Theme.tint(0.07) : "transparent" }
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { enabled: chapter.modelData.page >= 0; onTapped: win.toPage(chapter.modelData.page, chapter.modelData.top, true) }
                Text {
                    anchors { left: parent.left; right: parent.right; leftMargin: 10 + Math.min(5, chapter.modelData.level) * 12; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: chapter.modelData.title; textFormat: Text.PlainText; elide: Text.ElideRight
                    color: chapter.on ? Theme.paper : chapter.modelData.level ? Theme.textMuted : Theme.accent
                    font.family: Theme.face; font.pixelSize: Theme.sizeSm
                }
            }
        }
        Scroller { flick: thumbs.visible ? thumbs : chapters; anchors { right: parent.right; rightMargin: 2; top: thumbs.top; bottom: thumbs.bottom } }
    }
    onSideChanged: Desk.remember("reader/side", side)

    // ── the pages ──────────────────────────────────────────────
    Item {
        id: room
        anchors { left: aside.visible ? aside.right : parent.left; leftMargin: aside.visible ? 4 : 1; right: parent.right; top: parent.top; bottom: parent.bottom; rightMargin: 1; topMargin: 1; bottomMargin: 1 }
        clip: true
        Parts.PageView {
            id: view
            anchors.fill: parent
            reader: core
            across: flick.contentX
            above: flick.contentY
            head: win.full ? 12 : win.top + 6
            foot: win.full ? 12 : 60
            dark: win.dark
            ink: Theme.accent
            onLaid: if (!win.laying && win.here) { win.moving = true; win.settle(); Qt.callLater(win.rest) }
        }
        Flickable {
            id: flick
            anchors.fill: parent
            focus: true
            contentWidth: Math.max(width, view.wide)
            contentHeight: Math.max(height, view.tall)
            boundsBehavior: Flickable.StopAtBounds
            onContentYChanged: Qt.callLater(win.note)       // when the pages know where they are too
            MouseArea {
                id: hand
                x: flick.contentX; y: flick.contentY
                width: flick.width; height: flick.height
                hoverEnabled: true
                preventStealing: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton | Qt.BackButton
                property var over: ({})
                property point from
                property point grip
                property int clicks: 0
                property bool moved: false
                property var line: []
                cursorShape: pressedButtons & Qt.MiddleButton ? Qt.ClosedHandCursor : win.tool === "pen" ? Qt.CrossCursor : win.tool === "text" ? Qt.IBeamCursor
                             : over.kind === "link" || over.kind === "mark" || (over.kind === "field" && over.is !== "text") ? Qt.PointingHandCursor : over.kind === "text" || over.kind === "field" ? Qt.IBeamCursor : Qt.ArrowCursor
                onPressed: function (m) {
                    flick.forceActiveFocus()
                    filler.done(true)
                    glide.stop()
                    moved = false
                    from = Qt.point(m.x, m.y); grip = Qt.point(flick.contentX, flick.contentY)
                    if (m.button === Qt.BackButton) return win.back()
                    if (m.button !== Qt.LeftButton || !win.here) return
                    if (win.tool === "pen") { line = [from]; return }
                    if (win.tool === "text") return
                    clicks = again.running && Math.abs(m.x - again.x) + Math.abs(m.y - again.y) < 6 ? clicks + 1 : 1
                    again.x = m.x; again.y = m.y; again.restart()
                    if (clicks > 1) view.selectHere(m.x, m.y, Math.min(3, clicks))
                    else if (m.modifiers & Qt.ShiftModifier) view.selectTo(m.x, m.y)
                    else { over = view.at(m.x, m.y); view.selectFrom(m.x, m.y) }
                }
                Timer { id: again; property real x; property real y; interval: 400 }
                onPositionChanged: function (m) {
                    win.wake()
                    if (!pressed) { if (win.here && !flick.moving) over = view.at(m.x, m.y); return }
                    if (Math.abs(m.x - from.x) + Math.abs(m.y - from.y) > 4) moved = true
                    if (pressedButtons & Qt.MiddleButton) return win.go(Qt.point(grip.x + from.x - m.x, grip.y + from.y - m.y))
                    if (!(pressedButtons & Qt.LeftButton) || !win.here) return
                    if (win.tool === "pen") { line = line.concat([Qt.point(m.x, m.y)]); return }
                    if (win.tool === "" && moved && clicks < 2) view.selectTo(m.x, m.y)
                }
                // Past the edge, what is there comes along.
                Timer {
                    interval: 30; repeat: true
                    running: hand.pressed && hand.moved && win.tool === "" && (hand.mouseY < win.top || hand.mouseY > hand.height - 20)
                    onTriggered: {
                        win.go(Qt.point(flick.contentX, flick.contentY + (hand.mouseY < win.top ? Math.max(-40, hand.mouseY - win.top) : Math.min(40, hand.mouseY - hand.height + 20))))
                        view.selectTo(hand.mouseX, hand.mouseY)
                    }
                }
                onReleased: function (m) {
                    if (!win.here) return
                    if (m.button === Qt.LeftButton && win.tool === "pen") {
                        if (line.length && !view.draw(line, win.ink, win.nib)) win.say("The pen writes on the page")
                        line = []
                    }
                }
                onClicked: function (m) {
                    if (!win.here) return
                    over = view.at(m.x, m.y)
                    if (m.button === Qt.RightButton) return win.pageMenu(m.x, m.y)
                    if (m.button !== Qt.LeftButton || moved || clicks > 1) return
                    if (win.tool === "text") { if (over.page >= 0) filler.write(m.x, m.y); return }
                    if (win.tool) return
                    if (over.kind === "link") win.follow(over)
                    else if (over.kind === "field") filler.fill(over)
                    else if (over.kind === "mark" && over.text && over.is === "note") win.ask({ title: "Note", text: over.text, buttons: [{ t: "Done", a: "y", solid: true }] })
                }
                onWheel: function (w) {
                    if (w.modifiers & Qt.ControlModifier) win.zoom(view.zoom * Math.pow(1.0014, w.angleDelta.y || w.pixelDelta.y * 2), w.x, w.y)
                    else { glide.stop(); w.accepted = false }
                }
            }
            PinchHandler {
                target: null
                property real start: 1
                onActiveChanged: if (active) start = view.zoom
                onActiveScaleChanged: if (active) win.zoom(start * activeScale, centroid.position.x - flick.contentX, centroid.position.y - flick.contentY)
            }
        }
        // What the pen is doing, until it is on the page.
        Canvas {
            id: wet
            anchors.fill: parent
            visible: hand.line.length > 0
            readonly property var line: hand.line
            onLineChanged: requestPaint()
            onPaint: {
                var c = getContext("2d")
                c.clearRect(0, 0, width, height)
                if (!line.length) return
                c.strokeStyle = win.ink; c.lineWidth = win.nib * view.zoom * 96 / 72; c.lineCap = "round"; c.lineJoin = "round"
                c.beginPath(); c.moveTo(line[0].x, line[0].y)
                for (var i = 1; i < line.length; i++) c.lineTo(line[i].x, line[i].y)
                c.stroke()
            }
        }
        // ── writing: in a field of the form, or anywhere on the page ───────
        Rectangle {
            id: filler
            visible: false
            property var of: null           // the field; nothing for words on the page
            property var spot: ({})         // where those are, on the page
            property bool lines: false
            readonly property real k: view.zoom * 96 / 72
            readonly property rect place: { flick.contentX; flick.contentY; view.wide; view.tall; return of ? view.boxOf(of.page, of.box) : Qt.rect(spot.x - flick.contentX, spot.y - flick.contentY, 0, 0) }
            readonly property real letter: of ? (of.size > 0 ? of.size * k : lines ? 12 * k : Math.min(14 * k, place.height * 0.68)) : 14 * k
            x: place.x; y: place.y
            width: of ? place.width : Math.max(60, typed.implicitWidth + 12); height: of ? place.height : typed.implicitHeight + 6
            color: "white"
            border { width: 1; color: "black" }
            function fill(f) {
                if (f.locked) return win.say("This one cannot be changed")
                if (f.is === "box") return core.fill(f.page, f.id, f.value ? "" : "1")
                if (f.is === "radio") return core.fill(f.page, f.id, "1")
                if (f.is === "choice") {
                    win.about = f
                    var b = view.boxOf(f.page, f.box)
                    return win.popup(room, b.x, b.y + b.height + 4, f.choices.slice(0, 24).map(function (c, i) { return { label: c, action: "choice:" + i, on: c === f.value } }))
                }
                of = f; lines = f.lines
                start(f.value)
                win.go(view.show(f.page, f.box))
            }
            function write(x, y) { of = null; spot = { x: x + flick.contentX, y: y + flick.contentY - letter * 0.7 }; lines = true; start("") }
            function start(t) { typed.text = t; visible = true; typed.forceActiveFocus(); typed.selectAll() }
            function done(keep) {
                if (!visible) return
                visible = false
                var t = typed.text
                flick.forceActiveFocus()
                if (!keep) return
                if (of) { if (t !== of.value) core.fill(of.page, of.id, t) }
                else if (t.trim()) view.write(x, y, "text", t.replace(/\s+$/, ""), win.ink, 14)
            }
            function next(by) { var f = of; done(true); if (f) { var n = view.field(f.page, f.id, by); if (n.id !== undefined) { if (n.is === "text" || n.is === "secret") fill(n); else win.go(view.show(n.page, n.box)) } } }
            TextEdit {
                id: typed
                anchors { left: parent.left; right: filler.of ? parent.right : undefined; leftMargin: 3; rightMargin: 3 }
                y: filler.lines ? 3 : (parent.height - height) / 2
                color: filler.of ? "black" : win.ink
                font.family: "Helvetica"; font.pixelSize: Math.max(4, filler.letter)
                wrapMode: filler.of && filler.lines ? TextEdit.Wrap : TextEdit.NoWrap
                textFormat: TextEdit.PlainText
                selectByMouse: true
                selectionColor: "black"; selectedTextColor: "white"
                Keys.onPressed: function (e) {
                    e.accepted = true
                    if (e.key === Qt.Key_Escape) filler.done(false)
                    else if (e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab) filler.next(e.key === Qt.Key_Tab ? 1 : -1)
                    else if ((e.key === Qt.Key_Return || e.key === Qt.Key_Enter) && (!filler.lines || e.modifiers & Qt.ControlModifier)) filler.done(true)
                    else e.accepted = false
                }
                onTextChanged: if (filler.of && filler.of.most > 0 && length > filler.of.most) remove(filler.of.most, length)
            }
        }
        Scroller { flick: flick; anchors { right: parent.right; rightMargin: 3; top: parent.top; bottom: parent.bottom; topMargin: win.top + 4; bottomMargin: 16 } }
        Scroller { across: true; flick: flick; anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 16; rightMargin: 16; bottomMargin: 3 } }
        // Nothing to read.
        Column {
            anchors.centerIn: parent
            spacing: 16
            visible: !win.here
            GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 66; height: 66; glyph: "book"; opacity: 0.35 }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, room.width - 80); wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter; textFormat: Text.PlainText
                text: core.state === "opening" ? "Getting it ready…" : core.state === "failed" ? core.why : core.state === "password" ? "It is locked" : "Nothing open"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeMd
            }
            HudButton {
                visible: core.state !== "opening"; anchors.horizontalCenter: parent.horizontalCenter; text: core.state === "password" ? "Unlock…" : "Open…"
                onClicked: if (core.state === "password") { win.shown = ""; win.came() } else win.choose()
            }
        }
    }
    function follow(l) {
        if (l.to >= 0) return toPage(l.to, l.top, true)
        if (!/^(https?|mailto|ftp):/i.test(l.url)) return say("It leads to something that is not a page")
        ask({ title: "Open this link?", text: l.url, buttons: [{ t: "Open", a: "y", solid: true }], then: function (a) { if (a) Qt.openUrlExternally(l.url) } })
    }
    function pageMenu(x, y) {
        var o = hand.over, l = []
        about = { page: o.page, name: o.name, text: o.text, url: o.url, x: x, y: y }
        if (view.selected) l.push({ label: "Copy", action: "copy" }, { label: "Highlight", action: "highlight", enabled: mayMark }, { label: "Underline", action: "underline", enabled: mayMark }, { label: "Strike out", action: "strike", enabled: mayMark }, { separator: true })
        if (o.kind === "mark") { if (o.text) l.push({ label: "Copy its words", action: "words" }); l.push({ label: "Take it off", action: "off", enabled: mayMark && !!o.name }, { separator: true }) }
        if (o.kind === "link" && o.url) l.push({ label: "Copy the link", action: "link" }, { separator: true })
        l.push({ label: "A note here…", action: "note", enabled: mayMark && o.page >= 0 }, { label: "Select all", action: "all" }, { label: "Undo", action: "undo", enabled: core.canUndo }, { separator: true }, { label: "Print…", action: "print" })
        popup(hand, x, y, l)
    }

    // ── what floats ────────────────────────────────────────────
    chrome: Item {
        anchors.fill: parent
        Capsule {
            id: first
            anchors { left: parent.left; leftMargin: 10; top: parent.top; topMargin: 10 }
            ToolButton { glyph: "panel"; tip: "Pages and contents  F9"; enabled: win.here; on: aside.visible; onClicked: win.side = win.side ? "" : core.outline.length ? "contents" : "pages" }
            ToolButton { glyph: "files"; tip: "Open  Ctrl O"; onClicked: win.choose() }
            ToolButton { visible: win.trail.length > 0; glyph: "left"; tip: "Back to where you were  Alt ←"; onClicked: win.back() }
        }
        Text {
            anchors { left: first.right; leftMargin: 12; right: tools.left; rightMargin: 12; verticalCenter: first.verticalCenter }
            visible: width > 50
            text: core.name + (core.modified ? "  ·  not saved" : "")
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            color: Theme.accent
            font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Medium
        }
        Capsule {
            id: tools
            visible: win.here
            anchors { right: parent.right; rightMargin: win.controls + 14; top: parent.top; topMargin: 10 }
            ToolButton { glyph: "search"; tip: "Find  Ctrl F"; on: finder.visible; onClicked: if (finder.visible) win.unfind(); else win.find() }
            ToolButton { glyph: "minus"; tip: "Smaller  Ctrl −"; onClicked: win.zoom(view.zoom / 1.2) }
            Item {
                id: how
                width: 48; height: 30
                Rectangle { anchors.fill: parent; radius: 9; color: Theme.tint(over2.hovered ? 0.09 : 0) }
                Text { anchors.centerIn: parent; text: Math.round(view.zoom * 100) + " %"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                HoverHandler { id: over2; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: win.viewMenu(how) }
            }
            ToolButton { glyph: "plus"; tip: "Larger  Ctrl +"; onClicked: win.zoom(view.zoom * 1.2) }
            ToolButton { glyph: "pen"; tip: "Pen"; on: win.tool === "pen"; onClicked: win.use("pen") }
            ToolButton { glyph: "text"; tip: "Write on the page"; on: win.tool === "text"; onClicked: win.use("text") }
            ToolButton { id: more; glyph: "more"; tip: "More"; onClicked: win.moreMenu(more) }
        }
        // ── what to draw with ──
        Capsule {
            visible: win.tool !== ""
            anchors { right: tools.right; top: tools.bottom; topMargin: 8 }
            pad: 6
            spacing: 4
            Repeater {
                model: ["#111111", "#d92d20", "#1f4fd8", "#1a8f4c", "#f2b100"]
                Item {
                    id: pot
                    required property string modelData
                    width: 24; height: 30
                    Rectangle { anchors.centerIn: parent; width: 16; height: 16; radius: 8; color: pot.modelData }
                    Rectangle { visible: Qt.colorEqual(win.ink, pot.modelData); anchors.centerIn: parent; width: 22; height: 22; radius: 11; color: "transparent"; border { width: 1.5; color: Theme.accent } }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { win.ink = pot.modelData; Desk.remember("reader/ink", pot.modelData) } }
                }
            }
            Repeater {
                model: win.tool === "pen" ? [1, 2, 4, 10] : []
                Item {
                    id: tip
                    required property real modelData
                    width: 24; height: 30
                    Rectangle { anchors.fill: parent; anchors.margins: 1; radius: 8; color: win.nib === tip.modelData ? Theme.tint(0.14) : "transparent" }
                    Rectangle { anchors.centerIn: parent; width: Math.min(14, tip.modelData + 2); height: width; radius: width / 2; color: Theme.accent }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { win.nib = tip.modelData; Desk.remember("reader/nib", tip.modelData) } }
                }
            }
        }
        // ── what is selected, and what can be done with it ──
        Capsule {
            id: deeds
            clarity: 0.12
            visible: view.selected && !hand.pressed && win.tool === "" && !flick.moving
            property point place: Qt.point(0, 0)
            onVisibleChanged: if (visible) place = Qt.point(hand.mouseX, hand.mouseY)
            x: Math.max(room.x + 8, Math.min(win.width - width - 16, room.x + place.x - width / 2))
            y: place.y > win.top + 60 ? room.y + place.y - 56 : room.y + place.y + 24
            ToolButton { glyph: "copy"; tip: "Copy  Ctrl C"; onClicked: win.copy() }
            ToolButton { glyph: "paint"; tip: "Highlight"; onClicked: win.markIt("highlight") }
            ToolButton { glyph: "underline"; tip: "Underline"; onClicked: win.markIt("underline") }
            ToolButton { glyph: "strike"; tip: "Strike out"; onClicked: win.markIt("strike") }
        }
        // ── looking for words ──
        Item {
            id: finder
            visible: false
            anchors { right: tools.right; top: tools.bottom; topMargin: 8 }
            width: 330; height: 44
            Glass { radius: 22; clarity: 0.2; fixed: !Fx.rich }
            HudField {
                id: what
                anchors { left: parent.left; leftMargin: 8; right: tally.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                placeholder: "Find"
                onEdited: soon.restart()
                onAccepted: if (soon.running) { soon.stop(); core.from(view.page); core.wanted = text } else core.step(1)
                onEscaped: win.unfind()
                Timer { id: soon; interval: 250; onTriggered: { core.from(view.page); core.wanted = what.text } }
            }
            Text {
                id: tally
                anchors { right: steps.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
                text: !core.wanted ? "" : core.found ? (core.hit + 1) + " of " + core.found + (core.searching ? "…" : "") : core.searching ? "…" : "None"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
            Row {
                id: steps
                anchors { right: parent.right; rightMargin: 7; verticalCenter: parent.verticalCenter }
                ToolButton { glyph: "up"; enabled: core.found > 0; onClicked: core.step(-1) }
                ToolButton { glyph: "down"; enabled: core.found > 0; onClicked: core.step(1) }
                ToolButton { glyph: "close"; onClicked: win.unfind() }
            }
        }
        // ── which page ──
        Capsule {
            visible: win.here && core.count > 1
            clarity: 0.12
            x: room.x + (room.width - width) / 2
            anchors { bottom: parent.bottom; bottomMargin: 12 }
            ToolButton { glyph: "left"; enabled: view.page > 0; onClicked: win.turnPage(-1) }
            Item {
                width: numbers.width; height: 30
                Row {
                    id: numbers
                    anchors.verticalCenter: parent.verticalCenter
                    TextInput {
                        id: where
                        width: Math.max(18, contentWidth + 8); horizontalAlignment: Text.AlignRight
                        text: core.label(view.page)
                        color: Theme.accent; selectionColor: Theme.accent; selectedTextColor: Theme.paper
                        font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Medium
                        selectByMouse: true
                        onActiveFocusChanged: if (!activeFocus) text = Qt.binding(function () { core.count; return core.label(view.page) })
                        Keys.onEscapePressed: flick.forceActiveFocus()
                        onAccepted: {
                            var t = text.trim(), n = -1
                            for (var i = 0; i < core.count && n < 0; i++) if (core.label(i) === t) n = i
                            if (n < 0 && /^\d+$/.test(t)) n = Math.min(core.count, Number(t)) - 1
                            if (n >= 0) win.toPage(n, 0, true); else win.say("There is no page " + t)
                            flick.forceActiveFocus()
                        }
                    }
                    Text { text: "  of " + core.count + "  "; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                }
            }
            ToolButton { glyph: "right"; enabled: view.page < core.count - 1; onClicked: win.turnPage(1) }
        }
    }
    front: [ FilePicker { id: picker; anchors.fill: parent } ]
}
