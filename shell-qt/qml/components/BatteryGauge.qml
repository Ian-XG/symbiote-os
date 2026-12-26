import QtQuick
import QtQuick.Shapes
import Symbiote

/* The battery, drawn rather than spelled out.
 *
 * It used to be the digits "77%" in grey next to the clock, which reads the
 * same at 77% and at 7% — the one moment the number matters is the one moment
 * it does not stand out. Here the cell fills and drains, the reading is
 * reversed out of a black bar once it is low, and charging is a bolt rather than a
 * word buried in a tooltip nobody opens. */
Item {
    id: root

    property int percent: 100
    property bool charging: false
    property bool present: true
    /** Time to empty or to full, straight from UPower. Empty when unknown. */
    property string remaining: ""
    property bool showLabel: true

    readonly property bool low: percent <= 20 && !charging
    readonly property bool critical: percent <= 10 && !charging

    readonly property color tint: Theme.accent

    implicitWidth: cell.width + cap.width + (showLabel ? label.width + 6 : 0)
    implicitHeight: 14

    Rectangle {
        id: cell
        width: 22
        height: 10
        anchors.verticalCenter: parent.verticalCenter
        color: "transparent"
        border.width: 1
        border.color: root.tint

        // Charge level. Inset by the border so it never overlaps it.
        Rectangle {
            x: 2
            anchors.verticalCenter: parent.verticalCenter
            height: parent.height - 4
            width: Math.max(1, (parent.width - 4) * Math.max(0, Math.min(100, root.percent)) / 100)
            color: root.tint
            opacity: root.charging ? 0.45 : 1
            Behavior on width { NumberAnimation { duration: Theme.durMed
                                                  easing.type: Easing.OutCubic } }

            /* Charging reads as motion, not as a static colour: the fill
               breathes while power is going in. */
            SequentialAnimation on opacity {
                running: root.charging && Prefs.motionOn
                loops: Animation.Infinite
                NumberAnimation { to: 0.8; duration: 1100; easing.type: Easing.InOutSine }
                NumberAnimation { to: 0.3; duration: 1100; easing.type: Easing.InOutSine }
            }
        }

        // Bolt, drawn over the fill so it stays legible at any level.
        Shape {
            anchors.fill: parent
            visible: root.charging
            ShapePath {
                strokeColor: Theme.bgVoid
                strokeWidth: 2.5
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathPolyline {
                    path: [Qt.point(12, 1), Qt.point(9, 5),
                           Qt.point(13, 5), Qt.point(10, 9)]
                }
            }
            ShapePath {
                strokeColor: Theme.accent
                strokeWidth: 1
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                joinStyle: ShapePath.RoundJoin
                PathPolyline {
                    path: [Qt.point(12, 1), Qt.point(9, 5),
                           Qt.point(13, 5), Qt.point(10, 9)]
                }
            }
        }
    }

    // Terminal nub.
    Rectangle {
        id: cap
        anchors { left: cell.right; verticalCenter: parent.verticalCenter }
        width: 2
        height: 4
        color: root.tint
    }

    StateTag {
        id: label
        visible: root.showLabel
        anchors { left: cap.right; leftMargin: 6; verticalCenter: parent.verticalCenter }
        text: root.present ? root.percent + "%" : "AC"
        state_: root.critical ? "critical" : root.low ? "attention" : "ok"
    }
}
