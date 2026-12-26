import QtQuick
import QtQuick.Window
import Symbiote
import Symbiote.Parts as Parts

/* The screen, standing still, to take a piece of and to point at things in.
 * Started without a file it is the screen; with one, that picture. */
Window {
    id: win
    flags: Qt.Window | Qt.FramelessWindowHint
    color: "black"
    title: "Capture"
    visible: false

    readonly property string file: Host.args.length ? Host.args[0] : ""
    /** Pixels of the picture to one unit of this window. */
    readonly property real ratio: shot.size.width > 0 ? shot.size.width / shot.width : 1
    property bool chosen: false
    /** What is taken, in this window's units, relative to the picture. */
    property rect area: Qt.rect(0, 0, 0, 0)
    property string tool: ""
    property int steps: 0
    property var typing: null

    Component.onCompleted: {
        Prefs.loaded = true
        var why = file ? shot.open(file) : shot.grab(Screen.name)
        if (why) { Host.complain(why); Qt.quit(); return }
        shot.dots = file ? Math.max(1, shot.size.width / 1400) : Math.max(1, shot.size.width / Screen.width)
        showFullScreen()
        if (file) Qt.callLater(whole)
    }
    function whole() {
        area = Qt.rect(0, 0, shot.width, shot.height)
        chosen = true
        if (!tool) tool = "arrow"
    }
    onWidthChanged: if (file && chosen) Qt.callLater(whole)
    onHeightChanged: if (file && chosen) Qt.callLater(whole)

    function box() { return chosen ? Qt.rect(area.x * ratio, area.y * ratio, area.width * ratio, area.height * ratio) : Qt.rect(0, 0, 0, 0) }
    function save() {
        finishText()
        win.visible = false
        var r = shot.save(box())
        if (r.error) { Host.complain(r.error); Qt.quit(); return }
        shot.copy(box())
        Host.shell("shot:" + r.path)
        Qt.quit()
    }
    function copy() {
        finishText()
        win.visible = false
        var why = shot.copy(box())
        if (why) Host.complain(why); else Host.say("Copied")
        Qt.quit()
    }
    function undo() {
        if (typing) { typing = null; return }
        var m = shot.marks.slice(), gone = m.pop()
        if (gone && gone.kind === "step") steps--
        shot.marks = m
    }
    function add(mark) { shot.marks = shot.marks.concat([mark]) }
    function finishText() {
        if (typing && words.text.trim()) add({ kind: "text", points: [typing.x * ratio, typing.y * ratio], text: words.text.trim() })
        typing = null
        words.text = ""
        keys.forceActiveFocus()
    }

    Parts.Capture {
        id: shot
        readonly property real fit: size.width > 0 ? win.file
            // With room for the bar under it.
            ? Math.min((win.width - 60) / size.width, (win.height - 130) / size.height, 1 / Screen.devicePixelRatio)
            : Math.min(win.width / size.width, win.height / size.height) : 1
        width: Math.round(size.width * fit)
        height: Math.round(size.height * fit)
        anchors.centerIn: parent
        anchors.verticalCenterOffset: win.file ? -30 : 0
    }

    // Everything that is not taken steps back.
    Item {
        id: veil
        anchors.fill: shot
        readonly property color shade: Qt.rgba(0, 0, 0, 0.46)
        Rectangle { width: parent.width; height: win.area.y; color: veil.shade }
        Rectangle { y: win.area.y + win.area.height; width: parent.width; height: parent.height - y; color: veil.shade }
        Rectangle { y: win.area.y; width: win.area.x; height: win.area.height; color: veil.shade }
        Rectangle { x: win.area.x + win.area.width; y: win.area.y; width: parent.width - x; height: win.area.height; color: veil.shade }
        Rectangle {
            visible: win.area.width > 0 && !win.file
            x: win.area.x - 1; y: win.area.y - 1; width: win.area.width + 2; height: win.area.height + 2
            color: "transparent"; border.width: 1; border.color: "white"
        }
    }

    // ── taking hold of it ───────────────────────────────────────────────────
    MouseArea {
        id: hand
        anchors.fill: shot
        hoverEnabled: true
        property real sx: 0
        property real sy: 0
        property string doing: ""
        property rect before: Qt.rect(0, 0, 0, 0)
        /** "l", "tr"… when on an edge or corner of what is taken, "in" inside it. */
        function where(x, y) {
            var a = win.area, n = 9
            if (!win.chosen || win.file) return win.chosen ? "in" : ""
            if (x < a.x - n || x > a.x + a.width + n || y < a.y - n || y > a.y + a.height + n) return ""
            var s = (Math.abs(y - a.y) <= n ? "t" : Math.abs(y - a.y - a.height) <= n ? "b" : "")
                  + (Math.abs(x - a.x) <= n ? "l" : Math.abs(x - a.x - a.width) <= n ? "r" : "")
            return s || "in"
        }
        cursorShape: {
            var w = pressed ? doing : where(mouseX, mouseY)
            if (w === "tl" || w === "br") return Qt.SizeFDiagCursor
            if (w === "tr" || w === "bl") return Qt.SizeBDiagCursor
            if (w === "t" || w === "b") return Qt.SizeVerCursor
            if (w === "l" || w === "r") return Qt.SizeHorCursor
            if (w === "in" && !win.tool) return Qt.SizeAllCursor
            return win.tool === "text" ? Qt.IBeamCursor : Qt.CrossCursor
        }
        onPressed: function (m) {
            if (win.typing) { win.finishText(); doing = "none"; return }
            sx = m.x; sy = m.y
            before = win.area
            doing = where(m.x, m.y)
            if (doing === "in" && win.tool) {
                doing = "draw"
                var x = m.x * win.ratio, y = m.y * win.ratio
                if (win.tool === "step") { win.steps++; win.add({ kind: "step", points: [x, y], text: String(win.steps) }); doing = "none" }
                else if (win.tool === "text") { win.typing = Qt.point(m.x, m.y); words.forceActiveFocus(); doing = "none" }
                else win.add({ kind: win.tool, points: [x, y, x, y] })
            } else if (doing === "") {
                if (win.shotsMarked()) { doing = "none"; return }
                doing = "new"
                win.chosen = false
            }
        }
        onPositionChanged: function (m) {
            if (!pressed || doing === "none") return
            var x = Math.max(0, Math.min(width, m.x)), y = Math.max(0, Math.min(height, m.y))
            if (doing === "new") {
                win.area = Qt.rect(Math.min(sx, x), Math.min(sy, y), Math.abs(x - sx), Math.abs(y - sy))
            } else if (doing === "draw") {
                var all = shot.marks.slice(), last = Object.assign({}, all[all.length - 1])
                last.points = last.kind === "pen" ? last.points.concat([x * win.ratio, y * win.ratio])
                                                  : [last.points[0], last.points[1], x * win.ratio, y * win.ratio]
                all[all.length - 1] = last
                shot.marks = all
            } else if (doing === "in") {
                win.area = Qt.rect(Math.max(0, Math.min(width - before.width, before.x + m.x - sx)),
                                   Math.max(0, Math.min(height - before.height, before.y + m.y - sy)), before.width, before.height)
            } else {
                var l = before.x, t = before.y, r = l + before.width, b = t + before.height
                if (doing.indexOf("l") >= 0) l = x
                if (doing.indexOf("r") >= 0) r = x
                if (doing.indexOf("t") >= 0) t = y
                if (doing.indexOf("b") >= 0) b = y
                win.area = Qt.rect(Math.min(l, r), Math.min(t, b), Math.abs(r - l), Math.abs(b - t))
            }
        }
        onReleased: {
            if (doing === "new") {
                // A click and no more: no area, and what there was is gone.
                if (win.area.width < 6 || win.area.height < 6) win.area = Qt.rect(0, 0, 0, 0)
                else win.chosen = true
            } else if (doing === "draw") {
                var all = shot.marks.slice(), p = all[all.length - 1].points
                if (Math.abs(p[p.length - 2] - p[0]) + Math.abs(p[p.length - 1] - p[1]) < 5 * win.ratio && all[all.length - 1].kind !== "pen") {
                    all.pop()
                    shot.marks = all
                }
            }
            doing = ""
        }
        onDoubleClicked: if (win.chosen && !win.tool) win.save()
    }
    function shotsMarked() { return shot.marks.length > 0 }

    Rectangle {
        id: plate
        visible: !!win.typing
        x: shot.x + (win.typing ? win.typing.x : 0)
        y: shot.y + (win.typing ? win.typing.y : 0)
        width: Math.max(40, words.contentWidth + 18)
        height: words.contentHeight + 9
        radius: 7
        color: "white"
        border.width: 1.5; border.color: "black"
        TextInput {
            id: words
            anchors.centerIn: parent
            color: "black"
            selectionColor: "black"
            font.family: Theme.face
            font.weight: Font.Medium
            font.pixelSize: Math.max(4, Math.round(16 * shot.dots / win.ratio))
            onAccepted: win.finishText()
            Keys.onEscapePressed: { text = ""; win.finishText() }
        }
    }

    // ── what is said about it ───────────────────────────────────────────────
    Rectangle {
        visible: !win.file && win.area.width > 0
        x: shot.x + win.area.x
        y: Math.max(6, shot.y + win.area.y - 28)
        width: dims.implicitWidth + 16; height: 21; radius: 7
        color: "black"
        Text { id: dims; anchors.centerIn: parent; color: "white"; font.family: Theme.face; font.pixelSize: Theme.size2xs
               text: Math.round(win.area.width * win.ratio) + " × " + Math.round(win.area.height * win.ratio) }
    }
    Rectangle {
        visible: !win.chosen && !hand.pressed
        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 70 }
        width: hint.implicitWidth + 36; height: 36; radius: 18
        color: Theme.sheet(0.94); border.width: 1; border.color: Theme.line
        Text { id: hint; anchors.centerIn: parent; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm
               text: "Drag over what you want.   Enter takes the whole screen.   Escape leaves." }
    }

    Rectangle {
        id: bar
        visible: win.chosen && !(hand.pressed && hand.doing !== "none")
        width: row.width + 12; height: 42; radius: 21
        color: Theme.sheet(0.95)
        border.width: 1; border.color: Theme.line
        x: Math.round(Math.max(8, Math.min(win.width - width - 8, shot.x + win.area.x + win.area.width / 2 - width / 2)))
        // Under it; over it if there is no room; and inside if there is none there either.
        y: {
            var under = shot.y + win.area.y + win.area.height + 12, over = shot.y + win.area.y - height - 36
            return Math.round(under + height + 8 <= win.height ? under : over >= 8 ? over : win.height - height - 24)
        }
        MouseArea { anchors.fill: parent }
        Row {
            id: row
            x: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            component Tool: ToolButton {
                property string kind: ""
                on: win.tool === kind
                onClicked: { win.finishText(); win.tool = win.tool === kind && !win.file ? "" : kind }
            }
            component Gap: Item { width: 9; height: 30; Rectangle { anchors.centerIn: parent; width: 1; height: 18; color: Theme.line } }
            Tool { kind: "arrow"; glyph: "arrow"; tip: "Arrow" }
            Tool { kind: "box"; glyph: "box"; tip: "Box" }
            Tool { kind: "pen"; glyph: "edit"; tip: "Pen" }
            Tool { kind: "text"; glyph: "text"; tip: "Words" }
            Tool { kind: "step"; glyph: "step"; tip: "Numbers, one after another" }
            Tool { kind: "hide"; glyph: "hide"; tip: "Black out" }
            Gap {}
            ToolButton { glyph: "undo"; tip: "Undo"; enabled: shot.marks.length > 0; onClicked: win.undo() }
            Gap {}
            ToolButton { glyph: "close"; tip: "Leave"; onClicked: Qt.quit() }
            ToolButton { glyph: "copy"; tip: "Only copy"; onClicked: win.copy() }
            HudButton { anchors.verticalCenter: parent.verticalCenter; variant: "solid"; text: "Save"; onClicked: win.save() }
        }
    }

    Item {
        id: keys
        focus: true
        Keys.onEscapePressed: Qt.quit()
        Keys.onReturnPressed: win.save()
        Keys.onEnterPressed: win.save()
        Keys.onPressed: function (e) {
            if (e.matches(StandardKey.Copy)) win.copy()
            else if (e.matches(StandardKey.Undo)) win.undo()
            else if (e.matches(StandardKey.Save)) win.save()
            else if (e.matches(StandardKey.SelectAll)) { win.area = Qt.rect(0, 0, shot.width, shot.height); win.chosen = true }
            else if (win.chosen && !win.tool && [Qt.Key_Left, Qt.Key_Right, Qt.Key_Up, Qt.Key_Down].indexOf(e.key) >= 0) {
                // A pixel at a time; with Shift the other corner instead.
                var dx = (e.key === Qt.Key_Right) - (e.key === Qt.Key_Left), dy = (e.key === Qt.Key_Down) - (e.key === Qt.Key_Up), a = win.area
                win.area = e.modifiers & Qt.ShiftModifier
                    ? Qt.rect(a.x, a.y, Math.max(6, Math.min(shot.width - a.x, a.width + dx)), Math.max(6, Math.min(shot.height - a.y, a.height + dy)))
                    : Qt.rect(Math.max(0, Math.min(shot.width - a.width, a.x + dx)), Math.max(0, Math.min(shot.height - a.height, a.y + dy)), a.width, a.height)
            } else return
            e.accepted = true
        }
    }
}
