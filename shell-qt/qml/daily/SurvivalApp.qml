import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* For when the power, the network or the help is not there: what to do, in
 * words that are on the computer; tools that ask nobody; books to bring while
 * there is a connection; and the computer itself made to last. */
AppWindow {
    id: win
    width: 980
    height: 660
    minimumWidth: 680
    minimumHeight: 440
    thins: false
    extra: dark.visible || picking.visible

    property string page: "mode"
    property string words: ""
    property var ticked: []
    readonly property bool lasting: Prefs.blackout
    readonly property var guide: guides.all.find(function (g) { return g.id === win.page }) || null

    Guides { id: guides }
    Parts.Survive { id: wits }
    Parts.Shelf {
        id: store
        onOpened: function (url) { Qt.openUrlExternally(url) }
        onFailed: function (why) { win.say(why) }
        onSaid: function (what) { win.say(what) }
    }
    Component.onCompleted: {
        ticked = JSON.parse(Desk.recall("survival/kit", "[]"))
        var a = Host.args[0]
        if (a) go(a)
        menuList.forceActiveFocus()
    }
    function go(id) { if (rows.some(function (r) { return r.id === id })) page = id }
    function tick(id) {
        var t = ticked.slice(), i = t.indexOf(id)
        if (i < 0) t.push(id); else t.splice(i, 1)
        ticked = t
        Desk.remember("survival/kit", JSON.stringify(t))
    }
    function hours(min) { var h = Math.floor(min / 60); return h > 47 ? Math.round(h / 24) + " days" : (h ? h + " h " : "") + (h > 9 ? "" : min % 60 + " min") }

    readonly property var rows: [{ id: "mode", glyph: "moon", title: "Blackout mode" }, { id: "library", glyph: "book", title: "Library" }, { id: "tools", glyph: "settings", title: "Tools" }, { id: "kit", glyph: "check", title: "Kit" }]
        .concat(guides.all.map(function (g) { return { id: g.id, glyph: g.glyph, title: g.title } }))
    /** What the words are in: [{ id, title, h, text }] */
    readonly property var hits: {
        var w = words.trim().toLowerCase()
        if (w.length < 2) return []
        var out = []
        guides.all.forEach(function (g) {
            g.parts.forEach(function (p) {
                var all = [p.h].concat(p.steps, p.note || "", p.warn || ""), line = all.find(function (t) { return t.toLowerCase().indexOf(w) >= 0 })
                if (line || g.title.toLowerCase().indexOf(w) >= 0) out.push({ id: g.id, title: g.title, h: p.h, text: line || p.steps[0] })
            })
        })
        return out
    }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+F"]; onActivated: looker.focusInput() }
    DropArea { anchors.fill: parent; keys: ["text/uri-list"]; onDropped: function (d) { var p = Desk.toPaths(d.urls); d.accept(Qt.CopyAction); win.page = "library"; win.say(store.take(p[0])) } }

    component Words: Text {
        color: Theme.accent
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        font.family: Theme.face; font.pixelSize: 13; lineHeight: 1.35
    }
    component Head: Text {
        color: Theme.accent
        textFormat: Text.PlainText
        font.family: Theme.face; font.pixelSize: 15; font.weight: Font.Medium
    }

    /** The pages where something was read, to open when there is a connection. */
    component Origins: Flow {
        id: origins
        property var ids: []
        visible: ids.length > 0
        spacing: 12
        Repeater {
            model: origins.ids
            Text {
                id: origin
                required property string modelData
                readonly property var page: guides.sources[modelData]
                text: page[0] + ": " + page[1]
                color: originOver.hovered ? Theme.accent : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.underline: originOver.hovered
                Accessible.role: Accessible.Link; Accessible.name: text
                HoverHandler { id: originOver; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: Host.page(origin.page[2]) }
            }
        }
    }

    // ── which ──────────────────────────────────────────────────
    Item {
        id: side
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 10 }
        width: 230
        Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        HudField {
            id: looker
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 10 }
            placeholder: "Search the guides"
            onEdited: function (t) { win.words = t }
            onEscaped: { clear(); win.words = ""; menuList.forceActiveFocus() }
        }
        ListView {
            id: menuList
            anchors { left: parent.left; right: parent.right; top: looker.bottom; bottom: parent.bottom; margins: 6; topMargin: 10 }
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: win.rows
            currentIndex: win.rows.findIndex(function (r) { return r.id === win.page })
            highlightFollowsCurrentItem: false
            keyNavigationEnabled: false
            onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
            Keys.onUpPressed: win.page = win.rows[Math.max(0, currentIndex - 1)].id
            Keys.onDownPressed: win.page = win.rows[Math.min(win.rows.length - 1, currentIndex + 1)].id
            delegate: Item {
                id: one
                required property var modelData
                required property int index
                readonly property bool on: win.page === modelData.id && !win.hits.length
                readonly property color pen: on ? Theme.paper : Theme.accent
                width: ListView.view.width
                height: index === 4 ? 56 : 32
                Text {
                    visible: one.index === 4
                    x: 10; y: 10
                    text: "Guides"
                    color: Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs
                }
                Rectangle { id: pill; anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 32; radius: 10; color: one.on ? Theme.accent : over.hovered ? Theme.tint(0.06) : "transparent" }
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { looker.clear(); win.words = ""; win.page = one.modelData.id; menuList.forceActiveFocus() } }
                GlyphIcon { x: 11; anchors.verticalCenter: pill.verticalCenter; width: 11; height: 11; glyph: one.modelData.glyph; stroke: one.pen }
                Text { x: 32; width: parent.width - 42; anchors.verticalCenter: pill.verticalCenter; elide: Text.ElideRight; text: one.modelData.title; color: one.pen; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                Rectangle { visible: one.modelData.id === "mode" && win.lasting; anchors { right: pill.right; rightMargin: 12; verticalCenter: pill.verticalCenter } width: 6; height: 6; radius: 3; color: one.pen }
            }
        }
        Scroller { flick: menuList; anchors { right: parent.right; rightMargin: 2; top: menuList.top; bottom: menuList.bottom } }
    }

    // ── what ───────────────────────────────────────────────────
    Flickable {
        id: sheet
        anchors { left: side.right; leftMargin: 34; right: parent.right; rightMargin: 24; top: parent.top; bottom: parent.bottom }
        topMargin: 56; bottomMargin: 40
        contentHeight: loader.height
        contentWidth: width
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Loader {
            id: loader
            width: Math.min(sheet.width - 16, 720)
            sourceComponent: win.hits.length || win.words.trim().length > 1 ? finds : win.guide ? reading : win.page === "library" ? books : win.page === "tools" ? tools : win.page === "kit" ? kit : mode
            onSourceComponentChanged: sheet.contentY = -sheet.topMargin
        }
        Connections { target: win; function onPageChanged() { sheet.contentY = -sheet.topMargin } }
    }
    Scroller { flick: sheet; anchors { right: parent.right; rightMargin: 4; top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 12 } }

    Component {
        id: finds
        Column {
            spacing: 4
            Head { text: win.hits.length ? win.hits.length + (win.hits.length === 1 ? " place" : " places") : "Nothing about that in the guides"; bottomPadding: 10 }
            Repeater {
                model: win.hits
                Item {
                    id: hit
                    required property var modelData
                    width: parent.width; height: inside.height + 18
                    Rectangle { anchors.fill: parent; anchors.leftMargin: -12; radius: 10; color: hitOver.hovered ? Theme.tint(0.06) : "transparent" }
                    HoverHandler { id: hitOver; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { looker.clear(); win.words = ""; win.page = hit.modelData.id } }
                    Column {
                        id: inside
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 12
                        spacing: 3
                        Words { width: parent.width; text: hit.modelData.title + "  ·  " + hit.modelData.h; font.weight: Font.Medium }
                        Words { width: parent.width; text: hit.modelData.text; color: Theme.textMuted; maximumLineCount: 2; elide: Text.ElideRight }
                    }
                }
            }
        }
    }

    Component {
        id: reading
        Column {
            spacing: 26
            Column {
                width: parent.width
                spacing: 8
                Text { text: win.guide.title; color: Theme.accent; font.family: Theme.face; font.pixelSize: 30; font.weight: Font.Thin }
                Words { width: parent.width; text: win.guide.lead; color: Theme.textMuted }
            }
            Repeater {
                model: win.guide.parts
                Column {
                    id: part
                    required property var modelData
                    width: parent.width
                    spacing: 9
                    Head { text: part.modelData.h }
                    Repeater {
                        model: part.modelData.steps
                        Row {
                            id: step
                            required property string modelData
                            required property int index
                            width: parent.width
                            spacing: 12
                            Text { width: 16; horizontalAlignment: Text.AlignRight; text: step.index + 1; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: 13; lineHeight: 1.35 }
                            Words { width: parent.width - 28; text: step.modelData }
                        }
                    }
                    Words { visible: text !== ""; x: 28; width: parent.width - 28; text: part.modelData.note || ""; color: Theme.textMuted }
                    Rectangle {
                        visible: !!part.modelData.warn
                        x: 28; width: parent.width - 28
                        height: visible ? care.height + 20 : 0
                        radius: 10
                        color: Theme.accent
                        Words { id: care; x: 14; y: 10; width: parent.width - 28; text: part.modelData.warn || ""; color: Theme.paper }
                    }
                    Origins { x: 28; width: parent.width - 28; ids: part.modelData.src }
                }
            }
            Words { width: parent.width; text: "Every line was read on the pages named under it, on " + guides.read + ". It does not take the place of a doctor or of the authorities where you are."; color: Theme.textMuted; font.pixelSize: Theme.sizeXs }
        }
    }

    Component {
        id: mode
        Column {
            spacing: 24
            readonly property var b: wits.battery
            Column {
                width: parent.width
                spacing: 6
                Text {
                    text: !b.there ? "No battery" : b.mains ? b.percent + " %" : b.left ? win.hours(b.left) : b.percent + " %"
                    color: Theme.accent; font.family: Theme.face; font.pixelSize: 54; font.weight: Font.Thin
                }
                Words {
                    width: parent.width
                    color: Theme.textMuted
                    text: !b.there ? "This computer turns off when the power does. A UPS or a power station keeps it on: Tools works out for how long."
                        : b.mains ? "On mains power." + (b.full ? " Full it holds " + b.full.toFixed(0) + " Wh." : "") + (b.health && b.health < 80 ? " It holds " + b.health + " % of what it did when new." : "")
                        : "left at this rate: " + b.watts.toFixed(1) + " W, with " + b.wh.toFixed(0) + " Wh in the battery, " + b.percent + " %"
                }
            }
            Rectangle {
                width: parent.width; height: 84; radius: 16
                color: Theme.sunk
                border { width: win.lasting ? 2 : 1; color: win.lasting ? Theme.accent : Theme.line }
                Column {
                    anchors { left: parent.left; leftMargin: 20; right: go.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    spacing: 4
                    Head { text: win.lasting ? "Blackout mode is on" : "Blackout mode"; color: Theme.accent }
                    Words { width: parent.width; text: win.lasting ? "Everything goes back to how it was when you turn it off" : "Dark, dim, slow and quiet, until you turn it off"; color: Theme.textMuted }
                }
                HudButton { id: go; anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } text: win.lasting ? "Turn off" : "Turn on"; variant: win.lasting ? "outline" : "solid"; onClicked: Host.shell(win.lasting ? "blackout:off" : "blackout:on") }
            }
            Column {
                width: parent.width
                spacing: 9
                Head { text: "What it does" }
                Repeater {
                    model: ["The screen at 15 %, and black where it can be", "The processor in saver mode", "Bluetooth off. Wi-Fi stays, for news: turn it off in the taskbar when there is none", "Nothing moves on the desktop", "The screen goes off after 2 minutes, and the computer sleeps after 10"]
                    Row { id: does; required property string modelData; spacing: 12; width: parent.width
                        GlyphIcon { y: 4; width: 11; height: 11; glyph: "check" }
                        Words { width: parent.width - 24; text: does.modelData } }
                }
            }
            Row {
                spacing: 8
                HudButton { text: "What to do now"; onClicked: win.page = "blackout" }
                HudButton { text: "Light the room"; onClicked: dark.begin("light") }
                HudButton { text: "Send SOS"; onClicked: dark.begin("sos") }
            }
        }
    }

    Component {
        id: kit
        Column {
            spacing: 24
            Column {
                width: parent.width
                spacing: 8
                Text { text: win.ticked.length + " of " + guides.kit.reduce(function (n, g) { return n + g.l.length }, 0); color: Theme.accent; font.family: Theme.face; font.pixelSize: 30; font.weight: Font.Thin }
                Words { width: parent.width; text: "What civil protection recommends keeping at home. Go through it every year, and replace what has expired."; color: Theme.textMuted }
                Origins { width: parent.width; ids: guides.kitFrom }
            }
            Repeater {
                model: guides.kit
                Column {
                    id: group
                    required property var modelData
                    width: parent.width
                    spacing: 2
                    Head { text: group.modelData.t; bottomPadding: 6 }
                    Repeater {
                        model: group.modelData.l
                        Item {
                            id: thing
                            required property var modelData
                            readonly property bool on: win.ticked.indexOf(modelData[0]) >= 0
                            width: parent.width; height: 30
                            activeFocusOnTab: true
                            Keys.onSpacePressed: win.tick(modelData[0])
                            HoverHandler { cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: win.tick(thing.modelData[0]) }
                            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; radius: 4; color: thing.on ? Theme.accent : "transparent"; border { width: 1; color: thing.on || thing.activeFocus ? Theme.accent : Theme.hairline }
                                GlyphIcon { visible: thing.on; anchors.centerIn: parent; width: 11; height: 11; glyph: "check"; stroke: Theme.paper } }
                            Words { x: 28; width: parent.width - 28; anchors.verticalCenter: parent.verticalCenter; text: thing.modelData[1]; opacity: thing.on ? 0.5 : 1 }
                        }
                    }
                }
            }
        }
    }

    Component { id: tools; SurvivalTools { core: wits; onDark: function (how, signs) { dark.begin(how, signs) } onSaid: function (t) { win.say(t) } } }
    Component { id: books; SurvivalShelf { shelf: store; app: win; picker: picking } }

    // ── the screen as a lamp ───────────────────────────────────
    front: [
    FilePicker { id: picking; anchors.fill: parent },
    Item {
        id: dark
        anchors.fill: parent
        visible: false
        property string how: ""
        property var beats: []
        property int at: 0
        property bool lit: false
        property int was: 0
        function begin(h, signs) {
            how = h
            beats = h === "light" ? [] : wits.beats(signs || "... --- ...")
            at = 0
            lit = true
            was = win.visibility
            win.showFullScreen()
            visible = true
            lamp.forceActiveFocus()
            Host.stayAwake(true, "The screen is a lamp")
            if (beats.length) { blink.interval = unit * beats[0]; blink.restart() }
        }
        function end() {
            if (!visible) return
            blink.stop()
            visible = false
            Host.stayAwake(false, "")
            if (was === Window.Maximized) win.showMaximized(); else win.showNormal()
        }
        readonly property int unit: 220
        Timer {
            id: blink
            onTriggered: {
                dark.at = (dark.at + 1) % dark.beats.length
                dark.lit = dark.at % 2 === 0
                interval = Math.max(50, dark.unit * dark.beats[dark.at])
                restart()
            }
        }
        Rectangle { anchors.fill: parent; color: dark.lit ? "#ffffff" : "#000000" }
        Item { id: lamp; anchors.fill: parent; Keys.onPressed: function (e) { e.accepted = true; dark.end() } }
        MouseArea { anchors.fill: parent; cursorShape: Qt.BlankCursor; onClicked: dark.end() }
        Text { anchors { bottom: parent.bottom; bottomMargin: 20; horizontalCenter: parent.horizontalCenter } text: "Any key to stop"; color: "#888888"; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
    }
    ]
}
