import QtQuick
import QtQuick.Window
import Symbiote
import Symbiote.Parts as Parts

/* What every surface is made of. Fills its parent, sits under its content.
 *
 * With a GPU it is glass, alive: see shaders/glass.frag. Without one, and in a
 * menu over somebody's window, it is the same glass over a picture of what is
 * behind: see src/Lens.h. If there is no picture either it is a sheet with the
 * same outline. Whichever it is, what is underneath is never readable through
 * it, so a window over the status rail does not print its text on top. */
Item {
    id: glass

    property real radius: Theme.radius
    /** 0 frosted, 1 clear. Windows with a lot to read want less than panels. */
    property real clarity: Prefs.clarity
    property bool shadow: true

    anchors.fill: parent

    /* In the window that carries menus over other people's there is no ground
       to bend, and whatever is behind cannot be blurred from here. */
    readonly property bool overWindows: !!(Window.window && Window.window.overWindows)
    /** Part of something that changes windows. The ground belongs to one of them
        and may not be held from the other, not even while crossing over. */
    property bool moves: false
    /* Whether it may show a picture of the windows behind. That is of the moment
       it opened: right for a menu, and soon wrong for what stays open. */
    property bool fleeting: true
    readonly property bool rich: Fx.rich && !overWindows && !(moves && Fx.crossing)

    /** Part of a window's own furniture, over what moves under it: a picture of
        that would be old at once, so without a GPU it is a pale sheet. */
    property bool fixed: false
    readonly property int photo: rich || fixed ? 0 : overWindows ? (fleeting ? Photos.screen : 0) : Photos.desk

    property rect box: Qt.rect(0, 0, 1, 1)
    readonly property int bleed: 26
    readonly property real corner: Math.min(radius, width / 2, height / 2)

    /* Where the glass is, in the window. Asked for every tick rather than bound,
       because nothing tells an item that something above it moved: a panel
       inside a scrolling rail would go on bending the ground it left behind. */
    function locate() {
        if (!visible || width <= 0) return
        var o = glass.mapToItem(null, 0, 0)
        if (o.x !== box.x || o.y !== box.y || width !== box.width || height !== box.height)
            box = Qt.rect(o.x, o.y, width, height)
    }
    Connections {
        target: Fx
        enabled: glass.rich || glass.photo > 0
        function onTick() { glass.locate() }
    }
    /* And once more when everything around it has found its place: what shows
       itself late is asked before it is where it is going to be. */
    function found() { locate(); Qt.callLater(locate) }
    // What is held to the right or the foot moves when its window gets its size.
    Connections {
        target: glass.parent
        function onXChanged() { glass.found() }
        function onYChanged() { glass.found() }
    }
    onVisibleChanged: found()
    onWidthChanged: found()
    onHeightChanged: found()
    Component.onCompleted: found()

    Loader {
        active: glass.rich
        anchors { fill: parent; margins: -glass.bleed }
        sourceComponent: ShaderEffect {
            fragmentShader: "qrc:/shaders/glass.frag.qsb"
            property var ground: Fx.ground
            property real clarity: glass.clarity
            property real bend: Prefs.refraction
            property real radius: glass.corner
            property real bleed: glass.bleed
            property real dark: Prefs.dark ? 1 : 0
            property size area: Fx.area
            property vector4d box: Qt.vector4d(glass.box.x, glass.box.y, glass.box.width, glass.box.height)
            property vector3d pointer: Qt.vector3d(Fx.pointer.x, Fx.pointer.y, Fx.pointerOn)
        }
    }

    Loader {
        active: glass.photo > 0
        anchors { fill: parent; margins: -glass.bleed }
        sourceComponent: Parts.Lens {
            screen: glass.overWindows
            serial: glass.photo
            box: glass.box
            bleed: glass.bleed
            radius: glass.corner
            clarity: glass.clarity
            bend: Prefs.refraction
            dark: Prefs.dark
        }
    }

    Loader {
        active: !glass.rich && !glass.photo
        anchors.fill: parent
        sourceComponent: Rectangle {
            radius: glass.corner
            // A popup may land on a panel, and there is no bending that away.
            color: Theme.sheet(glass.overWindows ? 0.96 : glass.fixed ? 0.9 : glass.clarity > 0.5 ? 0.80 : 1)
            border.width: 1
            border.color: Theme.line
            Rectangle {
                anchors { fill: parent; margins: 1 }
                radius: Math.max(0, glass.corner - 1)
                color: "transparent"
                border.width: 1
                border.color: Theme.bgVoid
            }
        }
    }
}
