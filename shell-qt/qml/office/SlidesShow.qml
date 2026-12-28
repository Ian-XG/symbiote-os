import QtQuick
import QtQuick.Window
import Symbiote
import Symbiote.Parts as Parts

/* The show: one window with nothing but the slide, and another for whoever is
   talking, with the notes, what comes next and how long it has been. */
Item {
    id: root
    property var deck
    property bool running: false
    onRunningChanged: Host.stayAwake(running, "A presentation is being shown")
    property int at: 0
    property int before: -1
    property real t: 1                      // of the way from `before` to `at`
    property string kind: "cut"
    property int side: 0
    property string veil: ""                // "black", "white", or "end"
    property string tool: ""                // "laser", "pen"
    property string digits: ""
    property bool notes: false
    property double since: 0
    property int seconds: 0
    property var ink: ({})                  // what was drawn on each slide
    readonly property int after: running ? deck.beyond(at, 1) : -1
    readonly property string words: running ? deck.notesOf(at) : ""
    signal over(int slide)
    property alias screenItem: face
    property alias deskItem: talk

    function begin(from, withNotes) {
        var first = deck.beyond(from - 1, 1)
        if (first < 0) first = deck.beyond(-1, 1)
        if (first < 0) return "All slides are hidden"
        before = -1; at = first; t = 1; veil = ""; tool = ""; digits = ""; ink = ({})
        since = Date.now(); seconds = 0
        // The other screen is the one people look at.
        var all = Qt.application.screens
        notes = withNotes || all.length > 1
        if (all.length > 1) stage.screen = all[1]
        running = true
        stage.showFullScreen()
        stage.requestActivate()
        face.forceActiveFocus()
        if (notes) { desk.show(); if (all.length > 1) desk.requestActivate() }
        arm()
        return ""
    }
    function end() {
        if (!running) return
        running = false
        auto.stop(); run.stop()
        stage.hide(); desk.hide()
        over(at)
    }
    function go(to, still) {
        if (to < 0 || to >= deck.count) return
        run.stop()
        var p = deck.passing(to)
        // Back is only back: nobody wants to see it all again.
        var ms = still || to === at ? 0 : Prefs.dur(p.ms || 0)
        before = at; at = to; veil = ""
        kind = ms > 0 ? p.kind : "cut"; side = p.from || 0
        board.requestPaint()
        if (ms > 0) { t = 0; run.duration = ms; run.start() } else { t = 1; before = -1 }
        arm()
    }
    function arm() { var p = deck.passing(at); auto.stop(); if (p.after > 0) { auto.interval = Math.max(200, p.after); auto.start() } }
    function next() {
        if (run.running) { run.stop(); t = 1; before = -1; return }
        if (veil === "end") return end()
        if (veil) { veil = ""; return }
        var n = deck.beyond(at, 1)
        if (n < 0) { veil = "end"; auto.stop() } else go(n)
    }
    function back() {
        if (veil) { veil = ""; return }
        var n = deck.beyond(at, -1)
        if (n >= 0) go(n, true)
    }
    function follow(url) {
        if (url.indexOf("slide:") === 0) go(parseInt(url.slice(6)))
        // Only the web and mail: a deck has no business starting a program.
        else if (/^(https?:\/\/|mailto:)/i.test(url)) Qt.openUrlExternally(url)
    }
    function key(e) {
        e.accepted = true
        if (e.text >= "0" && e.text <= "9" && e.text.length === 1) { digits = (digits + e.text).slice(-4); return }
        var n = digits; digits = ""
        switch (e.key) {
        case Qt.Key_Return: case Qt.Key_Enter: if (n) go(Math.max(0, Math.min(deck.count, parseInt(n)) - 1), true); else next(); break
        case Qt.Key_Right: case Qt.Key_Down: case Qt.Key_Space: case Qt.Key_PageDown: case Qt.Key_N: case Qt.Key_MediaNext: next(); break
        case Qt.Key_Left: case Qt.Key_Up: case Qt.Key_Backspace: case Qt.Key_PageUp: case Qt.Key_P: case Qt.Key_MediaPrevious: back(); break
        case Qt.Key_Home: go(deck.beyond(-1, 1), true); break
        case Qt.Key_End: go(deck.beyond(deck.count, -1), true); break
        case Qt.Key_B: case Qt.Key_Period: veil = veil === "black" ? "" : "black"; break
        case Qt.Key_W: case Qt.Key_Comma: veil = veil === "white" ? "" : "white"; break
        case Qt.Key_L: tool = tool === "laser" ? "" : "laser"; break
        case Qt.Key_D: tool = tool === "pen" ? "" : "pen"; break
        case Qt.Key_E: { var k = ink; delete k[at]; ink = k; board.requestPaint(); break }
        case Qt.Key_S: notes = !notes; if (notes) desk.show(); else desk.hide(); stage.requestActivate(); break
        case Qt.Key_F5: case Qt.Key_Escape: if (!n) end(); break
        default: e.accepted = false
        }
    }
    NumberAnimation { id: run; target: root; property: "t"; from: 0; to: 1; easing.type: root.kind === "fade" ? Easing.Linear : Easing.InOutCubic; onFinished: root.before = -1 }
    Timer { id: auto; onTriggered: root.next() }
    Timer { interval: 500; repeat: true; running: root.running; onTriggered: root.seconds = (Date.now() - root.since) / 1000 }

    Window {
        id: stage
        title: "Slides"
        color: "black"
        width: 960; height: 540
        flags: Qt.Window | Qt.FramelessWindowHint
        onClosing: root.end()

        Item {
            id: face
            anchors.fill: parent
            focus: true
            Keys.onPressed: function (e) { root.key(e) }

            Item {
                id: box
                readonly property real k: Math.min(face.width / root.deck.slideWidth, face.height / root.deck.slideHeight)
                width: Math.round(root.deck.slideWidth * k); height: Math.round(root.deck.slideHeight * k)
                anchors.centerIn: parent
                clip: true
                readonly property int dx: root.side === 0 ? 1 : root.side === 2 ? -1 : 0
                readonly property int dy: root.side === 1 ? 1 : root.side === 3 ? -1 : 0
                readonly property bool push: root.kind === "push"
                Parts.DeckSlide {           // what was there
                    deck: root.deck; wait: true
                    visible: root.running && root.before >= 0 && root.kind !== "morph"
                    index: root.before
                    width: box.width; height: box.height
                    x: box.push ? -box.dx * box.width * root.t : 0
                    y: box.push ? -box.dy * box.height * root.t : 0
                }
                Parts.DeckSlide {           // what is, or is coming
                    deck: root.deck; wait: true
                    visible: root.running && !(root.before >= 0 && root.kind === "morph")
                    index: root.at
                    width: box.width; height: box.height
                    x: box.push ? box.dx * box.width * (1 - root.t) : 0
                    y: box.push ? box.dy * box.height * (1 - root.t) : 0
                    opacity: root.kind === "fade" ? root.t : 1
                }
                Parts.DeckSlide {
                    deck: root.deck; wait: true
                    visible: root.running && root.before >= 0 && root.kind === "morph"
                    from: visible ? root.before : -1
                    index: root.at
                    t: root.t
                    width: box.width; height: box.height
                }
                // The next one is made ready while this one is looked at.
                Parts.DeckSlide { deck: root.deck; visible: root.after >= 0 && root.t === 1; opacity: 0.001; index: root.after; width: box.width; height: box.height; z: -1 }

                Canvas {
                    id: board
                    anchors.fill: parent
                    onPaint: {
                        var c = getContext("2d")
                        c.clearRect(0, 0, width, height)
                        c.lineCap = "round"; c.lineJoin = "round"; c.lineWidth = Math.max(2, width / 320)
                        var all = root.ink[root.at] || []
                        for (var i = 0; i < all.length; i++) {
                            var s = all[i]
                            // Pale around, so that it is seen on whatever is behind.
                            for (var pass = 0; pass < 2; pass++) {
                                c.strokeStyle = pass ? "#e63c28" : "rgba(255,255,255,0.65)"
                                c.lineWidth = Math.max(2, width / 320) * (pass ? 1 : 1.9)
                                c.beginPath()
                                for (var k = 0; k < s.length; k++) k ? c.lineTo(s[k][0] * width, s[k][1] * height) : c.moveTo(s[k][0] * width, s[k][1] * height)
                                c.stroke()
                            }
                        }
                    }
                }
            }
            Rectangle {
                anchors.fill: parent
                visible: root.veil !== ""
                color: root.veil === "white" ? "white" : "black"
                Text { visible: root.veil === "end"; anchors.centerIn: parent; text: "The end. Once more to leave."; color: "#6a6a6a"; font.family: Theme.face; font.pixelSize: 13 }
            }
            MouseArea {
                id: hand
                anchors.fill: parent
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                hoverEnabled: true
                property bool still: true
                property real sx: 0
                property real sy: 0
                cursorShape: root.tool === "laser" || still ? Qt.BlankCursor : root.tool === "pen" ? Qt.CrossCursor : url !== "" ? Qt.PointingHandCursor : Qt.ArrowCursor
                property string url: ""
                function place(m) { var p = mapToItem(box, m.x, m.y); return [p.x / box.width, p.y / box.height] }
                function linked(m) { var p = place(m); return root.deck.linkAt(root.at, p[0] * root.deck.slideWidth, p[1] * root.deck.slideHeight) }
                onPositionChanged: function (m) {
                    if (Math.abs(m.x - sx) + Math.abs(m.y - sy) < 3) return
                    sx = m.x; sy = m.y
                    still = false; rest.restart()
                    if (pressed && root.tool === "pen") {
                        var all = root.ink; all[root.at][all[root.at].length - 1].push(place(m)); root.ink = all; board.requestPaint()
                    } else if (!root.tool) url = linked(m)
                }
                onPressed: function (m) {
                    if (root.tool !== "pen" || m.button !== Qt.LeftButton) return
                    var all = root.ink; (all[root.at] = all[root.at] || []).push([place(m)]); root.ink = all
                }
                onClicked: function (m) {
                    face.forceActiveFocus()
                    if (root.tool === "pen") return
                    if (m.button === Qt.RightButton) return root.back()
                    var u = root.veil ? "" : linked(m)
                    if (u) root.follow(u); else root.next()
                }
                onWheel: function (w) { if (settle.running) return; settle.start(); w.angleDelta.y < 0 ? root.next() : root.back() }
                Timer { id: settle; interval: 260 }
                Timer { id: rest; interval: 1800; onTriggered: hand.still = true }
            }
            Rectangle {
                visible: root.tool === "laser" && hand.containsMouse
                x: hand.mouseX - width / 2; y: hand.mouseY - height / 2
                width: 26; height: 26; radius: 13
                color: "#44ff2a12"
                Rectangle { anchors.centerIn: parent; width: 12; height: 12; radius: 6; color: "#ff2a12"; border.width: 1.5; border.color: "#ffd9d2" }
            }
            Rectangle {
                visible: root.digits !== ""
                anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 40 }
                width: num.width + 36; height: 40; radius: 20; color: "#e6000000"
                Text { id: num; anchors.centerIn: parent; text: "Slide " + root.digits; color: "white"; font.family: Theme.face; font.pixelSize: 15 }
            }
        }
    }

    Window {
        id: desk
        title: "Slides – notes"
        width: 1040; height: 660
        color: "#111111"
        onClosing: root.notes = false
        Item {
            id: talk
            anchors.fill: parent
            focus: true
            property int size: 20
            Keys.onPressed: function (e) { root.key(e) }
            function clock(s) { var m = Math.floor(s / 60), x = Math.floor(s % 60); return (m < 10 ? "0" : "") + m + ":" + (x < 10 ? "0" : "") + x }
            component Quiet: Text { color: "#8a8a8a"; font.family: Theme.face; font.pixelSize: 12 }
            component Press: Rectangle {
                id: press
                property string word
                signal clicked()
                width: label.width + 28; height: 34; radius: 17
                color: over.hovered ? "#333333" : "#222222"
                Text { id: label; anchors.centerIn: parent; text: press.word; color: "white"; font.family: Theme.face; font.pixelSize: 12 }
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: { press.clicked(); talk.forceActiveFocus() } }
            }
            Item {
                id: left
                anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 24 }
                width: parent.width * 0.6
                Row {
                    id: times
                    spacing: 18
                    Text { text: talk.clock(root.seconds); color: "white"; font.family: Theme.face; font.pixelSize: 30; font.weight: Font.Light
                           TapHandler { onTapped: { root.since = Date.now(); root.seconds = 0 } } }
                    Quiet { anchors.verticalCenter: parent.verticalCenter; text: (root.seconds, Qt.formatTime(new Date(), "hh:mm")) }
                    Quiet { anchors.verticalCenter: parent.verticalCenter; text: "Slide " + (root.at + 1) + " of " + root.deck.count + (root.veil ? "  ·  the screen is dark" : "") }
                }
                Parts.DeckSlide {
                    id: big
                    deck: root.deck; index: root.at
                    visible: root.notes && root.running
                    anchors { top: times.bottom; topMargin: 16 }
                    width: Math.min(parent.width, (parent.height - 120) * root.deck.ratio); height: width / root.deck.ratio
                }
                Row {
                    anchors { top: big.bottom; topMargin: 16 }
                    spacing: 8
                    Press { word: "Back"; onClicked: root.back() }
                    Press { word: "Next"; onClicked: root.next() }
                    Press { word: root.veil === "black" ? "Show" : "Dark"; onClicked: root.veil = root.veil === "black" ? "" : "black" }
                    Press { word: "End"; onClicked: root.end() }
                }
            }
            Item {
                anchors { left: left.right; right: parent.right; top: parent.top; bottom: parent.bottom; margins: 24 }
                Quiet { id: nextly; text: following.index < 0 ? "Nothing after this" : "Next"; height: 38; verticalAlignment: Text.AlignVCenter }
                Parts.DeckSlide {
                    id: following
                    deck: root.deck; index: root.after
                    visible: root.notes && root.running && index >= 0
                    anchors.top: nextly.bottom; anchors.topMargin: 14
                    width: Math.min(parent.width, 340); height: width / root.deck.ratio
                }
                Row {
                    id: sizes
                    anchors { top: following.bottom; topMargin: 18 }
                    spacing: 8
                    Quiet { text: "Notes"; anchors.verticalCenter: parent.verticalCenter }
                    Press { word: "A−"; onClicked: talk.size = Math.max(12, talk.size - 2) }
                    Press { word: "A+"; onClicked: talk.size = Math.min(48, talk.size + 2) }
                }
                Flickable {
                    anchors { top: sizes.bottom; topMargin: 14; left: parent.left; right: parent.right; bottom: parent.bottom }
                    clip: true
                    contentHeight: words.height
                    Text {
                        id: words
                        width: parent.width
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        text: root.words || "No notes for this slide"
                        color: root.words ? "white" : "#6a6a6a"
                        font.family: Theme.face; font.pixelSize: talk.size
                        lineHeight: 1.25
                    }
                }
            }
        }
    }
}
