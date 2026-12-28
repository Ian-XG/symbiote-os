import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Copies of one's own folder on a drive, and getting things back out of them.
   See src/apps/Backup.h. */
AppWindow {
    id: win
    width: 860
    height: 600
    minimumWidth: 640
    minimumHeight: 440

    /** The drive that was chosen, as its device: where it is may still change. */
    property string device: ""
    /** What is wrong with what was typed. */
    property string no: ""
    property int copy: 0
    property bool now: Host.args.indexOf("--now") >= 0
    readonly property var chosen: backup.copies[copy] || null
    readonly property bool working: backup.busy === "backup" || backup.busy === "restore"
    readonly property var drives: Desk.drives.filter(function (d) { return d.device !== "" })
    readonly property var drive: drives.find(function (d) { return d.device === win.device }) || null

    Parts.Backup {
        id: backup
        onDone: function (text) { win.say(text); if (!win.active) Host.say(text) }
        onBroughtBack: function (folder) {
            win.say("It is in “" + Desk.nameOf(folder) + "”", "Show", function () { Desk.app("files", ["--select", folder]) })
        }
        onCopiesChanged: { win.copy = 0; Qt.callLater(win.enter) }
    }
    /** Opened to make one: it starts when the drive is open. */
    readonly property string stage: backup.state + "/" + backup.busy
    onStageChanged: if (now && stage === "ready/") { now = false; backup.run() }
    Connections {
        target: Desk
        function onDrivesChanged() { win.settle() }
        function onSaid(what) { win.say(what) }
        function onTrouble(why) { win.say(why) }
    }
    Component.onCompleted: Desk.watchDrives()

    /** The one used the last time if it is here, or the only one there is. */
    function settle() {
        if (working) return
        if (!drive) {
            var all = drives
            var it = all.find(function (d) { return d.path !== "" && d.path === win.was.place })
                  || (all.length === 1 && all[0].path !== "" ? all[0] : null)
            device = it ? it.device : ""
        }
        backup.place = drive ? drive.path : ""
    }
    readonly property var was: backup.last()
    function choose(d) {
        if (working) return
        if (d.locked) return say("It is encrypted. Open it in Files first, and it appears here", "Files", function () { Desk.app("files", []) })
        device = d.device
        if (d.path === "") Desk.mount(d.device)
        else backup.place = d.path
    }
    /** In the middle of a sentence. */
    function when(t) { return Desk.when(t).replace(/^(Today|Yesterday)/, function (w) { return w.toLowerCase() }) }
    function enter() {
        if (chosen) backup.browse(chosen.id, chosen.root)
    }
    function start() {
        no = backup.wrong(one.text, two.text)
        if (!no) backup.begin(one.text)
    }
    function bring(it) {
        ask({ title: it ? "Bring back “" + it.name + "”?" : "Bring everything back?",
              text: "As it was " + when(chosen.time) + ". " + (it ? "It goes into a folder of its own in your home, and nothing you have now is touched."
                    : "Into a folder of its own, or where it was: only what is missing now, and nothing you have is replaced."),
              buttons: it ? [{ t: "Bring it back", a: "new", solid: true }] : [{ t: "What is missing", a: "home" }, { t: "New folder", a: "new", solid: true }],
              then: function (a) { if (a) backup.bringBack(win.chosen.id, it ? it.path : "", it ? it.folder : true, a === "home") } })
    }
    onClosing: function (e) {
        if (!working) return
        e.accepted = false
        ask({ title: backup.busy === "backup" ? "Stop the backup?" : "Stop bringing it back?",
              text: backup.busy === "backup" ? "What was copied is not lost: the next one goes on from there. This window can also be put away while it works."
                                             : "What came back so far stays where it is.",
              buttons: [{ t: "Stop", a: "stop", solid: true }],
              then: function (a) { if (a) { backup.stop(); win.leave = true } } })
    }
    property bool leave: false
    onWorkingChanged: if (leave && !working) close()

    component Words: Text {
        textFormat: Text.PlainText
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.sizeSm
        wrapMode: Text.Wrap
        lineHeight: 1.35
    }
    component Headline: Text {
        textFormat: Text.PlainText
        color: Theme.accent
        font.family: Theme.face; font.pixelSize: 22; font.weight: Font.Light
        elide: Text.ElideRight
    }

    // ── which drive ────────────────────────────────────────────
    chrome: Item {
        anchors.fill: parent
        Row {
            anchors { left: parent.left; leftMargin: 12; top: parent.top; topMargin: 12 }
            spacing: 8
            Repeater {
                model: win.drives.slice(0, 5)
                delegate: HudButton {
                    required property var modelData
                    readonly property bool on: modelData.device === win.device
                    text: modelData.t
                    variant: on ? "solid" : "outline"
                    enabled: !win.working
                    onClicked: win.choose(modelData)
                }
            }
        }
    }

    // ── nothing there yet ──────────────────────────────────────
    Column {
        id: first
        visible: backup.state !== "ready" && !(backup.busy === "open" && backup.state === "looking")
        anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: 14 }
        width: Math.min(380, win.width - 80)
        spacing: 14
        GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: backup.state === "locked" ? "lock" : backup.state === "" ? "usb" : "backup" }
        Headline {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            text: !backup.installed ? "restic is not installed" : backup.state === "" ? (win.drives.length ? "Choose a drive" : "Plug in a drive")
                : backup.state === "locked" ? "There is a backup here" : backup.state === "broken" ? "It cannot be read" : "Keep a copy of your files"
        }
        Words {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            text: !backup.installed ? "It is what makes the copies. In a terminal: sudo apt install restic"
                : backup.state === "" ? (win.drives.length ? "The copies go into one folder on it. What is there already stays."
                                                           : "A stick or a disk with more room than your files need. The copies go into one folder on it, and what is there already stays.")
                : backup.state === "locked" ? "Type its password to see what is in it, and to go on adding to it."
                : backup.state === "broken" ? backup.error
                : "Everything in your folder goes to " + (win.drive ? win.drive.t : "the drive") + ", encrypted. Only caches, the trash and downloaded AI models stay out."
        }
        Column {
            visible: backup.installed && (backup.state === "none" || backup.state === "locked")
            width: parent.width
            spacing: 8
            enabled: backup.busy === ""
            HudField { id: one; width: parent.width; password: true; label: "Password"; placeholder: backup.state === "none" ? "eight letters or more" : ""
                       onEdited: win.no = ""; onAccepted: backup.state === "none" ? two.focusInput() : backup.unlock(text) }
            HudField { id: two; visible: backup.state === "none"; width: parent.width; password: true; label: "Again"; onAccepted: win.start() }
            Words { visible: backup.state === "none"; width: parent.width; horizontalAlignment: Text.AlignHCenter; font.pixelSize: Theme.sizeXs
                    text: "Write it down somewhere else. On another machine it is the only way in, and nobody can recover it." }
            Text { visible: text !== ""; text: win.no || backup.error; textFormat: Text.PlainText
                   width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                   color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal }
            HudButton {
                anchors.horizontalCenter: parent.horizontalCenter
                variant: "solid"
                text: backup.busy !== "" ? backup.doing + "…" : backup.state === "none" ? "Back up now" : "Open"
                onClicked: backup.state === "none" ? win.start() : backup.unlock(one.text)
            }
        }
    }

    // ── the last one, and the next ─────────────────────────────
    Item {
        id: head
        visible: backup.state === "ready" || backup.state === "looking"
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: win.top + 6; leftMargin: 20; rightMargin: 18 }
        height: 58
        Headline {
            id: big
            anchors { left: parent.left; right: act.left; rightMargin: 14 }
            text: win.working ? backup.doing + (backup.portion > 0 ? "   " + Math.round(backup.portion * 100) + "%" : "")
                : backup.state === "looking" ? "Looking…"
                : backup.copies.length ? "Last copy " + win.when(backup.copies[0].time) : "Nothing copied yet"
        }
        Words {
            anchors { left: parent.left; right: act.left; rightMargin: 14; top: big.bottom; topMargin: 4 }
            elide: Text.ElideRight; wrapMode: Text.NoWrap
            color: backup.error ? Theme.accent : Theme.textMuted
            text: backup.error ? backup.error : !win.drive ? "The drive is not here"
                : backup.copies.length ? Desk.size(backup.copies[0].bytes) + " in " + Number(backup.copies[0].files).toLocaleString(Qt.locale("en_US"), "f", 0) + " files, "
                    + (backup.copies.length === 1 ? "one copy" : backup.copies.length + " copies") + " on " + win.drive.t + ", " + Desk.size(Desk.freeSpace(win.drive.path)) + " free"
                : Desk.size(Desk.freeSpace(win.drive.path)) + " free on " + win.drive.t
        }
        HudButton {
            id: act
            anchors { right: parent.right; top: parent.top; topMargin: 6 }
            variant: win.working ? "outline" : "solid"
            text: win.working ? "Stop" : "Back up now"
            enabled: win.working || (backup.busy === "" && backup.state === "ready")
            onClicked: win.working ? backup.stop() : backup.run()
        }
    }
    Rectangle { id: rule; visible: head.visible; anchors { top: head.bottom; topMargin: 6 } width: parent.width; height: 1; color: Theme.line }
    Item {
        visible: win.working && head.visible
        anchors { top: rule.top; topMargin: -1 }
        width: parent.width; height: 3
        ScanFill { radius: 0; level: 1; portion: Math.max(0.02, backup.portion) }
    }

    // ── each copy ──────────────────────────────────────────────
    ListView {
        id: list
        visible: head.visible
        anchors { left: parent.left; top: rule.bottom; bottom: parent.bottom; margins: 14 }
        width: 200
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: backup.copies.length
        delegate: Item {
            id: row
            required property int index
            readonly property var it: backup.copies[index] || ({})
            readonly property bool on: index === win.copy
            width: list.width; height: 42
            Rectangle { anchors { fill: parent; margins: 1 } radius: 10; color: row.on ? Theme.accent : over.hovered ? Theme.tint(0.05) : "transparent" }
            Text { x: 12; y: 6; width: parent.width - 20; elide: Text.ElideRight; textFormat: Text.PlainText; text: Desk.when(row.it.time || 0)
                   color: row.on ? Theme.paper : Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal }
            Text { x: 12; y: 22; width: parent.width - 20; elide: Text.ElideRight; textFormat: Text.PlainText
                   text: Desk.size(row.it.bytes || 0) + (row.it.mine ? "" : ", " + row.it.user + " on " + row.it.host)
                   color: row.on ? Theme.paper : Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { enabled: backup.busy === ""; onTapped: { win.copy = row.index; win.enter() } }
        }
    }

    // ── and what is in one ─────────────────────────────────────
    Item {
        id: path
        visible: head.visible && win.chosen !== null
        anchors { left: list.right; leftMargin: 18; right: parent.right; rightMargin: 16; top: rule.bottom; topMargin: 10 }
        height: 28
        ToolButton { id: up; glyph: "up"; tip: "Up"; enabled: backup.busy === "" && !!win.chosen && backup.at !== win.chosen.root && backup.at !== ""
                     onClicked: backup.browse(win.chosen.id, Desk.parentOf(backup.at)) }
        Text {
            anchors { left: up.right; leftMargin: 8; right: all.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
            elide: Text.ElideLeft; textFormat: Text.PlainText
            text: win.chosen ? "Home" + backup.at.slice(win.chosen.root.length).split("/").join("  /  ") : ""
            color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
        }
        HudButton { id: all; anchors { right: parent.right; verticalCenter: parent.verticalCenter } implicitHeight: Theme.ctrlHeightSm
                    text: "Bring everything back…"; enabled: backup.busy === ""; onClicked: win.bring(null) }
    }
    ListView {
        id: files
        visible: path.visible
        anchors { left: path.left; right: path.right; top: path.bottom; topMargin: 6; bottom: parent.bottom; bottomMargin: 10 }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        opacity: backup.busy === "browse" ? 0.45 : 1
        model: backup.inside
        delegate: Item {
            id: line
            required property var modelData
            width: files.width; height: 30
            Rectangle { anchors.fill: parent; radius: 8; color: here.hovered ? Theme.tint(0.05) : "transparent" }
            GlyphIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 11; height: 11; glyph: line.modelData.folder ? "files" : "doc"; opacity: line.modelData.name[0] === "." ? 0.45 : 1 }
            Text { x: 32; width: parent.width - 32 - 210; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideMiddle; textFormat: Text.PlainText
                   text: line.modelData.name; color: Theme.accent; opacity: line.modelData.name[0] === "." ? 0.6 : 1
                   font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal }
            Text { visible: !here.hovered; anchors { right: parent.right; rightMargin: 110; verticalCenter: parent.verticalCenter }
                   text: line.modelData.folder ? "" : Desk.size(line.modelData.size); color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            Text { visible: !here.hovered; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                   text: Desk.when(line.modelData.time); color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            HoverHandler { id: here; cursorShape: line.modelData.folder ? Qt.PointingHandCursor : Qt.ArrowCursor }
            TapHandler { enabled: line.modelData.folder && backup.busy === ""; onTapped: backup.browse(win.chosen.id, line.modelData.path) }
            HudButton { visible: here.hovered && backup.busy === ""; anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                        implicitHeight: 24; text: "Bring back…"; onClicked: win.bring(line.modelData) }
        }
    }
    Scroller { flick: files; visible: path.visible; anchors { right: parent.right; rightMargin: 2; top: files.top; bottom: files.bottom } }
}
