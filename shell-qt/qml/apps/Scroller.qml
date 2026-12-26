import QtQuick
import Symbiote

/* How far down one is, and a handle to go elsewhere. Beside its Flickable. */
Item {
    id: bar
    property Flickable flick: null
    property bool across: false
    readonly property real view: flick ? (across ? flick.width : flick.height) : 1
    readonly property real all: flick ? (across ? flick.contentWidth : flick.contentHeight + flick.topMargin + flick.bottomMargin) : 1
    readonly property real start: flick ? (across ? flick.originX : flick.originY - flick.topMargin) : 0
    readonly property real at: flick ? (across ? flick.contentX : flick.contentY) - start : 0
    readonly property real room: (across ? width : height) - thumb.length

    visible: all - (across || !flick ? 0 : flick.bottomMargin) > view + 1
    width: 10
    height: 10

    function go(to) {
        var v = Math.max(0, Math.min(all - view, to)) + start
        if (across) flick.contentX = v; else flick.contentY = v
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        property real grip: 0
        onPressed: function (m) {
            var p = bar.across ? m.x - thumb.x : m.y - thumb.y
            grip = p >= 0 && p <= thumb.length ? p : thumb.length / 2
            move(m)
        }
        onPositionChanged: function (m) { if (pressed) move(m) }
        function move(m) {
            bar.go(((bar.across ? m.x : m.y) - grip) / Math.max(1, bar.room) * (bar.all - bar.view))
        }
    }
    Rectangle {
        id: thumb
        readonly property real length: Math.max(28, bar.view / Math.max(1, bar.all) * (bar.across ? bar.width : bar.height))
        readonly property real thick: mouse.containsMouse || mouse.pressed ? 6 : 3
        readonly property real place: bar.room * Math.max(0, Math.min(1, bar.at / Math.max(1, bar.all - bar.view)))
        x: bar.across ? place : parent.width - thick - 2
        y: bar.across ? parent.height - thick - 2 : place
        width: bar.across ? length : thick
        height: bar.across ? thick : length
        radius: thick / 2
        color: Theme.tint(mouse.containsMouse || mouse.pressed ? 0.55 : 0.28)
    }
}
