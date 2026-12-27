import QtQuick
import Symbiote

/* How well a network is heard: the Wi-Fi mark, with as much of it lit as there
 * is signal. While it is being joined the arcs come one after the other. */
Item {
    id: root
    /** 0 none, 4 all there is. */
    property int bars: 0
    property bool searching: false
    property color stroke: Theme.textBody

    property int step: 1
    readonly property int level: searching ? step : bars >= 3 ? 3 : bars
    implicitWidth: Theme.navIcon
    implicitHeight: Theme.navIcon

    Timer {
        running: root.searching && root.visible && Prefs.motionOn
        interval: 340
        repeat: true
        onTriggered: root.step = root.step % 3 + 1
        onRunningChanged: root.step = running ? 1 : 2
    }
    GlyphIcon {
        anchors.fill: parent
        visible: root.level < 3
        opacity: 0.22
        glyph: "wifi"
        stroke: root.stroke
    }
    GlyphIcon {
        anchors.fill: parent
        visible: root.level > 0
        glyph: root.level === 1 ? "wifi-1" : root.level === 2 ? "wifi-2" : "wifi"
        stroke: root.stroke
    }
}
