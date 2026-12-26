import QtQuick
import QtQuick.Window
import Symbiote

/* An application's icon: its own if it has one, the shell's drawing if not.
 *
 * Installed programs keep their own logo, because a column of identical window
 * outlines cannot say which one is Wireshark. It is printed in black dots like
 * everything else on the screen; see InkProvider in src/PixelIcons.h. */
Item {
    id: root

    property string glyph: ""
    /** Absolute path to a real icon, or empty to use the glyph. */
    property string source: ""
    property color stroke: Theme.textBody
    property bool lit: true

    readonly property bool usingImage: source !== "" && image.status === Image.Ready
                                       && image.implicitWidth > 1
    readonly property real ratio: Screen.devicePixelRatio || 1

    Image {
        id: image
        source: root.source ? "image://ink/" + drawn.ink + "/" + encodeURIComponent(root.source) : ""
        // One dot is one whole screen pixel, or two on a dense panel.
        readonly property int dot: Math.max(1, Math.round(root.ratio))
        readonly property int dots: Math.max(8, Math.floor(Math.min(root.width, root.height)
                                                           * root.ratio / dot))
        sourceSize: Qt.size(dots, dots)
        width: dots * dot / root.ratio
        height: width
        x: Math.round((root.width - width) / 2 * root.ratio) / root.ratio
        y: Math.round((root.height - height) / 2 * root.ratio) / root.ratio
        smooth: false
        asynchronous: true
        visible: root.usingImage
        opacity: root.lit ? 1.0 : 0.55
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
    }

    GlyphIcon {
        id: drawn
        anchors.fill: parent
        visible: !root.usingImage
        glyph: root.glyph
        stroke: root.stroke
    }
}
