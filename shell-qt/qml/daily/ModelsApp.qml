import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Language models to have on this computer. Which ones, how large and whether
 * they work here; talking to them is for the terminal. */
AppWindow {
    id: win
    width: 920
    height: 660
    minimumWidth: 640
    minimumHeight: 420
    thins: false
    extra: picking.visible

    property string page: "chosen"
    property string open: ""
    readonly property var machine: core.machine
    readonly property int wide: Math.min(sheet.width - 16, 760)

    Parts.Models {
        id: core
        onSaid: function (what) { win.say(what) }
    }
    Component.onCompleted: {
        core.start()
        sheet.forceActiveFocus()
    }
    // What is here comes first, once there is something.
    property bool looked: false
    Connections {
        target: core
        function onChanged() {
            if (win.looked || core.state !== "ready") return
            win.looked = true
            Qt.callLater(function () { if (core.mine.length && win.page === "chosen") win.page = "mine" })
        }
    }

    function get(name, size) {
        var f = core.fits(size, machine.memory)
        var go = function () { var no = core.get(name, size); if (no) win.say(no) }
        if (f.v === "no" || size > 8e9)
            win.ask({ title: "Download " + Desk.size(size) + "?", text: (f.v === "no" ? f.t + ": it would be very slow, or not start. " : "") + "There are " + Desk.size(machine.room) + " free on the disk. It can be stopped, and goes on from where it was.",
                      buttons: [{ t: "Download", a: "y", solid: true }], then: function (a) { if (a) go() } })
        else go()
    }
    function remove(m) { win.ask({ title: "Delete “" + m.title + "”?", text: "It gives back " + Desk.size(m.size) + ". It can be downloaded again.", buttons: [{ t: "Delete", a: "y", solid: true }], then: function (a) { if (a) core.remove(m.name) } }) }
    function talk(name) { var no = core.talk(name); win.say(no || "Opening it in the terminal") }
    function has(name) { return core.mine.some(function (m) { return m.name === name }) }
    function many(n) { return n >= 1e6 ? (n / 1e6).toFixed(n < 1e7 ? 1 : 0) + " M" : n >= 1e3 ? Math.round(n / 1e3) + " k" : String(n) }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+F"]; onActivated: { win.page = "find"; Qt.callLater(box.focusInput) } }
    DropArea { anchors.fill: parent; keys: ["text/uri-list"]; onDropped: function (d) { d.accept(Qt.CopyAction); win.bring(Desk.toPaths(d.urls)[0]) } }
    function bring(p) { var no = core.take(p); win.page = "mine"; if (no) win.say(no) }

    component Words: Text {
        color: Theme.accent
        textFormat: Text.PlainText
        font.family: Theme.face; font.pixelSize: 13
    }
    component Head: Text { color: Theme.accent; textFormat: Text.PlainText; font.family: Theme.face; font.pixelSize: 15; font.weight: Font.Medium }

    /** How one comes along, and what can be done about it. */
    component Coming: Column {
        id: coming
        property var job: null
        readonly property bool going: !!job && ["waiting", "coming", "checking"].indexOf(job.state) >= 0
        visible: !!job
        spacing: 5
        Words {
            width: parent.width; elide: Text.ElideRight; color: Theme.textMuted; font.pixelSize: Theme.sizeXs
            text: {
                var j = coming.job
                if (!j) return ""
                if (j.state === "waiting") return core.state === "starting" ? "Starting Ollama" : "Waiting for the one before"
                if (j.state === "checking") return "Seeing that it came whole"
                if (j.state === "coming") return j.had ? Desk.size(j.had) + " of " + Desk.size(j.size) + (j.speed ? "  ·  " + Desk.size(j.speed) + "/s" : "") + (j.left > 5 ? "  ·  " + win.time(j.left) + " left" : "") : "Asking for it"
                return j.state === "stopped" ? "Stopped. " + Desk.size(j.had) + " are kept" : j.error
            }
        }
        Item { visible: coming.going; width: parent.width; height: 8
               Rectangle { anchors.fill: parent; radius: 4; color: "transparent"; border { width: 1; color: Theme.hairline } }
               ScanFill { level: 1; portion: coming.job && coming.job.size ? Math.min(1, coming.job.had / coming.job.size) : 0 } }
    }
    function time(s) { return s < 60 ? Math.round(s) + " s" : s < 3600 ? Math.round(s / 60) + " min" : Math.floor(s / 3600) + " h " + Math.round(s % 3600 / 60) + " min" }

    /** One size of one model: what it takes, whether it works here, and the button. */
    component Size: Item {
        id: size
        property var of: null
        readonly property var job: core.jobs[of.name] || null
        readonly property var fit: core.fits(of.size, win.machine.memory)
        readonly property bool here: win.has(of.name)
        width: parent ? parent.width : 0
        height: Math.max(44, words.height + 14)
        Column {
            id: words
            anchors { left: parent.left; right: keys.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
            spacing: 4
            Row {
                spacing: 10
                // Full, half or empty: it fits, just about, or not.
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 8; height: 8; radius: 4
                    color: size.fit.v === "yes" ? Theme.accent : "transparent"
                    border { width: 1; color: size.fit.v === "no" ? Theme.hairline : Theme.accent }
                    Rectangle { visible: size.fit.v === "tight"; width: 4; height: 8; color: Theme.accent; radius: 1 }
                }
                Words { width: 74; text: Desk.size(size.of.size) }
                Words { text: size.of.quant; color: Theme.textMuted }
            }
            Words { visible: !size.job; text: size.fit.t; color: Theme.textMuted; font.pixelSize: Theme.sizeXs; leftPadding: 18 }
            Coming { job: size.job; x: 18; width: parent.width - 18 }
        }
        Row {
            id: keys
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 6
            HudButton { visible: words.children.length > 0 && !!size.job && !["stopped", "failed"].some(function (s) { return size.job.state === s }); text: "Stop"; onClicked: core.stop(size.of.name) }
            HudButton { visible: !size.here && (!size.job || ["stopped", "failed"].indexOf(size.job.state) >= 0); text: size.job ? "Go on" : "Download"; onClicked: win.get(size.of.name, size.of.size) }
            HudButton { visible: size.here; text: "Talk to it"; variant: "solid"; onClicked: win.talk(size.of.name) }
        }
    }

    // ── which page ─────────────────────────────────────────────
    chrome: Item {
        anchors.fill: parent
        HudSegmented {
            anchors { left: parent.left; leftMargin: 14; top: parent.top; topMargin: 14 }
            options: [{ v: "mine", t: "Here" }, { v: "chosen", t: "Suggested" }, { v: "find", t: "Hugging Face" }]
            current: win.page
            onPicked: function (v) { win.page = v; if (v === "find") Qt.callLater(box.focusInput) }
        }
    }

    Flickable {
        id: sheet
        anchors { fill: parent; leftMargin: 26; rightMargin: 24 }
        topMargin: 76; bottomMargin: 40
        contentWidth: width
        contentHeight: all.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Keys.onUpPressed: contentY = Math.max(-topMargin, contentY - 60)
        Keys.onDownPressed: contentY = Math.max(-topMargin, Math.min(contentHeight + bottomMargin - height, contentY + 60))
        Connections { target: win; function onPageChanged() { sheet.contentY = -sheet.topMargin } }

        Column {
            id: all
            x: Math.max(0, (sheet.width - width) / 2)
            width: win.wide
            spacing: 24

            Column {
                width: parent.width
                spacing: 8
                Text { text: win.machine.memory ? Math.ceil(win.machine.memory / 1073741824) + " GB of memory" : "Models"; color: Theme.accent; font.family: Theme.face; font.pixelSize: 30; font.weight: Font.Thin }
                Words {
                    width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.35; color: Theme.textMuted
                    text: Desk.size(win.machine.room) + " free on the disk. Once a model is here it needs no network, and nothing you write to it leaves this computer. It can be wrong and sound sure: check what matters."
                }
                Words {
                    visible: !win.machine.kept
                    width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.35
                    text: "This session is in memory: what is downloaded goes when the computer is turned off. Install the system, or start it with persistence, to keep it."
                }
                Row {
                    visible: core.state === "starting" || core.state === "failed"
                    spacing: 12
                    Words { anchors.verticalCenter: parent.verticalCenter; text: core.state === "failed" ? core.error : "Starting Ollama…" }
                    HudButton { visible: core.state === "failed"; text: "Try again"; onClicked: core.start() }
                }
            }

            // ── here ───────────────────────────────────────────
            Column {
                visible: win.page === "mine"
                width: parent.width
                spacing: 4
                Words { visible: !core.mine.length && core.state === "ready"; text: "None yet"; color: Theme.textMuted; bottomPadding: 8 }
                Repeater {
                    model: win.page === "mine" ? core.mine : []
                    Item {
                        id: own
                        required property var modelData
                        width: parent.width; height: 58
                        Column {
                            anchors { left: parent.left; right: ownKeys.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                            spacing: 4
                            Words { width: parent.width; elide: Text.ElideMiddle; text: own.modelData.title }
                            Words { width: parent.width; elide: Text.ElideRight; color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                                    text: [Desk.size(own.modelData.size), own.modelData.params, own.modelData.quant].filter(function (t) { return t }).join("  ·  ")
                                        + (core.busy === own.modelData.name ? "  ·  Writing, to see how fast it is" : own.modelData.speed ? "  ·  writes " + Number(own.modelData.speed).toFixed(own.modelData.speed < 10 ? 1 : 0) + " tokens a second here" : "") }
                        }
                        Row {
                            id: ownKeys
                            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                            spacing: 6
                            HudButton { text: "Talk to it"; variant: "solid"; onClicked: win.talk(own.modelData.name) }
                            HudButton { text: "How fast"; busy: core.busy === own.modelData.name; enabled: core.busy === ""; onClicked: core.measure(own.modelData.name) }
                            HudButton { text: "Delete"; onClicked: win.remove(own.modelData) }
                        }
                    }
                }
                // What is on its way, wherever it was asked for.
                Repeater {
                    model: win.page === "mine" ? Object.keys(core.jobs) : []
                    Item {
                        id: way
                        required property string modelData
                        readonly property var job: core.jobs[modelData] || null
                        width: parent.width; height: 58
                        Column {
                            anchors { left: parent.left; right: wayKey.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                            spacing: 5
                            Words { width: parent.width; elide: Text.ElideMiddle; text: way.modelData }
                            Coming { width: parent.width; job: way.job }
                        }
                        HudButton { id: wayKey; readonly property bool still: !!way.job && ["stopped", "failed"].indexOf(way.job.state) >= 0
                                    anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: still ? "Go on" : "Stop"
                                    onClicked: if (still) { var no = core.get(way.modelData, way.job.size); if (no) win.say(no) } else core.stop(way.modelData) }
                    }
                }
                Row {
                    topPadding: 12
                    spacing: 8
                    HudButton { text: "Add a file…"; busy: core.busy !== "" && !win.has(core.busy); enabled: core.state === "ready" && core.busy === ""
                                onClicked: picking.pick({ title: "Choose a .gguf file", only: ["gguf"], folder: Desk.home, then: function (p) { win.bring(p) } }) }
                    HudButton { visible: win.machine.half > 1e6; text: "Throw away unfinished, " + Desk.size(win.machine.half); onClicked: core.sweep() }
                }
                Words { width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.35; topPadding: 14; color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                        text: "In the terminal:  ollama run NAME  talks to one, and  ollama list  says which there are. Other programs find them at 127.0.0.1:11434." }
            }

            // ── suggested ──────────────────────────────────────
            Column {
                visible: win.page === "chosen"
                width: parent.width
                spacing: 4
                Words { width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.35; color: Theme.textMuted; bottomPadding: 10
                        text: "The same model comes in several sizes, because its numbers can be written with fewer bits. Q8 is close to the original; Q4 is about half of that and the usual choice; below Q4 it makes more mistakes." }
                Repeater {
                    model: win.page === "chosen" ? core.chosen : []
                    Column {
                        id: one
                        required property var modelData
                        required property int index
                        width: parent.width
                        Head { visible: one.index === 0 || core.chosen[one.index - 1].group !== one.modelData.group; text: one.modelData.group; topPadding: one.index ? 22 : 4; bottomPadding: 8 }
                        Row {
                            width: parent.width; height: 26
                            spacing: 10
                            Words { id: name; anchors.verticalCenter: parent.verticalCenter; text: one.modelData.title; font.weight: Font.Medium }
                            Words { anchors.verticalCenter: parent.verticalCenter; width: parent.width - name.width - 10; elide: Text.ElideRight; color: Theme.textMuted; text: one.modelData.about + "  ·  " + one.modelData.params + "  ·  " + one.modelData.licence }
                        }
                        Repeater { model: one.modelData.sizes; Size { required property var modelData; of: modelData } }
                        Item { width: 1; height: 10 }
                    }
                }
                Words { width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.35; topPadding: 10; color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                        text: "From Ollama's library. Sizes as they were on 2 January 2027. Each has the licence of its makers, which says what it may be used for." }
            }

            // ── found ──────────────────────────────────────────
            Column {
                visible: win.page === "find"
                width: parent.width
                spacing: 4
                HudField { id: box; width: parent.width; placeholder: "Search models on Hugging Face"; onEdited: function (t) { wait.restart() } onEscaped: { clear(); core.find("") } }
                Timer { id: wait; interval: 450; onTriggered: core.find(box.text) }
                Words { topPadding: 10; width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.35; color: Theme.textMuted
                        text: core.asking ? "Looking…" : core.noFound || (core.found.length ? "" : "Anybody can put a model there. Look at who made it, and at what its page says."); visible: text !== "" }
                Repeater {
                    model: win.page === "find" ? core.found : []
                    Column {
                        id: hit
                        required property var modelData
                        readonly property bool spread: win.open === modelData.repo
                        readonly property var sizes: core.sizes[modelData.repo]
                        width: parent.width
                        Item {
                            width: parent.width; height: 48
                            Rectangle { anchors { fill: parent; leftMargin: -12; rightMargin: -12 } radius: 10; color: hitOver.hovered ? Theme.tint(0.06) : "transparent" }
                            HoverHandler { id: hitOver; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: { win.open = hit.spread ? "" : hit.modelData.repo; if (win.open) core.look(win.open) } }
                            GlyphIcon { id: fold; anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; glyph: hit.spread ? "down" : "right"; stroke: Theme.textMuted }
                            Column {
                                anchors { left: fold.right; leftMargin: 12; right: page.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                                spacing: 3
                                Words { width: parent.width; elide: Text.ElideMiddle; text: hit.modelData.title }
                                Words { width: parent.width; elide: Text.ElideRight; color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                                        text: ["by " + hit.modelData.by, win.many(hit.modelData.downloads) + " downloads", hit.modelData.licence, hit.modelData.closed ? "wants an account" : ""].filter(function (t) { return t }).join("  ·  ") }
                            }
                            HudButton { id: page; anchors { right: parent.right; verticalCenter: parent.verticalCenter } text: "Its page"; variant: "ghost"; onClicked: Host.page("https://huggingface.co/" + hit.modelData.repo) }
                        }
                        Column {
                            visible: hit.spread
                            x: 21; width: parent.width - 21
                            Words { visible: text !== ""; text: typeof hit.sizes === "string" ? hit.sizes : ""; color: Theme.textMuted; bottomPadding: 10 }
                            Repeater { model: hit.spread && typeof hit.sizes === "object" ? hit.sizes : []; Size { required property var modelData; of: modelData } }
                            Item { width: 1; height: 12 }
                        }
                    }
                }
            }
        }
    }
    Scroller { flick: sheet; anchors { right: parent.right; rightMargin: 4; top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 12 } }

    front: [ FilePicker { id: picking; anchors.fill: parent } ]
}
