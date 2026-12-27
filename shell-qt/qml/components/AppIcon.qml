import QtQuick
import QtQuick.Window
import Symbiote

/* An application's icon: its own if it has one, the shell's drawing if not.
 *
 * What the system brings itself is drawn, in one line and one colour. Everybody
 * else's program keeps the icon it is known by, colours and all; see
 * ArtProvider in src/PixelIcons.h. */
Item {
    id: root

    property string glyph: ""
    /** Absolute path to a real icon, or empty to use the glyph. */
    property string source: ""
    property color stroke: Theme.textBody
    property bool lit: true
    /** Going on black: at night, or under a highlight that is drawn solid. */
    property bool onBlack: stroke.hslLightness > 0.5

    readonly property bool usingImage: source !== "" && (day.status === Image.Ready
                                                         || night.status === Image.Ready)
    readonly property real ratio: Screen.devicePixelRatio || 1

    /* One for each ground, so that a highlight passing over the icon only
       changes which is seen. The second is fetched the first time it is
       wanted, and until it is there the first stays. */
    component Art: Image {
        property bool black: false
        property bool wanted: false
        readonly property bool mine: root.onBlack === black
        onMineChanged: if (mine) wanted = true
        Component.onCompleted: if (mine) wanted = true
        source: root.source && wanted ? "image://art/" + (black ? 1 : 0) + "/"
                                        + encodeURIComponent(root.source) : ""
        // Exactly as many pixels as the screen will show, on whole ones.
        readonly property int px: Math.max(8, Math.round(Math.min(root.width, root.height) * root.ratio))
        sourceSize: Qt.size(px, px)
        width: px / root.ratio
        height: width
        x: Math.round((root.width - width) / 2 * root.ratio) / root.ratio
        y: Math.round((root.height - height) / 2 * root.ratio) / root.ratio
        smooth: false
        asynchronous: true
        opacity: root.lit ? 1.0 : 0.45
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
    }
    Art { id: day; visible: status === Image.Ready && (mine || night.status !== Image.Ready) }
    Art { id: night; black: true; visible: status === Image.Ready && (mine || day.status !== Image.Ready) }

    GlyphIcon {
        anchors.fill: parent
        visible: !root.usingImage
        glyph: root.glyph
        stroke: root.stroke
    }
}
