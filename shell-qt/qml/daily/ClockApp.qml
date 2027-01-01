import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* The hour here and elsewhere, alarms, a stopwatch and timers. What rings is
 * rung by the desktop, so this window can be closed: see src/daily/Ringer.h. */
AppWindow {
    id: win
    width: 760
    height: 600
    minimumWidth: 560
    minimumHeight: 420
    extra: sheet.visible || finder.visible

    property string page: "world"
    /** Now, in ms; it moves as often as the page needs it to. */
    property double now: Date.now()
    /** World: how far from now one is looking, in minutes. */
    property int shift: 0
    readonly property var days: ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"]

    Parts.Clock { id: clock; onFailed: function (why) { win.say(why) } }
    Component.onCompleted: {
        var a = Host.args[0]
        if (["world", "alarms", "stopwatch", "timer"].indexOf(a) >= 0) page = a
    }
    readonly property bool running: clock.watch.began > 0
    readonly property bool counting: clock.timers.some(function (t) { return !t.left && t.ends > win.now })
    Timer {
        interval: win.page === "stopwatch" && win.running ? 40 : win.page === "timer" && win.counting ? 200 : 500
        running: win.visible; repeat: true
        onTriggered: win.now = Date.now()
    }

    function two(n) { return (n < 10 ? "0" : "") + n }
    /** Minutes of a day, as the taskbar would write them. */
    function hour(m) {
        m = ((Math.round(m) % 1440) + 1440) % 1440
        var h = Math.floor(m / 60)
        return Prefs.clock24 ? two(h) + ":" + two(m % 60) : (h % 12 || 12) + ":" + two(m % 60)
    }
    function half(m) { return Prefs.clock24 ? "" : ((Math.floor(m / 60) % 24 + 24) % 24) < 12 ? "am" : "pm" }
    /** ms as 1:02:03, and with `fine` the hundredths. */
    function span(ms, fine) {
        ms = Math.max(0, ms)
        var s = Math.floor(ms / 1000), h = Math.floor(s / 3600)
        return (h ? h + ":" : "") + two(Math.floor(s / 60) % 60) + ":" + two(s % 60) + (fine ? "." + two(Math.floor(ms / 10) % 100) : "")
    }
    function until(at) {
        var m = Math.max(1, Math.round((at - now) / 60000)), d = Math.floor(m / 1440), h = Math.floor(m / 60) % 24
        return "in " + (d ? d + (d === 1 ? " day " : " days ") + (h ? h + " h" : "") : h ? h + " h " + (m % 60 ? m % 60 + " min" : "") : m + " min").trim()
    }
    function repeats(d) {
        var l = d || []
        if (!l.length) return "Once"
        if (l.length === 7) return "Every day"
        var s = l.slice().sort().join("")
        return s === "12345" ? "Weekdays" : s === "67" ? "Weekends" : l.slice().sort().map(function (n) { return win.days[n - 1] }).join(", ")
    }

    component Word: Text {
        color: Theme.accent
        textFormat: Text.PlainText
        elide: Text.ElideRight
        font.family: Theme.face; font.pixelSize: Theme.sizeSm
    }
    component Huge: Text {
        color: Theme.accent
        font.family: Theme.face; font.weight: Font.Thin
    }

    // ── the world ──────────────────────────────────────────────
    Item {
        id: world
        anchors { fill: parent; topMargin: win.top }
        visible: win.page === "world"
        readonly property date here: new Date(win.now + win.shift * 60000)
        readonly property int minute: here.getHours() * 60 + here.getMinutes()

        Column {
            id: big
            anchors { top: parent.top; topMargin: 14; horizontalCenter: parent.horizontalCenter }
            spacing: 0
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                Huge { id: face; text: win.hour(world.minute); font.pixelSize: 92 }
                Huge { visible: text !== ""; anchors.baseline: face.baseline; text: win.half(world.minute); font.pixelSize: 26; font.weight: Font.Light }
                Huge { visible: win.shift === 0; anchors.baseline: face.baseline; text: win.two(world.here.getSeconds()); font.pixelSize: 26; color: Theme.textMuted; font.weight: Font.Light }
            }
            Word {
                anchors.horizontalCenter: parent.horizontalCenter
                color: Theme.textMuted
                text: world.here.toLocaleDateString(Qt.locale("en"), "dddd d MMMM") + "  ·  " + (clock.about(clock.here, win.now).city || "UTC")
                      + (win.shift ? "  ·  " + (win.shift > 0 ? "+" : "−") + Math.floor(Math.abs(win.shift) / 60) + " h" + (win.shift % 60 ? " " + Math.abs(win.shift) % 60 + " min" : "") : "")
            }
        }
        ListView {
            id: cities
            anchors { left: parent.left; right: parent.right; top: big.bottom; bottom: parent.bottom; topMargin: 24; leftMargin: 20; rightMargin: 20; bottomMargin: 1 }
            bottomMargin: 50
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: clock.zones
            /* Each has its day as twenty-four cells, one under the other, so that
               a column is one moment everywhere. Dragged, the moment moves. */
            delegate: Item {
                id: city
                required property string modelData
                readonly property var it: clock.about(modelData, win.now + win.shift * 60000)
                readonly property int at: world.minute + (it.ahead || 0)
                readonly property int day: Math.floor(at / 1440)
                width: cities.width
                height: 74
                HoverHandler { id: over }
                Word {
                    id: cityName
                    x: 2; y: 12
                    width: 170
                    text: city.it.city || city.modelData
                    font.pixelSize: Theme.sizeMd; font.weight: Font.Normal
                }
                Word {
                    x: 2; anchors.top: cityName.bottom; anchors.topMargin: 2
                    width: 170
                    color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                    text: {
                        var a = city.it.ahead || 0, h = Math.floor(Math.abs(a) / 60), m = Math.abs(a) % 60
                        return (a === 0 ? "Same hour" : (a > 0 ? "+" : "−") + h + (m ? ":" + win.two(m) : "") + " h")
                             + (city.day > 0 ? ", tomorrow" : city.day < 0 ? ", yesterday" : "")
                    }
                }
                Item {
                    id: strip
                    anchors { left: parent.left; leftMargin: 184; right: parent.right; rightMargin: 128; top: parent.top; topMargin: 18 }
                    height: 26
                    readonly property real cell: width / 24
                    Repeater {
                        model: 24
                        Rectangle {
                            id: hourCell
                            required property int index
                            readonly property int h: (((index * 60 + (city.it.ahead || 0)) / 60) % 24 + 24) % 24
                            readonly property bool light: h >= 7 && h < 19
                            readonly property bool on: index === Math.floor(world.minute / 60)
                            x: index * strip.cell
                            width: strip.cell - 2
                            height: 26
                            radius: 3
                            color: on ? Theme.accent : light ? "transparent" : Theme.tint(h >= 22 || h < 6 ? 0.2 : 0.09)
                            border { width: on || !light ? 0 : 1; color: Theme.line }
                            Word {
                                anchors.centerIn: parent
                                visible: strip.cell > 15 || hourCell.on
                                text: Math.floor(hourCell.h)
                                color: hourCell.on ? Theme.paper : Theme.textMuted
                                font.pixelSize: 9
                            }
                        }
                    }
                    MouseArea {
                        anchors { fill: parent; topMargin: -8; bottomMargin: -8 }
                        preventStealing: true
                        cursorShape: Qt.PointingHandCursor
                        function go(x) {
                            var d = new Date(win.now), m = Math.max(0, Math.min(1435, Math.round(x / strip.width * 1440 / 15) * 15))
                            win.shift = m - d.getHours() * 60 - d.getMinutes()
                        }
                        onPressed: function (e) { go(e.x) }
                        onPositionChanged: function (e) { go(e.x) }
                        onDoubleClicked: win.shift = 0
                    }
                }
                Huge {
                    id: theirs
                    anchors { right: ends.visible ? ends.left : parent.right; rightMargin: ends.visible ? 4 : 30; verticalCenter: strip.verticalCenter }
                    text: win.hour(city.at)
                    font.pixelSize: 30; font.weight: Font.ExtraLight
                }
                Word { id: ends; visible: !Prefs.clock24; anchors { right: parent.right; rightMargin: 30; baseline: theirs.baseline } text: win.half(city.at); font.pixelSize: Theme.sizeXs; color: Theme.textMuted }
                ToolButton {
                    anchors { right: parent.right; rightMargin: -4; verticalCenter: strip.verticalCenter }
                    visible: over.hovered
                    glyph: "close"; tip: "Remove"
                    onClicked: {
                        var z = city.modelData
                        clock.dropZone(z)
                        win.say("Removed", "Undo", function () { clock.addZone(z) })
                    }
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.rule }
            }
        }
        Scroller { flick: cities; anchors { right: parent.right; rightMargin: 3; top: cities.top; bottom: cities.bottom } }
        Word { visible: !clock.zones.length; anchors.centerIn: cities; color: Theme.textMuted; text: "Add a city to see its hour beside yours" }
    }

    // ── alarms ─────────────────────────────────────────────────
    Item {
        anchors { fill: parent; topMargin: win.top }
        visible: win.page === "alarms"
        ListView {
            id: alarms
            anchors { fill: parent; leftMargin: 20; rightMargin: 20; topMargin: 6; bottomMargin: 1 }
            bottomMargin: 54
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: clock.alarms
            delegate: Item {
                id: alarm
                required property var modelData
                readonly property double rings: { win.now; return clock.rings(modelData) }
                width: alarms.width
                height: 92
                opacity: modelData.on ? 1 : 0.45
                Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durMed) } }
                HoverHandler { id: on }
                Rectangle { anchors { fill: parent; margins: 3 } radius: 12; color: on.hovered ? Theme.tint(0.035) : "transparent" }
                Huge { id: at; x: 14; anchors.verticalCenter: parent.verticalCenter; text: win.hour(alarm.modelData.h * 60 + alarm.modelData.m); font.pixelSize: 50 }
                Word { visible: !Prefs.clock24; anchors { left: at.right; leftMargin: 5; baseline: at.baseline } text: win.half(alarm.modelData.h * 60); color: Theme.textMuted }
                Column {
                    anchors { left: parent.left; leftMargin: 210; right: switches.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Word { width: parent.width; text: alarm.modelData.name || "Alarm"; font.pixelSize: Theme.sizeMd; font.weight: Font.Normal }
                    Word {
                        width: parent.width
                        color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                        text: win.repeats(alarm.modelData.days) + (alarm.rings ? "  ·  " + win.until(alarm.rings) : "")
                    }
                }
                TapHandler { onTapped: sheet.begin(alarm.modelData) }
                HudToggle {
                    id: switches
                    anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    on: alarm.modelData.on && alarm.rings > 0
                    onToggled: clock.turn(alarm.modelData.id, !on)
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.rule }
            }
        }
        Scroller { flick: alarms; anchors { right: parent.right; rightMargin: 3; top: alarms.top; bottom: alarms.bottom } }
        Column {
            visible: !clock.alarms.length
            anchors.centerIn: parent
            spacing: 14
            GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: "alarm" }
            Word { anchors.horizontalCenter: parent.horizontalCenter; text: "No alarms"; font.pixelSize: Theme.sizeLg }
            HudButton { anchors.horizontalCenter: parent.horizontalCenter; variant: "solid"; text: "New alarm"; onClicked: sheet.begin(null) }
        }
    }

    // ── the stopwatch ──────────────────────────────────────────
    Item {
        id: watch
        anchors { fill: parent; topMargin: win.top }
        visible: win.page === "stopwatch"
        readonly property double passed: (clock.watch.kept || 0) + (clock.watch.began > 0 ? Math.max(0, win.now - clock.watch.began) : 0)
        readonly property var laps: clock.watch.laps || []
        /** Each lap by itself, and which was quickest and slowest. */
        readonly property var each: laps.map(function (v, i) { return v - (i ? laps[i - 1] : 0) })
        readonly property int best: each.length > 1 ? each.indexOf(Math.min.apply(null, each)) : -1
        readonly property int worst: each.length > 1 ? each.indexOf(Math.max.apply(null, each)) : -1
        function press() { if (win.running) clock.stopWatch(); else clock.startWatch(); win.now = Date.now() }

        Figures {
            id: dial
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: watch.laps.length ? 18 : parent.height * 0.2 }
            text: win.span(watch.passed, true)
            size: 96
            Behavior on anchors.topMargin { NumberAnimation { duration: Prefs.dur(Theme.durMed); easing.type: Theme.easeOut } }
        }
        Row {
            id: watchKeys
            anchors { horizontalCenter: parent.horizontalCenter; top: dial.bottom; topMargin: 18 }
            spacing: 10
            HudButton {
                text: win.running ? "Lap" : "Reset"
                enabled: win.running || watch.passed > 0
                onClicked: win.running ? clock.lap() : clock.clearWatch()
            }
            HudButton { variant: "solid"; text: win.running ? "Stop" : watch.passed > 0 ? "Go on" : "Start"; onClicked: watch.press() }
        }
        ListView {
            id: lapList
            anchors { horizontalCenter: parent.horizontalCenter; top: watchKeys.bottom; topMargin: 22; bottom: parent.bottom; bottomMargin: 12 }
            width: Math.min(parent.width - 40, 440)
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: watch.each.length
            delegate: Item {
                id: lap
                required property int index
                readonly property int n: watch.each.length - 1 - index       // the last one first
                width: lapList.width
                height: 32
                Word { x: 4; anchors.verticalCenter: parent.verticalCenter; text: "Lap " + (lap.n + 1); color: Theme.textMuted }
                StateTag { x: 84; anchors.verticalCenter: parent.verticalCenter; visible: text !== ""; state_: lap.n === watch.best ? "attention" : "ok"; text: lap.n === watch.best ? "Fastest" : lap.n === watch.worst ? "Slowest" : "" }
                Figures { anchors { right: parent.right; rightMargin: 130; verticalCenter: parent.verticalCenter } text: win.span(watch.each[lap.n] || 0, true); size: Theme.sizeMd; weight: Font.Normal; }
                Figures { anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter } text: win.span(watch.laps[lap.n] || 0, true); size: Theme.sizeMd; weight: Font.Light; color: Theme.textMuted }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.rule }
            }
        }
    }

    // ── timers ─────────────────────────────────────────────────
    Item {
        id: timerPage
        anchors { fill: parent; topMargin: win.top }
        visible: win.page === "timer"
        property int h: 0
        property int m: 5
        property int sec: 0
        readonly property int length: (h * 3600 + m * 60 + sec) * 1000
        function start() { if (length > 0) { clock.startTimer(length, called.text.trim(), tune.current); called.clear(); win.now = Date.now() } }

        Column {
            id: maker
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: clock.timers.length ? 10 : parent.height * 0.13 }
            spacing: 16
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 6
                Wheel { value: timerPage.h; most: 23; word: "h"; onMoved: function (v) { timerPage.h = v } }
                Wheel { value: timerPage.m; most: 59; word: "min"; onMoved: function (v) { timerPage.m = v } }
                Wheel { value: timerPage.sec; most: 59; word: "s"; onMoved: function (v) { timerPage.sec = v } }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 6
                Repeater {
                    model: [1, 3, 5, 10, 15, 25, 45, 60]
                    HudButton {
                        required property int modelData
                        readonly property bool on: timerPage.length === modelData * 60000
                        variant: on ? "solid" : "ghost"
                        text: String(modelData)
                        onClicked: { timerPage.h = Math.floor(modelData / 60); timerPage.m = modelData % 60; timerPage.sec = 0 }
                    }
                }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                HudField { id: called; width: 190; placeholder: "What for"; maximumLength: 60; onAccepted: timerPage.start() }
                HudDropdown { id: tune; width: 110; options: clock.tones.map(function (t) { return { v: t, t: t } }); current: "Glass"; onPicked: function (v) { current = v; clock.play(v) } }
                HudButton { variant: "solid"; text: "Start"; enabled: timerPage.length > 0; onClicked: timerPage.start() }
            }
        }
        ListView {
            id: timers
            anchors { left: parent.left; right: parent.right; top: maker.bottom; bottom: parent.bottom; margins: 20; bottomMargin: 1 }
            bottomMargin: 12
            clip: true
            spacing: 8
            boundsBehavior: Flickable.StopAtBounds
            model: clock.timers
            delegate: Item {
                id: one
                required property var modelData
                readonly property double remains: modelData.left > 0 ? modelData.left : Math.max(0, modelData.ends - win.now)
                readonly property bool held: modelData.left > 0
                readonly property bool over: remains <= 0
                width: timers.width
                height: 70
                Rectangle { anchors.fill: parent; radius: 14; color: Theme.sunk; border { width: 1; color: Theme.line } }
                // What is left, as ink under the figures.
                Item {
                    anchors { fill: parent; margins: 1 }
                    clip: true
                    opacity: one.held ? 0.06 : 0.14
                    ScanFill { radius: 13; level: 0.5; portion: one.over ? 0 : one.remains / one.modelData.length }
                }
                Figures { id: leftOver; x: 18; anchors.verticalCenter: parent.verticalCenter; text: one.over ? "Done" : win.span(Math.ceil(one.remains / 1000) * 1000); size: 36 }
                Column {
                    anchors { left: parent.left; leftMargin: 200; right: keys.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    Word { width: parent.width; text: one.modelData.name || win.span(one.modelData.length); font.weight: Font.Normal }
                    Word {
                        width: parent.width; color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                        text: one.held ? "Held" : (one.over ? "Ended at " : "Until ") + (function () { var d = new Date(one.modelData.ends); return win.hour(d.getHours() * 60 + d.getMinutes()) + " " + win.half(d.getHours() * 60) })().trim()
                    }
                }
                Row {
                    id: keys
                    anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                    spacing: 6
                    HudButton { visible: !one.over; text: one.held ? "Go on" : "Hold"; onClicked: clock.holdTimer(one.modelData.id) }
                    HudButton { visible: one.over; text: "Again"; onClicked: clock.again(one.modelData.id) }
                    ToolButton { anchors.verticalCenter: parent.verticalCenter; glyph: "close"; tip: "Remove"; onClicked: clock.dropTimer(one.modelData.id) }
                }
            }
        }
    }

    // ── the bar ────────────────────────────────────────────────
    chrome: Item {
        anchors.fill: parent
        Capsule {
            id: tabs
            x: 10; y: 10
            pad: 4
            HudSegmented {
                options: [{ v: "world", t: "World" }, { v: "alarms", t: "Alarms" }, { v: "stopwatch", t: "Stopwatch" }, { v: "timer", t: "Timer" }]
                current: win.page
                onPicked: function (v) { win.page = v; win.now = Date.now() }
            }
        }
        HudButton {
            visible: win.page === "world" && win.shift !== 0
            anchors { right: adder.left; rightMargin: 8; verticalCenter: tabs.verticalCenter }
            text: "Back to now"
            onClicked: win.shift = 0
        }
        HudButton {
            id: adder
            visible: win.page === "world" || win.page === "alarms"
            anchors { right: parent.right; rightMargin: win.controls + 14; verticalCenter: tabs.verticalCenter }
            text: win.page === "world" ? "Add a city" : "New alarm"
            onClicked: win.page === "world" ? finder.begin() : sheet.begin(null)
        }
    }

    // ── an alarm, looked at closely ────────────────────────────
    front: Item {
        anchors.fill: parent
        FocusScope {
            id: sheet
            anchors.fill: parent
            visible: false
            property var it: ({})
            property int h: 7
            property int m: 0
            property var on: []
            property string tone: "Glass"
            function begin(alarm) {
                Host.photograph(win)
                var d = new Date()
                it = alarm || {}
                h = alarm ? alarm.h : (d.getHours() + 1) % 24
                m = alarm ? alarm.m : 0
                on = alarm ? (alarm.days || []).slice() : []
                tone = alarm && alarm.tone || "Glass"
                label.text = alarm ? alarm.name || "" : ""
                visible = true
                hours.forceActiveFocus()
            }
            function end() { visible = false; clock.hush() }
            function keep() {
                if (!visible) return        // Enter in the name is heard by the box and by the form
                clock.setAlarm({ id: it.id || "", h: h, m: m, days: on, name: label.text.trim(), tone: tone })
                end()
                win.now = Date.now()
                var mine = clock.alarms.filter(function (a) { return a.h === sheet.h && a.m === sheet.m && a.on })[0]
                if (mine) win.say("Rings " + win.until(clock.rings(mine)))
            }
            Keys.onEscapePressed: end()
            Keys.onReturnPressed: keep()
            Rectangle { anchors.fill: parent; color: Theme.veil
                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: function (e) { e.accepted = true } onClicked: sheet.end() } }
            Item {
                width: 372; height: form.implicitHeight + 40
                anchors.centerIn: parent
                Glass { radius: 20; clarity: 0.3 }
                MouseArea { anchors.fill: parent }
                Column {
                    id: form
                    x: 20; y: 20
                    width: parent.width - 40
                    spacing: 16
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 6
                        Wheel { id: hours; value: sheet.h; most: 23; shownAs: Prefs.clock24 ? "" : String(sheet.h % 12 || 12); word: win.half(sheet.h * 60); onMoved: function (v) { sheet.h = v } }
                        Huge { anchors.verticalCenter: parent.verticalCenter; text: ":"; font.pixelSize: 40 }
                        Wheel { value: sheet.m; most: 59; onMoved: function (v) { sheet.m = v } }
                    }
                    Row {
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 5
                        Repeater {
                            model: 7
                            Rectangle {
                                id: dayKey
                                required property int index
                                readonly property bool lit: sheet.on.indexOf(index + 1) >= 0
                                width: 40; height: 30; radius: 15
                                color: lit ? Theme.accent : dayOver.hovered ? Theme.tint(0.08) : "transparent"
                                border { width: 1; color: lit ? Theme.accent : Theme.hairline }
                                Word { anchors.centerIn: parent; text: win.days[dayKey.index]; color: dayKey.lit ? Theme.paper : Theme.accent; font.pixelSize: Theme.sizeXs; font.weight: Font.Normal }
                                HoverHandler { id: dayOver; cursorShape: Qt.PointingHandCursor }
                                TapHandler { onTapped: { var l = sheet.on.slice(), i = l.indexOf(dayKey.index + 1); if (i < 0) l.push(dayKey.index + 1); else l.splice(i, 1); sheet.on = l } }
                            }
                        }
                    }
                    Word { width: parent.width; horizontalAlignment: Text.AlignHCenter; color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                           text: win.repeats(sheet.on) + ". It rings while the computer is on" }
                    Row {
                        width: parent.width
                        spacing: 8
                        HudField { id: label; width: parent.width - 118; placeholder: "Name"; maximumLength: 60; onAccepted: sheet.keep(); onEscaped: sheet.end() }
                        HudDropdown { width: 110; options: clock.tones.map(function (t) { return { v: t, t: t } }); current: sheet.tone; onPicked: function (v) { sheet.tone = v; clock.play(v) } }
                    }
                    Item {
                        width: parent.width; height: Theme.ctrlHeight
                        HudButton { visible: sheet.it.id !== undefined; text: "Delete"; danger: true
                                    onClicked: { var was = sheet.it; clock.dropAlarm(was.id); sheet.end(); win.say("Alarm deleted", "Undo", function () { clock.setAlarm(was); if (!was.on) clock.turn(was.id, false) }) } }
                        Row {
                            anchors.right: parent.right
                            spacing: 8
                            HudButton { variant: "ghost"; text: "Cancel"; onClicked: sheet.end() }
                            HudButton { variant: "solid"; text: "Done"; onClicked: sheet.keep() }
                        }
                    }
                }
            }
        }
        // ── a city, looked for ─────────────────────────────────
        FocusScope {
            id: finder
            anchors.fill: parent
            visible: false
            property int at: 0
            readonly property var hits: clock.find(where.text)
            function begin() { Host.photograph(win); where.clear(); at = 0; visible = true; where.focusInput() }
            function take(i) { if (hits[i]) { clock.addZone(hits[i].zone); visible = false } }
            Keys.onDownPressed: at = Math.min(hits.length - 1, at + 1)
            Keys.onUpPressed: at = Math.max(0, at - 1)
            Rectangle { anchors.fill: parent; color: Theme.veil
                        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: function (e) { e.accepted = true } onClicked: finder.visible = false } }
            Item {
                width: 372; height: Math.min(parent.height - 60, 400)
                anchors.centerIn: parent
                Glass { radius: 20; clarity: 0.3 }
                MouseArea { anchors.fill: parent }
                HudField { id: where; anchors { left: parent.left; right: parent.right; top: parent.top; margins: 18 } placeholder: "City or country"
                           onEdited: finder.at = 0; onAccepted: finder.take(finder.at); onEscaped: finder.visible = false }
                ListView {
                    id: found
                    anchors { left: parent.left; right: parent.right; top: where.bottom; bottom: parent.bottom; margins: 12 }
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: finder.hits
                    currentIndex: finder.at
                    delegate: Rectangle {
                        id: hit
                        required property var modelData
                        required property int index
                        readonly property bool lit: index === finder.at
                        width: found.width; height: 34; radius: 9
                        color: lit ? Theme.accent : "transparent"
                        Word { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 180; text: hit.modelData.city; color: hit.lit ? Theme.paper : Theme.accent; font.weight: Font.Normal }
                        Word { anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } width: Math.min(implicitWidth, 150); text: hit.modelData.land; color: hit.lit ? Theme.paper : Theme.textMuted; font.pixelSize: Theme.sizeXs }
                        HoverHandler { onHoveredChanged: if (hovered) finder.at = hit.index; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: finder.take(hit.index) }
                    }
                }
                Word { visible: !finder.hits.length; anchors.centerIn: found; color: Theme.textMuted; text: where.text.trim().length < 2 ? "Type where" : "No such place in the list" }
            }
        }
    }

    Shortcut { enabled: !win.modal; sequences: ["Ctrl+1"]; onActivated: win.page = "world" }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+2"]; onActivated: win.page = "alarms" }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+3"]; onActivated: win.page = "stopwatch" }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+4"]; onActivated: win.page = "timer" }
    Shortcut { enabled: !win.modal; sequences: ["Ctrl+N"]; onActivated: { if (win.page === "world") finder.begin(); else if (win.page === "alarms") sheet.begin(null) } }
    Shortcut { enabled: !win.modal && win.page === "stopwatch"; sequences: ["Space"]; onActivated: watch.press() }
    Shortcut { enabled: !win.modal && win.page === "stopwatch" && win.running; sequences: ["L"]; onActivated: clock.lap() }
}
