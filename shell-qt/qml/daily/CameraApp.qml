import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Camera: what it sees, pictures and films of it.
 *
 * It is on while it is looked at and at no other time: put away, the light of
 * the camera goes out. What is seen is as in a mirror, and what is kept is as
 * the others see it. */
AppWindow {
    id: win
    width: 860
    height: 620
    minimumWidth: 480
    minimumHeight: 380
    thins: false
    foot: core.cameras.length ? 84 : 0
    property string mode: Desk.recall("camera/mode", "photo")
    property bool mirror: Desk.recall("camera/mirror", "1") === "1"
    property bool sound: Desk.recall("camera/sound", "1") === "1"
    property string wait: Desk.recall("camera/wait", "0")
    property int left: 0
    property string last: ""
    property bool lastIsFilm: false
    readonly property bool away: visibility === Window.Minimized || visibility === Window.Hidden
    property bool leaving: false

    Parts.Camera {
        id: core
        wanted: !win.away
        onTaken: function (p) { flash.restart(); win.last = p; win.lastIsFilm = false }
        onFilmed: function (p) { win.last = p; win.lastIsFilm = true; if (win.leaving) win.close(); else win.say("In Videos", "Play", function () { Desk.open(p) }) }
        onFailed: function (t) { win.say(t); if (win.leaving && !core.filming && !core.finishing) win.close() }
    }
    onClosing: function (e) {
        if (!core.filming && !core.finishing) return
        // What was filmed is not lost for closing it.
        e.accepted = false
        leaving = true
        core.stop()
    }
    function keep(key, v) { Desk.remember("camera/" + key, v) }
    function shoot() {
        if (left > 0) { left = 0; return }
        if (core.filming) return core.stop()
        if (!core.live || core.finishing) return
        if (wait !== "0") left = Number(wait); else go()
    }
    function go() { if (mode === "photo") core.photo(); else core.film(sound) }
    Timer { running: win.left > 0; interval: 1000; repeat: true; onTriggered: if (--win.left === 0) win.go() }
    onAwayChanged: left = 0

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Space", "Return", "Enter"]; autoRepeat: false; onActivated: win.shoot() }
    Key { sequences: ["Escape"]; enabled: win.left > 0; onActivated: win.left = 0 }
    Key { sequences: ["M"]; onActivated: { win.mirror = !win.mirror; win.keep("mirror", win.mirror ? "1" : "0") } }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }

    Item {
        id: room
        anchors { fill: parent; margins: 10; topMargin: 58; bottomMargin: core.cameras.length ? 90 : 10 }
        Rectangle { visible: !core.live; anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        Parts.CameraView {
            id: view
            visible: core.live
            camera: core
            mirrored: win.mirror
            anchors.centerIn: parent
            width: Math.round(Math.min(parent.width, parent.height * core.shape))
            height: Math.round(width / core.shape)
        }
        Rectangle {
            anchors.fill: view
            color: "white"
            opacity: 0
            SequentialAnimation on opacity { id: flash; running: false; NumberAnimation { to: 0.85; duration: 40 } NumberAnimation { to: 0; duration: 320 } }
        }
        Column {
            visible: !core.live
            anchors.centerIn: parent
            spacing: 14
            GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: "camera"; stroke: Theme.accent }
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: core.why || "Waiting for the camera"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeMd }
            Text { visible: core.why !== ""; width: Math.min(implicitWidth, room.width - 40); wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter; anchors.horizontalCenter: parent.horizontalCenter; text: core.cameras.length ? "Close what is using it. It comes back by itself." : "Plug one in and it is here. Settings, Hardware says what is in this computer."; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
        }
        Text {
            visible: win.left > 0
            anchors.centerIn: parent
            text: win.left
            color: "white"
            style: Text.Outline; styleColor: "#60000000"
            font.family: Theme.face; font.pixelSize: 150; font.weight: Font.Light
        }
    }

    chrome: Item {
        anchors.fill: parent
        Capsule {
            id: how
            visible: core.cameras.length > 0
            x: 10; y: 10
            ToolButton { glyph: "flip"; on: win.mirror; tip: "As in a mirror  M"; onClicked: { win.mirror = !win.mirror; win.keep("mirror", win.mirror ? "1" : "0") } }
            ToolButton { glyph: "clock"; on: win.wait !== "0"; tip: win.wait === "0" ? "At once" : "After " + win.wait + " seconds"; enabled: !core.filming; onClicked: { win.wait = win.wait === "0" ? "3" : win.wait === "3" ? "10" : "0"; win.keep("wait", win.wait) } }
            Text { visible: win.wait !== "0"; height: parent.height; verticalAlignment: Text.AlignVCenter; text: win.wait + " s "; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            ToolButton { visible: win.mode === "film"; glyph: win.sound ? "volume" : "mute"; on: win.sound; enabled: !core.filming; tip: win.sound ? "With sound" : "Without sound"; onClicked: { win.sound = !win.sound; win.keep("sound", win.sound ? "1" : "0") } }
            ToolButton {
                id: more
                glyph: "more"
                tip: "Camera and size"
                enabled: !core.filming
                onClicked: win.popup(more, 0, more.height + 8,
                    (core.cameras.length > 1 ? core.cameras.map(function (c) { return { label: c.t, action: "cam " + c.v, on: c.v === core.device } }).concat([{ separator: true }]) : [])
                    .concat(core.sizes.slice(0, 7).map(function (s) { return { label: s.t, action: "size " + s.v, on: s.v === core.size } })))
            }
        }
        Capsule {
            visible: core.filming
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 10 }
            Item {
                width: 78; height: 30
                Rectangle { x: 12; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4; color: Theme.accent; SequentialAnimation on opacity { running: core.filming && Prefs.motionMoves; loops: Animation.Infinite; NumberAnimation { to: 0.2; duration: 600 } NumberAnimation { to: 1; duration: 600 } } }
                Text { x: 28; anchors.verticalCenter: parent.verticalCenter; text: Math.floor(core.seconds / 60) + ":" + String(core.seconds % 60).padStart(2, "0"); color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
            }
        }
        // ── what it is for ─────────────────────────────────────
        Item {
            visible: core.cameras.length > 0
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 12 }
            width: 364; height: 66
            Glass { radius: 33 }
            HudSegmented { anchors { left: parent.left; leftMargin: 14; verticalCenter: parent.verticalCenter } enabled: !core.filming && win.left === 0; options: [{ v: "photo", t: "Photo" }, { v: "film", t: "Video" }]; current: win.mode; onPicked: function (v) { win.mode = v; win.keep("mode", v) } }
            Item {
                id: shutter
                anchors.centerIn: parent
                width: 50; height: 50
                opacity: core.live && !core.finishing ? 1 : 0.35
                scale: press.pressed && Prefs.motionMoves ? 0.92 : 1
                Behavior on scale { NumberAnimation { duration: Prefs.dur(90) } }
                Rectangle { anchors.fill: parent; radius: 25; color: "transparent"; border { width: 2; color: Theme.accent } }
                Rectangle {
                    anchors.centerIn: parent
                    readonly property bool square: core.filming || win.left > 0
                    width: square ? 18 : 38; height: width
                    radius: square ? 4 : 19
                    color: win.mode === "film" && !square ? "transparent" : Theme.accent
                    border { width: win.mode === "film" && !square ? 11 : 0; color: Theme.accent }
                    Behavior on width { NumberAnimation { duration: Prefs.dur(140); easing.type: Theme.easeOut } }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { id: press; onTapped: win.shoot() }
            }
            // The last one, to see it.
            Item {
                anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                width: 46; height: 46
                visible: win.last !== "" || core.finishing
                Rectangle { anchors.fill: parent; radius: 10; color: Theme.sunk; border { width: 1; color: Theme.line } }
                Image { visible: !win.lastIsFilm && !core.finishing; anchors { fill: parent; margins: 3 } source: visible && win.last ? Desk.toUrl(win.last) : ""; sourceSize: Qt.size(160, 160); fillMode: Image.PreserveAspectCrop; asynchronous: true }
                GlyphIcon { visible: win.lastIsFilm || core.finishing; anchors.centerIn: parent; width: 18; height: 18; glyph: core.finishing ? "clock" : "play"; stroke: Theme.accent }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { enabled: !core.finishing; onTapped: Desk.open(win.last) }
            }
        }
    }
    onPicked: function (a) { if (a.indexOf("cam ") === 0) core.device = a.slice(4); else if (a.indexOf("size ") === 0) core.size = a.slice(5) }
}
