import QtQuick
import QtQuick.Window
import Symbiote

/* One icon, eleven cells by eleven. The drawings are in src/PixelIcons.h.
 *
 * It never resizes to fit: the cell is rounded to a whole number of screen
 * pixels and the icon is centred in whatever box it was given. A pixel icon at
 * seven tenths of its size is not a small icon, it is a smudge. */
Item {
    id: root

    property string glyph: ""
    property color stroke: Theme.textBody

    readonly property real ratio: Screen.devicePixelRatio || 1
    readonly property real side: Math.max(1, Math.round(Math.min(width, height) * ratio / 11)) * 11 / ratio

    /** The colour the way the image providers want it. */
    readonly property string ink: channel(stroke.r) + channel(stroke.g)
                                  + channel(stroke.b) + channel(stroke.a)
    function channel(v) { return ("0" + Math.round(v * 255).toString(16)).slice(-2) }

    Image {
        width: root.side
        height: root.side
        x: Math.round((root.width - width) / 2 * root.ratio) / root.ratio
        y: Math.round((root.height - height) / 2 * root.ratio) / root.ratio
        smooth: false
        source: root.glyph === "" ? "" : "image://px/" + root.glyph + "/" + root.ink
    }
}
