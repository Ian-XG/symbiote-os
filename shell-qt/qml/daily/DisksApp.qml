import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Disks: what drives there are, what is on each, how each is doing, and
 * emptying one or writing an image to it. With an image it asks for the drive.
 *
 * Nothing that loses something happens with one press: what is going to be
 * lost is said, and the button is held down. */
AppWindow {
    id: win
    width: 900
    height: 620
    minimumWidth: 640
    thins: false
    property string key: ""
    readonly property var it: core.drives.filter(function (d) { return d.key === win.key })[0] || null
    property string chosen: ""
    readonly property var part: it ? it.parts.filter(function (p) { return p.key === win.chosen })[0] || null : null
    readonly property bool idle: core.doing === ""
    /** Nothing of it is to be touched. */
    readonly property bool safe: !it || it.ours || it.fixed || it.image || it.optical
    property string image: ""
    property var how: null
    function size(b) { return Desk.size(b) }

    Parts.Disks {
        id: core
        onChanged: Qt.callLater(win.settle)
        onSaid: function (t) { win.say(t) }
        onFailed: function (t) { win.say(t) }
        onOpened: function (p) { Desk.open(p) }
        onRefused: function (k) { win.unlock("That is not its password.") }
        onHealthIs: function (k, h) { if (k === win.key) win.how = h }
    }
    function settle() {
        if (!it) key = core.drives.length ? ((image && core.drives.filter(function (d) { return d.removable && !d.ours && !d.fixed })[0]) || core.drives[0]).key : ""
        if (it && !part) chosen = it.parts.length ? it.parts.reduce(function (a, b) { return b.size > a.size ? b : a }).key : ""
        if (it) core.health(key)
    }
    onKeyChanged: { how = null; chosen = ""; Qt.callLater(settle) }
    Component.onCompleted: {
        list.forceActiveFocus()
        if (Host.args.length) take(Desk.toPath(Host.args[0]))
        core.read()
    }
    function take(file) {
        var no = core.badImage(file, 1e15)
        if (no) return say("“" + Desk.nameOf(file) + "”: " + no)
        image = file
        key = ""
        settle()
    }
    function unlock(why) {
        var p = part
        if (!p || !p.locked) return
        ask({ title: "“" + p.what + "” is locked", text: why || "", field: "Password", secret: true, buttons: [{ t: "Unlock", a: "y", solid: true }],
              then: function (a, text) { if (a && !text) return "It needs its password"; if (a) core.unlock(p.key, text) } })
    }
    function open() { if (!part || !idle) return; if (part.locked) unlock(""); else if (part.opens) core.open(part.key) }
    function rename() {
        var p = part
        ask({ title: "Rename “" + p.what + "”", field: "Name", value: p.label, buttons: [{ t: "Rename", a: "y", solid: true }],
              then: function (a, text) { if (!a) return; var no = core.badLabel(p.fs, text.trim()); if (no) return no; core.rename(p.key, text.trim()) } })
    }
    function remove() {
        var p = part
        ask({ title: "Remove “" + p.what + "”?", text: "Everything on it is lost, and does not go to the trash.", rows: lost([p]),
              buttons: [{ t: "Hold to remove", a: "y", solid: true, hold: true }], then: function (a) { if (a) core.remove(p.key) } })
    }
    /** What is on these, to be read before it is gone. */
    function lost(parts) {
        return parts.filter(function (p) { return !p.free }).slice(0, 6).map(function (p) { return { t: size(p.size), v: p.what + (p.kind ? "  ·  " + p.kind : "") + (p.used >= 0 ? "  ·  " + size(p.used) + " used" : "") } })
    }
    function pick() { picker.pick({ title: "An image to write", only: ["iso", "img", "raw", "xz", "zst", "gz", "bz2"], folder: Desk.recall("disks/folder", Desk.home), then: function (f) { Desk.remember("disks/folder", Desk.parentOf(f)); win.confirm(f) } }) }
    function confirm(file) {
        var d = it, no = core.badImage(file, d.size)
        if (no) return say("“" + Desk.nameOf(file) + "”: " + no)
        ask({ title: "Write “" + Desk.nameOf(file) + "” to “" + d.name + "”?", text: "Everything on the drive is lost. This is how to make a stick that a computer starts from.", rows: [{ t: "Drive", v: d.kind + "  ·  " + size(d.size) + "  ·  " + d.device }].concat(lost(d.parts)),
              buttons: [{ t: "Hold to write", a: "y", solid: true, hold: true }], then: function (a) { if (a) { win.image = ""; core.write(d.key, file) } } })
    }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["F5", "Ctrl+R"]; onActivated: core.read() }
    Key { sequences: ["Return", "Enter"]; onActivated: win.open() }
    DropArea { anchors.fill: parent; keys: ["text/uri-list"]; onDropped: function (d) { var p = Desk.toPaths(d.urls); d.accept(Qt.CopyAction); if (p.length) win.take(p[0]) } }
    // Half an image is of no use to anybody.
    onClosing: function (e) {
        if (!core.canStop) return
        e.accepted = false
        ask({ title: "Stop writing?", text: "What is on the drive now is of no use until an image is written whole.", buttons: [{ t: "Stop and close", a: "y" }, { t: "Go on writing", a: "n", solid: true }],
                          then: function (a) { if (a === "y") { core.stop(); win.leaving = true } } })
    }
    property bool leaving: false
    readonly property bool gone: leaving && !core.canStop
    onGoneChanged: if (gone) Qt.callLater(close)

    // ── which ──────────────────────────────────────────────────
    Item {
        id: side
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 10 }
        width: Math.round(Math.min(270, win.width * 0.34))
        Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        ListView {
            id: list
            anchors { fill: parent; margins: 6 }
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: core.drives
            currentIndex: core.drives.findIndex(function (d) { return d.key === win.key })
            highlightFollowsCurrentItem: false
            Keys.onUpPressed: if (currentIndex > 0) win.key = core.drives[currentIndex - 1].key
            Keys.onDownPressed: if (currentIndex + 1 < core.drives.length) win.key = core.drives[currentIndex + 1].key
            delegate: Item {
                id: one
                required property var modelData
                readonly property bool on: modelData.key === win.key
                readonly property color pen: on ? Theme.paper : Theme.accent
                width: list.width
                height: 52
                Rectangle { anchors.fill: parent; radius: 10; color: one.on ? Theme.accent : over.hovered ? Theme.tint(0.06) : "transparent" }
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { win.key = one.modelData.key; list.forceActiveFocus() } }
                GlyphIcon { id: face; x: 14; anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; glyph: one.modelData.optical || one.modelData.image ? "archive" : one.modelData.removable ? "usb" : "drive"; stroke: one.pen }
                Column {
                    anchors { left: face.right; leftMargin: 14; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    Text { width: parent.width; text: one.modelData.name; textFormat: Text.PlainText; elide: Text.ElideRight; color: one.pen; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                    Text { width: parent.width; elide: Text.ElideRight; text: win.size(one.modelData.size) + (one.modelData.ours ? "  ·  this system" : ""); color: one.pen; opacity: 0.6; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                }
            }
        }
        Text {
            visible: core.known && !core.drives.length
            anchors.centerIn: parent
            text: "No drives"
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeSm
        }
    }

    // ── what is on it ──────────────────────────────────────────
    Flickable {
        id: page
        visible: win.it !== null
        anchors { left: side.right; leftMargin: 22; right: parent.right; rightMargin: 22; top: parent.top; bottom: parent.bottom }
        contentHeight: col.height + 40
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        Column {
            id: col
            y: 20
            width: page.width
            spacing: 18
            Column {
                width: parent.width - win.controls
                spacing: 4
                Text { width: parent.width; text: win.it ? win.it.name : ""; textFormat: Text.PlainText; elide: Text.ElideRight; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeLg }
                Text { width: parent.width; elide: Text.ElideRight; text: win.it ? [win.it.kind, win.size(win.it.size), win.it.device].concat(win.it.fixed ? ["cannot be written"] : []).join("  ·  ") : ""; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
            }
            Row {
                spacing: 8
                visible: win.it !== null && !win.it.ours
                HudButton { visible: !win.safe; enabled: win.idle; text: win.image ? "Write “" + (Desk.nameOf(win.image).length > 26 ? Desk.nameOf(win.image).slice(0, 25) + "…" : Desk.nameOf(win.image)) + "”…" : "Write an image…"; variant: win.image ? "solid" : "outline"; onClicked: win.image ? win.confirm(win.image) : win.pick() }
                HudButton { visible: !win.safe; enabled: win.idle; text: "Erase all…"; onClicked: form.start("erase", win.it) }
                HudButton { visible: !!win.it && (win.it.removable || win.it.image); enabled: win.idle; text: win.it && win.it.image ? "Close" : "Eject"; onClicked: core.eject(win.key) }
            }

            // As much of the width as of the drive, and never too thin to press.
            Row {
                id: map
                width: parent.width
                height: 58
                spacing: 4
                readonly property var of: win.it ? win.it.parts : []
                readonly property real least: 26
                readonly property real total: of.reduce(function (n, p) { return n + p.size }, 0) || 1
                readonly property real spare: Math.max(0, width - of.length * least - Math.max(0, of.length - 1) * spacing)
                Repeater {
                    model: map.of
                    Item {
                        id: bit
                        required property var modelData
                        readonly property bool on: modelData.key === win.chosen
                        width: map.least + map.spare * modelData.size / map.total
                        height: map.height
                        Rectangle { anchors.fill: parent; radius: 9; color: bit.modelData.free ? "transparent" : Theme.sunk; border { width: bit.on ? 2 : 1; color: bit.on ? Theme.accent : Theme.line } }
                        Item {
                            anchors { fill: parent; margins: 4 }
                            clip: true
                            visible: bit.modelData.used > 0
                            Rectangle { width: Math.max(3, parent.width * Math.min(1, bit.modelData.used / bit.modelData.size)); height: parent.height; radius: 6; color: Theme.tint(0.16) }
                        }
                        Text {
                            visible: bit.width > 70
                            anchors { left: parent.left; right: parent.right; margins: 12; verticalCenter: parent.verticalCenter }
                            text: bit.modelData.what
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: bit.modelData.free ? Theme.textMuted : Theme.accent
                            font.family: Theme.face; font.pixelSize: Theme.sizeXs
                        }
                        HoverHandler { cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: win.chosen = bit.modelData.key }
                    }
                }
            }

            Column {
                id: rows
                width: parent.width
                Repeater {
                    model: win.it ? win.it.parts : []
                    Item {
                        id: row
                        required property var modelData
                        readonly property bool on: modelData.key === win.chosen
                        width: rows.width
                        height: on ? 46 + acts.height + 12 : 46
                        clip: true
                        Rectangle { anchors.fill: parent; radius: 10; color: row.on ? Theme.tint(0.06) : hov.hovered ? Theme.tint(0.03) : "transparent" }
                        HoverHandler { id: hov }
                        TapHandler { onTapped: win.chosen = row.modelData.key; onDoubleTapped: { win.chosen = row.modelData.key; win.open() } }
                        GlyphIcon { x: 14; y: 16; width: 14; height: 14; glyph: row.modelData.free ? "box" : row.modelData.locked ? "lock" : row.modelData.box ? "unlock" : "drive"; stroke: row.modelData.free ? Theme.textMuted : Theme.accent }
                        Column {
                            x: 42
                            y: Math.round((46 - height) / 2)
                            width: parent.width - x - much.width - 26
                            spacing: 2
                            Text { width: parent.width; text: row.modelData.what; textFormat: Text.PlainText; elide: Text.ElideRight; color: row.modelData.free ? Theme.textMuted : Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                            Text { visible: text !== ""; width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: [row.modelData.kind, row.modelData.at ? "open at " + row.modelData.at : row.modelData.locked ? "locked" : ""].filter(function (t) { return t }).join("  ·  "); color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                        }
                        Text { id: much; anchors { right: parent.right; rightMargin: 14 } y: 16; text: row.modelData.used >= 0 ? win.size(row.modelData.used) + " of " + win.size(row.modelData.size) : win.size(row.modelData.size); color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                        Flow {
                            id: acts
                            visible: row.on && !!win.it
                            x: 42; y: 46
                            width: parent.width - x - 12
                            spacing: 8
                            readonly property var p: row.modelData
                            readonly property bool may: win.idle && !p.ours
                            HudButton { visible: !acts.p.free && (acts.p.opens || acts.p.locked); enabled: win.idle; text: acts.p.locked ? "Unlock…" : acts.p.at ? "Show" : "Open"; variant: "solid"; onClicked: win.open() }
                            HudButton { visible: !acts.p.ours && (acts.p.at !== "" || (acts.p.box && !acts.p.locked)); enabled: acts.may; text: acts.p.box ? "Close and lock" : "Close"; onClicked: core.close(acts.p.key) }
                            HudButton { visible: acts.p.free && !win.it.fixed; enabled: win.idle; text: "Use this space…"; onClicked: form.start("make", acts.p) }
                            HudButton { visible: !win.safe && ["ext4", "vfat", "exfat", "ntfs"].indexOf(acts.p.fs) >= 0; enabled: acts.may; text: "Rename…"; onClicked: win.rename() }
                            HudButton { visible: !win.safe && ["ext4", "vfat", "exfat", "ntfs"].indexOf(acts.p.fs) >= 0; enabled: acts.may; text: "Check"; onClicked: core.check(acts.p.key) }
                            HudButton { visible: !acts.p.free && !acts.p.ours && !win.safe; enabled: acts.may; text: "Erase…"; onClicked: form.start("format", acts.p) }
                            HudButton { visible: !acts.p.free && !acts.p.ours && !win.safe && win.it.table; enabled: acts.may; text: "Remove…"; onClicked: win.remove() }
                            Text { visible: acts.p.ours; height: 30; verticalAlignment: Text.AlignVCenter; text: "The system runs from it, so it is left alone"; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                        }
                    }
                }
            }

            Column {
                visible: !!win.how && win.how.state !== ""
                width: parent.width
                spacing: 10
                Row {
                    spacing: 10
                    GlyphIcon { width: 14; height: 14; anchors.verticalCenter: parent.verticalCenter; glyph: win.how && win.how.state === "ok" ? "check" : "flag"; stroke: Theme.accent }
                    Text { text: win.how ? win.how.words : ""; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeMd; font.weight: win.how && win.how.state === "bad" ? Font.DemiBold : Theme.weight }
                }
                Flow {
                    width: parent.width
                    spacing: 26
                    Repeater {
                        model: win.how ? win.how.rows : []
                        Column {
                            id: fact
                            required property var modelData
                            spacing: 2
                            Text { text: fact.modelData[0]; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                            Text { text: fact.modelData[1]; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                        }
                    }
                }
            }
        }
    }

    chrome: Capsule {
        visible: !win.idle
        x: Math.round(page.x + (page.width - width) / 2)
        anchors { bottom: parent.bottom; bottomMargin: 22 }
        height: 48
        // A capsule lays its things in a row: this is the one thing.
        Item {
            width: 340
            height: 48
            Text { x: 12; y: core.progress < 0 ? 16 : 9; text: core.doing + (core.progress >= 0 ? "  ·  " + Math.floor(core.progress * 100) + " %" : "…"); color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
            Rectangle {
                visible: core.progress >= 0
                x: 12; y: 32
                width: parent.width - 24 - (halt.visible ? halt.width + 8 : 0)
                height: 3
                color: Theme.tint(0.15)
                Rectangle { width: parent.width * Math.max(0, core.progress); height: parent.height; color: Theme.accent }
            }
            ToolButton { id: halt; visible: core.canStop; anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter } glyph: "close"; tip: "Stop"; onClicked: core.stop() }
        }
    }

    front: Item {
        anchors.fill: parent
        // ── what to make of it ─────────────────────────────────
        FocusScope {
            id: form
            property string task: ""
            property var on: null
            property string fs: "exfat"
            property bool locks: false
            property string why: ""
            visible: false
            anchors.fill: parent
            function start(what, thing) {
                Host.photograph(win)
                task = what; on = thing; why = ""; locks = false; word.clear(); again.clear()
                fs = what === "erase" && !thing.removable ? "ext4" : what === "make" ? "ext4" : "exfat"
                name.text = what === "format" ? thing.label : ""
                visible = true
                name.focusInput()
            }
            function shut() { visible = false; word.clear(); again.clear(); list.forceActiveFocus() }
            function go() {
                var t = name.text.trim(), p = fs === "ext4" && locks ? word.text : ""
                why = core.badLabel(fs, t) || (fs === "ext4" && locks && !p ? "It needs a password" : p && p.length < 8 ? "A password of 8 letters or more" : p !== again.text && p ? "The two passwords are not the same" : "")
                if (why) return
                if (task === "erase") core.erase(on.key, fs, t, p)
                else if (task === "format") core.format(on.key, fs, t, p)
                else core.make(on.key, fs, t, p)
                shut()
            }
            Keys.onEscapePressed: shut()
            Rectangle { anchors.fill: parent; color: Theme.veil; MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: function (e) { e.accepted = true } onClicked: form.shut() } }
            Item {
                width: Math.min(parent.width - 32, 440)
                height: body.height + 44
                anchors.centerIn: parent
                Glass { radius: 20; clarity: 0.3 }
                MouseArea { anchors.fill: parent }
                Column {
                    id: body
                    x: 22; y: 22
                    width: parent.width - 44
                    spacing: 14
                    Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: !form.on ? "" : form.task === "make" ? "Use " + win.size(form.on.size) + " of free space" : "Erase “" + (form.on.name || form.on.what) + "”"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeLg }
                    Text {
                        visible: text !== ""
                        width: parent.width
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: {
                            if (!form.on || form.task === "make") return ""
                            var l = win.lost(form.task === "erase" ? form.on.parts : [form.on]).map(function (r) { return r.v })
                            return "This is lost, and does not go to the trash:\n" + l.join("\n")
                        }
                        color: Theme.textMuted
                        lineHeight: 1.3
                        font.family: Theme.face; font.pixelSize: Theme.sizeSm
                    }
                    HudSegmented { options: [{ v: "exfat", t: "exFAT" }, { v: "vfat", t: "FAT32" }, { v: "ntfs", t: "NTFS" }, { v: "ext4", t: "ext4" }]; current: form.fs; onPicked: function (v) { form.fs = v; form.why = "" } }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: ({ exfat: "For any computer: Symbiote OS, Windows and Mac.", vfat: "For cars, televisions, cameras and old computers. No file can be over 4 GB.", ntfs: "For Windows. A Mac can only read it.", ext4: "For Symbiote OS and other Linux systems. Windows and Mac do not open it." })[form.fs]
                        color: Theme.textMuted
                        font.family: Theme.face; font.pixelSize: Theme.sizeXs
                    }
                    HudField { id: name; width: parent.width; label: "Name"; placeholder: "None"; onEdited: form.why = "" }
                    Item {
                        visible: form.fs === "ext4"
                        width: parent.width; height: 28
                        Text { anchors.verticalCenter: parent.verticalCenter; text: "Lock it with a password"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                        HudToggle { anchors { right: parent.right; verticalCenter: parent.verticalCenter } on: form.locks; onToggled: form.locks = !form.locks }
                    }
                    HudField { id: word; visible: form.fs === "ext4" && form.locks; width: parent.width; password: true; label: "Password"; onEdited: form.why = "" }
                    HudField { id: again; visible: word.visible; width: parent.width; password: true; label: "Once more"; onEdited: form.why = "" }
                    Text { visible: word.visible && form.why === ""; width: parent.width; wrapMode: Text.Wrap; text: "Without it nobody can open the drive again, not even you."; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                    Text { visible: form.why !== ""; width: parent.width; wrapMode: Text.Wrap; text: form.why; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.DemiBold }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        HudButton { text: "Cancel"; variant: "ghost"; onClicked: form.shut() }
                        HudButton { text: form.task === "make" ? "Make it" : "Hold to erase"; variant: "solid"; hold: form.task !== "make"; onClicked: form.go() }
                    }
                }
            }
        }
        FilePicker { id: picker; anchors.fill: parent }
    }
    extra: picker.visible || form.visible
}
