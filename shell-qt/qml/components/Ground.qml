import QtQuick
import Symbiote

/* The wallpaper: a white television signal with the spider living in it.
 *
 * Three layers. The scene (the spider and the specks) is drawn first, black on
 * white even at night, and is never shown directly when there is a GPU: the ground shader reads it, bends
 * the scan lines round it and draws the result. The glass then reads that. */
Item {
    id: root
    property alias spider: spider

    onWidthChanged: Fx.area = Qt.size(Math.max(1, width), Math.max(1, height))
    onHeightChanged: Fx.area = Qt.size(Math.max(1, width), Math.max(1, height))

    Item {
        id: scene
        anchors.fill: parent

        // What stands still, and what is photographed for the glass.
        Item {
        id: still
        anchors.fill: parent

        Rectangle { anchors.fill: parent; color: Fx.rich ? "#ffffff" : Theme.bgVoid }

        /* The still picture of the signal, for machines that cannot run it.
           Painted once per size; only the band of static below moves. */
        Canvas {
            id: lines
            anchors.fill: parent
            visible: !Fx.rich && Prefs.scanline
            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                if (!visible) return
                var cx = spider.centreX, cy = spider.centreY, r = spider.unit * 1.25
                for (var y = 2.5; y < height; y += 5) {
                    var wave = 0.5 + 0.5 * Math.sin(y * 0.009)
                    var close = Math.abs(y - cy) < r * 1.5
                    ctx.strokeStyle = Theme.tint((0.04 + 0.09 * wave) * (0.4 + Prefs.texture))
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    if (!close) {
                        ctx.moveTo(0, y); ctx.lineTo(width, y)
                    } else {
                        // Lines near the spider part round it.
                        for (var x = 0; x <= width; x += Math.abs(x - cx) < r * 2 ? 8 : 40) {
                            var dx = (x - cx) / r, dy = (y - cy) / r
                            var push = Math.exp(-(dx * dx + dy * dy) * 1.6) * 20
                            var yy = y + (dy < 0 ? -push : push)
                            if (x === 0) ctx.moveTo(x, yy); else ctx.lineTo(x, yy)
                        }
                        // The steps do not land on the edge of every screen.
                        ctx.lineTo(width, y)
                    }
                    ctx.stroke()
                }
            }
            Connections {
                target: Prefs
                function onTextureChanged() { lines.requestPaint() }
                function onDarkChanged() { lines.requestPaint() }
            }
            Connections {
                target: spider
                function onUnitChanged() { lines.requestPaint() }
                function onCentreXChanged() { lines.requestPaint() }
                function onCentreYChanged() { lines.requestPaint() }
            }
        }

        Spider {
            id: spider
            anchors.fill: parent
            shown: Prefs.spider
        }
        }
        Image {
            visible: !Fx.rich && Prefs.scanline && Prefs.grain > 0
            source: "qrc:/assets/static" + Theme.night + ".png"
            fillMode: Image.TileHorizontally
            width: parent.width
            height: 56
            smooth: false
            opacity: Math.min(1, Prefs.grain * 1.6 * (1 + Fx.traffic))
            NumberAnimation on y {
                from: -56; to: root.height
                duration: 16000
                loops: Animation.Infinite
                running: !Fx.rich && Prefs.scanline && Prefs.motionMoves
            }
        }

        // Specks drifting through the signal, stepping aside for the pointer.
        Repeater {
            id: motes
            model: Fx.rich && Prefs.scanline && Prefs.motionMoves ? 44 : 0
            Rectangle {
                property real px: Math.random()
                property real py: Math.random()
                property real speed: 0.004 + Math.random() * 0.012
                property real phase: Math.random() * 7
                property real ox: 0
                property real oy: 0
                width: 2; height: 2
                color: "#000000"
            }
        }
    }

    ShaderEffectSource {
        id: sceneTexture
        sourceItem: Fx.rich ? scene : null
        /* Kept off the screen this way and not with `visible: false`, which
           everything inside the scene would inherit. */
        hideSource: true
        live: true
        mipmap: true
        smooth: true
        visible: false
        width: 1; height: 1
    }

    Loader {
        id: picture
        active: Fx.rich
        anchors.fill: parent
        sourceComponent: ShaderEffect {
            fragmentShader: "qrc:/shaders/ground.frag.qsb"
            property var scene: sceneTexture
            property real t: Fx.time
            property real tex: Prefs.scanline ? Prefs.texture : 0
            // The network is the one thing that thickens the static.
            property real grain: Prefs.scanline ? Prefs.grain * (1 + 1.6 * Fx.traffic) : 0
            property real dissolve: Fx.dissolve
            property real dark: Prefs.dark ? 1 : 0
            property size area: Fx.area
            property vector3d pointer: Qt.vector3d(Fx.pointer.x, Fx.pointer.y, Fx.pointerOn)
            property vector3d ring: Qt.vector3d(Fx.ring.x, Fx.ring.y, Fx.ringAge)
        }
    }

    /* The finished ground at logical size, for the glass. A high density panel
       has four times the pixels and the glass blurs them away again. */
    ShaderEffectSource {
        id: groundTexture
        sourceItem: Fx.rich ? picture : null
        textureSize: Qt.size(Math.max(1, root.width), Math.max(1, root.height))
        live: true
        mipmap: true
        smooth: true
        visible: false
        width: 1; height: 1
        Component.onCompleted: Fx.ground = groundTexture
    }

    /* Without shaders the glass bends a photograph of this. Taken again when the
       picture is another; the spider's breathing is not worth one. */
    Timer {
        id: photograph
        interval: 350
        running: !Fx.rich
        onTriggered: still.grabToImage(function (shot) { Photos.setDesk(shot.image) },
                                       Qt.size(root.width, root.height))
    }
    Connections {
        target: Prefs
        enabled: !Fx.rich
        function onDarkChanged() { photograph.restart() }
        function onTextureChanged() { photograph.restart() }
        function onScanlineChanged() { photograph.restart() }
        function onSpiderChanged() { photograph.restart() }
    }
    Connections {
        target: Fx
        enabled: !Fx.rich
        function onAreaChanged() { photograph.restart() }
    }

    Connections {
        target: Fx
        function onTick(dt) {
            var ease = 1 - Math.exp(-dt * 5)
            for (var i = 0; i < motes.count; i++) {
                var m = motes.itemAt(i)
                if (!m) continue
                m.px = (m.px + m.speed * dt) % 1
                var x = m.px * root.width
                var y = m.py * root.height + Math.sin(Fx.time * 0.4 + m.phase) * 14
                var dx = x + m.ox - Fx.pointer.x, dy = y + m.oy - Fx.pointer.y
                var d = Math.sqrt(dx * dx + dy * dy)
                var f = Fx.pointerInside && d < 110 ? (110 - d) * 0.9 / (d || 1) : 0
                m.ox += ((f ? m.ox + dx * f : 0) - m.ox) * ease
                m.oy += ((f ? m.oy + dy * f : 0) - m.oy) * ease
                m.x = Math.round(x + m.ox)
                m.y = Math.round(y + m.oy)
                m.opacity = 0.35 + 0.3 * Math.sin(Fx.time + m.phase)
            }
        }
    }
}
