import QtQuick
import Symbiote

/* Ink arriving as scan lines that thicken until they touch.
 *
 * How anything pressed, hovered or chosen fills in this interface. Plain
 * rectangles rather than a shader, so it is the same without a GPU. */
Item {
    id: fill
    /** 0 empty, 1 solid. */
    property real level: 0
    property real radius: height / 2
    property color color: Theme.accent
    /** Fill only this much of the width: a button that is its own meter. */
    property real portion: 1
    readonly property int pitch: 3

    /** "This one next": one line in three, pale enough to read a label through.
     *  Not a hair over a third, or without a GPU each line rounds up to two. */
    readonly property real hint: 0.33
    readonly property real hintOpacity: 0.2

    anchors.fill: parent
    visible: level > 0.01 && portion > 0

    Rectangle {
        anchors.fill: parent
        visible: fill.level >= 0.99 && fill.portion >= 1
        radius: Math.min(fill.radius, height / 2)
        color: fill.color
    }
    Item {
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom }
        width: parent.width * fill.portion
        clip: fill.portion < 1
        visible: fill.level < 0.99 || fill.portion < 1
        Repeater {
            model: fill.visible ? Math.ceil(fill.height / fill.pitch) : 0
            Rectangle {
                required property int index
                // A line near a rounded end starts further in.
                readonly property real r: Math.min(fill.radius, fill.height / 2)
                readonly property real mid: index * fill.pitch + fill.pitch / 2
                readonly property real d: mid < r ? r - mid : mid > fill.height - r ? mid - fill.height + r : 0
                readonly property real inset: r - Math.sqrt(Math.max(0, r * r - d * d))
                x: inset
                y: index * fill.pitch
                width: fill.width - inset * 2
                height: Math.min(fill.pitch * fill.level, fill.height - y)
                color: fill.color
            }
        }
    }
}
