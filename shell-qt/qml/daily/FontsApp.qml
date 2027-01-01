import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Fonts: the ones there are, how they look, and putting new ones in.
 * With files it shows those, which are in the system only when asked. */
AppWindow {
    id: win
    width: 920
    height: 620
    minimumWidth: 620
    thins: false
    readonly property var it: core.all[list.currentIndex] || null
    property string style: ""
    property string sample: Desk.recall("fonts/sample", "")
    readonly property string words: sample || "The quick brown fox jumps over the lazy dog 0123456789"
    property string view: "sample"
    /** A file of a font that the system has as well: nothing to put in. */
    property bool had: false

    Parts.Fonts { id: core; onChanged: Qt.callLater(win.settle) }
    property string was: ""
    onItChanged: {
        if (!it || it.family === was) return
        was = it.family
        style = plain(it.styles)
        had = core.visiting && core.has(it.family)
    }
    /** The one of them that is neither thin nor heavy. */
    function plain(s) { return s.length ? (["Regular", "Book", "Roman", "Normal"].filter(function (w) { return s.indexOf(w) >= 0 })[0] || s[0]) : "" }
    /** To the same one, if it is still there. */
    function settle() {
        var l = core.all, i = l.findIndex(function (f) { return f.family === win.was })
        list.currentIndex = i >= 0 ? i : l.length ? 0 : -1
    }
    Component.onCompleted: {
        list.forceActiveFocus()
        var f = Host.args.map(function (a) { return Desk.toPath(a) })
        if (!f.length || !visit(f)) core.read()
    }
    function visit(files) {
        var n = core.visit(files)
        if (!n) say(files.length === 1 ? "“" + Desk.nameOf(files[0]) + "” is not a font, or it is broken" : "There are no fonts there")
        else { was = ""; list.currentIndex = -1; settle() }
        return n > 0
    }
    function choose() { picker.pick({ title: "Open a font", only: ["ttf", "otf", "ttc", "woff", "woff2"], folder: Desk.recall("fonts/folder", Desk.home), then: function (p) { Desk.remember("fonts/folder", Desk.parentOf(p)); list.forceActiveFocus(); win.visit([p]) } }) }
    function install() {
        var files = []
        core.all.forEach(function (f) { f.files.forEach(function (x) { if (files.indexOf(x) < 0) files.push(x) }) })
        var no = core.install(files)
        if (no) return say(no)
        had = true
        say(core.all.length === 1 ? "Installed. Programs that are open see it when they are opened again" : core.all.length + " fonts installed", "", null)
    }
    function remove() {
        var f = it
        if (!f || !f.mine || core.visiting) return
        ask({ title: "Take out “" + f.family + "”?", text: f.files.length === 1 ? "Its file goes to the trash." : "Its " + f.files.length + " files go to the trash.",
              buttons: [{ t: "Take it out", a: "y", solid: true }], then: function (a) { if (a) { var no = core.remove(f.family); win.say(no || "It is in the trash") } } })
    }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Ctrl+O"]; onActivated: win.choose() }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+F"]; onActivated: if (!core.visiting) looker.focusInput() }
    DropArea { anchors.fill: parent; keys: ["text/uri-list"]; onDropped: function (d) { var p = Desk.toPaths(d.urls); d.accept(Qt.CopyAction); win.visit(p) } }

    // ── which ──────────────────────────────────────────────────
    Item {
        id: side
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 10 }
        width: Math.round(Math.min(280, win.width * 0.34))
        Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        HudField {
            id: looker
            visible: !core.visiting
            anchors { left: parent.left; right: opener.left; top: parent.top; margins: 10; rightMargin: 6 }
            placeholder: "Search " + core.count + " fonts"
            onEdited: function (t) { core.search = t }
            onAccepted: list.forceActiveFocus()
            onEscaped: { clear(); core.search = ""; list.forceActiveFocus() }
        }
        Text {
            visible: core.visiting
            anchors { left: parent.left; leftMargin: 18; verticalCenter: opener.verticalCenter }
            text: core.count === 1 ? "A font in a file" : core.count + " fonts in files"
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeSm
        }
        ToolButton { id: opener; anchors { right: parent.right; rightMargin: 8; top: parent.top; topMargin: 12 } glyph: core.visiting ? "list" : "files"; tip: core.visiting ? "All the fonts" : "Open  Ctrl O"; onClicked: if (core.visiting) { win.was = ""; core.read() } else win.choose() }
        HudSegmented {
            id: which
            visible: !core.visiting
            anchors { left: parent.left; right: parent.right; top: looker.bottom; margins: 10 }
            options: [{ v: "", t: "All" }, { v: "mine", t: "Yours" }, { v: "mono", t: "Fixed" }]
            current: core.only
            onPicked: function (v) { core.only = v }
        }
        ListView {
            id: list
            anchors { left: parent.left; right: parent.right; top: which.visible ? which.bottom : opener.bottom; bottom: parent.bottom; margins: 6; topMargin: 10 }
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: core.all
            currentIndex: -1
            highlightFollowsCurrentItem: false
            keyNavigationEnabled: true
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            delegate: Item {
                id: one
                required property var modelData
                required property int index
                readonly property bool on: ListView.isCurrentItem
                readonly property color pen: on ? Theme.paper : Theme.accent
                width: list.width
                height: 46
                Rectangle { anchors.fill: parent; radius: 10; color: one.on ? Theme.accent : over.hovered ? Theme.tint(0.06) : "transparent" }
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { list.currentIndex = one.index; list.forceActiveFocus() } }
                Item {
                    id: pair
                    x: 8; width: 40; height: parent.height
                    clip: true
                    Text { anchors.centerIn: parent; text: "Ag"; color: one.pen; font { family: one.modelData.face; styleName: win.plain(one.modelData.styles); pixelSize: 21 } }
                }
                Column {
                    anchors { left: pair.right; leftMargin: 10; right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    Text { width: parent.width; text: one.modelData.family; textFormat: Text.PlainText; elide: Text.ElideRight; color: one.pen; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                    Text { text: (one.modelData.styles.length || 1) + ((one.modelData.styles.length || 1) === 1 ? " style" : " styles") + (one.modelData.mine && !core.visiting ? "  ·  yours" : ""); color: one.pen; opacity: 0.6; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                }
            }
        }
        Scroller { flick: list; anchors { right: parent.right; rightMargin: 2; top: list.top; bottom: list.bottom } }
        Text {
            visible: !core.all.length
            anchors.centerIn: list
            width: list.width - 30
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: core.search ? "None has that name" : core.only === "mine" ? "None of your own yet. Open one, or drop it here" : ""
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeSm
        }
    }

    // ── how it looks ───────────────────────────────────────────
    Item {
        id: page
        visible: win.it !== null
        anchors { left: side.right; leftMargin: 22; right: parent.right; rightMargin: 22; top: parent.top; topMargin: 20; bottom: parent.bottom; bottomMargin: 16 }
        Text {
            id: head
            anchors { left: parent.left; right: parent.right; rightMargin: win.controls }
            text: win.it ? win.it.family : ""
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: Theme.accent
            font.family: Theme.face; font.pixelSize: Theme.sizeLg
        }
        Row {
            id: bar
            anchors { left: parent.left; top: head.bottom; topMargin: 16 }
            spacing: 10
            HudSegmented { options: [{ v: "sample", t: "Sample" }, { v: "letters", t: "Letters" }, { v: "about", t: "About" }]; current: win.view; onPicked: function (v) { win.view = v } }
            HudDropdown {
                visible: win.view !== "about" && !!win.it && win.it.styles.length > 1
                width: 170
                options: win.it ? win.it.styles.map(function (s) { return { v: s, t: s } }) : []
                current: win.style
                onPicked: function (v) { win.style = v }
            }
        }
        HudButton {
            anchors { right: parent.right; verticalCenter: bar.verticalCenter }
            visible: core.visiting || (!!win.it && win.it.mine)
            enabled: !core.visiting || !win.had
            text: !core.visiting ? "Take out…" : win.had ? "Installed" : core.count > 1 ? "Install all" : "Install"
            variant: core.visiting && !win.had ? "solid" : "outline"
            onClicked: core.visiting ? win.install() : win.remove()
        }
        HudField {
            id: own
            visible: win.view === "sample"
            anchors { left: parent.left; right: parent.right; top: bar.bottom; topMargin: 12 }
            text: win.sample
            placeholder: "Write something to see it in this font"
            onEdited: function (t) { win.sample = t; Desk.remember("fonts/sample", t) }
            onAccepted: list.forceActiveFocus()
            onEscaped: list.forceActiveFocus()
        }
        Flickable {
            id: steps
            visible: win.view === "sample"
            anchors { left: parent.left; right: parent.right; top: own.bottom; topMargin: 14; bottom: parent.bottom }
            clip: true
            contentHeight: ladder.height
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: ladder
                width: steps.width - 12
                spacing: 14
                Repeater {
                    model: [72, 48, 32, 24, 18, 14, 11]
                    Item {
                        id: rung
                        required property int modelData
                        width: ladder.width
                        height: line.height
                        Text { y: 3; width: 20; horizontalAlignment: Text.AlignRight; text: rung.modelData; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                        Text {
                            id: line
                            x: 34
                            width: parent.width - x
                            text: win.words
                            textFormat: Text.PlainText
                            wrapMode: rung.modelData <= 24 ? Text.Wrap : Text.NoWrap
                            elide: rung.modelData <= 24 ? Text.ElideNone : Text.ElideRight
                            maximumLineCount: rung.modelData <= 24 ? 6 : 1
                            color: Theme.accent
                            font { family: win.it ? win.it.face : Theme.face; styleName: win.style; pixelSize: rung.modelData }
                        }
                    }
                }
            }
        }
        Scroller { flick: steps; visible: steps.visible; anchors { right: parent.right; rightMargin: -8; top: steps.top; bottom: steps.bottom } }

        // Every letter that it has. One that is pressed is copied.
        GridView {
            id: grid
            visible: win.view === "letters"
            anchors { left: parent.left; right: parent.right; top: bar.bottom; topMargin: 16; bottom: parent.bottom }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 54)))
            cellHeight: 54
            model: visible && win.it ? core.letters(win.it.face, win.style) : []
            delegate: Item {
                id: cell
                required property string modelData
                width: grid.cellWidth; height: grid.cellHeight
                Rectangle { anchors { fill: parent; margins: 2 } radius: 9; color: on.hovered ? Theme.accent : "transparent"; border { width: 1; color: Theme.line } }
                Text { anchors.centerIn: parent; text: cell.modelData; textFormat: Text.PlainText; color: on.hovered ? Theme.paper : Theme.accent; font { family: win.it ? win.it.face : ""; styleName: win.style; pixelSize: 23 } }
                HoverHandler { id: on; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { Desk.putText(cell.modelData); win.say("“" + cell.modelData + "”  U+" + cell.modelData.codePointAt(0).toString(16).toUpperCase().padStart(4, "0") + "  copied") } }
            }
        }
        Scroller { flick: grid; visible: grid.visible; anchors { right: parent.right; rightMargin: -8; top: grid.top; bottom: grid.bottom } }

        Flickable {
            id: facts
            visible: win.view === "about"
            anchors { left: parent.left; right: parent.right; top: bar.bottom; topMargin: 20; bottom: parent.bottom }
            clip: true
            contentHeight: table.height
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: table
                width: facts.width - 12
                spacing: 12
                Repeater {
                    model: facts.visible && win.it ? core.about(win.it.file) : []
                    Row {
                        id: fact
                        required property var modelData
                        spacing: 14
                        Text { width: 84; text: fact.modelData[0]; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                        Text { width: table.width - 98; text: fact.modelData[1]; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                    }
                }
            }
        }
    }
    front: FilePicker { id: picker; anchors.fill: parent }
    extra: picker.visible
}
