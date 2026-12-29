import QtQuick
import Symbiote

/* A slider you can actually aim at.
 *
 * The one in the media popup was 3px of track with a 3px handle and a hit area
 * the height of the track, which on a trackpad is a game rather than a control.
 * This one has a 20px grab band, keyboard steps, a wheel, and it commits
 * continuously while dragging so the value under your finger is the value the
 * system has.
 *
 * Still not QtQuick.Controls: pulling in the control set and restyling it costs
 * more than the ninety lines it would save, and every other control here is
 * drawn in the same vocabulary.
 */
Item {
    id: sl

    property string label: ""
    property int value: 0
    property int minimum: 0
    property int maximum: 100
    property int step: 5
    property string suffix: "%"
    property bool enabled: true

    /* The control has nothing to control — no audio device, no backlight.
       Distinct from disabled, and it says which rather than showing a dead
       slider at zero that looks like a setting somebody chose. */
    property bool absent: false
    property string absentText: ""

    /** Struck through and greyed, without pretending the value changed. */
    property bool muted: false

    /** Anything to put at the right of the label row — a mute button, usually. */
    default property alias trailing: trailingHolder.data

    signal moved(int v)

    readonly property bool live: enabled && !absent
    readonly property real fraction: {
        var span = Math.max(1, maximum - minimum)
        return Math.max(0, Math.min(1, (value - minimum) / span))
    }

    implicitHeight: 44
    height: implicitHeight

    function commitAt(px) {
        var f = Math.max(0, Math.min(1, px / Math.max(1, track.width)))
        var v = Math.round(minimum + f * (maximum - minimum))
        // Snap to the step so dragging produces round numbers, not 63%.
        v = Math.round(v / sl.step) * sl.step
        v = Math.max(sl.minimum, Math.min(sl.maximum, v))
        if (v !== sl.value)
            sl.moved(v)
    }

    function nudge(delta) {
        var v = Math.max(sl.minimum, Math.min(sl.maximum, sl.value + delta))
        if (v !== sl.value)
            sl.moved(v)
    }

    // ── label row ──────────────────────────────────────────────
    Text {
        id: slLabel
        anchors.left: parent.left
        text: sl.label
        color: sl.absent ? Theme.textMuted : Theme.accent
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
    }

    Row {
        anchors { right: parent.right; verticalCenter: slLabel.verticalCenter }
        spacing: Theme.space3

        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: sl.absent ? sl.absentText
                : sl.value + sl.suffix
            color: sl.muted || sl.absent ? Theme.textMuted : Theme.textBody
            font.strikeout: sl.muted
            font.family: Theme.face
            font.pixelSize: Theme.sizeXs
        }
        Item {
            id: trailingHolder
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width
            height: childrenRect.height
        }
    }

    // ── track ──────────────────────────────────────────────────
    Item {
        id: track
        anchors { left: parent.left; right: parent.right; top: slLabel.bottom; topMargin: 14 }
        height: 20

        /* A ruler rather than a rail: the part behind the handle stands taller,
           so the setting is legible as a proportion and as a position. With
           nothing to control it fades to almost nothing, which is the point. */
        Repeater {
            model: 61
            Rectangle {
                required property int index
                readonly property real at: index / 60
                readonly property bool on: !sl.absent && at <= sl.fraction
                x: Math.round(at * (track.width - 1))
                width: 1
                height: on ? 12 : (index % 15 === 0 ? 8 : 5)
                y: (track.height - height) / 2
                color: on ? (sl.muted ? Theme.textMuted : Theme.accent)
                          : Theme.tint(sl.absent ? 0.08 : 0.30)
            }
        }

        Rectangle {
            visible: sl.activeFocus
            anchors.centerIn: handle
            width: 13; height: 26; radius: 5
            color: "transparent"
            border.width: 1; border.color: Theme.accent
        }
        // The handle.
        Rectangle {
            id: handle
            visible: !sl.absent
            width: 5
            height: grab.pressed ? 22 : hover.hovered || sl.activeFocus ? 20 : 16
            anchors.verticalCenter: parent.verticalCenter
            x: (track.width - width) * sl.fraction
            color: sl.muted ? Theme.textMuted : Theme.accent
            // No animation while dragging: it must track the finger, not chase it.
            Behavior on x {
                enabled: !grab.pressed && Prefs.motionOn
                NumberAnimation { duration: Prefs.dur(Theme.durFast) }
            }
            Behavior on height { NumberAnimation { duration: Prefs.dur(Theme.durInstant) } }
        }

        HoverHandler { id: hover; enabled: sl.live; cursorShape: Qt.PointingHandCursor }

        MouseArea {
            id: grab
            anchors.fill: parent
            enabled: sl.live
            // Dragging and clicking are the same gesture.
            onPressed: function (mouse) { sl.forceActiveFocus(); sl.commitAt(mouse.x) }
            onPositionChanged: function (mouse) { if (pressed) sl.commitAt(mouse.x) }
            onWheel: function (wheel) {
                sl.nudge(wheel.angleDelta.y > 0 ? sl.step : -sl.step)
            }
        }
    }

    // Arrow keys, once it has been clicked or reached with Tab: the only way to
    // set an exact value without a mouse.
    activeFocusOnTab: live
    Keys.onLeftPressed: sl.nudge(-sl.step)
    Keys.onRightPressed: sl.nudge(sl.step)
}
