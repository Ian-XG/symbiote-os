import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Small slides to choose from: themes for a new deck, or layouts for a slide. */
Item {
    id: root
    property var deck
    property string mode: ""         // "start", "theme", "layout", "new"
    property int size: mode === "layout" || mode === "new" ? 150 : 200
    readonly property var all: mode === "" ? [] : mode === "start" || mode === "theme" ? deck.themeList() : deck.layoutList()
    signal chosen(string what)
    signal opened()
    visible: mode !== ""
    readonly property int across: Math.max(2, Math.min(mode === "layout" || mode === "new" ? 5 : 4, Math.floor((width - 80) / (size + 18))))

    MouseArea { anchors.fill: parent; onClicked: root.mode = ""; onWheel: {} hoverEnabled: true }
    Rectangle { anchors.fill: parent; color: Theme.veil }
    Item {
        id: card
        anchors.centerIn: parent
        width: grid.width + 48
        height: Math.min(root.height - 90, head.height + grid.height + 62)
        Glass { radius: 26; clarity: 0.25; fixed: true }
        MouseArea { anchors.fill: parent }
        Item {
            id: head
            x: 24; y: 20
            width: grid.width
            height: 40
            Column {
                spacing: 2
                Text { text: root.mode === "start" ? "A new presentation" : root.mode === "theme" ? "Theme" : root.mode === "new" ? "A new slide" : "Layout"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeLg }
                Text { text: root.mode === "start" ? "Choose how it looks. It can be changed at any time" : root.mode === "theme" ? "The slides keep what is on them" : root.mode === "new" ? "" : "What is on the slide moves to its new places"
                       color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
            }
            HudButton { visible: root.mode === "start"; anchors.right: parent.right; text: "Open a file…"; variant: "outline"; onClicked: root.opened() }
        }
        Flickable {
            id: flick
            anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: parent.bottom; leftMargin: 24; rightMargin: 12; topMargin: 14; bottomMargin: 14 }
            contentHeight: grid.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Grid {
                id: grid
                columns: root.across
                spacing: 18
                Repeater {
                    model: root.all
                    Item {
                        id: cell
                        required property var modelData
                        required property int index
                        readonly property bool themed: root.mode === "start" || root.mode === "theme"
                        readonly property bool now: themed ? root.mode === "theme" && root.deck.slide.theme === modelData.key : root.mode === "layout" && root.deck.slide.layout === index
                        width: root.size
                        height: root.size / root.deck.ratio + 26
                        Parts.DeckSlide {
                            id: small
                            width: parent.width; height: width / root.deck.ratio
                            deck: root.deck
                            theme: cell.themed ? cell.modelData.key : ""
                            layout: cell.themed ? -1 : cell.index
                        }
                        Rectangle {
                            anchors { fill: small; margins: -3 }
                            color: "transparent"
                            radius: 5
                            border.width: cell.now || over.hovered ? 2 : 0
                            border.color: cell.now ? Theme.accent : Theme.tint(0.45)
                        }
                        Rectangle { anchors.fill: small; color: "transparent"; border.width: 1; border.color: Theme.tint(0.14) }
                        Text { anchors { bottom: parent.bottom; left: parent.left } text: cell.themed ? cell.modelData.name : cell.modelData; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                        HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                        TapHandler { onTapped: { var m = root.mode; root.mode = ""; root.chosen(m + ":" + (cell.themed ? cell.modelData.key : cell.index)) } }
                    }
                }
            }
        }
    }
}
