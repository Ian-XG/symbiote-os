import QtQuick
import Symbiote

/* A few controls that belong together, on one piece of glass. */
Item {
    id: cap
    default property alias content: row.data
    property alias spacing: row.spacing
    property real pad: 3
    /** Less over words, so that its own can be read. */
    property real clarity: 0.45
    implicitWidth: row.width + pad * 2
    implicitHeight: 36
    width: implicitWidth
    height: implicitHeight
    Glass { radius: 18; clarity: cap.clarity; fixed: true }
    Row { id: row; x: cap.pad; anchors.verticalCenter: parent.verticalCenter; spacing: 1 }
}
