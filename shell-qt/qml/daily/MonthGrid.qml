import QtQuick
import Symbiote

/* A month of small days to choose one from. */
Column {
    id: root
    /** "2027-01-05" */
    property string chosen: ""
    property string today: ""
    property int weekStarts: 1
    /** Days that have something. */
    property var busy: ({})
    /** The first of the month that is seen. */
    property date month: new Date()
    property color pen: Theme.accent
    readonly property date first: {
        var d = new Date(month.getFullYear(), month.getMonth(), 1)
        return new Date(d.getFullYear(), d.getMonth(), 1 - (d.getDay() - weekStarts % 7 + 7) % 7)
    }
    signal picked(string day)
    signal turned(int by)
    spacing: 2
    function iso(d) { return d.getFullYear() + "-" + ("0" + (d.getMonth() + 1)).slice(-2) + "-" + ("0" + d.getDate()).slice(-2) }

    Item {
        width: root.width; height: 26
        Text {
            x: 8; anchors.verticalCenter: parent.verticalCenter
            text: root.month.toLocaleDateString(Qt.locale("en"), "MMMM yyyy")
            color: root.pen
            font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Medium
        }
        Row {
            anchors.right: parent.right
            Repeater {
                model: [-1, 1]
                Item {
                    id: arrow
                    required property int modelData
                    width: 26; height: 26
                    Rectangle { anchors.fill: parent; radius: 13; color: over.hovered ? Theme.tint(0.08) : "transparent" }
                    GlyphIcon { anchors.centerIn: parent; width: 11; height: 11; glyph: arrow.modelData < 0 ? "left" : "right"; stroke: root.pen }
                    HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.turned(arrow.modelData) }
                }
            }
        }
    }
    Row {
        Repeater {
            model: 7
            Text {
                required property int index
                width: root.width / 7; height: 18
                horizontalAlignment: Text.AlignHCenter
                text: "SMTWTFS"[(root.weekStarts + index) % 7]
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.size2xs
            }
        }
    }
    Grid {
        columns: 7
        Repeater {
            model: 42
            Item {
                id: one
                required property int index
                readonly property date at: new Date(root.first.getFullYear(), root.first.getMonth(), root.first.getDate() + index)
                readonly property string day: root.iso(at)
                readonly property bool on: day === root.chosen
                readonly property bool now: day === root.today
                width: root.width / 7; height: 28
                Rectangle {
                    anchors.centerIn: parent
                    width: 26; height: 26; radius: 13
                    color: one.on ? root.pen : near.hovered ? Theme.tint(0.08) : "transparent"
                    border { width: one.now && !one.on ? 1 : 0; color: root.pen }
                }
                Text {
                    anchors.centerIn: parent
                    text: one.at.getDate()
                    color: one.on ? Theme.paper : root.pen
                    opacity: one.on || one.at.getMonth() === root.month.getMonth() ? 1 : 0.35
                    font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: one.now ? Font.DemiBold : Font.Normal
                }
                Rectangle { visible: !!root.busy[one.day] && !one.on; anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 2 } width: 3; height: 3; color: root.pen }
                HoverHandler { id: near; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: root.picked(one.day) }
            }
        }
    }
}
