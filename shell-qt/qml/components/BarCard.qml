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
        width: strip.rich ? 264 : label.implicitWidth + 24
        height: strip.rich ? body.height + 16 : 26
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

        Glass { radius: strip.rich ? 14 : 13; clarity: Math.min(0.3, Prefs.clarity) }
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
            x: 8; y: 8
            width: parent.width - 16

            // Whose windows they are.
            Item {
                width: parent.width
                height: 28
                AppIcon {
                    id: badge
                    x: 6
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.navIcon; height: width
                    glyph: strip.glyph
                    source: strip.icon
                }
                Text {
                    anchors { left: badge.right; leftMargin: 9
                              right: strip.only ? onlyTools.left : tally.left; rightMargin: 8
                              verticalCenter: parent.verticalCenter }
                    text: strip.name
                    textFormat: Text.PlainText
                    color: Theme.accent
                    font.family: Theme.face
                    font.pixelSize: Theme.navText
                    font.weight: Font.Medium
                    elide: Text.ElideRight
                }
                Text {
                    id: tally
                    anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                    text: strip.list.length > 1 ? strip.list.length + " windows" : ""
                    color: Theme.textMuted
                    font.family: Theme.face
                    font.pixelSize: Theme.size2xs
                }
                WindowTools {
                    id: onlyTools
                    visible: !!strip.only
                    of: strip.only
                }
                // Its name is a way to it as well.
                TapHandler { enabled: !!strip.only; onTapped: strip.raise(strip.only.key) }
            }
            Text {
                visible: !!strip.only && strip.only.title !== strip.name
                x: 6
                width: parent.width - 12
                topPadding: 2; bottomPadding: 5
                text: strip.only ? strip.only.title : ""
                textFormat: Text.PlainText
                color: Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
                font.weight: Font.Normal
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
            }

            ListView {
                id: rows
                visible: !strip.only
                width: parent.width
                height: Math.min(contentHeight, 8 * 30)
                clip: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                model: strip.only ? [] : strip.list
                delegate: Item {
                    id: row
                    required property var modelData
                    width: rows.width
                    height: 30

                    HoverHandler { id: rowHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: strip.raise(row.modelData.key) }
                    TapHandler { acceptedButtons: Qt.MiddleButton
                                 onTapped: strip.shut(row.modelData.key) }

                    Rectangle {
                        anchors.fill: parent
                        radius: 9
                        color: rowHover.hovered ? Theme.tint(0.07) : "transparent"
                    }
                    // The same mark the bar puts under the one in front.
                    Rectangle {
                        visible: row.modelData.activated
                        x: 0
                        anchors.verticalCenter: parent.verticalCenter
                        width: 2; height: 14
                        color: Theme.accent
                    }
                    Text {
                        anchors { left: parent.left; leftMargin: 10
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
                        text: row.modelData.minimized ? "Minimised" : ""
                        color: Theme.textMuted
                        font.family: Theme.face
                        font.pixelSize: Theme.size2xs
                    }
                    WindowTools {
                        id: tools
                        visible: rowHover.hovered
                        of: row.modelData
                    }
                }
            }
        }
    }

    // What can be done to a window from here.
    component WindowTools: Row {
        id: does
        property var of: null
        anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
        WindowButton {
            kind: does.of && does.of.minimized ? "restore" : "minimise"
            onClicked: does.of.minimized ? strip.raise(does.of.key) : strip.lower(does.of.key)
        }
        WindowButton {
            kind: does.of && does.of.maximized ? "restore" : "maximise"
            // Settings has the one size.
            visible: !(does.of && (does.of.minimized || does.of.key === "settings"))
            onClicked: strip.maximise(does.of.key)
        }
        WindowButton { kind: "close"; onClicked: strip.shut(does.of.key) }
    }
}
