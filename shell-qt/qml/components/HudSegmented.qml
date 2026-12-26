import QtQuick
import Symbiote

/* One choice out of a few, with a thumb that slides to it. Right for two to
   four options; past that use HudDropdown, which is why that exists. */
Item {
    id: seg

    /** [{ v: "compact", t: "Compact" }, …] */
    property var options: []
    property string current: ""
    property bool enabled: true
    signal picked(string v)

    readonly property int at: {
        for (var i = 0; i < options.length; i++)
            if (options[i].v === current) return i
        return -1
    }
    readonly property real cell: widest.width + 26

    implicitWidth: cell * options.length + 4
    implicitHeight: Theme.ctrlHeight
    width: implicitWidth
    height: implicitHeight
    opacity: enabled ? 1 : 0.4

    activeFocusOnTab: enabled
    Keys.onLeftPressed: if (at > 0) picked(options[at - 1].v)
    Keys.onRightPressed: if (at < options.length - 1) picked(options[at + 1].v)

    TextMetrics {
        id: widest
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
        text: {
            var w = ""
            for (var i = 0; i < seg.options.length; i++)
                if (seg.options[i].t.length > w.length) w = seg.options[i].t
            return w
        }
    }

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: "transparent"
        border.width: 1
        border.color: seg.activeFocus ? Theme.accent : Theme.hairline
    }
    Rectangle {
        visible: seg.at >= 0
        x: 2 + seg.at * seg.cell
        y: 2
        width: seg.cell
        height: parent.height - 4
        radius: height / 2
        color: Theme.accent
        Behavior on x { NumberAnimation { duration: Prefs.dur(260); easing.type: Easing.OutBack
                                          easing.overshoot: 0.9 } }
    }

    Repeater {
        model: seg.options

        /* Addressed by id, not by walking `parent`: one level out and the
           comparison is against undefined, which marks nothing as selected
           and says nothing about it. */
        delegate: Item {
            id: cellItem
            required property var modelData
            required property int index
            readonly property bool on: index === seg.at

            x: 2 + index * seg.cell
            width: seg.cell
            height: seg.height

            HoverHandler { id: over; enabled: seg.enabled; cursorShape: Qt.PointingHandCursor }
            TapHandler {
                enabled: seg.enabled
                onTapped: { if (!cellItem.on) Fx.burst(cellItem, 12); seg.picked(cellItem.modelData.v) }
            }
            Text {
                anchors.centerIn: parent
                text: cellItem.modelData.t
                color: cellItem.on ? Theme.paper : over.hovered ? Theme.accent : Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
                Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durFast) } }
            }
        }
    }
}
