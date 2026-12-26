import QtQuick
import Symbiote

/* Folders and apps on the wallpaper. Single click opens — double click is the
   desktop convention, but here selection drives nothing, so a single click
   that only highlighted made the icons feel broken. */
Column {
    id: root
    spacing: 6

    property var items: {
        var out = []
        for (var i = 0; i < Prefs.desktopIds.length; i++) {
            var a = Prefs.appById(Prefs.desktopIds[i])
            if (a) out.push(a)
        }
        return out
    }
    property var openIds: []
    property var startingIds: []
    property var selectedIds: []
    signal activated(string id)
    signal contextRequested(string id, real sx, real sy)

    function isSelected(id) { return selectedIds.indexOf(id) !== -1 }

    /* Which icons fall inside a rubber band, in this column's coordinates.
       The marquee lives on the desktop and does not know where the icons are,
       so it asks. */
    function idsInRect(x, y, w, h) {
        var hits = []
        for (var i = 0; i < cells.count; i++) {
            var c = cells.itemAt(i)
            if (!c) continue
            if (c.x < x + w && c.x + c.width > x && c.y < y + h && c.y + c.height > y)
                hits.push(c.modelData.id)
        }
        return hits
    }

    Repeater {
        id: cells
        model: root.items

        Item {
            id: cell
            required property var modelData
            width: 76
            height: 70

            readonly property bool isOpen: root.openIds.indexOf(modelData.id) !== -1
            readonly property bool isStarting: root.startingIds.indexOf(modelData.id) !== -1
            readonly property bool selected: root.isSelected(modelData.id)
            readonly property bool lit: hover.hovered || isOpen || selected

            HoverHandler { id: hover }
            TapHandler { onTapped: root.activated(cell.modelData.id) }
            TapHandler {
                acceptedButtons: Qt.RightButton
                onTapped: function (point) {
                    var g = cell.mapToItem(null, point.position.x, point.position.y)
                    root.contextRequested(cell.modelData.id, g.x, g.y)
                }
            }

            /* No tile behind it. The icon is a shape with its own outline, and
               a frame round every one turns a column of things into a column of
               boxes. Selecting one fills in behind it. */
            Item {
                id: frame
                width: 46; height: 42
                anchors.horizontalCenter: parent.horizontalCenter

                ScanFill {
                    radius: 10
                    level: cell.selected ? 1 : 0
                    Behavior on level { NumberAnimation { duration: Prefs.dur(180) } }
                }
                AppIcon {
                    id: icon
                    anchors.centerIn: parent
                    width: 33; height: 33
                    glyph: cell.modelData.glyph
                    source: Prefs.iconPaths[cell.modelData.id] || ""
                    stroke: cell.selected ? Theme.paper : Theme.accent
                    // Lifts off the desktop when reached for.
                    transform: Translate {
                        y: hover.hovered && Prefs.motionMoves ? -3 : 0
                        Behavior on y { NumberAnimation { duration: Prefs.dur(Theme.durFast)
                                                          easing.type: Easing.OutBack } }
                    }
                }

                /* Open is a steady dot; starting is the same dot pulsing. One
                   mark, two states — the icon does not change shape under the
                   cursor mid-click. */
                Rectangle {
                    visible: cell.isOpen || cell.isStarting
                    width: 4; height: 4
                    color: Theme.accent
                    anchors { left: parent.right; leftMargin: 2; verticalCenter: parent.verticalCenter }
                    SequentialAnimation on opacity {
                        running: cell.isStarting && Prefs.motionOn
                        loops: Animation.Infinite
                        NumberAnimation { to: 0.2; duration: 520 }
                        NumberAnimation { to: 1.0; duration: 520 }
                    }
                }
            }

            Text {
                text: cell.modelData.short || cell.modelData.title
                color: Theme.textBody
                // The signal runs behind this; a paper edge keeps it readable.
                style: Text.Outline
                styleColor: Theme.halo
                font.family: Theme.face
                font.pixelSize: Theme.navText
                font.weight: Theme.navWeight
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: frame.bottom
                anchors.topMargin: 3
            }
        }
    }
}
