import QtQuick
import Symbiote

/* One metric: what it is, how much, the detail, and a level bar.
 *
 * The order matters and it used to be wrong. Code, value and label were all
 * set at the same 8px, so there was no hierarchy at all -- three pieces of
 * text differing only in colour. Worse, the label sat on its own line *below*
 * the row holding the value, so the two halves of a single fact ("processor"
 * and "10%") were split across two lines and two ends of the panel. Reading
 * one meter meant three eye movements.
 *
 * A readout on a HUD is glanced at, not studied. The number is the thing being
 * looked for, so it is the largest and it sits on the same baseline as the
 * name of what it measures. The detail line -- core count, capacity -- is
 * context and goes quiet underneath.
 */
Item {
    id: root

    property string code: ""
    property string label: ""
    property string value: ""
    /** 0..100. Drawn as a row of ticks, the filled part twice as thick. */
    property real level: 0
    property int segments: 24
    property bool critical: false
    property bool compact: true
    /* False when there is no reading at all -- no sensor, no such device.
     * "No sensor" was drawn in the same ink as "41°C" and sat over a
     * full eight-segment meter reading zero, so an absent sensor looked like a
     * cold one: a healthy number and a bar at the bottom of its range. An
     * absence is not a measurement and should not be dressed as one. */
    property bool known: true

    readonly property color tint: critical ? Theme.alert : Theme.accent

    implicitHeight: col.implicitHeight
    width: parent ? parent.width : 200

    Column {
        id: col
        width: parent.width
        spacing: 2

        // Name and number, one baseline. The pair that is actually read.
        Item {
            width: parent.width
            height: Math.max(nameText.implicitHeight, valueText.implicitHeight)

            Text {
                id: nameText
                anchors { left: parent.left; verticalCenter: valueText.verticalCenter }
                text: root.label
                color: root.critical ? Theme.alert : Theme.textBody
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
            }
            StateTag {
                id: valueText
                anchors { right: parent.right; top: parent.top }
                text: root.value
                state_: !root.known ? "idle" : root.critical ? "critical" : "ok"
            }
        }

        // Context, and quiet about it.
        Text {
            width: parent.width
            visible: root.code !== ""
            text: root.code
            color: Theme.textMuted
            font.family: Theme.face
            font.pixelSize: Theme.size2xs
            elide: Text.ElideRight
        }

        Row {
            width: parent.width
            visible: root.known
            spacing: (root.width - root.segments) / (root.segments - 1)
            topPadding: 2
            Repeater {
                model: root.segments
                Rectangle {
                    required property int index
                    readonly property bool on: index < Math.round(root.level / 100 * root.segments)
                    width: 1
                    height: 6
                    color: on ? Theme.accent : Theme.tint(0.18)
                    // The empty ticks stay on the board, so what is filled is
                    // read as a share of something.
                    Rectangle {
                        visible: parent.on
                        x: 0; y: 0; width: 2; height: parent.height
                        color: Theme.accent
                    }
                }
            }
        }
    }
}
