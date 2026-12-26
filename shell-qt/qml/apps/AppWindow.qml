import QtQuick
import QtQuick.Window
import Symbiote

/* The window every app of the desktop's own is: paper, a menu, a question and
 * a word at the foot of it, all of the same glass as the desktop's. */
Window {
    id: win
    visible: true
    color: Theme.bgVoid
    title: Host.title
    minimumWidth: 420
    minimumHeight: 320

    default property alias content: body.data
    readonly property bool modal: dialog.visible || menu.visible || extra
    /** Something of the app's own is lying over it. */
    property bool extra: false
    signal picked(string action)

    /** Entries as in ContextMenu, at a point of `item`. */
    function popup(item, x, y, entries) {
        Host.photograph(win)
        var p = item.mapToItem(menu, x, y)
        menu.entries = entries
        menu.popup(p.x, p.y)
    }
    /** See AppDialog.qml. */
    function ask(q) {
        if (!dialog.visible) Host.photograph(win)
        dialog.ask(q)
    }
    /** New rows for the question that is being shown. */
    function tell(rows) { dialog.rows = rows }
    /** Say something in passing; `act` is a word to press, and `then` what it does. */
    function say(text, act, then) {
        if (!text) return
        toast.text = text
        toast.act = act || ""
        toast.then = then || null
        toast.up = true
        gone.interval = act ? 7000 : Math.max(2600, text.length * 65)
        gone.restart()
    }

    Component.onCompleted: { Prefs.loaded = true; Fx.sparks = sparks; Fx.area = Qt.size(width, height) }
    Connections { target: Store; function onChanged() { Prefs.loaded = false; Prefs.load(); Prefs.loaded = true } }
    // For a theme that changes with the hour; the desktop has its own.
    Timer {
        interval: 20000; repeat: true; running: true
        onTriggered: Prefs.minuteNow = Prefs.minuteOf(new Date())
    }
    // Only while something moves.
    FrameAnimation {
        running: win.visible && (menu.visible || dialog.visible || win.extra || sparks.busy)
        onTriggered: Fx.advance(Math.min(0.1, frameTime))
    }

    Item { id: body; anchors.fill: parent }

    Item {
        id: toast
        property string text: ""
        property string act: ""
        property var then: null
        property bool up: false
        z: 50
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - height - 44 + (up ? 0 : Theme.slide)
        width: Math.min(parent.width - 40, words.implicitWidth + (act ? deed.width + 14 : 0) + 32)
        height: words.implicitHeight + 16
        opacity: up ? 1 : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
        Behavior on y { NumberAnimation { duration: Prefs.dur(Theme.durMed); easing.type: Theme.easeOut } }
        Timer { id: gone; onTriggered: if (!stay.hovered) toast.up = false; else restart() }
        HoverHandler { id: stay }

        Rectangle { anchors.fill: parent; radius: Math.min(16, height / 2); color: Theme.accent }
        Text {
            id: words
            anchors { left: parent.left; leftMargin: 16; verticalCenter: parent.verticalCenter }
            width: Math.min(implicitWidth, win.width - 72 - (toast.act ? deed.width + 14 : 0))
            wrapMode: Text.Wrap
            text: toast.text
            textFormat: Text.PlainText
            color: Theme.paper
            font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
        }
        Text {
            id: deed
            visible: toast.act !== ""
            anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
            text: toast.act
            color: Theme.paper
            font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.DemiBold
            font.underline: over.hovered
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: { toast.up = false; if (toast.then) toast.then() } }
        }
    }

    AppDialog { id: dialog; anchors.fill: parent; z: 60 }
    ContextMenu {
        id: menu
        anchors.fill: parent
        z: 70
        onPicked: function (a) { win.picked(a) }
    }
    Shortcut { enabled: menu.visible; sequences: ["Escape"]; onActivated: menu.dismiss() }
    Sparks { id: sparks; anchors.fill: parent; z: 80 }
}
