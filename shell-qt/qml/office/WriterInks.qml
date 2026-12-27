import QtQuick
import Symbiote

/* Colours for letters, or for what is behind them. "" is none of its own. */
Item {
    id: inks
    property string current: ""
    property bool behind: false
    signal picked(string v)
    readonly property var all: behind
        ? ["", "#fff3a3", "#d6f5c8", "#cfe8ff", "#ffd9d6", "#e8defc", "#ebebeb"]
        : ["", "#111111", "#6a6a6a", "#b42318", "#b54708", "#2e7d32", "#1d4ed8", "#6d28d9"]
    height: 22
    width: row.width
    Row {
        id: row
        spacing: 6
        Repeater {
            model: inks.all
            Item {
                id: dot
                required property string modelData
                readonly property bool on: modelData.toLowerCase() === inks.current.toLowerCase()
                width: 21; height: 22
                Rectangle {
                    anchors.centerIn: parent
                    width: 17; height: 17; radius: 8.5
                    color: dot.modelData || "transparent"
                    border.width: 1
                    border.color: over.hovered ? Theme.accent : Theme.hairline
                    Rectangle {
                        visible: dot.modelData === ""
                        anchors.centerIn: parent
                        width: 1; height: 17; rotation: 45
                        color: Theme.hairline
                    }
                }
                Rectangle { visible: dot.on; anchors.centerIn: parent; width: 22; height: 22; radius: 11; color: "transparent"
                            border.width: 1; border.color: Theme.accent }
                HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: inks.picked(dot.modelData) }
            }
        }
    }
}
