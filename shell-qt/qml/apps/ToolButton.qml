import QtQuick
import QtQuick.Window
import Symbiote

/* A drawing to press, which says its name when pointed at for a while. */
Item {
    id: btn
    property string glyph: ""
    property string tip: ""
    property bool on: false
    property bool enabled: true
    signal clicked()

    implicitWidth: 30
    implicitHeight: 30
    width: implicitWidth
    height: implicitHeight
    opacity: enabled ? 1 : 0.3

    Rectangle {
        anchors.fill: parent
        radius: 9
        color: btn.on ? Theme.accent : hover.hovered ? Theme.tint(0.09) : "transparent"
        Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
    }
    GlyphIcon {
        anchors.centerIn: parent
        width: 11; height: 11
        scale: tap.pressed && Prefs.motionMoves ? 0.85 : 1
        glyph: btn.glyph
        stroke: btn.on ? Theme.paper : Theme.accent
    }
    HoverHandler { id: hover; enabled: btn.enabled; cursorShape: Qt.PointingHandCursor }
    TapHandler { id: tap; enabled: btn.enabled; onTapped: { Fx.burst(btn, 10); btn.clicked() } }

    Rectangle {
        id: tag
        z: 99
        visible: hover.hovered && slow.done && btn.tip !== ""
        // Kept inside the window, whichever end of the bar it is at.
        x: {
            var w = btn.Window.width || 0
            var o = visible ? btn.mapToItem(null, 0, 0).x : 0
            return Math.round(Math.max(6 - o, Math.min(w - width - 6 - o, (btn.width - width) / 2)))
        }
        y: btn.height + 5
        width: name.implicitWidth + 16
        height: 21
        radius: 7
        color: Theme.accent
        Text {
            id: name
            anchors.centerIn: parent
            text: btn.tip
            color: Theme.paper
            font.family: Theme.face; font.pixelSize: Theme.size2xs; font.weight: Font.Normal
        }
        Timer {
            id: slow
            property bool done: false
            interval: 550
            running: hover.hovered
            onTriggered: done = true
            onRunningChanged: if (!hover.hovered) done = false
        }
    }
}
