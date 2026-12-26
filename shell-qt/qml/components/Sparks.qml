import QtQuick
import Symbiote

/* Specks thrown off a control that did something. A fixed pool: a burst that
   finds nothing free is a smaller burst, not a longer frame. */
Item {
    id: root
    property bool busy: false

    function around(item, n) {
        var o = item.mapToItem(root, 0, 0), w = item.width, h = item.height
        for (var i = 0; i < pool.count && n > 0; i++) {
            var s = pool.itemAt(i)
            if (s.life > 0) continue
            var flat = Math.random() < 0.7
            s.x = o.x + (flat ? Math.random() * w : (Math.random() < 0.5 ? 0 : w))
            s.y = o.y + (flat ? (Math.random() < 0.5 ? 0 : h) : Math.random() * h)
            s.vx = (Math.random() - 0.5) * 260
            s.vy = (Math.random() - 0.5) * 170
            s.fade = 1.1 + Math.random() * 1.6
            s.life = 1
            n--
        }
        busy = true
    }

    Repeater {
        id: pool
        model: 90
        Rectangle {
            property real vx: 0
            property real vy: 0
            property real fade: 1
            property real life: 0
            visible: life > 0
            width: life > 0.6 ? 3 : 2
            height: 2
            color: Theme.accent
            opacity: Math.min(1, life * 1.6)
        }
    }

    Connections {
        target: Fx
        enabled: root.busy
        function onTick(dt) {
            var alive = false
            for (var i = 0; i < pool.count; i++) {
                var s = pool.itemAt(i)
                if (s.life <= 0) continue
                s.x += s.vx * dt; s.y += s.vy * dt
                s.vx *= 0.9; s.vy *= 0.9
                s.life -= dt * s.fade
                alive = true
            }
            root.busy = alive
        }
    }
}
