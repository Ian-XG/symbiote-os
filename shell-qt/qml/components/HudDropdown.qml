import QtQuick
import QtQuick.Window
import Symbiote

/* A dropdown, which the shell had none of.
 *
 * Every choice in Settings was a Segmented row: one bordered box per option,
 * laid out across the panel. That is right for two or three options and wrong
 * for more — the keyboard layout row rendered one box per installed layout and
 * ran off the edge of the window, and the launcher's tool categories would do
 * the same. A list that grows needs a control that does not.
 *
 * The popup is reparented to the window's content item on the way up. Inside
 * the Settings body it would otherwise be clipped by the scroll area it lives
 * in, which is the failure that makes hand-rolled dropdowns feel broken: the
 * list opens and the bottom three entries are simply not there.
 */
Item {
    id: dd

    /** [{ v: "auto", t: "AUTO", hint: "…" }, …] */
    property var options: []
    property string current: ""
    property bool enabled: true
    /** Shown when `current` matches nothing — a value the system chose, say. */
    property string placeholder: "—"

    signal picked(string v)

    readonly property string currentText: {
        for (var i = 0; i < options.length; i++)
            if (options[i].v === current) return options[i].t
        return placeholder
    }

    property bool open: false

    implicitWidth: Math.max(132, Math.min(240, widest.implicitWidth + 50))
    implicitHeight: Theme.ctrlHeight
    width: implicitWidth
    height: implicitHeight

    // Measured, never drawn: the box is as wide as its longest option so the
    // control does not resize as the selection changes.
    Text {
        id: widest
        visible: false
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
        text: {
            var longest = dd.placeholder
            for (var i = 0; i < dd.options.length; i++)
                if (String(dd.options[i].t).length > longest.length)
                    longest = dd.options[i].t
            return longest
        }
    }

    activeFocusOnTab: enabled
    Keys.onSpacePressed: open = !open
    Keys.onReturnPressed: open = !open
    Keys.onEscapePressed: function (e) { e.accepted = open; open = false }
    // Up and down change it in place, as they do in every other dropdown.
    function shift(by) {
        for (var i = 0; i < options.length; i++)
            if (options[i].v === current && options[i + by]) { picked(options[i + by].v); return }
    }
    Keys.onUpPressed: shift(-1)
    Keys.onDownPressed: shift(1)

    HoverHandler { id: hover; enabled: dd.enabled; cursorShape: Qt.PointingHandCursor }
    TapHandler {
        enabled: dd.enabled
        onTapped: dd.open = !dd.open
    }

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: dd.open ? Theme.tint(0.05) : "transparent"
        border.width: 1
        border.color: !dd.enabled ? Theme.line
                    : (dd.open || hover.hovered || dd.activeFocus) ? Theme.accent : Theme.hairline
        Behavior on border.color { ColorAnimation { duration: Prefs.dur(Theme.durInstant) } }
    }

    Text {
        anchors { left: parent.left; leftMargin: 13; right: caret.left; rightMargin: 8
                  verticalCenter: parent.verticalCenter }
        text: dd.currentText
        color: !dd.enabled ? Theme.textMuted : Theme.accent
        font.family: Theme.face
        font.pixelSize: Theme.sizeXs
        elide: Text.ElideRight
    }

    // A chevron that turns over, so the open state is visible on the control
    // itself and not only in the list that may be off the bottom of a scroll.
    Canvas {
        id: caret
        width: 9; height: 6
        anchors { right: parent.right; rightMargin: 13; verticalCenter: parent.verticalCenter }
        rotation: dd.open ? 180 : 0
        Behavior on rotation { NumberAnimation { duration: Prefs.dur(Theme.durFast)
                                                 easing.type: Theme.easeOut } }
        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            ctx.strokeStyle = dd.enabled ? Theme.accent : Theme.textMuted
            ctx.lineWidth = 1
            ctx.beginPath()
            ctx.moveTo(0.5, 1); ctx.lineTo(width / 2, height - 1); ctx.lineTo(width - 0.5, 1)
            ctx.stroke()
        }
    }

    // ── the list, hoisted out of whatever is clipping us ───────
    Item {
        id: overlay
        parent: dd.Window.contentItem
        visible: dd.open
        anchors.fill: parent
        z: 9000

        // Click-away. Anywhere outside the list closes it, including on the
        // control itself — the TapHandler above then reopens it, which is what
        // a second click on a dropdown should do.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onPressed: dd.open = false
        }

        Item {
            id: sheet
            /* Positioned in window coordinates every time it opens. Anchoring
               to the control is not possible once the popup lives somewhere
               else in the scene. */
            readonly property point origin: dd.open && dd.Window.contentItem
                ? dd.mapToItem(dd.Window.contentItem, 0, 0) : Qt.point(0, 0)
            readonly property real listHeight: Math.min(268, dd.options.length * 26 + 10)
            // Flips above the control when there is no room below.
            readonly property bool above: origin.y + dd.height + listHeight
                                          > (dd.Window.contentItem ? dd.Window.contentItem.height : 0) - 8

            x: origin.x
            y: above ? origin.y - listHeight - 2 : origin.y + dd.height + 2
            width: Math.max(dd.width, widest.implicitWidth + 44, 148)
            height: listHeight

            MouseArea { anchors.fill: parent }

            Glass { moves: true; fleeting: false; radius: 14; clarity: 0.12 }

            opacity: dd.open ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
            /* Poured out of the control: it starts as a line under it and
               stretches to its height. */
            transform: Scale {
                origin.y: sheet.above ? sheet.height : 0
                yScale: dd.open || !Prefs.motionMoves ? 1 : 0.6
                Behavior on yScale { NumberAnimation { duration: Prefs.dur(220)
                                                       easing.type: Easing.OutBack
                                                       easing.overshoot: 1.1 } }
            }

            ListView {
                anchors { fill: parent; margins: 5 }
                id: list
                clip: true
                model: dd.options
                interactive: contentHeight > height
                currentIndex: -1

                /* One highlight that slides to the row under the pointer,
                   rather than one per row blinking on and off. */
                property int over: -1
                Rectangle {
                    parent: list.contentItem
                    visible: list.over >= 0
                    y: Math.max(0, list.over) * 26
                    width: list.width
                    height: 26
                    radius: 9
                    color: Theme.accent
                    z: 0
                    Behavior on y { NumberAnimation { duration: Prefs.dur(Theme.durFast)
                                                      easing.type: Theme.easeOut } }
                }

                /* Addressed by id throughout. Walking `parent` from inside a
                   delegate is how the Segmented control in Settings ended up
                   comparing against undefined and never marking anything as
                   selected — one level out and it fails silently. */
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: ListView.view.width
                    height: 26
                    z: 1
                    readonly property bool under: list.over === index

                    readonly property bool on: row.modelData.v === dd.current

                    HoverHandler {
                        cursorShape: Qt.PointingHandCursor
                        onHoveredChanged: {
                            if (hovered) list.over = row.index
                            else if (list.over === row.index) list.over = -1
                        }
                    }
                    TapHandler {
                        onTapped: {
                            dd.open = false
                            if (!row.on)
                                dd.picked(row.modelData.v)
                        }
                    }

                    // The chosen row carries a square; hovering is the black
                    // bar. Two marks, so the list never forgets which is which.
                    Rectangle {
                        visible: row.on
                        x: 10; width: 4; height: 4
                        anchors.verticalCenter: parent.verticalCenter
                        color: row.under ? Theme.paper : Theme.accent
                    }
                    Text {
                        anchors { left: parent.left; leftMargin: 21; right: parent.right
                                  rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: row.modelData.t
                        color: row.under ? Theme.paper : Theme.textBody
                        font.family: Theme.face
                        font.pixelSize: Theme.sizeXs
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    // A dropdown left open behind a closing panel would sit on the desktop
    // with nothing under it.
    onVisibleChanged: if (!visible) open = false
    Component.onDestruction: open = false
}
