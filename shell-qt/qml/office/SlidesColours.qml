import QtQuick
import Symbiote

/* A colour to choose: those of the theme first, because they change with it. */
Column {
    id: root
    property var deck
    property string label: ""
    property string value: ""        // as the deck writes it, "t:4" or "#aabbcc"
    property string shown: ""        // what it looks like
    property bool none: true         // there may be none
    property bool more: false
    signal chosen(string v)
    signal wanted()                  // one of one's own
    spacing: 7
    readonly property var theirs: root.deck.slide.colours || []

    component Dot: Item {
        id: dot
        property string v: ""
        property color ink: "transparent"
        property bool on: root.value !== "" ? root.value === v : v === "" && root.shown === ""
        width: 20; height: 20
        Rectangle {
            anchors { fill: parent; margins: dot.on ? 3 : 1 }
            radius: width / 2
            color: dot.ink
            border.width: 1
            border.color: Theme.tint(0.22)
        }
        Rectangle { visible: dot.v === ""; anchors.centerIn: parent; width: 14; height: 1; rotation: -45; color: Theme.textMuted }
        Rectangle { visible: dot.on; anchors.fill: parent; radius: 10; color: "transparent"; border.width: 1.5; border.color: Theme.accent }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: root.chosen(dot.v) }
    }
    Item {
        width: parent.width
        height: 14
        Text { text: root.label; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs; anchors.verticalCenter: parent.verticalCenter }
        Text {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            text: root.more ? "Less" : "More"
            color: over.hovered ? Theme.accent : Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.size2xs
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.more = !root.more }
        }
    }
    Flow {
        width: parent.width
        spacing: 2                  // none and nine fill one row
        Dot { visible: root.none; v: "" }
        Repeater {
            // Each only once: some themes use a colour for two things.
            model: {
                var all = [], seen = {}
                for (var i = 0; i < Math.min(10, root.theirs.length); i++)
                    if (!seen[root.theirs[i]] || root.value === "t:" + i) { seen[root.theirs[i]] = true; all.push(i) }
                return all.slice(0, root.none ? 9 : 10)
            }
            Dot { required property int modelData; v: "t:" + modelData; ink: root.theirs[modelData] || "transparent" }
        }
    }
    Flow {
        visible: root.more
        width: parent.width
        spacing: 2
        Repeater {
            model: ["#d7263d", "#f46036", "#f2b134", "#2e933c", "#1b998b", "#2274a5", "#4c4cba", "#8e44ad", "#c2185b", "#6d4c41", "#ffffff", "#000000"]
            Dot { required property string modelData; v: modelData; ink: modelData }
        }
        Item {
            width: 44; height: 20
            Text { anchors.centerIn: parent; text: "Other"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.size2xs }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: root.wanted() }
        }
    }
}
