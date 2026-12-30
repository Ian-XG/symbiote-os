import QtQuick
import Symbiote

/* The button, once.
 *
 * Hovered, it fills with scan lines and its label loses the signal for a
 * moment. Pressed, it throws specks. Anything that cannot be undone sets
 * `hold`: the button is its own countdown and letting go early cancels it,
 * which asks "are you sure" without a second button to press by reflex.
 */
Item {
    id: btn

    property string text: ""
    /** "outline" (default) · "solid" · "ghost" */
    property string variant: "outline"
    property bool danger: false
    property bool enabled: true
    /* Waiting on something. Reads as disabled, but says why: a button that
       greys out with no explanation looks broken rather than busy. */
    property bool busy: false
    property string busyText: ""
    /** Fills whatever it is put in, rather than hugging its label. */
    property bool fill: false
    /** Must be held down to act. */
    property bool hold: false
    readonly property int holdMs: 900

    signal clicked()

    readonly property bool live: enabled && !busy
    readonly property bool lit: live && (hover.hovered || variant === "solid") && !hold

    // Whole pixels, or the last one of the outline is cut off.
    implicitWidth: Math.ceil(label.implicitWidth) + 28
    implicitHeight: Theme.ctrlHeight
    width: fill ? (parent ? parent.width : implicitWidth) : implicitWidth
    height: implicitHeight

    activeFocusOnTab: live
    Keys.onSpacePressed: function (e) { if (live && !hold) fire(); e.accepted = !hold }
    Keys.onReturnPressed: function (e) { if (live && !hold) fire(); e.accepted = !hold }

    function fire() {
        Fx.burst(btn, hold ? 44 : 26)
        btn.clicked()
    }

    HoverHandler {
        id: hover
        enabled: btn.live
        cursorShape: Qt.PointingHandCursor
        onHoveredChanged: if (hovered && Fx.playful) jam.start()
    }
    TapHandler {
        id: tap
        enabled: btn.live
        longPressThreshold: btn.hold ? 60 : -1
        onTapped: if (!btn.hold) btn.fire()
        onPressedChanged: {
            if (!btn.hold) return
            if (pressed) holding.start(); else holding.stop()
            if (!pressed) charge.portion = 0
        }
    }

    // ── held ───────────────────────────────────────────────────
    NumberAnimation {
        id: holding
        target: charge
        property: "portion"
        from: 0; to: 1
        // Not shortened by the motion setting: this is a safety, not a flourish.
        duration: btn.holdMs
        onFinished: { charge.portion = 0; btn.fire() }
    }

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: "transparent"
        border.width: btn.variant === "ghost" ? 0 : 1
        border.color: !btn.live ? Theme.line
                    : hover.hovered || btn.activeFocus ? Theme.accent : Theme.hairline
        Behavior on border.color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
    }
    ScanFill {
        level: btn.lit ? 1 : 0
        Behavior on level { NumberAnimation { duration: Prefs.dur(220); easing.type: Easing.InOutQuad } }
    }
    ScanFill {
        id: charge
        level: 1
        portion: 0
    }

    scale: tap.pressed && !hold && Prefs.motionMoves ? 0.965 : 1
    Behavior on scale { NumberAnimation { duration: Prefs.dur(Theme.durInstant) } }

    // ── the label ──────────────────────────────────────────────
    readonly property string full: btn.busy && btn.busyText ? btn.busyText : btn.text
    property int found: 999
    onFullChanged: found = 999
    Timer {
        id: jam
        interval: 28; repeat: true
        onRunningChanged: if (running) btn.found = 0
        onTriggered: {
            btn.found += Math.max(1, Math.ceil(btn.full.length / 9))
            if (btn.found >= btn.full.length) stop()
        }
    }
    Text {
        id: label
        // Measured whole, so the button does not breathe while it scrambles.
        visible: false
        text: btn.full
        font: shown.font
    }
    Text {
        id: shown
        anchors.centerIn: parent
        text: btn.found >= btn.full.length ? btn.full : Fx.scramble(btn.full, btn.found)
        color: !btn.live ? Theme.textMuted
             : (btn.lit || charge.portion > 0.5) ? Theme.paper : Theme.accent
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
    }

    /* A busy button paces rather than freezes. Without it the only difference
       between "working" and "dead" is a word, and people click again. */
    SequentialAnimation on opacity {
        running: btn.busy && Prefs.motionOn
        loops: Animation.Infinite
        NumberAnimation { to: 0.45; duration: 620; easing.type: Theme.easeStandard }
        NumberAnimation { to: 1.0;  duration: 620; easing.type: Theme.easeStandard }
        onStopped: btn.opacity = 1
    }
}
