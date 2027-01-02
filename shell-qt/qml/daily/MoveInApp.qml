import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* What one had in Windows or on a Mac, brought here. See src/daily/MoveIn.h. */
AppWindow {
    id: win
    width: 760
    height: 600
    minimumWidth: 560
    minimumHeight: 460

    /** Whose: an index in move.people. */
    property int who: 0
    readonly property var person: move.people[who] || null
    readonly property var parts: person ? person.parts.filter(function (p) { return p.files !== 0 }) : []
    readonly property string system: person && person.mac ? "the Mac" : "Windows"
    /** What was changed from how it came: { id: bool } */
    property var choice: ({})
    function wanted(p) { return choice[p.id] !== undefined ? choice[p.id] : p.on }
    function turn(id, to) {
        var c = {}
        for (var k in choice) c[k] = choice[k]
        c[id] = to
        choice = c
    }
    readonly property bool marks: choice.bookmarks !== undefined ? choice.bookmarks : true
    readonly property var chosen: parts.filter(wanted)
    readonly property bool counted: parts.every(function (p) { return p.files >= 0 })
    readonly property real bytes: chosen.reduce(function (n, p) { return n + p.bytes }, 0)
    readonly property real room: { void move.result; return Desk.freeSpace(Desk.home) }
    readonly property bool fits: bytes < room - 500e6
    readonly property bool over: move.result.files !== undefined && !again
    property bool again: false

    Parts.MoveIn {
        id: move
        onFinished: {
            win.again = false
            if (!win.active) Host.say(result.stopped ? "Moving in was stopped" : "Your things are here")
            if (win.leaving) win.close()
        }
    }

    // ── finding it ─────────────────────────────────────────────
    /* A disk of this computer that is closed is opened only to be read, which
       also works with a Windows that did not shut down all the way, and is
       closed again when this is over. */
    property var mine: []
    property var tried: []
    property string opening: ""
    readonly property var drives: Desk.drives.filter(function (d) { return d.device !== "" })
    /** Macs that asked for a password. */
    property var macs: []
    readonly property var shut: drives.filter(function (d) { return d.fs === "BitLocker" || (d.path === "" && win.macs.indexOf(d.device) >= 0) })
    readonly property bool shutMac: shut.length > 0 && shut[0].fs === "apfs"
    readonly property var places: Host.args.filter(function (a) { return a[0] === "/" })
                                  .concat(drives.filter(function (d) { return d.path !== "" }).map(function (d) { return d.path }))
    readonly property string key: places.join("\n")
    onKeyChanged: if (!move.busy) Qt.callLater(search)
    function search() { if (!move.busy) move.look(places) }
    function settle() {
        if (move.busy || opening !== "") return
        var d = drives.find(function (d) { return d.path === "" && ["ntfs", "apfs", "hfsplus"].indexOf(d.fs) >= 0 && d.bytes > 8e9 && win.tried.indexOf(d.device) < 0 })
        if (!d) return
        tried = tried.concat([d.device])
        opening = d.device
        Desk.mount(d.device, true)
    }
    Connections {
        target: Desk
        function onDrivesChanged() { Qt.callLater(win.settle) }
        function onMounted(path) {
            if (win.opening !== "") win.mine = win.mine.concat([win.opening])
            win.opening = ""
            Qt.callLater(win.settle)
        }
        function onNotMounted(device) { win.opening = ""; Qt.callLater(win.settle) }
        function onLocked(device, why) {
            win.opening = ""
            if (why !== "" || !win.drives.some(function (d) { return d.device === device && d.fs === "apfs" })) return win.unlock(device, why)
            // Only looked at: whoever is here says when to open it.
            if (win.macs.indexOf(device) < 0) win.macs = win.macs.concat([device])
            Qt.callLater(win.settle)
        }
        function onTrouble(why) { win.say(why) }
    }
    Component.onCompleted: { Desk.watchDrives(); Qt.callLater(settle) }

    function unlock(device, why) {
        var mac = drives.some(function (d) { return d.device === device && d.fs === "apfs" })
        ask({ title: mac ? "This Mac is locked with FileVault" : "This Windows is locked with BitLocker", field: "", secret: true,
              text: (why ? why + " " : "") + (mac ? (why ? "The disk inside a Mac with an Apple chip, or with the T2 chip of 2018, can only be opened by that Mac: copy from it to a drive there. " : "")
                    + "Type the password you sign in with on it, or its recovery key: 24 letters and numbers with their dashes." : "Type its password or its recovery key: 48 numbers with their dashes. It is at account.microsoft.com/devices/recoverykey"),
              buttons: [{ t: "Open", a: "open", solid: true }],
              then: function (a, typed) { if (a && typed) { win.opening = device; Desk.unlock(device, typed.trim(), true) } } })
    }

    // ── bringing it ────────────────────────────────────────────
    function begin() {
        again = false
        move.begin(person.path, chosen.map(function (p) { return p.id }).concat(marks && person.marks ? ["bookmarks"] : []))
    }
    property bool leaving: false
    onClosing: function (e) {
        if (move.busy) {
            e.accepted = false
            ask({ title: "Stop moving in?", text: "What came stays, and the next time it goes on from there. This window can also be put away while it works.",
                  buttons: [{ t: "Stop", a: "stop", solid: true }],
                  then: function (a) { if (a) { win.leaving = true; move.stop() } } })
            return
        }
        mine.forEach(function (d) { Desk.letGo(d) })
    }
    function number(n) { return Number(n).toLocaleString(Qt.locale("en_US"), "f", 0) }
    function many(n, one) { return number(n) + " " + one + (n === 1 ? "" : "s") }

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

    // ── nobody yet ─────────────────────────────────────────────
    Column {
        visible: !win.person && !move.busy && !win.over
        anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: 10 }
        width: Math.min(400, win.width - 80)
        spacing: 14
        readonly property bool looking: move.looking || win.opening !== ""
        GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: win.shut.length && !parent.looking ? "lock" : "transit" }
        Headline {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            text: parent.looking ? "Looking for your things…" : win.shut.length ? "There is a locked drive" : "No Windows or Mac here"
        }
        Words {
            visible: !parent.looking
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            text: win.shutMac ? "A Mac with FileVault locks its disk. With your password there it can be opened here, only to read it." : win.shut.length ? "Windows locks its disk by itself on many computers. With its key it can be opened here, only to read it."
                                  : "Plug in the disk it was on, or a drive with a copy of its Users folder, and it appears."
        }
        HudButton {
            visible: win.shut.length > 0 && !parent.looking
            anchors.horizontalCenter: parent.horizontalCenter
            variant: "solid"; text: "Open it…"
            onClicked: win.unlock(win.shut[0].device, "")
        }
    }

    // ── whose and what ─────────────────────────────────────────
    Item {
        id: choosing
        visible: win.person !== null && !move.busy && !win.over
        anchors { fill: parent; topMargin: win.top + 6; leftMargin: 24; rightMargin: 24; bottomMargin: 16 }
        Headline { id: big; anchors { left: parent.left; right: names.left; rightMargin: 12 } text: win.person ? win.person.name + "’s things, in " + win.system : "" }
        HudDropdown {
            id: names
            visible: move.people.length > 1
            width: visible ? implicitWidth : 0
            anchors { right: parent.right; verticalCenter: big.verticalCenter }
            options: move.people.map(function (p, i) { return { v: String(i), t: p.name } })
            current: String(win.who)
            onPicked: function (v) { win.who = parseInt(v); win.choice = ({}) }
        }
        Words {
            id: small
            anchors { left: parent.left; right: parent.right; top: big.bottom; topMargin: 6 }
            text: "They are copied. " + (win.system === "Windows" ? "Windows" : "The Mac") + " keeps its own, and nothing you have here is replaced."
        }
        Flickable {
            id: flick
            anchors { left: parent.left; right: parent.right; top: small.bottom; topMargin: 14; bottom: foot.top; bottomMargin: 12 }
            contentHeight: rows.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: rows
                width: parent.width - 10
                Repeater {
                    model: win.parts
                    delegate: Line {
                        required property var modelData
                        glyph: modelData.glyph; title: modelData.t
                        note: modelData.files < 0 ? "Counting" : win.many(modelData.files, "file") + ", " + Desk.size(modelData.bytes)
                        on: win.wanted(modelData)
                        onPressed: win.turn(modelData.id, !win.wanted(modelData))
                    }
                }
                Line {
                    visible: !!win.person && win.person.marks > 0
                    glyph: "star"; title: "Bookmarks"
                    note: win.person ? win.number(win.person.marks) + " from " + win.person.browsers : ""
                    on: win.marks
                    onPressed: win.turn("bookmarks", !win.marks)
                }
            }
        }
        Scroller { flick: flick; anchors { right: parent.right; rightMargin: -18; top: flick.top; bottom: flick.bottom } }
        Item {
            id: foot
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
            height: Math.max(34, notes.height)
            Words {
                id: notes
                anchors { left: parent.left; right: go.left; rightMargin: 16; verticalCenter: parent.verticalCenter }
                font.pixelSize: Theme.sizeXs
                color: !win.fits || move.passing ? Theme.accent : Theme.textMuted
                text: !win.fits ? Desk.size(win.bytes) + " do not fit: there are " + Desk.size(win.room) + " free here. Leave something out."
                    : move.passing ? "This system runs from a stick and forgets when it is turned off. Install it first, and do this there."
                    : (win.counted ? "" : "At least ") + Desk.size(win.bytes) + " of the " + Desk.size(win.room) + " free here. Passwords stay " + (win.system === "Windows" ? "in Windows: export them from its browser." : "on the Mac: export them from Safari or from your browser.")
            }
            HudButton {
                id: go
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                variant: "solid"; text: "Bring them"
                enabled: win.fits && (win.chosen.length > 0 || (win.marks && !!win.person && win.person.marks > 0))
                onClicked: win.begin()
            }
        }
    }
    component Line: Item {
        id: line
        property string glyph
        property string title
        property string note
        property bool on
        signal pressed()
        width: parent ? parent.width : 300
        height: visible ? 40 : 0
        Rectangle { anchors.fill: parent; radius: 10; color: here.hovered ? Theme.tint(0.05) : "transparent" }
        GlyphIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 14; height: 14; glyph: line.glyph; opacity: line.on ? 1 : 0.4 }
        Text { id: name; x: 36; anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, parent.width - 320); elide: Text.ElideMiddle; textFormat: Text.PlainText
               text: line.title; color: Theme.accent; opacity: line.on ? 1 : 0.55; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal }
        Text { anchors { right: flip.left; rightMargin: 18; verticalCenter: parent.verticalCenter }
               text: line.note; textFormat: Text.PlainText; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
        HudToggle { id: flip; anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter } on: line.on; onToggled: line.pressed() }
        HoverHandler { id: here }
    }

    // ── on its way ─────────────────────────────────────────────
    Column {
        visible: move.busy
        anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: 10 }
        width: Math.min(420, win.width - 80)
        spacing: 14
        GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: "transit" }
        Headline { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: move.portion > 0 ? Math.round(move.portion * 100) + "%" : "Getting ready…" }
        Item { width: parent.width; height: 4; ScanFill { radius: 0; level: 1; portion: Math.max(0.01, move.portion) } }
        Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.NoWrap; elide: Text.ElideMiddle; text: move.doing || " " }
        HudButton { anchors.horizontalCenter: parent.horizontalCenter; text: "Stop"; onClicked: move.stop() }
    }

    // ── here ───────────────────────────────────────────────────
    Column {
        visible: win.over && !move.busy
        anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: 10 }
        width: Math.min(440, win.width - 80)
        spacing: 14
        readonly property var r: move.result
        GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: parent.r.stopped ? "pause" : "check" }
        Headline { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: parent.r.stopped ? "Stopped" : "You have moved in" }
        Words {
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            readonly property var r: move.result
            text: {
                if (!win.over) return ""
                var t = [r.files || !r.same ? win.many(r.files, "file") + " came." : "Everything was here already."]
                if (r.same && r.files) t.push(win.many(r.same, "file") + (r.same === 1 ? " was" : " were") + " here already.")
                if (r.renamed) t.push(win.many(r.renamed, "file") + " had the name of another one here, and got a number.")
                if (r.failed) t.push(win.many(r.failed, "file") + " did not come" + (r.online === r.failed ? (r.mac ? ": iCloud keeps them, and not that disk. Get them from icloud.com." : ": OneDrive keeps them online, and not on that disk. Get them from onedrive.com.")
                                     : r.online ? ", " + win.number(r.online) + " of them because " + (r.mac ? "iCloud" : "OneDrive") + " keeps them online." : "."))
                if (r.stopped) t.push("The next time it goes on from there.")
                return t.join(" ")
            }
        }
        Words {
            visible: !!parent.r.marks
            width: parent.width; horizontalAlignment: Text.AlignHCenter
            text: "The bookmarks are in “Bookmarks from " + (move.result.mac ? "the Mac" : "Windows") + "”, in Documents. In Firefox press Ctrl+Shift+O, then Import and Backup, Import Bookmarks from HTML."
        }
        Row {
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            HudButton { visible: !!move.result.list; text: "What did not come"; onClicked: Desk.open(move.result.list) }
            HudButton { visible: !!move.result.marks; text: "Firefox"; onClicked: Host.shell("start:browser") }
            HudButton { visible: !!move.result.stopped; text: "Go on"; onClicked: win.begin() }
            HudButton { visible: !move.result.stopped; text: "Bring more"; onClicked: { win.again = true; win.search() } }
            HudButton { variant: "solid"; text: "See them"; onClicked: Desk.app("files", [Desk.home]) }
        }
    }
}
