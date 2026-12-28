import QtQuick
import QtQuick.Window
import Symbiote

/* The way in, on a system that is installed: the spider, the time, who it is
 * and what they answer. Laid out as the lock screen is, so that the two are the
 * same thing seen from either side. The conversation is in src/Greeter.h. */
Window {
    id: win
    visible: true
    visibility: Window.FullScreen
    color: Theme.bgVoid
    title: "Symbiote sign in"

    readonly property var people: Door.people
    readonly property bool several: people.length > 1
    readonly property bool asking: Door.state === "ask"
    readonly property bool open: Door.state === "open"
    /** Low screens do without the room round the clock. */
    readonly property bool low: height < 640
    property bool seen: false

    function nameOf(who) {
        for (var i = 0; i < people.length; i++)
            if (people[i].name === who) return people[i].full
        return who
    }
    function go() {
        if (open) Door.enter()
        else if (asking) Door.answer(field.text)
    }

    Component.onCompleted: {
        Prefs.loaded = true
        Fx.sparks = sparks
        Fx.dissolve = 1
        if (people.length) Door.choose(people[0].name)
        else nobody.visible = true
    }

    Connections {
        target: Door
        function onRefused() { field.clear(); shake.restart() }
        function onChanged() { if (win.asking || win.open) field.focusInput() }
        function onDone() { leave.start() }
        // symbiote-signin then asks on the console instead.
        function onLost() { Qt.exit(1) }
    }

    Ground {
        id: ground
        anchors.fill: parent
        // As large and as high as in the picture of the lock screen.
        spider.size: 0.8
        spider.centreY: win.height * (win.low ? 0.18 : 0.24)
        spider.load: 0.12
        spider.memory: 0.3
        spider.paused: !Prefs.motionMoves
    }
    HoverHandler {
        onPointChanged: Fx.pointer = point.position
        onHoveredChanged: Fx.pointerInside = hovered
    }
    // Thirty times a second is plenty for a spider that breathes, as on the desktop.
    FrameAnimation {
        property real since: 0
        running: Prefs.motionOn
        onTriggered: {
            since += Math.min(0.1, frameTime)
            if (since < (Fx.sparks.busy ? 0 : 0.03)) return
            Fx.advance(since)
            since = 0
        }
    }
    // Out of the static, and back into it on the way in.
    NumberAnimation {
        target: Fx; property: "dissolve"; from: 1; to: 0
        running: true
        duration: Prefs.dur(900); easing.type: Easing.OutCubic
    }
    SequentialAnimation {
        id: leave
        ParallelAnimation {
            NumberAnimation { target: Fx; property: "dissolve"; to: 1; duration: Prefs.dur(260) }
            NumberAnimation { target: middle; property: "opacity"; to: 0; duration: Prefs.dur(200) }
        }
        ScriptAction { script: Qt.quit() }
    }

    Timer {
        interval: 1000; repeat: true; running: true; triggeredOnStart: true
        onTriggered: middle.now = new Date()
    }

    Column {
        id: middle
        property date now: new Date()
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round(win.height * (win.low ? 0.34 : 0.45))
        width: Math.min(400, win.width - 40)

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: Qt.formatTime(middle.now, "HH:mm")
            color: Theme.accent
            font { family: Theme.face; pixelSize: win.low ? 46 : 64; weight: Theme.weightLarge }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: middle.now.toLocaleDateString(Qt.locale("en_GB"), "dddd d MMMM")
            color: Theme.textMuted
            font { family: Theme.face; pixelSize: Theme.sizeSm }
        }

        Item { width: 1; height: win.low ? 18 : 34 }

        // Who. One person is a name; several are names to choose from.
        Text {
            visible: !win.several && win.people.length > 0
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(implicitWidth, parent.width)
            elide: Text.ElideRight
            text: win.nameOf(Door.who)
            textFormat: Text.PlainText
            color: Theme.accent
            font { family: Theme.face; pixelSize: Theme.sizeMd; weight: Font.Medium }
        }
        ListView {
            id: list
            visible: win.several
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(contentWidth, parent.width)
            height: 30
            orientation: ListView.Horizontal
            spacing: 6
            clip: true
            model: win.people
            boundsBehavior: Flickable.StopAtBounds
            delegate: Item {
                id: one
                required property var modelData
                required property int index
                readonly property bool on: Door.who === modelData.name
                width: Math.min(160, label.implicitWidth + 28)
                height: 30
                activeFocusOnTab: true
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.full
                Accessible.checked: on
                Keys.onSpacePressed: pick()
                Keys.onReturnPressed: pick()
                function pick() {
                    if (!on) { field.clear(); Door.choose(modelData.name) }
                    list.positionViewAtIndex(index, ListView.Contain)
                }
                Rectangle {
                    anchors.fill: parent
                    radius: height / 2
                    color: one.on ? Theme.accent : "transparent"
                    border.width: 1
                    border.color: one.on || over.hovered || one.activeFocus ? Theme.accent : Theme.hairline
                    Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durFast) } }
                }
                Text {
                    id: label
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, parent.width - 24)
                    elide: Text.ElideRight
                    text: one.modelData.full
                    textFormat: Text.PlainText
                    color: one.on ? Theme.paper : Theme.accent
                    font { family: Theme.face; pixelSize: Theme.sizeSm }
                }
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: one.pick() }
            }
        }
        Text {
            id: nobody
            visible: false
            anchors.horizontalCenter: parent.horizontalCenter
            text: "There is no account on this system."
            color: Theme.accent
            font { family: Theme.face; pixelSize: Theme.sizeSm }
        }

        Item { width: 1; height: 14 }

        Row {
            id: line
            visible: win.people.length > 0 && Door.state !== "shut"
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: 8
            property bool secret: true
            transform: Translate { id: nudge }
            SequentialAnimation {
                id: shake
                NumberAnimation { target: nudge; property: "x"; to: -9; duration: Prefs.dur(50) }
                NumberAnimation { target: nudge; property: "x"; to: 8; duration: Prefs.dur(70) }
                NumberAnimation { target: nudge; property: "x"; to: -5; duration: Prefs.dur(60) }
                NumberAnimation { target: nudge; property: "x"; to: 0; duration: Prefs.dur(60) }
            }

            HudField {
                id: field
                visible: !win.open
                width: 270
                implicitHeight: 36
                glass: true
                label: Door.question || "Password"
                password: Door.secret && !win.seen
                onAccepted: win.go()
                // What is being checked is not to be changed under it.
                opacity: Door.state === "wait" || Door.state === "in" ? 0.55 : 1
                Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
                HudButton {
                    visible: Door.secret && field.text !== ""
                    anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                    variant: "ghost"
                    text: win.seen ? "Hide" : "Show"
                    onClicked: { win.seen = !win.seen; field.focusInput() }
                }
            }
            HudButton {
                id: button
                height: 36
                variant: "solid"
                text: win.open ? "Open" : "Sign in"
                busy: Door.state === "wait" || Door.state === "in"
                onClicked: win.go()
                focus: win.open
            }
        }

        Item { width: 1; height: 12 }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: Door.error || (Door.caps && win.asking ? "Caps Lock is on." : "") || Door.note
                  || (win.open ? "No password is set." : " ")
            textFormat: Text.PlainText
            color: Door.error ? Theme.accent : Theme.textMuted
            font { family: Theme.face; pixelSize: Theme.sizeSm; weight: Door.error ? Font.Medium : Theme.weight }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }

    // ── the foot ───────────────────────────────────────────────
    Text {
        anchors { left: parent.left; leftMargin: 26; verticalCenter: feet.verticalCenter }
        visible: Door.keyboard !== ""
        text: "Keyboard  " + Door.keyboard
        color: Theme.textMuted
        font { family: Theme.face; pixelSize: Theme.sizeXs }
    }
    Row {
        id: feet
        anchors { right: parent.right; bottom: parent.bottom; margins: 22 }
        spacing: 8
        HudButton { text: "Restart"; hold: true; onClicked: Door.restart() }
        HudButton { text: "Shut down"; hold: true; onClicked: Door.powerOff() }
    }

    Sparks { id: sparks; anchors.fill: parent }

    // Enter opens where there is nothing to type; typing goes to the field from anywhere.
    Shortcut { sequences: ["Return", "Enter"]; enabled: win.open; onActivated: win.go() }
}
