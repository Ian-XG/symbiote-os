import QtQuick
import Symbiote

/* The paper of an app: the desktop's signal, very faint and standing still. It
 * is what a piece of glass has to bend when nothing else is under it. */
Item {
    id: paper
    readonly property int pitch: 5
    visible: Prefs.scanline
    clip: true
    Repeater {
        model: paper.visible ? Math.ceil(paper.height / paper.pitch) : 0
        Rectangle {
            required property int index
            y: index * paper.pitch + 2
            width: paper.width
            height: 1
            color: Theme.tint((0.018 + 0.03 * (0.5 + 0.5 * Math.sin(y * 0.011))) * (0.5 + Prefs.texture))
        }
    }
}
