import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* nmap with a face. See src/apps/Scan.h for what it will and will not pass on. */
AppWindow {
    id: win
    width: 860
    height: 640
    minimumWidth: 620
    extra: picker.visible

    property string kind: "quick"
    readonly property var kinds: ({
        find: "Which machines are there. No ports are touched.",
        quick: "The hundred ports most often open. Seconds for each machine.",
        services: "The thousand most common, and what is listening on them.",
        deep: "Every port, what is listening, and nmap's usual scripts. Can take long.",
        weak: "Services, and nmap's scripts for known weaknesses. Loud, and may upset old devices."
    })
    property int host: -1
    readonly property var machine: scan.hosts[host] || null
    readonly property string command: scan.command(target.text || "TARGET", kind, ports.text)

    Parts.Scan {
        id: scan
        onHostsChanged: if (win.host < 0 && hosts.length) win.host = 0; else if (!hosts.length) win.host = -1
    }
    Component.onCompleted: { if (Host.args.length) target.text = Host.args.join(" "); target.focusInput() }

    function go() {
        if (scan.running) return scan.stop()
        var no = scan.wrong(target.text, ports.text)
        if (no) return say(no)
        // A whole network, or something heavy, is worth a second's thought.
        host = -1
        scan.start(target.text, kind, ports.text)
    }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+Return", "F5"]; onActivated: win.go() }

    Column {
        id: top
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 16 }
        spacing: 10
        Item {
            width: parent.width; height: Theme.ctrlHeight
            HudField {
                id: target
                anchors { left: parent.left; right: mine.left; rightMargin: 8 }
                label: "Target"
                placeholder: "192.168.1.10, box.lan or 192.168.1.0/24"
                enabled: !scan.running
                onAccepted: win.go()
            }
            HudButton {
                id: mine
                anchors { right: ports.left; rightMargin: 8 }
                text: "My network"
                enabled: !scan.running
                onClicked: { var n = scan.ownNetwork(); if (n) { target.text = n; win.kind = "find" } else win.say("This machine is not in a network") }
            }
            HudField {
                id: ports
                anchors { right: start.left; rightMargin: 8 }
                width: 190
                label: "Ports"
                placeholder: "as below"
                enabled: !scan.running && win.kind !== "find"
                onAccepted: win.go()
            }
            HudButton { id: start; anchors.right: parent.right; width: 84; variant: "solid"; text: scan.running ? "Stop" : "Scan"; onClicked: win.go() }
        }
        Item {
            width: parent.width; height: Theme.ctrlHeight
            HudSegmented {
                id: how
                options: [{ v: "find", t: "Find" }, { v: "quick", t: "Quick" }, { v: "services", t: "Services" }, { v: "deep", t: "Deep" }, { v: "weak", t: "Weaknesses" }]
                current: win.kind
                enabled: !scan.running
                onPicked: function (v) { win.kind = v }
            }
            Text {
                anchors { left: how.right; leftMargin: 14; right: parent.right; verticalCenter: parent.verticalCenter }
                wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                text: win.kinds[win.kind]
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
        }
        // The command itself: this window teaches nmap, it does not hide it.
        Item {
            width: parent.width; height: 28
            Rectangle { anchors.fill: parent; radius: 9; color: Theme.sunk }
            Text {
                anchors { left: parent.left; leftMargin: 12; right: copy.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: "$ " + win.command
                color: Theme.accent
                font.family: "JetBrains Mono"; font.pixelSize: Theme.sizeXs
            }
            Text {
                id: copy
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                text: "Copy"
                color: on.hovered ? Theme.accent : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
                HoverHandler { id: on; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { Desk.putText(win.command); win.say("Command copied") } }
            }
        }
    }
    Rectangle { id: rule; anchors { top: top.bottom; topMargin: 12 } width: parent.width; height: 1; color: Theme.line }
    Item {
        visible: scan.running
        anchors { top: rule.top; topMargin: -1 }
        width: parent.width; height: 3
        ScanFill { radius: 0; level: 1; portion: Math.max(0.02, scan.portion) }
    }

    // ── machines ───────────────────────────────────────────────
    ListView {
        id: list
        anchors { left: parent.left; top: rule.bottom; bottom: foot.top; margins: 8 }
        width: 250
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: scan.hosts.length
        delegate: Item {
            id: row
            required property int index
            readonly property var it: scan.hosts[index] || ({})
            readonly property bool on: index === win.host
            width: list.width; height: 42
            Rectangle { anchors { fill: parent; margins: 1 } radius: 10; color: row.on ? Theme.accent : over.hovered ? Theme.tint(0.05) : "transparent" }
            Text {
                x: 12; y: 6
                width: parent.width - 60
                elide: Text.ElideRight; textFormat: Text.PlainText
                text: row.it.address || ""
                color: row.on ? Theme.paper : Theme.accent
                font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
            }
            Text {
                x: 12; y: 22
                width: parent.width - 60
                elide: Text.ElideRight; textFormat: Text.PlainText
                text: row.it.name || row.it.vendor || "No name"
                color: row.on ? Theme.paper : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
            Text {
                visible: (row.it.open || 0) > 0
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                text: row.it.open + " open"
                color: row.on ? Theme.paper : Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: win.host = row.index }
        }
    }
    Rectangle { visible: list.count > 0; anchors { left: list.right; leftMargin: 4; top: rule.bottom; bottom: foot.top } width: 1; color: Theme.line }

    // ── and what is open on one ────────────────────────────────
    ListView {
        id: open
        anchors { left: list.right; leftMargin: 18; right: parent.right; rightMargin: 16; top: rule.bottom; topMargin: 8; bottom: foot.top }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: win.machine ? win.machine.ports : []
        header: Item {
            width: open.width
            height: win.machine ? about.height + 14 : 0
            visible: win.machine !== null
            Column {
                id: about
                y: 4
                width: parent.width
                spacing: 3
                Text { text: win.machine ? win.machine.address + (win.machine.name ? "   " + win.machine.name : "") : ""; textFormat: Text.PlainText
                       width: parent.width; elide: Text.ElideRight
                       color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeLg }
                Text { visible: text !== ""; textFormat: Text.PlainText; width: parent.width; elide: Text.ElideRight
                       text: win.machine ? [win.machine.vendor, win.machine.mac, win.machine.os].filter(function (x) { return x }).join("   ") : ""
                       color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                Text { visible: !!win.machine && win.machine.ports.length === 0; topPadding: 10
                       text: win.kind === "find" ? "It answered. Scan it with Quick or Services to see its ports" : "It answered, and none of the ports looked at is open"
                       width: parent.width; wrapMode: Text.Wrap
                       color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
                HudButton { visible: !!win.machine && win.machine.ports.length === 0 && !scan.running; text: "Look at its services"
                            onClicked: { target.text = win.machine.address; win.kind = "services"; win.go() } }
                TextEdit { visible: text !== ""; topPadding: 8; width: parent.width; wrapMode: TextEdit.Wrap; textFormat: TextEdit.PlainText; readOnly: true; selectByMouse: true
                           text: win.machine ? win.machine.notes : ""; color: Theme.textMuted; selectionColor: Theme.accent; selectedTextColor: Theme.paper
                           font.family: "JetBrains Mono"; font.pixelSize: Theme.size2xs }
            }
        }
        delegate: Item {
            id: port
            required property var modelData
            readonly property bool isOpen: modelData.state === "open"
            width: open.width
            height: Math.max(30, said.y + (said.visible ? said.height + 8 : 0))
            Text { x: 0; y: 8; width: 84; text: port.modelData.port + "/" + port.modelData.proto; color: port.isOpen ? Theme.accent : Theme.textMuted
                   font.family: "JetBrains Mono"; font.pixelSize: Theme.sizeXs }
            StateTag { x: 88; y: 7; text: port.modelData.state; state_: port.isOpen ? "attention" : "idle" }
            Text { x: 158; y: 8; width: 110; elide: Text.ElideRight; textFormat: Text.PlainText; text: port.modelData.service || "–"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Normal }
            Text { x: 274; y: 8; width: parent.width - x; elide: Text.ElideRight; textFormat: Text.PlainText; text: port.modelData.version; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            TextEdit {
                id: said
                x: 88; y: 30
                visible: text !== ""
                width: parent.width - x
                text: port.modelData.notes
                textFormat: TextEdit.PlainText
                wrapMode: TextEdit.Wrap
                readOnly: true; selectByMouse: true
                color: Theme.textMuted; selectionColor: Theme.accent; selectedTextColor: Theme.paper
                font.family: "JetBrains Mono"; font.pixelSize: Theme.size2xs
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.rule }
        }
    }
    Scroller { flick: open; anchors { right: parent.right; rightMargin: 2; top: open.top; bottom: open.bottom } }

    Column {
        anchors { horizontalCenter: parent.horizontalCenter; top: rule.bottom; topMargin: Math.max(20, (foot.y - rule.y) / 2 - 60) }
        visible: scan.hosts.length === 0
        spacing: 14
        GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 55; height: 55; glyph: "radar"; opacity: scan.running ? 0.9 : 0.35
            SequentialAnimation on opacity { running: scan.running && Prefs.motionOn; loops: Animation.Infinite
                NumberAnimation { to: 0.25; duration: 700 } NumberAnimation { to: 0.9; duration: 700 } } }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, win.width - 80); wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
            textFormat: Text.PlainText
            text: scan.error || (scan.running ? "Looking…" : scan.summary || "Scan only what is yours, or what you have been asked to test")
            color: scan.error ? Theme.accent : Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeMd
        }
    }

    Item {
        id: foot
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
        height: 34
        Rectangle { width: parent.width; height: 1; color: Theme.line }
        Text {
            anchors { left: parent.left; leftMargin: 18; right: save.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
            elide: Text.ElideRight; textFormat: Text.PlainText
            text: scan.running ? (scan.doing || "Working") + (scan.portion > 0 ? "  " + Math.round(scan.portion * 100) + "%" : "")
                               : scan.hosts.length ? scan.error || scan.summary : "Yours, or with permission. Anything else is against the law in most places"
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeXs
        }
        HudButton {
            id: save
            anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            implicitHeight: Theme.ctrlHeightSm
            text: "Save as XML…"
            enabled: !scan.running && scan.hosts.length > 0
            onClicked: picker.pick({ title: "Save what nmap said", save: true, name: "scan.xml",
                                     then: function (p) { win.say(scan.save(p) || "Saved as " + Desk.nameOf(p)) } })
        }
    }
    FilePicker { id: picker; anchors.fill: parent; z: 30 }
}
