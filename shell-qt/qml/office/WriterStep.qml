import QtQuick
import Symbiote

/* A number with what it is of, to type or to step up and down. */
Item {
    id: step
    property string label: ""
    property real value: 0
    property real by: 1
    property real least: 0
    property real most: 1000
    property string unit: ""
    property int digits: 0
    signal picked(real v)

    height: 27
    function put(v) { step.picked(Math.max(least, Math.min(most, Math.round(v * 100) / 100))) }
    function show(v) { return String(Math.round(v * Math.pow(10, digits)) / Math.pow(10, digits)) }

    Text {
        anchors { left: parent.left; verticalCenter: parent.verticalCenter }
        text: step.label
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.sizeXs
    }
    Rectangle {
        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
        width: 104; height: 25
        radius: 12.5
        color: Theme.sunk
        border.width: 1
        border.color: box.activeFocus ? Theme.accent : hover.hovered ? Theme.hairline : Theme.line
        HoverHandler { id: hover }
        component Sign: Item {
            id: sign
            property string t: ""
            signal pressed()
            width: 24; height: 25
            Text { anchors.centerIn: parent; text: sign.t; color: over.hovered ? Theme.accent : Theme.textMuted
                   font.family: Theme.face; font.pixelSize: Theme.sizeMd }
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: sign.pressed() }
        }
        Sign { t: "−"; onPressed: step.put(step.value - step.by) }
        Sign { t: "+"; anchors.right: parent.right; onPressed: step.put(step.value + step.by) }
        TextInput {
            id: box
            anchors.centerIn: parent
            width: 54
            horizontalAlignment: Text.AlignHCenter
            text: step.show(step.value) + (activeFocus ? "" : step.unit)
            color: Theme.accent
            selectionColor: Theme.accent; selectedTextColor: Theme.paper
            font.family: Theme.face; font.pixelSize: Theme.sizeXs
            selectByMouse: true
            onActiveFocusChanged: if (activeFocus) selectAll()
            function done() {
                var v = parseFloat(text.replace(",", "."))
                if (!isNaN(v) && step.show(v) !== step.show(step.value)) step.put(v)
                text = Qt.binding(function () { return step.show(step.value) + (activeFocus ? "" : step.unit) })
            }
            onEditingFinished: done()
            Keys.onUpPressed: step.put(step.value + step.by)
            Keys.onDownPressed: step.put(step.value - step.by)
        }
        WheelHandler { onWheel: function (e) { step.put(step.value + (e.angleDelta.y > 0 ? step.by : -step.by)) } }
    }
}
