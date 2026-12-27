import QtQuick
import Symbiote

/* The headings, and below them what others have said about the text. */
Item {
    id: side
    property var paper: null
    /** Which heading is in sight. */
    property int at: 0
    signal went()
    Glass { radius: 18; clarity: 0.2; fixed: true }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: function (w) { w.accepted = true } }

    readonly property var heads: paper ? paper.outline : []
    readonly property int here: {
        var k = -1
        for (var i = 0; i < heads.length; i++) if (heads[i].pos <= at) k = i
        return k
    }
    Flickable {
        id: flick
        anchors { fill: parent; margins: 8 }
        contentHeight: col.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: flick.width
            component Head: Text { x: 10; topPadding: 6; bottomPadding: 6; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
            Head { text: "Contents" }
            Repeater {
                model: side.heads
                Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: col.width; height: 26
                    Rectangle { anchors.fill: parent; radius: 9; color: over.hovered ? Theme.tint(0.08) : "transparent" }
                    Rectangle { visible: row.index === side.here; x: 2; width: 2; height: 12; anchors.verticalCenter: parent.verticalCenter; color: Theme.accent }
                    Text {
                        anchors { left: parent.left; leftMargin: 11 + row.modelData.level * 12; right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: row.modelData.t
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: row.modelData.level ? Theme.textMuted : Theme.accent
                        font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: row.index === side.here ? Font.Medium : Font.Normal
                    }
                    HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { side.paper.go(row.modelData.pos); side.went() } }
                }
            }
            Text {
                visible: side.heads.length === 0
                x: 10; width: col.width - 20
                wrapMode: Text.Wrap
                text: "Headings appear here. Type “# ” at the start of a line to make one."
                color: Theme.textMuted
                lineHeight: 1.25
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
            Item { width: 1; height: 10; visible: notes.count > 0 }
            Head { visible: notes.count > 0; text: "Comments" }
            Repeater {
                id: notes
                model: side.paper ? side.paper.remarks : []
                Item {
                    id: note
                    required property var modelData
                    width: col.width; height: words.height + 16
                    Rectangle { anchors { fill: parent; bottomMargin: 4 } radius: 9; color: about.hovered ? Theme.tint(0.08) : Theme.sunk }
                    HoverHandler { id: about; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { side.paper.act("goRemark", note.modelData.id); side.went() } }
                    Column {
                        id: words
                        x: 10; y: 6; width: parent.width - 34
                        spacing: 2
                        Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: note.modelData.author + " on “" + note.modelData.about + "”"
                               color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                        Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: note.modelData.text
                               color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                    }
                    ToolButton { anchors { right: parent.right; top: parent.top; margins: 1 } implicitWidth: 22; implicitHeight: 22
                                 glyph: "close"; tip: "Settled"; onClicked: side.paper.act("dropRemark", note.modelData.id) }
                }
            }
        }
    }
    Scroller { flick: flick; anchors { right: parent.right; rightMargin: 2; top: flick.top; bottom: flick.bottom } }
}
