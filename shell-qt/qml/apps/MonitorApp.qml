import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* What the machine is doing, and what is doing it. */
AppWindow {
    id: win
    width: 860
    height: 620
    minimumWidth: 560

    property int chosen: 0
    property var cpu: []
    property var mem: []
    property var down: []
    property var upl: []
    property real peak: 0.1          // MB/s at the top of the network's graph

    Parts.Tasks { id: tasks; Component.onCompleted: begin() }
    function push(list, v) { var l = list.slice(-59); l.push(v); return l }
    Connections {
        target: System
        function onChanged() {
            win.cpu = win.push(win.cpu, (System.cpu.usage || 0) / 100)
            win.mem = win.push(win.mem, (System.memory.usage || 0) / 100)
            var p = System.primary || {}
            win.down = win.push(win.down, p.rx || 0)
            win.upl = win.push(win.upl, p.tx || 0)
            win.peak = Math.max.apply(null, win.down.concat(win.upl, [0.1])) * 1.1
        }
    }
    function end(force) {
        var t = tasks.task(chosen)
        if (!t.pid) return
        var no = tasks.end(t.pid, force)
        say(no || (force ? t.name + " was ended" : t.name + " was asked to end"))
    }
    function askEnd() {
        var t = tasks.task(chosen)
        if (!t.pid) return
        ask({ title: "End " + t.name + "?", text: "Asked to end, it may save its work first. Forced, whatever it has not saved is lost.",
              buttons: [{ t: "Hold to force", a: "force", hold: true }, { t: "Ask it to end", a: "ask", solid: true }],
              then: function (a) { if (a) win.end(a === "force") } })
    }
    function facts() {
        var t = tasks.task(chosen)
        if (t.pid) ask({ title: t.name, rows: [{ t: "Number", v: String(t.pid) }, { t: "Started by", v: String(t.parent) }, { t: "User", v: t.user },
            { t: "Memory", v: Desk.size(t.memory) }, { t: "State", v: t.doing }, { t: "Command", v: t.command || "–" }] })
    }
    onPicked: function (a) {
        if (a === "end") askEnd()
        else if (a === "facts") facts()
        else if (a === "copy") { Desk.putText(tasks.task(chosen).command || ""); say("Command copied") }
    }
    Shortcut { enabled: !win.modal; sequences: ["Delete"]; onActivated: win.askEnd() }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+F"]; onActivated: search.focusInput() }

    Row {
        id: graphs
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 14; topMargin: win.top + 4 }
        height: 116
        spacing: 10
        readonly property real each: (width - spacing * 2) / 3
        Graph { width: graphs.each; height: parent.height; title: "Processor"; series: win.cpu
                reading: Math.round(System.cpu.usage || 0) + "%"; note: "Load " + System.load.toFixed(2) }
        Graph { width: graphs.each; height: parent.height; title: "Memory"; series: win.mem
                reading: Math.round(System.memory.usage || 0) + "%"
                note: (System.memory.usedGb || 0) + " of " + (System.memory.totalGb || 0) + " GB" }
        Graph { width: graphs.each; height: parent.height; title: "Network"
                series: win.down.map(function (v) { return v / win.peak }); second: win.upl.map(function (v) { return v / win.peak })
                reading: ((System.primary || {}).rx || 0).toFixed(1) + " MB/s"; note: "Up " + ((System.primary || {}).tx || 0).toFixed(1) + " MB/s" }
    }

    Item {
        id: head
        anchors { left: parent.left; right: parent.right; top: graphs.bottom; leftMargin: 14; rightMargin: 14; topMargin: 8 }
        height: 26
        component Head: Text {
            property string key: ""
            readonly property bool on: tasks.sort === key
            anchors.verticalCenter: parent.verticalCenter
            color: on || hot.hovered ? Theme.accent : Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.size2xs; font.weight: Font.Normal
            HoverHandler { id: hot; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: tasks.sortBy(key, on ? !tasks.down : key === "cpu" || key === "memory") }
        }
        function mark(h) { return h.on ? (tasks.down ? " ↓" : " ↑") : "" }
        Head { x: 10; key: "name"; text: "Name" + head.mark(this) }
        Head { x: head.width - list.userAt; key: "user"; text: "User" + head.mark(this) }
        Head { anchors.right: parent.right; anchors.rightMargin: 160; key: "cpu"; text: "Processor" + head.mark(this) }
        Head { anchors.right: parent.right; anchors.rightMargin: 74; key: "memory"; text: "Memory" + head.mark(this) }
        Head { anchors.right: parent.right; anchors.rightMargin: 10; key: "pid"; text: "Number" + head.mark(this) }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.line }
    }
    ListView {
        id: list
        readonly property int userAt: 340
        anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: parent.bottom; leftMargin: 14; rightMargin: 14; topMargin: 3; bottomMargin: 1 }
        bottomMargin: 46
        clip: true
        model: tasks
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        focus: true
        Keys.onReturnPressed: win.facts()
        delegate: Item {
            id: row
            required property int index
            required property int pid
            required property string name
            required property string user
            required property string command
            required property string doing
            required property real cpu
            required property real memory
            readonly property bool on: pid === win.chosen
            readonly property color ink: on ? Theme.paper : Theme.accent
            readonly property color soft: on ? Theme.paper : Theme.textMuted
            width: list.width
            height: 26
            Rectangle { anchors.fill: parent; radius: 8; color: row.on ? Theme.accent : over.containsMouse ? Theme.tint(0.05) : "transparent" }
            // How much of the processor, behind the figure.
            Item {
                anchors { right: parent.right; rightMargin: 156; verticalCenter: parent.verticalCenter }
                width: 60; height: 12
                visible: !row.on && row.cpu >= 0.5
                opacity: 0.25
                ScanFill { level: 0.34; radius: 0; portion: Math.min(1, row.cpu / 100) }
            }
            Text {
                id: called
                x: 10
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, row.width - list.userAt - 30)
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.name
                color: row.ink
                font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
            }
            Text {
                anchors { left: called.right; leftMargin: 10; verticalCenter: parent.verticalCenter }
                width: Math.max(0, row.width - list.userAt - 20 - x)
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: row.command
                color: row.soft; opacity: 0.75
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
            Text { x: row.width - list.userAt; width: 110; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: row.user; color: row.soft; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            Text { anchors { right: parent.right; rightMargin: 160; verticalCenter: parent.verticalCenter } text: row.cpu >= 0.05 ? row.cpu.toFixed(1) + "%" : "–"; color: row.ink; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            Text { anchors { right: parent.right; rightMargin: 74; verticalCenter: parent.verticalCenter } text: Desk.size(row.memory); color: row.ink; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            Text { anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } text: row.pid; color: row.soft; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            MouseArea {
                id: over
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                onPressed: function (m) {
                    win.chosen = row.pid
                    list.forceActiveFocus()
                    if (m.button === Qt.RightButton)
                        win.popup(over, m.x, m.y, [{ label: "About", action: "facts" }, { label: "Copy command", action: "copy" }, { separator: true }, { label: "End…", action: "end", danger: true }])
                }
                onDoubleClicked: win.facts()
            }
        }
    }
    Scroller { flick: list; anchors { right: parent.right; rightMargin: 3; top: list.top; bottom: list.bottom; bottomMargin: 18 } }
    chrome: Item {
        anchors.fill: parent
        HudField {
            id: search
            glass: true
            anchors { left: parent.left; leftMargin: 10; top: parent.top; topMargin: 10 }
            width: 210; height: 36
            placeholder: "Name, command or number"
            onEdited: function (t) { tasks.filter = t }
            onEscaped: { text = ""; list.forceActiveFocus() }
        }
        HudSegmented {
            id: whose
            anchors { left: search.right; leftMargin: 10; verticalCenter: search.verticalCenter }
            options: [{ v: "all", t: "Everyone's" }, { v: "mine", t: "Mine" }]
            current: tasks.mine ? "mine" : "all"
            onPicked: function (v) { tasks.mine = v === "mine" }
        }
        HudButton {
            anchors { right: parent.right; rightMargin: win.controls + 14; verticalCenter: search.verticalCenter }
            text: "End…"
            enabled: win.chosen > 0 && (tasks.count, !!tasks.task(win.chosen).pid)
            onClicked: win.askEnd()
        }
        Capsule {
            id: foot
            anchors { right: parent.right; rightMargin: 14; bottom: parent.bottom; bottomMargin: 10 }
            implicitHeight: 28; pad: 14; spacing: 14
            Text {
                text: tasks.count === tasks.total ? tasks.total + " running" : tasks.count + " of " + tasks.total
                color: Theme.accent
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
            Text {
                readonly property int m: Math.floor(System.uptime / 60)
                text: "Up " + (m >= 1440 ? Math.floor(m / 1440) + " d " : "") + (m >= 60 ? Math.floor(m / 60) % 24 + " h " : "") + m % 60 + " min"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
        }
    }
}
