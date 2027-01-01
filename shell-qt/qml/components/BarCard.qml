import QtQuick
import QtQuick.Window
import Symbiote

/* What the bar says about the thing under the pointer: a name for a button,
 * and for a program with windows open, those windows.
 *
 * It is a window of the kind tooltips are, because the bar belongs to the
 * desktop and the desktop is behind everything: drawn in there, it was hidden
 * by any maximised window, which is when the names are needed. A tooltip goes
 * in front of all of them and never takes the keyboard from the one in use.
 *
 * It spans the whole bar and only what is drawn catches the pointer, so the
 * card can slide from one button to the next without the window moving. */
Window {
    id: strip

    property Window desktop: null
    property string edge: "bottom"
    /** Where the bar is, in the desktop's coordinates. */
    property rect bar: Qt.rect(0, 0, 0, 0)
    readonly property bool vertical: edge === "left" || edge === "right"

    property bool shown: false
    /** The middle of the button it is about, along the bar. */
    property real at: 0
    /** Plain words, when there are no windows to list. */
    property string words: ""
    property string name: ""
    property string glyph: "app"
    property string icon: ""
    /** [{ key, title, activated, minimized, maximized }] */
    property var list: []
    readonly property bool rich: list.length > 0
    /** Just the one: then it needs no list, only its buttons and its title. */
    readonly property var only: list.length === 1 ? list[0] : null
    readonly property bool hovered: cardHover.hovered

    signal raise(string key)
    signal lower(string key)
    signal maximise(string key)
    signal shut(string key)

    /** Read by Glass: there is no ground in here to look at. */
    readonly property bool overWindows: true
    readonly property int reach: 340
    transientParent: desktop
    flags: Qt.ToolTip | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus
    color: "transparent"
    visible: shown || card.opacity > 0
    x: (desktop ? desktop.x : 0) + (edge === "left" ? bar.x + bar.width : edge === "right" ? bar.x - reach : bar.x)
    y: (desktop ? desktop.y : 0) + (edge === "top" ? bar.y + bar.height : edge === "bottom" ? bar.y - reach : bar.y)
    width: Math.max(1, vertical ? reach : bar.width)
    height: Math.max(1, vertical ? bar.height : reach)

    // Nothing at all while it fades, or is only a name: a pixel out of the way.
    readonly property rect catches: shown && rich
        ? Qt.rect(card.x, card.y, card.width, card.height) : Qt.rect(-9, -9, 1, 1)
    onCatchesChanged: WorkArea.catchInside(strip, catches)
    onVisibleChanged: if (visible) WorkArea.catchInside(strip, catches)

    Item {
        id: card
        width: strip.rich ? 300 : label.implicitWidth + 24
        height: strip.rich ? body.height + 20 : 26
        readonly property int off: 4
        x: Math.round(strip.edge === "left" ? off : strip.edge === "right" ? strip.width - width - off
           : Math.max(6, Math.min(strip.width - width - 6, strip.at - width / 2)))
        y: Math.round(strip.edge === "top" ? off : strip.edge === "bottom" ? strip.height - height - off
           : Math.max(6, Math.min(strip.height - height - 6, strip.at - height / 2)))
        opacity: strip.shown ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
        // It slides along only once it is there; it does not fly in.
        Behavior on x { enabled: card.opacity > 0.5 && !strip.vertical && Prefs.motionMoves
                        NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut } }
        Behavior on y { enabled: card.opacity > 0.5 && strip.vertical && Prefs.motionMoves
                        NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut } }

        Glass { radius: strip.rich ? 18 : 13; clarity: Math.min(0.3, Prefs.clarity) }
        HoverHandler { id: cardHover; enabled: strip.shown && strip.rich }

        Text {
            id: label
            visible: !strip.rich
            anchors.centerIn: parent
            text: strip.words
            textFormat: Text.PlainText
            color: Theme.textBody
            font.family: Theme.face
            font.pixelSize: Theme.sizeXs
        }

        Column {
            id: body
            visible: strip.rich
            x: 10; y: 10
            width: parent.width - 20
            spacing: 6

            /* Whose windows they are: its icon, its name, and under it what the
               one window is called or what it is doing. */
            Item {
                id: head
                width: parent.width
                height: 40
                HoverHandler { id: headHover; enabled: !!strip.only; cursorShape: Qt.PointingHandCursor }
                // Its name is a way to it as well.
                TapHandler { enabled: !!strip.only; onTapped: strip.raise(strip.only.key) }
                TapHandler { enabled: !!strip.only; acceptedButtons: Qt.MiddleButton; onTapped: strip.shut(strip.only.key) }
                Rectangle {
                    id: badge
                    width: 40; height: 40
                    radius: 12
                    color: headHover.hovered ? Theme.tint(0.1) : Theme.sunk
                    border { width: 1; color: Theme.line }
                    Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
                    AppIcon {
                        anchors.centerIn: parent
                        width: Theme.navIcon; height: width
                        glyph: strip.glyph
                        source: strip.icon
                    }
                }
                Column {
                    anchors { left: badge.right; leftMargin: 11; right: does.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    spacing: 1
                    Text {
                        width: parent.width
                        text: strip.name
                        textFormat: Text.PlainText
                        color: Theme.accent
                        font.family: Theme.face
                        font.pixelSize: Theme.sizeMd
                        font.weight: Font.Medium
                        elide: Text.ElideRight
                    }
                    Text {
                        width: parent.width
                        text: !strip.only ? strip.list.length + " windows"
                            : strip.only.title !== strip.name ? strip.only.title
                            : strip.only.minimized ? "Put away" : strip.only.activated ? "In front" : "Open"
                        textFormat: Text.PlainText
                        color: Theme.textMuted
                        font.family: Theme.face
                        font.pixelSize: Theme.sizeXs
                        elide: Text.ElideRight
                    }
                }
                // The same capsule the windows themselves have.
                Rectangle {
                    id: does
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    width: (strip.only ? onlyTools.width : all.width) + 6
                    height: 34
                    radius: 17
                    color: "transparent"
                    border { width: 1; color: Theme.line }
                    WindowTools {
                        id: onlyTools
                        anchors.centerIn: parent
                        visible: !!strip.only
                        of: strip.only
                    }
                    Item {
                        id: all
                        visible: !strip.only
                        anchors.centerIn: parent
                        width: allWords.implicitWidth + 24
                        height: 28
                        HoverHandler { id: allHover; cursorShape: Qt.PointingHandCursor }
                        Rectangle { anchors.fill: parent; radius: 14; color: allHover.hovered ? Theme.accent : "transparent"
                                    Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } } }
                        Text {
                            id: allWords
                            anchors.centerIn: parent
                            text: "Close all"
                            color: allHover.hovered ? Theme.paper : Theme.accent
                            font.family: Theme.face
                            font.pixelSize: Theme.sizeXs
                        }
                        MouseArea { anchors.fill: parent
                                    onClicked: strip.list.map(function (w) { return w.key }).forEach(function (k) { strip.shut(k) }) }
                    }
                }
            }

            ListView {
                id: rows
                visible: !strip.only
                width: parent.width
                height: Math.min(contentHeight, 7 * 34)
                clip: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                model: strip.only ? [] : strip.list
                delegate: Item {
                    id: row
                    required property var modelData
                    width: rows.width
                    height: 34

                    HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: strip.raise(row.modelData.key) }
                    TapHandler { acceptedButtons: Qt.MiddleButton
                                 onTapped: strip.shut(row.modelData.key) }

                    Rectangle {
                        anchors.fill: parent
                        radius: 12
                        color: rowHover.hovered ? Theme.tint(0.07) : "transparent"
                    }
                    // In front is filled, open is a ring, put away is a dash.
                    Rectangle {
                        readonly property var of: row.modelData
                        x: 16
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: of.minimized ? 2 : 8
                        radius: of.minimized ? 0 : 4
                        color: of.activated ? Theme.accent : of.minimized ? Theme.textMuted : "transparent"
                        border { width: of.activated || of.minimized ? 0 : 1; color: Theme.textMuted }
                    }
                    Text {
                        anchors { left: parent.left; leftMargin: 51
                                  right: rowHover.hovered ? tools.left : state.left; rightMargin: 6
                                  verticalCenter: parent.verticalCenter }
                        text: row.modelData.title
                        textFormat: Text.PlainText
                        color: row.modelData.minimized ? Theme.textMuted : Theme.textBody
                        font.family: Theme.face
                        font.pixelSize: Theme.sizeXs
                        font.weight: row.modelData.activated ? Font.Medium : Font.Normal
                        elide: Text.ElideRight
                    }
                    Text {
                        id: state
                        visible: !rowHover.hovered
                        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: row.modelData.minimized ? "Put away" : ""
                        color: Theme.textMuted
                        font.family: Theme.face
                        font.pixelSize: Theme.size2xs
                    }
                    WindowTools {
                        id: tools
                        anchors { right: parent.right; rightMargin: 3; verticalCenter: parent.verticalCenter }
                        visible: rowHover.hovered
                        of: row.modelData
                    }
                }
            }
        }
    }

    // What can be done to a window from here.
    component WindowTools: Row {
        id: kit
        property var of: null
        WindowButton {
            kind: kit.of && kit.of.minimized ? "restore" : "minimise"
            onClicked: kit.of.minimized ? strip.raise(kit.of.key) : strip.lower(kit.of.key)
        }
        WindowButton {
            kind: kit.of && kit.of.maximized ? "restore" : "maximise"
            // Settings has the one size.
            visible: !(kit.of && (kit.of.minimized || kit.of.key === "settings"))
            onClicked: strip.maximise(kit.of.key)
        }
        WindowButton { onClicked: strip.shut(kit.of.key) }
    }
}
