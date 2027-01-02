import QtQuick
import QtQuick.Window
import Symbiote

/* The window every app of the desktop's own is: paper, a menu, a question and
 * a word at the foot of it, all of the same glass as the desktop's. */
Window {
    id: win
    visible: true
    color: "transparent"
    title: Host.title
    minimumWidth: 420
    minimumHeight: 320

    default property alias content: body.data
    /** What floats over the content, of glass. */
    property alias chrome: floating.data
    /** Over everything, the floating part too: a picker, a closer look. */
    property alias front: first.data
    /** Kept free at the top right for the window's own buttons. */
    readonly property int controls: 104
    readonly property int top: 56
    readonly property bool filling: visibility === Window.Maximized || visibility === Window.FullScreen
    /** Pictures hides everything when it fills the screen. */
    property bool bare: false
    property bool thins: true
    /** What the app shows hides the paper, all of it. */
    property bool covered: false

    // The frame is this window's own; labwc draws none round it.
    flags: Qt.Window | Qt.FramelessWindowHint
    readonly property bool modal: dialog.visible || menu.visible || printing.visible || extra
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
    /** See PrintDialog.qml. */
    function toPaper(job) {
        if (!printing.visible) Host.photograph(win)
        printing.begin(job)
    }
    /** New rows for the question that is being shown. */
    function tell(rows) { dialog.rows = rows }
    /** Say something in passing; `act` is a word to press, and `then` what it does. */
    /** How tall what stands at the foot of the window is: words go above it. */
    property real foot: 0
    function say(text, act, then) {
        if (!text) return
        toast.text = text
        toast.act = act || ""
        toast.then = then || null
        toast.up = true
        gone.interval = act ? 7000 : Math.max(2600, text.length * 65)
        gone.restart()
    }

    Component.onCompleted: { Prefs.loaded = true; Fx.sparks = sparks; settled() }
    Connections { target: Store; function onChanged() { Prefs.loaded = false; Prefs.load(); Prefs.loaded = true } }
    // For a theme that changes with the hour; the desktop has its own.
    Timer {
        interval: 20000; repeat: true; running: true
        onTriggered: Prefs.minuteNow = Prefs.minuteOf(new Date())
    }
    /* A window gets its size, and everything in it its place, some frames after
       it is asked for. The glass looks for where it is until then. */
    Timer { id: young; interval: 600 }
    // Only while something moves.
    FrameAnimation {
        running: win.visible && (menu.visible || dialog.visible || win.extra || sparks.busy || young.running)
        onTriggered: Fx.advance(Math.min(0.1, frameTime))
    }

    Item {
        id: under
        anchors.fill: parent
        Rectangle { anchors.fill: parent; radius: win.filling ? 0 : 16; color: Theme.bgVoid }
        ScanPaper { visible: !win.covered; anchors { fill: parent; margins: win.filling ? 0 : 1 } }
        Item { id: body; anchors.fill: parent }
        // What goes up under the bar thins out before it reaches the edge.
        Rectangle {
            visible: !win.bare && win.thins
            x: 1; y: 1
            width: parent.width - 2; height: win.top + 8
            radius: win.filling ? 0 : 15
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.sheet(0.96) }
                GradientStop { position: 0.45; color: Theme.sheet(0.7) }
                GradientStop { position: 1; color: Theme.sheet(0) }
            }
        }
    }
    /* What the glass bends: the content as it is now, so that a list goes past
       under the bar above it. Without a GPU there is none; see Glass.qml. */
    ShaderEffectSource {
        id: ground
        sourceItem: Fx.rich ? under : null
        textureSize: Qt.size(Math.max(1, win.width), Math.max(1, win.height))
        live: !win.bare         // nothing is there to bend it
        mipmap: true
        smooth: true
        visible: false
        width: 1; height: 1
        Component.onCompleted: Fx.ground = ground
    }
    onVisibleChanged: if (visible) { young.restart(); Qt.callLater(win.settled) }
    onWidthChanged: { young.restart(); Qt.callLater(win.settled) }
    onHeightChanged: { young.restart(); Qt.callLater(win.settled) }
    function settled() { Fx.area = Qt.size(Math.max(1, width), Math.max(1, height)); Fx.advance(0) }

    // By the top it is moved, and pressed twice it fills the screen.
    Item {
        width: parent.width; height: win.top
        z: 9
        visible: !win.bare
        DragHandler { target: null; onActiveChanged: if (active) win.startSystemMove() }
        TapHandler { onDoubleTapped: win.fill() }
    }
    function fill() { if (filling) showNormal(); else showMaximized() }
    Item { id: floating; anchors.fill: parent; z: 10; visible: !win.bare }
    Item { id: first; anchors.fill: parent; z: 40 }
    Capsule {
        z: 85        // a question does not keep anybody from putting the window away
        visible: !win.bare
        anchors { right: parent.right; rightMargin: 10; top: parent.top; topMargin: 10 }
        pad: 4
        WindowButton { kind: "minimise"; onClicked: win.showMinimized() }
        WindowButton { kind: win.filling ? "restore" : "maximise"; onClicked: win.fill() }
        WindowButton { onClicked: win.close() }
    }
    // The edges, for making it larger and smaller.
    Repeater {
        model: win.filling ? [] : [
            { e: Qt.LeftEdge, x: 0, y: .5, c: Qt.SizeHorCursor }, { e: Qt.RightEdge, x: 1, y: .5, c: Qt.SizeHorCursor },
            { e: Qt.TopEdge, x: .5, y: 0, c: Qt.SizeVerCursor }, { e: Qt.BottomEdge, x: .5, y: 1, c: Qt.SizeVerCursor },
            { e: Qt.TopEdge | Qt.LeftEdge, x: 0, y: 0, c: Qt.SizeFDiagCursor }, { e: Qt.BottomEdge | Qt.RightEdge, x: 1, y: 1, c: Qt.SizeFDiagCursor },
            { e: Qt.TopEdge | Qt.RightEdge, x: 1, y: 0, c: Qt.SizeBDiagCursor }, { e: Qt.BottomEdge | Qt.LeftEdge, x: 0, y: 1, c: Qt.SizeBDiagCursor }]
        MouseArea {
            required property var modelData
            readonly property int thick: 5
            z: 90
            x: modelData.x === .5 ? 14 : modelData.x * (win.width - width)
            y: modelData.y === .5 ? 14 : modelData.y * (win.height - height)
            width: modelData.x === .5 ? win.width - 28 : modelData.y === .5 ? thick : 12
            height: modelData.y === .5 ? win.height - 28 : modelData.x === .5 ? thick : 12
            cursorShape: modelData.c
            onPressed: win.startSystemResize(modelData.e)
        }
    }
    Rectangle {
        anchors.fill: parent
        z: 95
        visible: !win.filling
        radius: 16
        color: "transparent"
        border.width: 1
        border.color: Theme.hairline
    }

    Item {
        id: toast
        property string text: ""
        property string act: ""
        property var then: null
        property bool up: false
        z: 50
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - height - 44 - win.foot + (up ? 0 : Theme.slide)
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

    PrintDialog { id: printing; anchors.fill: parent; z: 59; onSaid: function (t) { win.say(t) } }
    AppDialog { id: dialog; anchors.fill: parent; z: 60 }
    ContextMenu {
        id: menu
        anchors.fill: parent
        z: 70
        onPicked: function (a) { win.picked(a) }
        onVisibleChanged: Host.holdKeys(win, visible)
    }
    Connections { target: Host; enabled: menu.visible; function onHeldKey(k, text) { menu.key(k, text) } }
    Sparks { id: sparks; anchors.fill: parent; z: 80 }
}
