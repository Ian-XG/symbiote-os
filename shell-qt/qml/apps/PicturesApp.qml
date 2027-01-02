import QtQuick
import QtQuick.Window
import Symbiote
import Symbiote.Parts as Parts

/* One picture, as large as there is room, and the others in its folder. */
AppWindow {
    id: win
    width: 900
    height: 620
    title: path ? Desk.nameOf(path) : "Pictures"
    extra: picker.visible
    bare: full
    thins: false

    property string path: ""
    property var info: ({})
    property real zoom: 1            // of what fits
    property int turned: 0
    readonly property bool full: visibility === Window.FullScreen
    readonly property bool sideways: turned % 180 !== 0
    readonly property real fit: {
        if (!info.width) return 1
        var w = sideways ? info.height : info.width, h = sideways ? info.width : info.height
        // Small ones are not blown up.
        return Math.min(1, (stage.width - (win.full ? 0 : 40)) / w, (stage.height - (win.full ? 0 : 130)) / h)
    }
    readonly property real scale_: fit * zoom

    Parts.Pictures { id: pics }
    Parts.Folder {
        id: folder
        only: pics.endings()
        onFilled: win.row = win.path ? rowOf(win.path) : -1
    }
    property int row: -1

    Component.onCompleted: {
        if (Host.args.length) show(Desk.toPath(Host.args[0]))
        stage.forceActiveFocus()
    }
    function show(p) {
        path = p
        info = pics.look(p)
        turned = 0
        reset()
        var f = Desk.parentOf(p)
        if (folder.path !== f) folder.path = f; else row = folder.rowOf(p)
    }
    function reset() { zoom = 1; pan.x = 0; pan.y = 0 }
    function step(by) {
        for (var i = row + by; i >= 0 && i < folder.count; i += by)
            if (!folder.at(i).dir) return show(folder.at(i).path)
        say(by > 0 ? "That was the last one" : "That was the first one")
    }
    function zoomTo(z, x, y) {
        z = Math.max(0.2, Math.min(40 / Math.max(0.001, fit), z))
        var k = z / zoom
        // What is under the pointer stays under it.
        var dx = x - stage.width / 2, dy = y - stage.height / 2
        pan.x = dx - (dx - pan.x) * k
        pan.y = dy - (dy - pan.y) * k
        zoom = z
        hold()
    }
    function hold() {
        var w = (sideways ? info.height : info.width) * scale_, h = (sideways ? info.width : info.height) * scale_
        var mx = Math.max(0, (w - stage.width) / 2), my = Math.max(0, (h - stage.height) / 2)
        pan.x = Math.max(-mx, Math.min(mx, pan.x)); pan.y = Math.max(-my, Math.min(my, pan.y))
    }
    function open() {
        picker.pick({ title: "Open a picture", only: pics.endings(),
                      folder: path ? Desk.parentOf(path) : (Desk.places.filter(function (p) { return p.t === "Pictures" })[0] || { path: Desk.home }).path,
                      then: function (p) { win.show(p); stage.forceActiveFocus() } })
    }
    function trash() {
        if (!path) return
        var was = path, next = ""
        for (var i = row + 1; i < folder.count && !next; i++) if (!folder.at(i).dir) next = folder.at(i).path
        for (i = row - 1; i >= 0 && !next; i--) if (!folder.at(i).dir) next = folder.at(i).path
        Work.trash([was])
        if (next) show(next); else { path = ""; info = {} }
    }
    Connections {
        target: Work
        function onFinished(summary, errors, made) {
            if (errors.length) win.say(errors[0])
            else win.say(summary, Work.undoText ? "Undo" : "", function () { Work.undo() })
            if (made.length) win.show(made[0])
        }
    }
    Connections { target: Desk; function onTrouble(why) { win.say(why) } }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Right", "Space", "PgDown"]; onActivated: win.step(1) }
    Key { sequences: ["Left", "Backspace", "PgUp"]; onActivated: win.step(-1) }
    Key { sequences: ["+", "Ctrl++", "Ctrl+=", "="]; onActivated: win.zoomTo(win.zoom * 1.25, stage.width / 2, stage.height / 2) }
    Key { sequences: ["-", "Ctrl+-"]; onActivated: win.zoomTo(win.zoom / 1.25, stage.width / 2, stage.height / 2) }
    Key { sequences: ["0", "Ctrl+0"]; onActivated: win.reset() }
    Key { sequences: ["1"]; onActivated: win.zoomTo(1 / win.fit, stage.width / 2, stage.height / 2) }
    Key { sequences: ["R"]; onActivated: { win.turned = (win.turned + 90) % 360; win.reset() } }
    Key { sequences: ["Shift+R"]; onActivated: { win.turned = (win.turned + 270) % 360; win.reset() } }
    Key { sequences: ["F", "F11"]; onActivated: win.visibility = win.full ? Window.Windowed : Window.FullScreen }
    Key { sequences: ["Escape"]; onActivated: if (win.full) win.visibility = Window.Windowed; else win.reset() }
    Key { sequences: ["Delete"]; onActivated: win.trash() }
    Key { sequences: ["Ctrl+O"]; onActivated: win.open() }
    Key { sequences: ["Ctrl+P"]; onActivated: win.putOnPaper() }
    Key { sequences: ["Ctrl+C"]; onActivated: if (win.path) { Desk.putFiles([win.path], false); win.say("Picture copied") } }

    Item {
        id: stage
        anchors { fill: parent; margins: win.full ? 0 : 1 }
        clip: true
        onWidthChanged: win.hold()
        onHeightChanged: win.hold()

        Item {
            id: pan
            width: parent.width; height: parent.height
            AnimatedImage {
                id: moving
                visible: win.info.ok === true && win.info.moves === true
                source: visible ? Desk.toUrl(win.path) : ""
                anchors.centerIn: parent
                width: win.info.width || 0; height: win.info.height || 0
                scale: win.scale_; rotation: win.turned
                playing: visible && Prefs.motionOn
            }
            Image {
                id: still
                visible: win.info.ok === true && !win.info.moves
                source: visible ? Desk.toUrl(win.path) : ""
                sourceSize: Qt.size(win.info.loadWidth || 0, win.info.loadHeight || 0)
                autoTransform: true
                asynchronous: true
                cache: false
                anchors.centerIn: parent
                width: win.info.width || 0; height: win.info.height || 0
                scale: win.scale_; rotation: win.turned
                smooth: win.scale_ < 3       // close up, the pixels themselves
                mipmap: win.scale_ < 0.6
                opacity: status === Image.Ready ? 1 : 0
                Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
            }
        }
        Column {
            anchors.centerIn: parent
            spacing: 16
            visible: !win.path || win.info.ok === false || still.status === Image.Error
            GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 66; height: 66; glyph: "picture"; opacity: 0.35 }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: !win.path ? "No picture open" : win.info.error || "This picture is damaged"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeMd
            }
            HudButton { visible: !win.path; anchors.horizontalCenter: parent.horizontalCenter; text: "Open…"; onClicked: win.open() }
        }
        MouseArea {
            anchors.fill: parent
            visible: win.info.ok === true
            acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.BackButton | Qt.ForwardButton
            hoverEnabled: true
            cursorShape: pressed && win.zoom > 1 ? Qt.ClosedHandCursor : Qt.ArrowCursor
            property point from
            onPressed: function (m) {
                from = Qt.point(m.x - pan.x, m.y - pan.y)
                if (m.button === Qt.BackButton) win.step(-1)
                if (m.button === Qt.ForwardButton) win.step(1)
                if (m.button === Qt.RightButton)
                    win.popup(this, m.x, m.y, [{ label: "Copy", action: "copy" }, { label: "Print…", action: "print" }, { label: "Show in Files", action: "files" },
                        { label: "Send with Drop…", action: "drop" }, { separator: true }, { label: "Move to trash", action: "trash", danger: true }])
            }
            onPositionChanged: function (m) {
                bar.wake()
                if (!(m.buttons & Qt.LeftButton)) return
                pan.x = m.x - from.x; pan.y = m.y - from.y
                win.hold()
            }
            onDoubleClicked: function (m) { if (win.zoom !== 1) win.reset(); else win.zoomTo(Math.max(2, 1 / win.fit), m.x, m.y) }
            onWheel: function (e) { win.zoomTo(win.zoom * Math.pow(1.0015, e.angleDelta.y || e.pixelDelta.y * 2), e.x, e.y) }
        }
    }
    function putOnPaper() {
        if (path) toPaper({ title: path.split("/").pop(), pages: false, send: function (how) { return Printing.sendPicture(win.path, how) } })
    }
    onPicked: function (a) {
        if (a === "print") putOnPaper()
        else if (a === "copy") { Desk.putFiles([path], false); say("Picture copied") }
        else if (a === "files") Desk.app("files", ["--select", path])
        else if (a === "drop") Desk.sendWithDrop([path])
        else if (a === "trash") trash()
    }

    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: function (d) { var p = Desk.toPaths(d.urls); d.accept(Qt.CopyAction); if (p.length) win.show(p[0]) }
    }
    front: [
        Item {
            id: bar
            property bool awake: true
            function wake() { awake = true; doze.restart() }
            Timer { id: doze; interval: 2200; onTriggered: bar.awake = !win.full }
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 12 }
            width: tools.width + 16
            height: 40
            opacity: !win.full || awake ? 1 : 0
            visible: opacity > 0
            Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durMed) } }
            Glass { radius: 20; clarity: 0.5; fixed: true }
            Row {
                id: tools
                anchors.centerIn: parent
                spacing: 2
                ToolButton { glyph: "files"; onClicked: win.open() }
                ToolButton { glyph: "left"; enabled: win.row > 0; onClicked: win.step(-1) }
                ToolButton { glyph: "right"; enabled: win.row >= 0 && win.row < folder.count - 1; onClicked: win.step(1) }
                ToolButton { glyph: "minus"; enabled: !!win.info.ok; onClicked: win.zoomTo(win.zoom / 1.25, stage.width / 2, stage.height / 2) }
                Text {
                    width: 210; height: 30
                    horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                    text: win.info.ok ? Math.round(win.scale_ * 100) + " %   " + win.info.width + " × " + win.info.height + "   " + win.info.format : "–"
                    color: Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs
                }
                ToolButton { glyph: "plus"; enabled: !!win.info.ok; onClicked: win.zoomTo(win.zoom * 1.25, stage.width / 2, stage.height / 2) }
                ToolButton { glyph: "turn"; enabled: !!win.info.ok; onClicked: { win.turned = (win.turned + 90) % 360; win.reset() } }
                ToolButton { glyph: "display"; onClicked: win.visibility = win.full ? Window.Windowed : Window.FullScreen }
                ToolButton { glyph: "trash"; enabled: !!win.path; onClicked: win.trash() }
            }
        },
        FilePicker { id: picker; anchors.fill: parent }
    ]
}
