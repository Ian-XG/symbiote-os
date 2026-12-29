import QtQuick
import Symbiote

/* The spider.
 *
 * A body and eight legs of three pieces each. Nobody animates the legs: the
 * body goes where it is going, each foot stays on the spot it is standing on,
 * and when that spot has fallen too far behind the foot is picked up and put
 * down ahead. The joints are solved from the hip to the foot. That is how the
 * animal does it, and it is why the walk does not look like a loop.
 *
 * It shows the machine it lives in. It is restless when the processor is busy,
 * and its breath deepens as memory fills. The line under it says so.
 */
Item {
    id: root

    property real load: 0        // 0..1, processor
    property real memory: 0      // 0..1, in use
    property bool paused: false

    /** Of the size it has on the desktop. */
    property real size: 1
    readonly property real unit: Math.min(width * 0.21, height * 0.155) * size
    property real centreX: width / 2
    property real centreY: height * 0.49

    readonly property real q: unit / 980
    // Where each foot of the right side rests, and where each leg joins.
    readonly property var rest: [[441, -812], [666, -391], [633, 397], [504, 962]]
    readonly property var hips: [[70, -62], [92, -12], [96, 52], [66, 86]]
    readonly property var legScale: [0.94, 0.765, 0.705, 1.09]
    // The three pieces of a leg inside the drawing: from joint, to joint.
    readonly property var bones: [[10, 102, 315, 40], [315, 40, 550, 55], [550, 55, 935, 69]]
    readonly property var cuts: [[1, 324], [306, 559], [541, 944]]
    readonly property var boneLength: bones.map(function (b) {
        return Math.hypot(b[2] - b[0], b[3] - b[1]) })
    readonly property var boneAngle: bones.map(function (b) {
        return Math.atan2(b[3] - b[1], b[2] - b[0]) })

    property var body: null
    property var feet: []
    property real wander: 0      // advances faster when the processor is busy

    function turn(x, y) {
        var c = Math.cos(body.a), s = Math.sin(body.a)
        return [body.x + (x * c - y * s) * q, body.y + (x * s + y * c) * q]
    }
    function footprint(i) {
        return turn(rest[i % 4][0] * (i < 4 ? 1 : -1), rest[i % 4][1])
    }
    function settle() {
        if (width <= 0 || height <= 0) return
        body = { x: centreX, y: centreY, a: 0 }
        var out = []
        for (var i = 0; i < 8; i++) {
            var p = footprint(i)
            out.push({ x: p[0], y: p[1], fx: 0, fy: 0, t: 1 })
        }
        feet = out
        draw(1)
    }
    /* Later, and once. A change of size moves the unit, the middle and the
       scale one after another, and settling in between used the new size with
       the old scale. At the start that scale is nought, and so was the spider. */
    onUnitChanged: Qt.callLater(settle)
    onCentreXChanged: Qt.callLater(settle)
    onCentreYChanged: Qt.callLater(settle)
    onRatioChanged: Qt.callLater(settle)
    Component.onCompleted: settle()
    // Back from being hidden: stand where it should be now, not where it was.
    onShownChanged: if (shown) Qt.callLater(settle)

    /* Asked for, rather than `visible`: what is drawn only into a texture has
       every right to call itself invisible, and it stood still whenever there
       was a graphics card to draw it with. */
    property bool shown: true
    opacity: shown ? 1 : 0
    Behavior on opacity { NumberAnimation { duration: Prefs.dur(420); easing.type: Easing.InOutQuad } }

    function step(dt) {
        if (!body || paused || !shown) return
        wander += dt * (0.35 + 1.3 * load)
        var reach = 0.05 + 0.16 * load
        var mx = 0, my = 0
        if (Fx.pointerInside) {
            mx = (Fx.pointer.x / width - 0.5) * 2
            my = (Fx.pointer.y / height - 0.5) * 2
        }
        var e = 1 - Math.exp(-dt * 2.4)
        body.x += (centreX + mx * unit * 0.2 + Math.sin(wander) * unit * reach - body.x) * e
        body.y += (centreY + my * unit * 0.14 + Math.cos(wander * 0.74) * unit * reach - body.y) * e
        body.a += (mx * 0.28 + Math.sin(wander * 0.6) * 0.06 - body.a) * e

        for (var i = 0; i < 8; i++) {
            var f = feet[i], p = footprint(i), group = (i % 4 + (i > 3 ? 1 : 0)) % 2
            if (f.t >= 1 && Math.hypot(p[0] - f.x, p[1] - f.y) > unit * 0.07) {
                // Alternate legs. A foot lifts only while the other four stand.
                var free = true
                for (var k = 0; k < 8; k++)
                    if (feet[k].t < 1 && (k % 4 + (k > 3 ? 1 : 0)) % 2 !== group) free = false
                if (free) { f.t = 0; f.fx = f.x; f.fy = f.y }
            }
            if (f.t < 1) {
                f.t = Math.min(1, f.t + dt * (5 + 4 * load))
                var s = f.t * f.t * (3 - 2 * f.t)
                f.x = f.fx + (p[0] - f.fx) * s
                f.y = f.fy + (p[1] - f.fy) * s
            }
        }
        draw(1 + (0.006 + 0.03 * memory) * Math.sin(Fx.time * 2))
    }

    function reachOf(t, z) {
        var x = 0, y = 0
        for (var k = 0; k < 3; k++) {
            x += Math.cos(k * t) * boneLength[k] * z
            y += Math.sin(k * t) * boneLength[k] * z
        }
        return [x, y]
    }

    function draw(breath) {
        if (legs.count < 8 || feet.length < 8) return
        for (var i = 0; i < 8; i++) {
            var side = i < 4 ? 1 : -1, f = feet[i], z = legScale[i % 4] * q
            var h = turn(hips[i % 4][0] * side, hips[i % 4][1])
            var dx = f.x - h[0], dy = f.y - h[1], d = Math.hypot(dx, dy)
            var bendTo = side * (i % 4 < 2 ? -1 : 1)
            // How far each knee must bend for the leg to end at the foot.
            var lo = 0, hi = 1.5
            for (var n = 0; n < 12; n++) {
                var m = (lo + hi) / 2, r = reachOf(m, z)
                if (Math.hypot(r[0], r[1]) > d) lo = m; else hi = m
            }
            var end = reachOf(lo, z)
            var base = Math.atan2(dy, dx) - Math.atan2(end[1], end[0]) * bendTo
            var x = h[0], y = h[1], leg = legs.itemAt(i)
            for (var k = 0; k < 3; k++) {
                var a = base + k * lo * bendTo
                leg.pose(k, x, y, a, z, z * side)
                x += Math.cos(a) * boneLength[k] * z
                y += Math.sin(a) * boneLength[k] * z
            }
        }
        var c = Math.cos(body.a) * q * breath, s = Math.sin(body.a) * q * breath
        trunk.matrix = Qt.matrix4x4(c, -s, 0, body.x, s, c, 0, body.y, 0, 0, 1, 0, 0, 0, 0, 1)
    }

    Connections {
        target: Fx
        function onTick(dt) { root.step(dt) }
    }

    readonly property real ratio: Screen.devicePixelRatio

    Repeater {
        id: legs
        model: 8
        onItemAdded: root.draw(1)

        Item {
            id: leg
            required property int index

            function pose(k, x, y, a, sx, sy) {
                /* Joint at the origin, turned level, mirrored for the left
                   side, turned to its angle, moved to where the joint is. */
                var b = -root.boneAngle[k]
                var cb = Math.cos(b), sb = Math.sin(b), ca = Math.cos(a), sa = Math.sin(a)
                var m00 = ca * sx * cb - sa * sy * sb, m01 = -ca * sx * sb - sa * sy * cb
                var m10 = sa * sx * cb + ca * sy * sb, m11 = -sa * sx * sb + ca * sy * cb
                var ox = root.cuts[k][0] - root.bones[k][0], oy = -root.bones[k][1]
                pieces.itemAt(k).place = Qt.matrix4x4(
                    m00, m01, 0, x + m00 * ox + m01 * oy,
                    m10, m11, 0, y + m10 * ox + m11 * oy,
                    0, 0, 1, 0, 0, 0, 0, 1)
            }

            Repeater {
                id: pieces
                model: 3
                Image {
                    required property int index
                    property alias place: at.matrix
                    // The far piece goes underneath the one that carries it.
                    z: 3 - index
                    source: "qrc:/assets/spider/leg-" + index + (Fx.rich ? "" : Theme.night) + ".png"
                    width: root.cuts[index][1] - root.cuts[index][0]
                    height: 120
                    /* Decoded at the size it is shown. Shrinking a large
                       picture while drawing it is what makes thin legs crawl. */
                    sourceSize.width: Math.max(8, Math.round(width * root.q * 1.1 * root.ratio))
                    sourceSize.height: Math.max(4, Math.round(height * root.q * 1.1 * root.ratio))
                    smooth: true
                    transform: Matrix4x4 { id: at }
                }
            }
        }
    }
    Image {
        x: 0; y: 0; z: 4
        source: "qrc:/assets/spider/body" + (Fx.rich ? "" : Theme.night) + ".png"
        width: 328; height: 720
        sourceSize.width: Math.max(8, Math.round(328 * root.q * root.ratio))
        sourceSize.height: Math.max(8, Math.round(720 * root.q * root.ratio))
        smooth: true
        transform: [Translate { x: -164; y: -220 }, Matrix4x4 { id: trunk }]
    }
}
