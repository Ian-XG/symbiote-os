import QtQuick
import QtQuick.Window
import Symbiote
import Symbiote.Parts as Parts

/* Films and music. A film has the whole window, and what there is to press
 * steps back while it plays; music has its record and its list. */
AppWindow {
    id: win
    width: 940
    height: 600
    minimumWidth: 480
    minimumHeight: 320
    title: core.loaded ? (core.artist && !film ? core.artist + ", " : "") + core.title : "Player"
    extra: picker.visible
    thins: false
    foot: film && !awake ? 0 : 74
    covered: film
    bare: film && !awake && bar.opacity === 0
    readonly property bool film: core.video
    readonly property bool full: visibility === Window.FullScreen
    property bool awake: true
    property bool listed: Desk.recall("player/list", false)
    readonly property bool showsList: listed && core.list.length > 0 && width > 640
    property bool remains: false
    property int was: Window.Windowed

    Parts.Player { id: core; onSaid: function (t) { win.say(t) } }
    Parts.Mpris { player: core; onRaise: win.requestActivate(); onQuit: win.close() }
    Component.onCompleted: {
        if (Host.args.length) core.open(Host.args.map(function (a) { return a.indexOf("://") > 0 ? a : Desk.toPath(a) }))
        keys.forceActiveFocus()
    }
    onClosing: core.leave()
    readonly property bool watching: core.playing && film
    onWatchingChanged: Host.stayAwake(watching, "A film is playing")

    /** Somebody is there: what there is to press comes back for a while. */
    function wake() { awake = true; sleepy.restart() }
    Timer { id: sleepy; interval: 2600; running: true; onTriggered: if (core.playing && win.film && !win.modal && !bar.busy) win.awake = false; else restart() }
    onModalChanged: wake()
    onFilmChanged: wake()
    // What is said is read above what there is to press.
    Binding { target: core; property: "lift"; value: win.film && win.awake ? 88 / Math.max(200, win.height) : 0 }
    Connections { target: core; function onStateChanged() { if (!core.playing) win.wake() } }

    function fullScreen() {
        if (full) { if (was === Window.Maximized) showMaximized(); else showNormal() }
        else { was = visibility; showFullScreen() }
        wake()
    }
    /* The window takes the shape of the film, once: what somebody made of it
       afterwards is theirs. */
    property real took: 0
    function take() {
        if (!film || full || filling || Math.abs(core.shape - took) < 0.01) return
        took = core.shape
        var area = Math.sqrt(width * height * core.shape), w = Math.max(minimumWidth, Math.min(Screen.width * 0.86, area)), h = w / core.shape
        if (h > Screen.height * 0.8) { h = Screen.height * 0.8; w = Math.max(minimumWidth, h * core.shape) }
        width = Math.round(w); height = Math.round(Math.max(minimumHeight, h))
    }
    Timer { id: settled; interval: 60; onTriggered: win.take() }
    Connections { target: core; function onShapeChanged() { settled.restart() } function onTracksChanged() { settled.restart() } }

    function choose() { picker.pick({ title: "Open", only: core.endings(), folder: Desk.recall("player/folder", Desk.home), then: function (p) { Desk.remember("player/folder", Desk.parentOf(p)); core.open([p]) } }) }
    function louder(by) { core.volume = Math.max(0, Math.min(100, core.volume + by)); if (film) say("Volume " + core.volume + " %"); wake() }
    function faster(by) {
        var all = [0.5, 0.75, 1, 1.25, 1.5, 1.75, 2, 3], i = 0
        while (i < all.length - 1 && all[i] < core.speed - 0.01) i++
        core.speed = all[Math.max(0, Math.min(all.length - 1, i + by))]
        say(core.speed + " ×")
    }
    function still() {
        var p = core.picture()
        if (p) say("In Pictures", "Show", function () { Desk.app("files", ["--select", p]) })
    }
    function around() { core.again = core.again === "" ? "all" : core.again === "all" ? "one" : ""; say(core.again === "" ? "Stops at the end of the list" : core.again === "all" ? "The list again and again" : "This one again and again") }

    function soundMenu(item) {
        popup(item, 0, -12 - 27 * core.sounds.length, core.sounds.map(function (t) { return { label: t.label, action: "sound:" + t.id, on: t.now } }))
    }
    function subtitleMenu(item) {
        var l = core.subtitles.map(function (t) { return { label: t.label, action: "subtitle:" + t.id, on: t.now } })
        if (l.length) l.push({ label: "None", action: "subtitle:0", on: !core.subtitles.some(function (t) { return t.now }) }, { separator: true })
        l.push({ label: "From a file…", action: "subtitles" })
        popup(item, 0, -20 - 27 * l.length, l)
    }
    function moreMenu(item, x, y) {
        popup(item, x, y, [
            { label: "Open…", action: "open" }, { label: "Show in Files", action: "files", enabled: core.at >= 0 }, { separator: true }].concat(
            core.sounds.length > 1 ? core.sounds.map(function (t) { return { label: t.label, action: "sound:" + t.id, on: t.now } }).concat([{ separator: true }]) : []).concat([
            { label: "Slower", action: "slower" }, { label: "At its own speed", action: "own", on: core.speed === 1 }, { label: "Faster", action: "faster" }]).concat(
            film ? [{ separator: true }, { label: "Keep this picture", action: "still" }] : []))
    }
    onPicked: function (a) {
        if (a.indexOf("sound:") === 0) return core.track("sound", Number(a.slice(6)))
        if (a.indexOf("subtitle:") === 0) return core.track("subtitle", Number(a.slice(9)))
        switch (a) {
        case "open": return choose()
        case "files": return Desk.app("files", ["--select", core.list[core.at].path])
        case "slower": return faster(-1)
        case "faster": return faster(1)
        case "own": core.speed = 1; return
        case "still": return still()
        case "out": return core.leaveOut(about)
        case "subtitles": return picker.pick({ title: "Subtitles", only: ["srt", "ass", "ssa", "vtt", "sub", "sup", "smi"], folder: core.at >= 0 ? Desk.parentOf(core.list[core.at].path) : Desk.home, then: function (p) { core.addSubtitles(p) } })
        }
    }
    property int about: -1
    DropArea { anchors.fill: parent; onDropped: function (d) { core.add(Desk.toPaths(d.urls)); win.wake() } }

    Item {
        id: keys
        focus: true
        Keys.onPressed: function (e) {
            if (win.modal) return
            var c = e.modifiers & Qt.ControlModifier, far = e.modifiers & Qt.ShiftModifier
            e.accepted = true
            if (c) {
                if (e.key === Qt.Key_O) win.choose(); else if (e.key === Qt.Key_W) win.close(); else e.accepted = false
                return
            }
            switch (e.key) {
            case Qt.Key_Space: case Qt.Key_K: core.toggle(); break
            case Qt.Key_Left: core.by(far ? -30 : -5); break
            case Qt.Key_Right: core.by(far ? 30 : 5); break
            case Qt.Key_J: core.by(-10); break
            case Qt.Key_L: core.by(10); break
            case Qt.Key_Up: win.louder(5); return
            case Qt.Key_Down: win.louder(-5); return
            case Qt.Key_M: core.muted = !core.muted; break
            case Qt.Key_F: case Qt.Key_F11: win.fullScreen(); break
            case Qt.Key_Escape: if (win.full) win.fullScreen(); break
            case Qt.Key_N: case Qt.Key_PageDown: core.next(); break
            case Qt.Key_P: case Qt.Key_PageUp: core.back(); break
            case Qt.Key_Comma: core.pause(); core.step(-1); break
            case Qt.Key_Period: core.pause(); core.step(1); break
            case Qt.Key_BracketLeft: win.faster(-1); break
            case Qt.Key_BracketRight: win.faster(1); break
            case Qt.Key_S: win.still(); break
            case Qt.Key_Home: core.seek(0); break
            default:
                if (e.key >= Qt.Key_0 && e.key <= Qt.Key_9 && core.length) core.seek(core.length * (e.key - Qt.Key_0) / 10)
                else { e.accepted = false; return }
            }
            win.wake()
        }
    }

    // ── what is seen ───────────────────────────────────────────
    Rectangle { visible: win.film; anchors.fill: parent; radius: win.filling || win.full ? 0 : 16; color: "black" }
    Item {
        id: record
        visible: !win.film
        anchors { fill: parent; rightMargin: list.visible ? list.width + 12 : 0; topMargin: win.top; bottomMargin: 114 }
        readonly property real side: Math.max(60, Math.min(width - 80, height - 92, 420))
        readonly property real x0: (width - side) / 2
        readonly property real y0: Math.max(0, (height - side - 84) / 2)
        Item {
            x: record.x0; y: record.y0; width: record.side; height: record.side
            Rectangle { anchors.fill: parent; radius: 18; color: Theme.sunk; border { width: 1; color: Theme.line } }
            // Without a picture, the sound itself: bars that are as tall as chance has it.
            Row {
                anchors.centerIn: parent
                spacing: Math.round(record.side / 36)
                visible: core.loaded && !core.cover
                Repeater {
                    model: 12
                    Rectangle {
                        id: reed
                        required property int index
                        property real tall: 0.18
                        width: Math.round(record.side / 30); height: record.side * tall
                        anchors.verticalCenter: parent.verticalCenter
                        color: Theme.accent
                        Behavior on tall { NumberAnimation { duration: 260; easing.type: Easing.InOutSine } }
                        Timer { interval: 230 + reed.index * 17 % 90; repeat: true; running: core.playing && win.visible && !core.cover && !win.film; onTriggered: reed.tall = 0.08 + Math.random() * 0.4 * Math.sin((reed.index + 1.5) / 14 * Math.PI) }
                    }
                }
            }
            GlyphIcon { visible: !core.loaded; anchors.centerIn: parent; width: 66; height: 66; glyph: "play"; stroke: Theme.accent }
        }
        Column {
            anchors { left: parent.left; right: parent.right; leftMargin: 30; rightMargin: 30 }
            y: record.y0 + record.side + 20
            spacing: 5
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; textFormat: Text.PlainText
                text: core.broken || (core.loaded ? core.title : "Drop a film or some music here")
                color: Theme.accent
                font.family: Theme.face; font.pixelSize: 20; font.weight: Font.Medium
            }
            Text {
                visible: core.loaded
                width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; textFormat: Text.PlainText
                text: [core.artist, core.album].filter(function (t) { return t }).join("  ·  ")
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeMd
            }
            HudButton { visible: !core.loaded && !core.broken; anchors.horizontalCenter: parent.horizontalCenter; variant: "solid"; text: "Open…"; onClicked: win.choose() }
        }
    }
    // It is never away, only small: what plays needs to have somewhere to draw.
    Loader {
        id: screen
        x: win.film ? 0 : record.x + record.x0 + 10
        y: win.film ? 0 : record.y + record.y0 + 10
        width: win.film ? win.width : record.side - 20
        height: win.film ? win.height : record.side - 20
        opacity: win.film || core.cover ? 1 : 0.004
        sourceComponent: softwareRender ? soft : hard
        Component {
            id: hard
            Parts.Screen {
                id: lit
                player: core
                layer.enabled: screen.radius > 0
                layer.effect: ShaderEffect { property var source; property size size: Qt.size(lit.width, lit.height); property real radius: screen.radius; fragmentShader: "qrc:/shaders/round.frag.qsb" }
            }
        }
        Component { id: soft; Parts.SoftScreen { player: core; radius: screen.radius } }
        readonly property real radius: win.film ? win.filling ? 0 : 16 : 10
    }
    MouseArea {
        id: stage
        anchors.fill: parent
        enabled: win.film
        hoverEnabled: win.film
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: win.awake ? Qt.ArrowCursor : Qt.BlankCursor
        property point from
        property bool moved: false
        onPressed: function (m) { from = Qt.point(m.x, m.y); moved = false }
        onEntered: win.wake()
        onPositionChanged: function (m) {
            win.wake()
            if (pressed && !moved && Math.abs(m.x - from.x) + Math.abs(m.y - from.y) > 12 && !win.full) { moved = true; win.startSystemMove() }
        }
        onClicked: function (m) { if (m.button === Qt.RightButton) win.moreMenu(stage, m.x, m.y); else if (!moved) once.restart() }
        onDoubleClicked: { once.stop(); win.fullScreen() }
        onWheel: function (w) { win.louder(w.angleDelta.y > 0 ? 5 : -5) }
        Timer { id: once; interval: 220; onTriggered: { core.toggle(); win.wake() } }
    }

    // What floats: it is out of what the glass bends, which is the film.
    chrome: Item {
        anchors.fill: parent
        // ── the list ───────────────────────────────────────────────
        Item {
            id: list
            visible: win.showsList
            opacity: win.film && !win.awake ? 0 : 1
            Behavior on opacity { enabled: !win.awake; NumberAnimation { duration: Prefs.dur(Theme.durMed) } }   // gone slowly, and back at once
            anchors { right: parent.right; top: parent.top; bottom: bar.top; rightMargin: 12; topMargin: win.top + 2; bottomMargin: 12 }
            width: Math.min(300, win.width * 0.36)
            Glass { radius: 16; clarity: win.film ? 0.35 : 0.5; fixed: !Fx.rich }
            ListView {
                id: rows
                anchors { fill: parent; margins: 6 }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: core.list
                currentIndex: core.at
                highlightFollowsCurrentItem: false
                onCurrentIndexChanged: if (currentIndex >= 0) positionViewAtIndex(currentIndex, ListView.Contain)
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: rows.width; height: 36
                    HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: core.pick(row.index) }
                    TapHandler { acceptedButtons: Qt.RightButton; onTapped: function (e) { win.about = row.index; win.popup(row, e.position.x, e.position.y, [{ label: "Take it off the list", action: "out" }]) } }
                    Rectangle { anchors.fill: parent; radius: 10; color: row.modelData.now ? Theme.accent : over.hovered ? Theme.tint(0.07) : "transparent" }
                    Text {
                        anchors { left: parent.left; right: parent.right; leftMargin: 12; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        text: row.modelData.title
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: row.modelData.now ? Theme.paper : Theme.accent
                        font.family: Theme.face; font.pixelSize: Theme.sizeSm
                    }
                }
            }
            Scroller { flick: rows; anchors { right: parent.right; rightMargin: 2; top: rows.top; bottom: rows.bottom } }
        }

        // ── what there is to press ─────────────────────────────────
        Item {
            id: bar
            readonly property bool busy: over.hovered || line.pressed || loud.pressed
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 }
            height: 88
            visible: opacity > 0
            opacity: win.film && !win.awake ? 0 : 1
            Behavior on opacity { enabled: !win.awake; NumberAnimation { duration: Prefs.dur(Theme.durMed) } }   // gone slowly, and back at once
            Glass { radius: 20; clarity: win.film ? 0.35 : 0.5; fixed: !Fx.rich }
            HoverHandler { id: over; onPointChanged: win.wake() }
            MouseArea { anchors.fill: parent }

            component Hour: Text { color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            Hour { id: now; x: 18; anchors.verticalCenter: line.verticalCenter; width: 52; text: core.clock(line.pressed ? line.want : core.time) }
            Hour {
                id: end
                anchors { right: parent.right; rightMargin: 18; verticalCenter: line.verticalCenter }
                width: 52; horizontalAlignment: Text.AlignRight
                text: core.length ? (win.remains ? "−" + core.clock(core.length - core.time) : core.clock(core.length)) : ""
                TapHandler { onTapped: win.remains = !win.remains }
            }
            MouseArea {
                id: line
                anchors { left: now.right; right: end.left; leftMargin: 6; rightMargin: 6; top: parent.top; topMargin: 10 }
                height: 24
                enabled: core.length > 0
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                preventStealing: true
                property real want: 0
                readonly property real share: core.length ? Math.max(0, Math.min(1, (pressed ? want : core.time) / core.length)) : 0
                function to(x) { want = Math.max(0, Math.min(1, x / width)) * core.length }
                onPressed: function (m) { to(m.x); core.seek(want, false) }
                onPositionChanged: function (m) { if (pressed) { to(m.x); if (!soon.running) soon.start() } }
                onReleased: core.seek(want)
                onWheel: function (w) { core.by(w.angleDelta.y > 0 ? 5 : -5) }
                // While it is dragged the picture follows, as often as it can.
                Timer { id: soon; interval: 120; onTriggered: if (line.pressed) core.seek(line.want, false) }
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 2; color: Theme.tint(0.2) }
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width * line.share; height: line.containsMouse || line.pressed ? 4 : 2; color: Theme.accent }
                Repeater {
                    model: core.length ? core.chapters.length > 1 ? core.chapters : [] : []
                    Rectangle { required property var modelData; x: line.width * modelData.time / core.length; y: 7; width: 1; height: 10; color: Theme.accent; visible: modelData.time > 0 }
                }
                Rectangle { x: line.width * line.share - 3; anchors.verticalCenter: parent.verticalCenter; width: 6; height: line.containsMouse || line.pressed ? 16 : 10; color: Theme.accent; visible: core.length > 0 }
                Rectangle {
                    visible: line.containsMouse && core.length > 0
                    readonly property real at: Math.max(0, Math.min(1, line.mouseX / line.width)) * core.length
                    readonly property var chapter: core.chapters.filter(function (c) { return c.time <= at && c.title }).pop()
                    x: Math.max(0, Math.min(line.width - width, line.mouseX - width / 2)); y: -30
                    width: said.implicitWidth + 18; height: 24; radius: 12; color: Theme.accent
                    Text { id: said; anchors.centerIn: parent; text: core.clock(parent.at) + (parent.chapter ? "  " + parent.chapter.title : ""); color: Theme.paper; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                }
            }

            Row {
                anchors { left: parent.left; leftMargin: 12; verticalCenter: middle.verticalCenter }
                spacing: 4
                visible: bar.width > 430
                ToolButton { glyph: core.muted || core.volume === 0 ? "mute" : "volume"; tip: core.muted ? "Sound on  M" : "Sound off  M"; onClicked: core.muted = !core.muted }
                MouseArea {
                    id: loud
                    width: 84; height: 32
                    cursorShape: Qt.PointingHandCursor
                    function to(x) { core.volume = Math.round(Math.max(0, Math.min(1, x / width)) * 100) }
                    onPressed: function (m) { to(m.x) }
                    onPositionChanged: function (m) { to(m.x) }
                    onWheel: function (w) { core.volume = Math.max(0, Math.min(100, core.volume + (w.angleDelta.y > 0 ? 5 : -5))) }
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Repeater {
                            model: 17
                            Rectangle { required property int index; width: 2; height: 12; color: !core.muted && core.volume > index * 100 / 17 ? Theme.accent : Theme.tint(0.2) }
                        }
                    }
                }
            }
            Row {
                id: middle
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 9 }
                spacing: 8
                ToolButton { anchors.verticalCenter: parent.verticalCenter; glyph: "before"; tip: "Back  P"; enabled: core.loaded; onClicked: core.back() }
                Rectangle {
                    width: 42; height: 42; radius: 21
                    color: big.hovered ? Theme.accent : "transparent"
                    border { width: 1; color: Theme.accent }
                    GlyphIcon { anchors.centerIn: parent; width: 15; height: 15; glyph: core.playing ? "pause" : "play"; stroke: big.hovered ? Theme.paper : Theme.accent }
                    HoverHandler { id: big; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: core.loaded || core.list.length ? core.toggle() : win.choose() }
                }
                ToolButton { anchors.verticalCenter: parent.verticalCenter; glyph: "next"; tip: "Next  N"; enabled: core.at + 1 < core.list.length || core.again === "all"; onClicked: core.next() }
            }
            Row {
                anchors { right: parent.right; rightMargin: 12; verticalCenter: middle.verticalCenter }
                spacing: 2
                ToolButton { visible: !win.film && bar.width > 620; glyph: "mix"; tip: "In any order"; on: core.mixed; enabled: core.list.length > 1; onClicked: core.mixed = !core.mixed }
                ToolButton { visible: !win.film && bar.width > 620; glyph: core.again === "one" ? "again1" : "again"; tip: "Again"; on: core.again !== ""; onClicked: win.around() }
                ToolButton { id: words; visible: win.film; glyph: "captions"; tip: "Subtitles"; on: core.subtitles.some(function (t) { return t.now }); onClicked: win.subtitleMenu(words) }
                ToolButton { glyph: "list"; tip: "What comes next"; on: win.showsList; enabled: core.list.length > 0; onClicked: { win.listed = !win.listed; Desk.remember("player/list", win.listed) } }
                ToolButton { id: more; glyph: "more"; tip: "More"; onClicked: win.moreMenu(more, -120, -190 - (win.film ? 36 : 0) - (core.sounds.length > 1 ? core.sounds.length * 27 + 9 : 0)) }
                ToolButton { glyph: "full"; tip: win.full ? "As it was  F" : "The whole screen  F"; visible: win.film; onClicked: win.fullScreen() }
            }
        }

        Text {
            visible: win.film
            opacity: bar.opacity
            anchors { left: parent.left; leftMargin: 20; right: parent.right; rightMargin: win.controls + 30; top: parent.top; topMargin: 19 }
            text: core.title
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: "white"
            style: Text.Outline; styleColor: "#60000000"
            font.family: Theme.face; font.pixelSize: Theme.sizeMd; font.weight: Font.Medium
        }
    }
    front: FilePicker { id: picker; anchors.fill: parent }
}
