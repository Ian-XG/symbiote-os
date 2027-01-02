import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Paper Scanner: sheets of paper to a PDF or to pictures, or straight to the
 * printer.
 *
 * What was scanned is on the disk from the moment it came, and is here the next
 * time if it was not saved. What is done to a sheet can always be undone: the
 * picture that came is never changed. */
AppWindow {
    id: win
    width: 1040
    height: 720
    minimumWidth: 760
    minimumHeight: 480
    thins: false
    extra: picker.visible
    readonly property var all: core.pages
    property int at: 0
    readonly property var page: all[at] || null
    property bool cropping: false
    /** The first look around is over. */
    property bool knows: false
    /** Something is on its way to the disk. */
    property bool leaving: false

    Parts.Scanner {
        id: core
        onCame: function (i) { win.cropping = false; win.at = i; list.positionViewAtEnd() }
        onEnded: function (n) { if (n > 1) win.say(n + " sheets") }
        onSaved: function (path, why) {
            win.leaving = false
            if (why) return win.ask({ title: "It was not saved", text: why + ".\nThe sheets are still here." })
            win.say("Saved " + Desk.nameOf(path), "Open", function () { Desk.open(path) })
        }
        onFailed: function (why) { win.say(why) }
        onPagesChanged: { if (win.at >= win.all.length) win.at = Math.max(0, win.all.length - 1); if (!win.all.length) win.cropping = false }
        onScannersChanged: if (!looking) win.knows = true
    }
    Component.onCompleted: {
        if (core.pages.length) say("These are from the last time, and were not saved", "Throw away", function () { win.empty() })
        var f = Host.args.map(function (a) { return Desk.toPath(a) })
        if (f.length) bring(f)
        core.look()
        room.forceActiveFocus()
    }
    onClosing: if (!core.unsaved && !core.busy) core.clear()

    function go() { if (core.busy) core.stop(); else if (ready) core.scan() }
    readonly property bool ready: !core.busy && (core.can.inks || []).length > 0
    function bring(files) {
        var n = core.bring(files)
        if (!n) return say(files.length === 1 ? "“" + Desk.nameOf(files[0]) + "” is not a picture" : "There are no pictures there")
        at = all.length - 1
    }
    function choose() { picker.pick({ title: "Bring a picture", only: ["jpg", "jpeg", "png", "heic", "webp", "tif", "tiff", "bmp"], folder: Desk.isFolder(Desk.home + "/Pictures") ? Desk.home + "/Pictures" : Desk.home, then: function (p) { room.forceActiveFocus(); win.bring([p]) } }) }
    function address() {
        ask({ title: "A scanner by its address", text: "For one on this network that did not say it is there. Its own screen says the address, under Network.", field: "192.168.1.20",
              buttons: [{ t: "Look there", a: "y", solid: true }], then: function (a, text) { if (a && text.trim()) core.add(text) } })
    }
    function empty() { core.clear(); at = 0; room.forceActiveFocus() }
    function throwAll() {
        if (!core.unsaved) return empty()
        ask({ title: "Throw these sheets away?", text: all.length === 1 ? "It is not saved anywhere." : "The " + all.length + " of them are not saved anywhere.",
              buttons: [{ t: "Throw away", a: "y", solid: true }], then: function (a) { if (a) win.empty() } })
    }
    function save(kind, small) {
        if (!all.length || leaving) return
        var d = new Date(), two = function (n) { return String(n).padStart(2, "0") }
        picker.pick({ title: kind === "pdf" ? "Save as PDF" : all.length > 1 ? "Save " + all.length + " pictures" : "Save the picture", save: true,
            name: "Scan " + d.getFullYear() + "-" + two(d.getMonth() + 1) + "-" + two(d.getDate()) + "." + kind,
            folder: Desk.recall("scanner/folder", Desk.isFolder(Desk.home + "/Documents") ? Desk.home + "/Documents" : Desk.home),
            then: function (p) {
                if (!/\.(pdf|jpe?g|png)$/i.test(p)) p += "." + kind
                Desk.remember("scanner/folder", Desk.parentOf(p))
                room.forceActiveFocus()
                if (win.all.length > 3) win.say("Saving…")
                win.leaving = true
                core.save(p, small === true)
            } })
    }
    function putOnPaper() { if (all.length && !leaving) toPaper({ title: all.length === 1 ? "A sheet" : all.length + " sheets", pdf: function () { win.save("pdf") }, send: function (how) { return core.print(how) } }) }
    function step(n) { if (!cropping) at = Math.max(0, Math.min(all.length - 1, at + n)) }
    function crop() {
        if (!page) return
        if (cropping) { core.cut(at, frame.x0, frame.y0, frame.x1 - frame.x0, frame.y1 - frame.y0); cropping = false; return }
        frame.x0 = frame.y0 = 0; frame.x1 = frame.y1 = 1
        cropping = true
    }
    readonly property var looks: [{ v: "as", t: "As it came" }, { v: "clean", t: "White paper" }, { v: "black", t: "Black and white" }]
    onPicked: function (a) {
        if (a.indexOf("look ") === 0) core.wear(win.at, a.slice(5))
        else if (a.indexOf("all ") === 0) core.wear(-1, a.slice(4))
        else if (a === "small") save("pdf", true)
        else if (a === "jpg" || a === "png" || a === "pdf") save(a)
        else if (a === "print") putOnPaper()
        else if (a === "bring") choose()
        else if (a === "address") address()
        else if (a === "look") core.look()
        else if (a === "forget") core.forget(core.device)
        else if (a === "empty") throwAll()
        else if (a === "uncut") core.uncut(win.at)
    }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Space"]; autoRepeat: false; onActivated: win.go() }
    Key { sequences: ["Return", "Enter"]; autoRepeat: false; onActivated: if (win.cropping) win.crop(); else win.go() }
    Key { sequences: ["Escape"]; onActivated: if (win.cropping) win.cropping = false; else if (core.busy) core.stop() }
    Key { sequences: [StandardKey.Save]; onActivated: win.save("pdf") }
    Key { sequences: [StandardKey.Print]; onActivated: win.putOnPaper() }
    Key { sequences: [StandardKey.Open]; onActivated: win.choose() }
    Key { sequences: [StandardKey.Undo]; onActivated: core.undo() }
    Key { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; onActivated: core.redo() }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Delete"]; enabled: !win.modal && !win.cropping; onActivated: core.remove(win.at) }
    Key { sequences: ["R"]; onActivated: core.turn(win.at, 1) }
    Key { sequences: ["Shift+R"]; onActivated: core.turn(win.at, -1) }
    Key { sequences: ["S"]; onActivated: core.straighten(win.at) }
    Key { sequences: ["C"]; onActivated: win.crop() }
    Key { sequences: ["Up", "PgUp", "Left"]; onActivated: win.step(-1) }
    Key { sequences: ["Down", "PgDown", "Right"]; onActivated: win.step(1) }
    DropArea { anchors.fill: parent; keys: ["text/uri-list"]; onDropped: function (d) { var p = Desk.toPaths(d.urls); d.accept(Qt.CopyAction); win.bring(p) } }

    // ── the sheets ─────────────────────────────────────────────
    Item {
        id: side
        visible: win.all.length > 0
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 10; topMargin: 58 }
        width: visible ? 128 : 0
        Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        ListView {
            id: list
            anchors { fill: parent; margins: 1 }
            topMargin: 12; bottomMargin: 12
            clip: true
            spacing: 12
            // By how many there are: each stays itself while others come and go.
            model: win.all.length
            interactive: drag.from < 0
            boundsBehavior: Flickable.StopAtBounds
            currentIndex: win.at
            highlightFollowsCurrentItem: false
            onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: Item {
                id: one
                required property int index
                readonly property var it: win.all[index] || ({ key: "", shape: 0.7 })
                readonly property bool now: win.at === index
                width: list.width
                height: small.height
                Text { x: 0; width: 22; y: 2; horizontalAlignment: Text.AlignRight; text: one.index + 1; color: one.now ? Theme.accent : Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                Rectangle { anchors { fill: small; margins: -4 } radius: 7; color: "transparent"; border.width: one.now ? 2 : 1.5; border.color: one.now ? Theme.accent : touch.containsMouse ? Theme.tint(0.2) : "transparent" }
                Rectangle {
                    id: small
                    x: 32
                    width: list.width - 46
                    height: Math.round(Math.min(150, width / one.it.shape))
                    color: "white"
                    opacity: drag.from === one.index ? 0.3 : 1
                    Image { anchors.fill: parent; source: one.it.key ? "image://sheet/" + one.it.key : ""; sourceSize.width: 180; fillMode: Image.PreserveAspectFit; asynchronous: true }
                    Rectangle { anchors.fill: parent; color: "transparent"; border { width: 1; color: Theme.tint(0.14) } }
                }
                MouseArea {
                    id: touch
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    property real py: 0
                    onPressed: function (m) { py = m.y; if (!win.cropping) win.at = one.index; room.forceActiveFocus() }
                    onPositionChanged: function (m) {
                        if (!pressed || win.cropping) return
                        if (drag.from < 0 && Math.abs(m.y - py) > 8 && win.all.length > 1) drag.from = one.index
                        if (drag.from < 0) return
                        var y = mapToItem(list.contentItem, m.x, m.y).y, i = list.indexAt(40, y)
                        if (i >= 0) drag.to = i
                        else if (y > list.contentHeight - 20) drag.to = win.all.length - 1
                    }
                    onReleased: { var a = drag.from, b = drag.to; drag.from = drag.to = -1; if (a >= 0 && b >= 0 && a !== b) { core.move(a, b); win.at = b } }
                    onCanceled: drag.from = drag.to = -1
                }
                Rectangle {
                    visible: drag.from >= 0 && drag.to === one.index && drag.to !== drag.from
                    x: 28; width: list.width - 38; height: 2; radius: 1
                    y: drag.to > drag.from ? parent.height + 5 : -7
                    color: Theme.accent
                }
            }
            QtObject { id: drag; property int from: -1; property int to: -1 }
        }
    }

    // ── the one being looked at ────────────────────────────────
    Item {
        id: room
        focus: true
        anchors { left: side.right; right: panel.left; top: parent.top; bottom: parent.bottom; margins: 16; topMargin: 64 }

        Rectangle {
            id: sheet
            visible: win.page !== null && !core.busy
            readonly property real shape: win.page ? win.page.shape : 0.7
            anchors.centerIn: parent
            width: Math.round(Math.min(room.width, room.height * shape))
            height: Math.round(width / shape)
            color: "white"
            // What was there stays until the new one is drawn.
            Image { id: before; anchors.fill: parent; sourceSize: now.sourceSize; fillMode: Image.PreserveAspectFit; visible: now.status === Image.Loading }
            Image {
                id: now
                anchors.fill: parent
                source: win.page ? "image://sheet/" + win.page.key : ""
                onStatusChanged: if (status === Image.Ready) before.source = source
                sourceSize.height: Math.ceil(room.height * Screen.devicePixelRatio / 200) * 200
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                mipmap: true
            }
            Rectangle { anchors { fill: parent; margins: -1 } color: "transparent"; border { width: 1; color: Theme.tint(0.18) } }

            Item {
                id: frame
                visible: win.cropping
                anchors.fill: parent
                property real x0: 0
                property real y0: 0
                property real x1: 1
                property real y1: 1
                readonly property real gap: 0.04
                function pull(h, v, x, y) {
                    x = Math.max(0, Math.min(1, x / width)); y = Math.max(0, Math.min(1, y / height))
                    if (h < 0) x0 = Math.min(x, x1 - gap); else if (h > 0) x1 = Math.max(x, x0 + gap)
                    if (v < 0) y0 = Math.min(y, y1 - gap); else if (v > 0) y1 = Math.max(y, y0 + gap)
                }
                Rectangle { color: "#8c000000"; width: parent.width; height: box.y }
                Rectangle { color: "#8c000000"; width: parent.width; y: box.y + box.height; height: parent.height - y }
                Rectangle { color: "#8c000000"; y: box.y; height: box.height; width: box.x }
                Rectangle { color: "#8c000000"; y: box.y; height: box.height; x: box.x + box.width; width: parent.width - x }
                Rectangle {
                    id: box
                    x: frame.x0 * frame.width; y: frame.y0 * frame.height
                    width: (frame.x1 - frame.x0) * frame.width; height: (frame.y1 - frame.y0) * frame.height
                    color: "transparent"
                    border { width: 1.5; color: "white" }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.SizeAllCursor
                        property point held
                        onPressed: function (m) { held = Qt.point(m.x, m.y) }
                        onPositionChanged: function (m) {
                            var w = frame.x1 - frame.x0, h = frame.y1 - frame.y0
                            var x = Math.max(0, Math.min(1 - w, frame.x0 + (m.x - held.x) / frame.width)), y = Math.max(0, Math.min(1 - h, frame.y0 + (m.y - held.y) / frame.height))
                            frame.x0 = x; frame.x1 = x + w; frame.y0 = y; frame.y1 = y + h
                        }
                    }
                }
                Repeater {
                    model: [[-1, -1], [0, -1], [1, -1], [-1, 0], [1, 0], [-1, 1], [0, 1], [1, 1]]
                    delegate: Item {
                        id: grip
                        required property var modelData
                        readonly property int h: modelData[0]
                        readonly property int v: modelData[1]
                        x: box.x + box.width * (h + 1) / 2 - 12; y: box.y + box.height * (v + 1) / 2 - 12
                        width: 24; height: 24
                        Rectangle { anchors.centerIn: parent; width: grip.h && grip.v ? 11 : grip.h ? 5 : 20; height: grip.h && grip.v ? 11 : grip.h ? 20 : 5; radius: 2.5; color: "white"; border { width: 1; color: "#60000000" } }
                        MouseArea {
                            anchors.fill: parent
                            preventStealing: true
                            cursorShape: !grip.v ? Qt.SizeHorCursor : !grip.h ? Qt.SizeVerCursor : grip.h === grip.v ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                            onPositionChanged: function (m) { var p = mapToItem(frame, m.x, m.y); frame.pull(grip.h, grip.v, p.x, p.y) }
                        }
                    }
                }
            }
        }

        // One that is coming: the light goes down it as it does over the paper.
        Rectangle {
            id: coming
            visible: core.busy
            readonly property var size: ({ a4: 0.707, letter: 0.773, legal: 0.607, a3: 0.707, a5: 0.705, "10x15": 0.667, "13x18": 0.713, card: 1.55 })[core.how.paper] || 0.72
            anchors.centerIn: parent
            width: Math.round(Math.min(room.width, room.height * size))
            height: Math.round(width / size)
            color: Theme.sunk
            border { width: 1; color: Theme.line }
            Rectangle { x: 1; y: 1; width: parent.width - 2; height: Math.max(0, lamp.y); color: "white"; opacity: Theme.dark ? 0.1 : 0.9 }
            Rectangle {
                id: lamp
                width: parent.width; height: 2
                y: core.part * (parent.height - 2)
                color: Theme.accent
                Behavior on y { enabled: Prefs.motionMoves && lamp.y < core.part * (coming.height - 2); NumberAnimation { duration: 220 } }
                Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.top } height: Math.min(46, lamp.y); gradient: Gradient { GradientStop { position: 0; color: "transparent" } GradientStop { position: 1; color: Theme.tint(0.16) } } }
            }
            Text { anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter }
                   text: core.part > 0 ? Math.round(core.part * 100) + " %" : "Waiting for the scanner"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeMd }
        }

        Column {
            visible: !core.busy && win.page === null
            anchors.centerIn: parent
            width: Math.min(360, room.width)
            spacing: 14
            GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: "scanner"; stroke: Theme.accent }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap
                text: core.scanners.length ? "Put the paper in, and press Scan" : win.knows && core.closed ? core.closed + " is on the cable" : win.knows ? "No scanner was found" : "Looking for scanners"
                color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeMd
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; lineHeight: 1.25
                text: core.scanners.length ? "On the glass, face down and into the corner with the arrow. In the feeder, as its drawing says."
                    : win.knows && core.closed ? "It is a printer as well, and is reached as one. Turn on printing in Settings, and then look again." : win.knows ? "See that it is on, and on the cable or on the same network as this computer. Pictures of papers from a phone can be brought in and made a PDF too." : "On the cable and on this network."
                color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeSm
            }
            Row {
                visible: !core.scanners.length && win.knows
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                HudButton { visible: core.closed !== ""; implicitHeight: Theme.ctrlHeightSm; variant: "solid"; text: "Settings"; onClicked: Host.shell("settings:PRINTERS") }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: core.looking ? "Looking…" : "Look again"; enabled: !core.looking; onClicked: core.look() }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: "By its address…"; onClicked: win.address() }
                HudButton { implicitHeight: Theme.ctrlHeightSm; text: "Bring pictures…"; onClicked: win.choose() }
            }
        }
    }

    // ── how ────────────────────────────────────────────────────
    Item {
        id: panel
        anchors { right: parent.right; top: parent.top; bottom: parent.bottom; margins: 10; topMargin: 58 }
        width: 232
        Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        component Name: Text { color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
        Column {
            id: how
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14 }
            spacing: 6
            enabled: !core.busy
            opacity: core.busy ? 0.4 : 1
            Name { text: "Scanner" }
            HudDropdown { width: parent.width; options: core.scanners; current: core.device; placeholder: core.looking ? "Looking…" : "None"; onPicked: function (v) { core.device = v } }
            Item { width: 1; height: 4 }
            Column {
                width: parent.width
                spacing: 6
                visible: win.ready || core.busy
                Name { visible: from.visible; text: "From" }
                HudDropdown { id: from; visible: options.length > 1; width: parent.width; options: core.can.from || []; current: core.how.from || ""; onPicked: function (v) { core.set("from", v) } }
                Item { visible: from.visible; width: 1; height: 4 }
                Name { text: "Colours" }
                HudDropdown { width: parent.width; options: core.can.inks || []; current: core.how.ink || ""; onPicked: function (v) { core.set("ink", v) } }
                Item { width: 1; height: 4 }
                Name { visible: fine.visible; text: "Detail" }
                HudDropdown { id: fine; visible: options.length > 0; width: parent.width; options: core.can.fines || []; current: core.how.fine || ""; onPicked: function (v) { core.set("fine", v) } }
                Item { visible: fine.visible; width: 1; height: 4 }
                Name { visible: size.visible; text: "Paper" }
                HudDropdown { id: size; visible: options.length > 0; width: parent.width; options: core.can.papers || []; current: core.how.paper || ""; onPicked: function (v) { core.set("paper", v) } }
            }
            Text {
                visible: text !== ""
                width: parent.width; wrapMode: Text.WordWrap
                text: core.why ? core.why + "." : core.scanners.length && !win.ready && !core.busy ? "Asking what it can do…" : ""
                color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
        }
        Column {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 14 }
            spacing: 8
            Text { visible: win.page !== null; width: parent.width; horizontalAlignment: Text.AlignHCenter; text: win.page ? win.page.mm : ""; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
            HudButton { width: parent.width; text: core.busy ? "Stop" : win.all.length ? "Scan another" : "Scan"; variant: core.busy ? "outline" : "solid"; enabled: core.busy || win.ready; onClicked: win.go() }
        }
    }

    chrome: Item {
        anchors.fill: parent
        Capsule {
            x: 10; y: 10
            ToolButton { glyph: "undo"; tip: "Undo  Ctrl Z"; enabled: core.canUndo && !win.cropping; onClicked: core.undo() }
            ToolButton { glyph: "redo"; tip: "Do it again  Ctrl Y"; enabled: core.canRedo && !win.cropping; onClicked: core.redo() }
            ToolButton { visible: win.page !== null; glyph: "turn"; tip: "Turn  R"; enabled: !win.cropping; onClicked: core.turn(win.at, 1) }
            ToolButton { visible: win.page !== null; glyph: "slant"; tip: "Straighten  S"; enabled: !win.cropping; onClicked: core.straighten(win.at) }
            ToolButton { visible: win.page !== null; glyph: win.cropping ? "check" : "crop"; on: win.cropping; tip: win.cropping ? "Cut here  Enter" : "Crop  C"; onClicked: win.crop() }
            ToolButton {
                id: wear
                visible: win.page !== null
                glyph: "sun"
                tip: "How it looks"
                enabled: !win.cropping
                on: !!win.page && win.page.look !== "as"
                onClicked: win.popup(wear, 0, wear.height + 8, win.looks.map(function (l) { return { label: l.t, action: "look " + l.v, on: win.page.look === l.v } })
                    .concat(win.all.length > 1 ? [{ separator: true }].concat(win.looks.map(function (l) { return { label: "All: " + l.t.toLowerCase(), action: "all " + l.v } })) : []))
            }
            ToolButton { visible: win.page !== null; glyph: "trash"; tip: "Take this sheet out  Del"; enabled: !win.cropping; onClicked: core.remove(win.at) }
            ToolButton {
                id: more
                glyph: "more"
                tip: "More"
                onClicked: win.popup(more, 0, more.height + 8, [{ label: "Bring a picture…", action: "bring" }]
                    .concat(win.page && (win.page.cut || win.page.tilt) ? [{ label: "All of this sheet again", action: "uncut" }] : [])
                    .concat(win.all.length ? [{ label: "Throw all away…", action: "empty", danger: true }] : [])
                    .concat([{ separator: true }, { label: "Look for scanners", action: "look" }, { label: "A scanner by its address…", action: "address" }])
                    .concat(core.device.indexOf("airscan:") === 0 && core.scanners.length ? [{ label: "Forget this scanner", action: "forget" }] : []))
            }
        }
        Capsule {
            visible: win.all.length > 0
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
            ToolButton { glyph: "save"; tip: "Save as PDF  Ctrl S"; enabled: !core.busy && !win.leaving; onClicked: win.save("pdf") }
            ToolButton { glyph: "printer"; tip: "Print: a copy  Ctrl P"; enabled: !core.busy && !win.leaving; onClicked: win.putOnPaper() }
            ToolButton { id: as; glyph: "down"; tip: "Save as…"; enabled: !core.busy && !win.leaving
                onClicked: win.popup(as, 0, as.height + 8, [{ label: "PDF…", action: "pdf" }, { label: "Small PDF, to send…", action: "small" }, { label: win.all.length > 1 ? "Pictures, JPG…" : "Picture, JPG…", action: "jpg" }, { label: win.all.length > 1 ? "Pictures, PNG…" : "Picture, PNG…", action: "png" }]) }
        }
    }

    front: FilePicker { id: picker; anchors.fill: parent }
}
