import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* The calendar: a month or a week, and what there is on a day. It is one .ics
 * file (src/daily/Diary.h), and the desktop reminds of what is in it. */
AppWindow {
    id: win
    width: 980
    height: 660
    minimumWidth: 720
    minimumHeight: 480
    thins: false
    extra: sheet.visible || picker.visible

    property string view: "month"
    property string day: iso(new Date())
    property string today: iso(new Date())
    property int minute: 0
    property var shown: ({})
    property string looked: ""
    property var about: null
    readonly property date at: read(day)
    readonly property date first: {
        var d = view === "month" ? new Date(at.getFullYear(), at.getMonth(), 1) : at
        return new Date(d.getFullYear(), d.getMonth(), d.getDate() - (d.getDay() - diary.weekStarts % 7 + 7) % 7)
    }
    onFirstChanged: Qt.callLater(load)
    onViewChanged: { Desk.remember("calendar/view", view); Qt.callLater(load) }

    Parts.Diary { id: diary; onChanged: win.load() }
    Component.onCompleted: {
        view = Desk.recall("calendar/view", "month") === "week" ? "week" : "month"
        load()
        var a = Host.args[0]
        if (a === "--new") sheet.begin({ day: day, endDay: day, from: 540, to: 600, allDay: false, alarm: 15 })
        else if (a) takeIn(Desk.toPath(a))
    }
    Timer {
        interval: 5000; running: win.visible; repeat: true; triggeredOnStart: true
        onTriggered: {
            var d = new Date(), t = win.iso(d)
            win.minute = d.getHours() * 60 + d.getMinutes()
            if (t !== win.today) { if (win.day === win.today) win.day = t; win.today = t }
        }
    }

    function two(n) { return (n < 10 ? "0" : "") + n }
    function iso(d) { return d.getFullYear() + "-" + two(d.getMonth() + 1) + "-" + two(d.getDate()) }
    function read(s) { var p = s.split("-"); return new Date(+p[0], p[1] - 1, +p[2]) }
    function plus(s, n) { var d = read(s); return iso(new Date(d.getFullYear(), d.getMonth(), d.getDate() + n)) }
    function long_(s) { return read(s).toLocaleDateString(Qt.locale("en"), "dddd d MMMM") }
    function load() { shown = diary.days(iso(first), view === "month" ? 42 : 7); beside.busy = diary.days(iso(beside.first), 42) }
    function hour(m) {
        m = m % 1440
        var h = Math.floor(m / 60)
        return Prefs.clock24 ? two(h) + ":" + two(m % 60) : (h % 12 || 12) + (m % 60 ? ":" + two(m % 60) : "") + (h < 12 ? " am" : " pm")
    }
    function go(s) { day = s; beside.month = read(s); load() }
    function step(n) {
        if (view === "week") return go(plus(day, 7 * n))
        var d = new Date(at.getFullYear(), at.getMonth() + n, 1)
        d.setDate(Math.min(at.getDate(), new Date(d.getFullYear(), d.getMonth() + 1, 0).getDate()))
        go(iso(d))
    }
    function fresh(onDay, from, to) {
        var f = from === undefined ? 540 : from
        sheet.begin({ day: onDay || day, endDay: onDay || day, from: f, to: to || Math.min(1440, f + 60), allDay: false, alarm: 15, repeat: "" })
    }
    function drop(e, only) {
        diary.drop(e.uid, only ? e.began : "")
        say(only || !e.repeats ? "Deleted" : "All of them are deleted", "Undo", function () { diary.undo() })
    }
    function menuFor(item, x, y, e) {
        about = e
        popup(item, x, y, [{ label: "Open", action: "open" }, { separator: true }].concat(e.repeats
            ? [{ label: "Delete only this one", action: "one" }, { label: "Delete all of them", action: "all" }] : [{ label: "Delete", action: "all" }]))
    }
    function carry(e, to) {
        if (to === e.began) return
        diary.move(e.uid, e.began, to)
        say("Moved to " + long_(to), "Undo", function () { diary.undo() })
    }
    function takeIn(path) {
        var f = diary.look(path)
        if (f.no) return say(f.no)
        ask({ title: f.count === 1 ? "Add this event?" : "Add " + f.count + " events?",
              text: f.first.join("\n") + (f.count > f.first.length ? "\nand " + (f.count - f.first.length) + " more" : "")
                    + (f.fresh < f.count ? "\n\n" + (f.count - f.fresh) + " of them are here already, and will be as this file says." : ""),
              buttons: [{ t: "Add", a: "add", solid: true }],
              then: function (a) { if (a) win.say(diary.take(path) || "Added", "Undo", function () { diary.undo() }) } })
    }
    onPicked: function (a) {
        switch (a) {
        case "open": return sheet.begin(diary.one(about.uid, about.began))
        case "one": return drop(about, true)
        case "all": return drop(about, false)
        case "in": return picker.pick({ title: "Add from a file", only: ["ics", "ical", "ifb"], then: function (p) { win.takeIn(p) } })
        case "out": return picker.pick({ title: "Save a copy", save: true, name: "calendar.ics", then: function (p) { var no = diary.give(p); win.say(no || "Saved. Any calendar can open it") } })
        }
    }
    DropArea {
        anchors.fill: parent
        onDropped: function (d) { var p = Desk.toPaths(d.urls); if (p.length) win.takeIn(p[0]) }
    }

    component Key: Shortcut { enabled: !win.modal && !looker.activeFocus }
    Key { sequences: ["Ctrl+N", "N"]; onActivated: win.fresh() }
    Key { sequences: ["T"]; onActivated: win.go(win.today) }
    Key { sequences: ["M"]; onActivated: win.view = "month" }
    Key { sequences: ["W"]; onActivated: win.view = "week" }
    Key { sequences: ["PgDown"]; onActivated: win.step(1) }
    Key { sequences: ["PgUp"]; onActivated: win.step(-1) }
    Key { sequences: ["Left"]; onActivated: win.go(win.plus(win.day, -1)) }
    Key { sequences: ["Right"]; onActivated: win.go(win.plus(win.day, 1)) }
    Key { sequences: ["Up"]; onActivated: win.go(win.plus(win.day, -7)) }
    Key { sequences: ["Down"]; onActivated: win.go(win.plus(win.day, 7)) }
    Key { sequences: ["Return"]; onActivated: win.fresh() }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+F"]; onActivated: looker.focusInput() }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+W"]; onActivated: win.close() }

    component Word: Text {
        color: Theme.accent
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.family: Theme.face; font.pixelSize: Theme.sizeSm
    }

    // ── a small month, and the day ─────────────────────────────
    Item {
        id: side
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 10 }
        width: 236
        Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
        HudField {
            id: looker
            anchors { left: parent.left; right: maker.left; top: parent.top; margins: 10; rightMargin: 6 }
            placeholder: "Search"
            onEdited: function (t) { win.looked = t.trim() }
            onEscaped: { clear(); win.looked = ""; side.forceActiveFocus() }
        }
        ToolButton { id: maker; anchors { right: parent.right; rightMargin: 8; verticalCenter: looker.verticalCenter } glyph: "plus"; tip: "New event  N"; onClicked: win.fresh() }
        MonthGrid {
            id: beside
            anchors { left: parent.left; right: parent.right; top: looker.bottom; margins: 10 }
            chosen: win.day; today: win.today; weekStarts: diary.weekStarts
            onPicked: function (d) { win.go(d) }
            onTurned: function (n) { month = new Date(month.getFullYear(), month.getMonth() + n, 1); busy = diary.days(iso(first), 42) }
        }
        Word {
            id: dayName
            anchors { left: parent.left; right: parent.right; top: beside.bottom; topMargin: 16; leftMargin: 18; rightMargin: 12 }
            text: win.looked ? "Found" : win.day === win.today ? "Today" : win.long_(win.day)
            font.weight: Font.Medium
        }
        ListView {
            id: list
            anchors { left: parent.left; right: parent.right; top: dayName.bottom; bottom: parent.bottom; margins: 6; topMargin: 8 }
            clip: true
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            model: { diary.count; win.shown; return win.looked ? diary.find(win.looked) : diary.days(win.day, 1)[win.day] || [] }
            delegate: Item {
                id: row
                required property var modelData
                readonly property var it: modelData
                width: list.width; height: 50
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { if (win.looked) win.go(row.it.began); else sheet.begin(diary.one(row.it.uid, row.it.began)) } }
                TapHandler { acceptedButtons: Qt.RightButton; onTapped: function (e) { win.menuFor(row, e.position.x, e.position.y, row.it) } }
                Rectangle { anchors.fill: parent; radius: 10; color: over.hovered ? Theme.tint(0.06) : "transparent" }
                Rectangle { x: 12; anchors { top: parent.top; bottom: parent.bottom; topMargin: 11; bottomMargin: 11 } width: 2; color: Theme.accent }
                Word { id: name; x: 24; y: 9; width: parent.width - 34; text: row.it.title; font.weight: Font.Medium }
                Word {
                    x: 24; anchors.top: name.bottom; anchors.topMargin: 3; width: name.width
                    color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                    text: (win.looked ? win.read(row.it.began).toLocaleDateString(Qt.locale("en"), "d MMM yyyy")
                                      : row.it.allDay || row.it.from === 0 && row.it.to === 1440 ? "All day" : win.hour(row.it.from) + " – " + win.hour(row.it.to))
                          + (row.it.place ? "  ·  " + row.it.place : "")
                }
            }
        }
        Word { visible: !list.count; anchors { left: dayName.left; top: dayName.bottom; topMargin: 10 } text: win.looked ? "Nothing has that" : "Nothing"; color: Theme.textMuted }
    }

    // ── the page ───────────────────────────────────────────────
    Item {
        id: page
        anchors { left: side.right; right: parent.right; top: parent.top; bottom: parent.bottom; topMargin: win.top + 4; leftMargin: 10; rightMargin: 10; bottomMargin: 10 }
        readonly property int weeks: 6
        readonly property int gutter: win.view === "week" ? 46 : 0
        readonly property real col: (width - gutter) / 7

        // The days' names, which stay.
        Row {
            id: names
            x: page.gutter
            Repeater {
                model: 7
                Item {
                    id: head
                    required property int index
                    readonly property date on: new Date(win.first.getFullYear(), win.first.getMonth(), win.first.getDate() + index)
                    readonly property bool now: win.view === "week" && win.iso(on) === win.today
                    width: page.col; height: win.view === "week" ? 40 : 24
                    Row {
                        anchors.centerIn: parent
                        spacing: 6
                        Word { anchors.verticalCenter: parent.verticalCenter; text: head.on.toLocaleDateString(Qt.locale("en"), "ddd"); color: Theme.textMuted; font.pixelSize: Theme.sizeXs }
                        Rectangle {
                            visible: win.view === "week"
                            width: 28; height: 28; radius: 14
                            color: head.now ? Theme.accent : "transparent"
                            Word { anchors.centerIn: parent; text: head.on.getDate(); color: head.now ? Theme.paper : Theme.accent; font.pixelSize: Theme.sizeMd }
                        }
                    }
                }
            }
        }

        // A month.
        Item {
            id: month
            visible: win.view === "month"
            anchors { fill: parent; topMargin: names.height }
            readonly property real tall: height / page.weeks
            readonly property int fits: Math.max(1, Math.floor((tall - 30) / 19))
            property string over: ""
            Rectangle { anchors.fill: parent; radius: 12; color: "transparent"; border { width: 1; color: Theme.line } }
            Repeater {
                model: 42
                Item {
                    id: cell
                    required property int index
                    readonly property date on: new Date(win.first.getFullYear(), win.first.getMonth(), win.first.getDate() + index)
                    readonly property string day: win.iso(on)
                    readonly property var all: win.shown[day] || []
                    readonly property bool mine: on.getMonth() === win.at.getMonth()
                    readonly property int most: all.length > month.fits ? month.fits - 1 : all.length
                    x: (index % 7) * page.col; y: Math.floor(index / 7) * month.tall
                    width: page.col; height: month.tall
                    Rectangle { visible: cell.index % 7 > 0; width: 1; height: parent.height; color: Theme.line }
                    Rectangle { visible: cell.index >= 7; width: parent.width; height: 1; color: Theme.line }
                    Rectangle {
                        anchors { fill: parent; margins: 3 }
                        radius: 9
                        color: month.over === cell.day ? Theme.tint(0.12) : cell.day === win.day ? Theme.tint(0.05) : "transparent"
                        border { width: cell.day === win.day ? 1 : 0; color: Theme.hairline }
                    }
                    TapHandler { onTapped: win.go(cell.day); onDoubleTapped: win.fresh(cell.day) }
                    Rectangle {
                        x: 7; y: 6; width: 20; height: 20; radius: 10
                        color: cell.day === win.today ? Theme.accent : "transparent"
                        Word { anchors.centerIn: parent; text: cell.on.getDate(); font.pixelSize: Theme.sizeXs
                               color: cell.day === win.today ? Theme.paper : Theme.accent; opacity: cell.mine || cell.day === win.today ? 1 : 0.35 }
                    }
                    Column {
                        x: 5; y: 29
                        width: parent.width - 10
                        spacing: 2
                        opacity: cell.mine ? 1 : 0.45
                        Repeater {
                            model: cell.all.slice(0, cell.most)
                            Item {
                                id: chip
                                required property var modelData
                                readonly property var it: modelData
                                readonly property bool whole: it.allDay || it.from === 0 && it.to === 1440
                                width: parent.width; height: 17
                                Rectangle {
                                    anchors.fill: parent
                                    radius: 5
                                    color: chip.whole ? Theme.accent : chipOver.hovered ? Theme.tint(0.1) : "transparent"
                                }
                                Row {
                                    anchors { fill: parent; leftMargin: 5; rightMargin: 4 }
                                    spacing: 5
                                    Word { id: hourOf; visible: !chip.whole && page.col > 96; anchors.verticalCenter: parent.verticalCenter; text: win.hour(chip.it.from); color: Theme.textMuted; font.pixelSize: Theme.size2xs }
                                    Word { anchors.verticalCenter: parent.verticalCenter; width: parent.width - (hourOf.visible ? hourOf.width + 5 : 0)
                                           text: chip.it.title; color: chip.whole ? Theme.paper : Theme.accent; font.pixelSize: Theme.sizeXs }
                                }
                                HoverHandler { id: chipOver; cursorShape: Qt.PointingHandCursor }
                                // Pressed, it opens; dragged, it goes to another day.
                                MouseArea {
                                    anchors.fill: parent
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    property point from
                                    property string to: ""
                                    preventStealing: true
                                    onPressed: function (m) { from = Qt.point(m.x, m.y); to = "" }
                                    onPositionChanged: function (m) {
                                        if (!(m.buttons & Qt.LeftButton) || !to && Math.abs(m.x - from.x) + Math.abs(m.y - from.y) < 8) return
                                        var p = mapToItem(month, m.x, m.y), c = Math.floor(p.x / page.col), r = Math.floor(p.y / month.tall)
                                        to = c >= 0 && c < 7 && r >= 0 && r < 6 ? win.plus(win.iso(win.first), r * 7 + c) : cell.day
                                        month.over = to
                                    }
                                    onCanceled: month.over = ""
                                    onReleased: function (m) {
                                        month.over = ""
                                        if (m.button === Qt.RightButton) return win.menuFor(this, m.x, m.y, chip.it)
                                        if (to) { var n = (win.read(to) - win.read(cell.day)) / 864e5; win.carry(chip.it, win.plus(chip.it.began, Math.round(n))) }
                                        else { var e = chip.it; win.go(cell.day); sheet.begin(diary.one(e.uid, e.began)) }
                                    }
                                }
                            }
                        }
                        Word { visible: cell.most < cell.all.length; x: 5; text: (cell.all.length - cell.most) + " more"; color: Theme.textMuted; font.pixelSize: Theme.size2xs }
                    }
                }
            }
        }

        // A week.
        Item {
            id: week
            visible: win.view === "week"
            anchors { fill: parent; topMargin: names.height }
            readonly property int hourTall: 46
            function wholeOf(i) { return (win.shown[win.plus(win.iso(win.first), i)] || []).filter(function (e) { return e.allDay || e.from === 0 && e.to === 1440 }) }
            readonly property int rows: { var n = 0; for (var i = 0; i < 7; i++) n = Math.max(n, wholeOf(i).length); return Math.min(4, n) }
            /** Side by side where they would lie on each other. */
            function laid(day) {
                var all = (win.shown[day] || []).filter(function (e) { return !(e.allDay || e.from === 0 && e.to === 1440) }).sort(function (a, b) { return a.from - b.from || b.to - a.to })
                var out = [], bunch = [], end = -1
                function close() { var n = 0; bunch.forEach(function (b) { n = Math.max(n, b.col + 1) }); bunch.forEach(function (b) { b.of = n; out.push(b) }); bunch = [] }
                all.forEach(function (e) {
                    var to = Math.max(e.to, e.from + 25)
                    if (e.from >= end) close()
                    var taken = bunch.filter(function (b) { return b.to > e.from }).map(function (b) { return b.col }), c = 0
                    while (taken.indexOf(c) >= 0) c++
                    bunch.push({ e: e, from: e.from, to: to, col: c })
                    end = Math.max(bunch.length > 1 ? end : 0, to)
                })
                close()
                return out
            }
            Row {
                id: wholes
                x: page.gutter
                height: week.rows * 20 + (week.rows ? 6 : 0)
                Repeater {
                    model: 7
                    Column {
                        id: dayWhole
                        required property int index
                        width: page.col
                        height: Math.max(1, wholes.height)      // a Row passes over what has no height
                        spacing: 2
                        Repeater {
                            model: week.wholeOf(dayWhole.index).slice(0, 4)
                            Rectangle {
                                id: bar
                                required property var modelData
                                x: 2; width: page.col - 4; height: 18; radius: 5; color: Theme.accent
                                Word { anchors { fill: parent; leftMargin: 6; rightMargin: 4 } verticalAlignment: Text.AlignVCenter; text: bar.modelData.title; color: Theme.paper; font.pixelSize: Theme.sizeXs }
                                HoverHandler { cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: sheet.begin(diary.one(bar.modelData.uid, bar.modelData.began)) }
                                TapHandler { acceptedButtons: Qt.RightButton; onTapped: function (e) { win.menuFor(bar, e.position.x, e.position.y, bar.modelData) } }
                            }
                        }
                    }
                }
            }
            Flickable {
                id: hours
                anchors { left: parent.left; right: parent.right; top: wholes.bottom; bottom: parent.bottom }
                clip: true
                interactive: false
                contentHeight: 24 * week.hourTall + 12
                function toHour(h) { contentY = Math.max(0, Math.min(contentHeight - height, (h - 0.4) * week.hourTall)) }
                Component.onCompleted: Qt.callLater(function () { hours.toHour(8) })
                onHeightChanged: if (contentY > contentHeight - height) contentY = Math.max(0, contentHeight - height)
                WheelHandler { onWheel: function (e) { hours.contentY = Math.max(0, Math.min(hours.contentHeight - hours.height, hours.contentY - (e.pixelDelta.y || e.angleDelta.y * 0.6))) } }
                Repeater {
                    model: 24
                    Item {
                        id: line
                        required property int index
                        y: 6 + index * week.hourTall
                        width: hours.width; height: week.hourTall
                        Rectangle { x: page.gutter; width: parent.width - x; height: 1; color: Theme.line }
                        Word { visible: line.index > 0; width: page.gutter - 8; horizontalAlignment: Text.AlignRight; y: -6; text: Prefs.clock24 ? win.hour(line.index * 60) : (line.index % 12 || 12) + (line.index < 12 ? " am" : " pm"); color: Theme.textMuted; font.pixelSize: Theme.size2xs }
                    }
                }
                Repeater {
                    model: 7
                    Item {
                        id: column
                        required property int index
                        readonly property string day: win.plus(win.iso(win.first), index)
                        x: page.gutter + index * page.col; y: 6
                        width: page.col; height: 24 * week.hourTall
                        function minuteAt(y) { return Math.max(0, Math.min(1440, Math.round(y / week.hourTall * 4) * 15)) }
                        Rectangle { width: 1; height: parent.height; color: Theme.line }
                        Rectangle { visible: column.day === win.day; anchors.fill: parent; color: Theme.tint(0.025) }
                        // Dragged down, it makes one as long as that.
                        MouseArea {
                            id: maker2
                            anchors.fill: parent
                            preventStealing: true
                            property real a: -1
                            property real b: -1
                            readonly property int from: column.minuteAt(Math.min(a, b))
                            readonly property int to: column.minuteAt(Math.max(a, b))
                            onPressed: function (m) { a = b = m.y }
                            onPositionChanged: function (m) { b = m.y }
                            onCanceled: a = b = -1
                            onReleased: function (m) {
                                var drawn = Math.abs(b - a) > 10 && to > from
                                if (drawn) win.fresh(column.day, from, to)
                                else win.go(column.day)
                                a = b = -1
                            }
                            onDoubleClicked: function (m) { win.fresh(column.day, Math.max(0, Math.min(1410, Math.floor(m.y / week.hourTall * 2) * 30))) }
                        }
                        Rectangle {
                            visible: maker2.pressed && Math.abs(maker2.b - maker2.a) > 10
                            x: 2; width: parent.width - 4; radius: 7
                            y: maker2.from / 60 * week.hourTall; height: Math.max(2, (maker2.to - maker2.from) / 60 * week.hourTall)
                            color: Theme.tint(0.14); border { width: 1; color: Theme.accent }
                            Word { x: 6; y: 4; text: win.hour(maker2.from) + " – " + win.hour(maker2.to); font.pixelSize: Theme.size2xs }
                        }
                        Repeater {
                            model: week.laid(column.day)
                            Rectangle {
                                id: block
                                required property var modelData
                                readonly property var e: modelData.e
                                readonly property real each: (page.col - 4) / modelData.of
                                x: 2 + modelData.col * each; width: each - 2
                                y: modelData.from / 60 * week.hourTall + 1
                                height: (modelData.to - modelData.from) / 60 * week.hourTall - 2
                                radius: 7
                                color: Theme.paper
                                border { width: 1; color: blockOver.hovered ? Theme.accent : Theme.hairline }
                                clip: true
                                Rectangle { anchors { fill: parent; margins: 1 } radius: 6; color: Theme.tint(blockOver.hovered ? 0.12 : 0.07) }
                                Rectangle { x: 4; y: 5; width: 2; height: parent.height - 10; color: Theme.accent }
                                Word { id: what; x: 11; y: 4; width: parent.width - 14; text: block.e.title; font.pixelSize: Theme.sizeXs; font.weight: Font.Medium
                                       wrapMode: block.height > 44 ? Text.WordWrap : Text.NoWrap; maximumLineCount: Math.max(1, Math.floor((block.height - 22) / 15)) }
                                Word { visible: block.height > 34; x: 11; anchors.top: what.bottom; width: what.width; text: win.hour(block.e.from) + (block.e.place ? "  " + block.e.place : ""); color: Theme.textMuted; font.pixelSize: Theme.size2xs }
                                HoverHandler { id: blockOver; cursorShape: Qt.PointingHandCursor }
                                MouseArea {
                                    anchors.fill: parent
                                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                                    onClicked: function (m) { if (m.button === Qt.RightButton) win.menuFor(this, m.x, m.y, block.e); else sheet.begin(diary.one(block.e.uid, block.e.began)) }
                                }
                            }
                        }
                        Item {
                            visible: column.day === win.today
                            y: win.minute / 60 * week.hourTall; width: parent.width
                            Rectangle { y: -0.5; width: parent.width; height: 1.5; color: Theme.accent }
                            Rectangle { x: -3; y: -3; width: 7; height: 7; color: Theme.accent }
                        }
                    }
                }
            }
            Scroller { flick: hours; anchors { right: parent.right; rightMargin: -7; top: hours.top; bottom: hours.bottom } }
        }
    }

    chrome: Item {
        anchors.fill: parent
        Text {
            anchors { left: parent.left; leftMargin: side.width + 30; verticalCenter: tools.verticalCenter }
            text: win.at.toLocaleDateString(Qt.locale("en"), "MMMM yyyy")
            color: Theme.accent
            font.family: Theme.face; font.pixelSize: 22; font.weight: Font.Light
        }
        Row {
            id: tools
            anchors { right: parent.right; rightMargin: win.controls + 14; top: parent.top; topMargin: 10 }
            spacing: 8
            HudSegmented { anchors.verticalCenter: parent.verticalCenter; options: [{ v: "month", t: "Month" }, { v: "week", t: "Week" }]; current: win.view; onPicked: function (v) { win.view = v } }
            Capsule {
                ToolButton { glyph: "left"; tip: win.view === "month" ? "Month before" : "Week before"; onClicked: win.step(-1) }
                ToolButton { glyph: "home"; tip: "Today  T"; on: win.day === win.today; onClicked: win.go(win.today) }
                ToolButton { glyph: "right"; tip: win.view === "month" ? "Month after" : "Week after"; onClicked: win.step(1) }
                ToolButton { id: moreKey; glyph: "more"; tip: "Files"; onClicked: win.popup(moreKey, 0, moreKey.height + 6, [
                    { label: "Add from a file…", action: "in" }, { label: "Save a copy…", action: "out", enabled: diary.count > 0 }]) }
            }
        }
    }

    // ── one of them, looked at closely ─────────────────────────
    front: Item {
        anchors.fill: parent
        FocusScope {
            id: sheet
            anchors.fill: parent
            visible: false
            property var it: ({})
            property bool whole: false
            property string from: ""
            property string to: ""
            property string repeat: ""
            property var alarm
            property string dating: ""
            property string why: ""
            property bool only: true
            readonly property bool fresh: !it.uid
            readonly property var alarms: {
                var l = whole ? [[undefined, "No reminder"], [-540, "That day, at 9:00"], [900, "The day before, at 9:00"], [9540, "A week before"]]
                              : [[undefined, "No reminder"], [0, "When it starts"], [5, "5 minutes before"], [15, "15 minutes before"], [30, "30 minutes before"], [60, "An hour before"], [1440, "A day before"]]
                if (alarm !== undefined && !l.some(function (a) { return a[0] === sheet.alarm })) l.push([alarm, alarm + " minutes before"])
                return l.map(function (a) { return { v: a[0] === undefined ? "none" : String(a[0]), t: a[1] } })
            }
            function begin(e) {
                if (!e || !e.day) return
                Host.photograph(win)
                it = e
                whole = !!e.allDay
                from = e.day; to = e.endDay || e.day
                repeat = e.repeat || ""
                alarm = e.alarm === undefined || e.alarm === null ? undefined : e.alarm
                title.text = e.title || ""
                place.text = e.place || ""
                notes.text = e.notes || ""
                start.text = win.hour(e.from)
                end.text = win.hour(e.to)
                dating = ""; why = ""; only = true
                visible = true
                title.focusInput()
            }
            function keep() {
                if (!visible) return        // Enter in a box is heard by the box and by the form
                var a = diary.hour(start.text), b = diary.hour(end.text), name = title.text.trim(), day = from, last = to, all = whole
                if (fresh && !all) {
                    // "Lunch 14:00" says the hour itself.
                    var u = diary.understand(name, from)
                    if (!u.allDay) { name = u.title; a = u.from; b = u.to }
                }
                if (!name) { why = "It needs a name"; return title.focusInput() }
                if (!all && a < 0) { why = "An hour is like 9:30 or 5pm"; return start.focusInput() }
                if (!all && b < 0) { why = "An hour is like 9:30 or 5pm"; return end.focusInput() }
                var no = diary.put({ uid: it.uid || "", began: it.began || "", title: name, place: place.text, notes: notes.text, allDay: all,
                                     day: day, endDay: last, from: a, to: b, repeat: repeat, alarm: alarm }, !fresh && it.repeats && only ? it.began : "")
                if (no) { why = no; return }
                visible = false
                win.go(day)
            }
            function choose(d) {
                var n = Math.round((win.read(to) - win.read(from)) / 864e5)
                if (dating === "from") { from = d; to = win.plus(d, n) }
                else { to = d; if (to < from) from = d }
                dating = ""
            }
            Keys.onEscapePressed: { if (dating) dating = ""; else visible = false }
            Keys.onReturnPressed: keep()
            Rectangle { anchors.fill: parent; color: Theme.veil
                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: function (e) { e.accepted = true } onClicked: sheet.visible = false } }

            component DayKey: Item {
                id: key
                property string which
                property string day
                width: 128; height: Theme.ctrlHeight
                Rectangle { anchors.fill: parent; radius: height / 2; color: sheet.dating === key.which ? Theme.accent : dayOver.hovered ? Theme.tint(0.08) : "transparent"; border { width: 1; color: Theme.hairline } }
                Word { anchors.centerIn: parent; text: win.read(key.day).toLocaleDateString(Qt.locale("en"), "ddd d MMM yyyy"); color: sheet.dating === key.which ? Theme.paper : Theme.accent; font.pixelSize: Theme.sizeXs }
                HoverHandler { id: dayOver; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { little.month = win.read(key.day); sheet.dating = sheet.dating === key.which ? "" : key.which } }
            }
            Item {
                width: 404; height: form.implicitHeight + 40
                anchors.centerIn: parent
                Glass { radius: 20; clarity: 0.3 }
                MouseArea { anchors.fill: parent }
                Column {
                    id: form
                    x: 20; y: 20
                    width: parent.width - 40
                    spacing: 14
                    HudField { id: title; width: parent.width; placeholder: sheet.fresh ? "Name, or “Lunch with Ana 14:00”" : "Name"; maximumLength: 200; onAccepted: sheet.keep(); onEscaped: sheet.visible = false }
                    Item {
                        width: parent.width; height: 22
                        Word { anchors.verticalCenter: parent.verticalCenter; text: "All day" }
                        HudToggle { anchors.right: parent.right; on: sheet.whole; onToggled: { sheet.whole = !sheet.whole; sheet.alarm = sheet.whole ? undefined : 15 } }
                    }
                    Row {
                        spacing: 8
                        DayKey { which: "from"; day: sheet.from }
                        HudField { id: start; visible: !sheet.whole; width: 84; onAccepted: sheet.keep(); onEscaped: sheet.visible = false }
                        Word { visible: sheet.whole; height: Theme.ctrlHeight; verticalAlignment: Text.AlignVCenter; text: "to"; color: Theme.textMuted }
                        DayKey { visible: sheet.whole; which: "to"; day: sheet.to }
                        Word { visible: !sheet.whole; height: Theme.ctrlHeight; verticalAlignment: Text.AlignVCenter; text: "to"; color: Theme.textMuted }
                        HudField { id: end; visible: !sheet.whole; width: 84; onAccepted: sheet.keep(); onEscaped: sheet.visible = false }
                    }
                    DayKey { visible: !sheet.whole && sheet.to !== sheet.from; which: "to"; day: sheet.to }
                    MonthGrid {
                        id: little
                        visible: sheet.dating !== ""
                        width: parent.width
                        chosen: sheet.dating === "to" ? sheet.to : sheet.from; today: win.today; weekStarts: diary.weekStarts
                        onPicked: function (d) { sheet.choose(d) }
                        onTurned: function (n) { month = new Date(month.getFullYear(), month.getMonth() + n, 1) }
                    }
                    Row {
                        spacing: 8
                        HudDropdown {
                            width: 178
                            enabled: sheet.fresh || !sheet.it.repeats || !sheet.only
                            options: [{ v: "", t: "Once" }, { v: "daily", t: "Every day" }, { v: "weekdays", t: "Every weekday" }, { v: "weekly", t: "Every week" }, { v: "fortnight", t: "Every two weeks" },
                                      { v: "monthly", t: "Every month" }, { v: "yearly", t: "Every year" }].concat(sheet.it.repeat === "other" ? [{ v: "other", t: "As it came" }] : [])
                            current: sheet.repeat
                            onPicked: function (v) { sheet.repeat = v }
                        }
                        HudDropdown { width: 178; options: sheet.alarms; current: sheet.alarm === undefined ? "none" : String(sheet.alarm); onPicked: function (v) { sheet.alarm = v === "none" ? undefined : Number(v) } }
                    }
                    HudField { id: place; width: parent.width; placeholder: "Place"; maximumLength: 300; onAccepted: sheet.keep(); onEscaped: sheet.visible = false }
                    HudField { id: notes; width: parent.width; placeholder: "Notes"; maximumLength: 4000; onAccepted: sheet.keep(); onEscaped: sheet.visible = false }
                    HudSegmented { visible: !sheet.fresh && !!sheet.it.repeats; options: [{ v: "one", t: "Only this one" }, { v: "all", t: "All of them" }]; current: sheet.only ? "one" : "all"; onPicked: function (v) { sheet.only = v === "one" } }
                    Word { visible: sheet.why !== ""; width: parent.width; text: sheet.why; wrapMode: Text.Wrap }
                    Item {
                        width: parent.width; height: Theme.ctrlHeight
                        HudButton { visible: !sheet.fresh; text: "Delete"; danger: true; onClicked: { sheet.visible = false; win.drop(sheet.it, !!sheet.it.repeats && sheet.only) } }
                        Row {
                            anchors.right: parent.right
                            spacing: 8
                            HudButton { variant: "ghost"; text: "Cancel"; onClicked: sheet.visible = false }
                            HudButton { variant: "solid"; text: "Done"; onClicked: sheet.keep() }
                        }
                    }
                }
            }
        }
        FilePicker { id: picker; anchors.fill: parent }
    }
}
