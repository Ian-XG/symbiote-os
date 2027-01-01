import QtQuick
import Symbiote

/* Right-click menu, in the shell's own vocabulary rather than a toolkit's.
   Built from a plain list so a caller decides what a right-click means in its
   own context: the desktop offers different things from an icon. */
Item {
    id: root
    visible: false

    /* [{ label, action, danger, separator, enabled }] — `action` is the string
       handed back through picked(). */
    property var entries: []
    signal picked(string action)

    property int over: -1
    property point at: Qt.point(0, 0)

    // Opened at a point in the parent's coordinates.
    function popup(x, y) {
        over = -1
        at = Qt.point(x, y)
        root.visible = true
    }
    function dismiss() { root.visible = false }

    // Click-away. Covers the whole surface so the next click closes the menu.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: root.dismiss()
    }

    /* An Item wrapping a Column, not a Column.
       The backdrop used to be two `anchors.fill: parent` Rectangles declared
       inside the Column — and a Column positions every child in its vertical
       run, ignoring anchors. So the menu shipped with no background whatever:
       just floating text and separators over the wallpaper. */
    Item {
        id: sheet
        width: 206
        height: rows.height + 10
        /* Flip rather than run off the edge. Bound, not worked out on opening:
           the rows have not been laid out by then, and the first menu asked of
           the taskbar took itself for an empty one and opened downwards. */
        x: Math.round(root.at.x + width > root.width ? Math.max(0, root.at.x - width) : root.at.x)
        y: Math.round(root.at.y + height > root.height ? Math.max(0, root.at.y - height) : root.at.y)

        // Pours open from the top, so it reads as arriving, not blinking.
        transform: Scale {
            origin.x: 0; origin.y: 0
            yScale: root.visible || !Prefs.motionMoves ? 1 : 0.7
            Behavior on yScale { NumberAnimation { duration: Prefs.dur(200)
                                                   easing.type: Theme.easeOut } }
        }
        opacity: root.visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }

        Glass { moves: true; radius: 14; clarity: Math.min(0.4, Prefs.clarity) }

        // One bar that slides to the entry under the pointer.
        Rectangle {
            readonly property Item target: root.over >= 0 ? list.itemAt(root.over) : null
            visible: target !== null
            x: 5
            y: target ? rows.y + target.y : 0
            width: sheet.width - 10
            height: 27
            radius: 9
            color: Theme.accent
            Behavior on y { NumberAnimation { duration: Prefs.dur(Theme.durInstant)
                                              easing.type: Theme.easeOut } }
        }

        Column {
            id: rows
            y: 5
            width: parent.width

            Repeater {
                id: list
                model: root.entries

                Item {
                    id: entry
                    required property var modelData
                    required property int index
                    width: rows.width
                    height: modelData.separator ? 9 : 27

                    readonly property bool usable: !modelData.separator
                                                   && modelData.enabled !== false

                    HoverHandler {
                        enabled: entry.usable
                        onHoveredChanged: {
                            if (hovered) root.over = entry.index
                            else if (root.over === entry.index) root.over = -1
                        }
                    }
                    TapHandler {
                        enabled: entry.usable
                        onTapped: {
                            Fx.burst(entry, 14)
                            root.dismiss()
                            root.picked(entry.modelData.action)
                        }
                    }

                    Rectangle {
                        visible: entry.modelData.separator === true
                        anchors.centerIn: parent
                        width: parent.width - 28
                        height: 1
                        color: Theme.line
                    }

                    // The one of several that it is now.
                    Rectangle {
                        visible: entry.modelData.on === true
                        anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                        width: 4; height: 4
                        color: root.over === entry.index ? Theme.paper : Theme.accent
                    }
                    Text {
                        visible: !entry.modelData.separator
                        anchors { left: parent.left; leftMargin: 15
                                  right: parent.right; rightMargin: 12
                                  verticalCenter: parent.verticalCenter }
                        text: entry.modelData.label || ""
                        color: !entry.usable ? Theme.textMuted
                             : root.over === entry.index ? Theme.paper : Theme.textBody
                        // The entry that ends something is set a weight heavier.
                        font.weight: entry.modelData.danger ? Font.Medium : Theme.weight
                        font.family: Theme.face
                        font.pixelSize: Theme.sizeXs
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }
}
