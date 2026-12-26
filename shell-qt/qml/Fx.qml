pragma Singleton
import QtQuick

/* The clock and the pointer, once, for everything that moves with the signal.
 *
 * The ground, the spider and every piece of glass read the same time and the
 * same pointer from here. One timer means one repaint per tick however many
 * panels are open, and one place to stop them all. */
QtObject {
    id: fx

    /* Refraction, shadows and moving grain need shaders, and Qt's software
       renderer has none. Without them the desktop is the same drawing with
       plain translucent panels over a still picture of the signal. */
    readonly property bool rich: !softwareRender && Prefs.effects !== "light"
    readonly property bool playful: Prefs.motionMoves

    property real time: 0
    property point pointer: Qt.point(-999, -999)
    property real pointerOn: 0
    property bool pointerInside: false
    property point ring: Qt.point(-999, -999)
    property real ringAge: 9
    /** 0 the spider is whole, 1 it is static. Rises at start and falls away. */
    property real dissolve: 0
    /** 0..1, how busy the network is. Main feeds it; the static shows it. */
    property real traffic: 0

    /** The finished ground as a texture. Null without shaders. */
    property var ground: null
    property size area: Qt.size(1, 1)
    property var sparks: null

    signal tick(real dt)

    function advance(dt) {
        time = (time + dt) % 600
        pointerOn += ((pointerInside && playful ? 1 : 0) - pointerOn) * Math.min(1, dt * 7)
        ringAge = Math.min(9, ringAge + dt)
        tick(dt)
    }
    /** Menus are being handed from one window to the other; see Main.lift(). */
    property bool crossing: false
    function click(x, y) { ring = Qt.point(x, y); ringAge = 0 }

    /** Specks thrown off the edge of an item, for a press that did something. */
    function burst(item, n) {
        if (sparks && playful && Prefs.motionOn)
            sparks.around(item, n || 24)
    }

    // The label of a hovered control loses the signal and finds it again.
    readonly property string noise: "01<>/\\|=+*#:."
    function scramble(text, shown) {
        var out = text.slice(0, shown)
        for (var i = shown; i < text.length; i++)
            out += text[i] === " " ? " " : noise[Math.floor(Math.random() * noise.length)]
        return out
    }
}
