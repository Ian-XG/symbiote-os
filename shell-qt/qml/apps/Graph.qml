import QtQuick
import Symbiote

/* One reading over the last minute or two: a name, the figure, and the line,
 * with scan lines under it so that it reads as an amount. */
Item {
    id: root
    property string title: ""
    property string reading: ""
    property string note: ""
    /** Oldest first, 0..1. A second one is drawn thin, over the first. */
    property var series: []
    property var second: []
    readonly property int points: 60

    Rectangle { anchors.fill: parent; radius: 16; color: Theme.sheet(0.75); border.width: 1; border.color: Theme.line }
    Rectangle { anchors { fill: parent; margins: 1 } radius: 15; color: "transparent"; border.width: 1; border.color: Theme.bgVoid }
    Text {
        x: 14; y: 10
        text: root.title
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.sizeXs
    }
    Text {
        anchors { right: parent.right; rightMargin: 14; top: parent.top; topMargin: 6 }
        text: root.reading
        color: Theme.accent
        font.family: Theme.face; font.pixelSize: Theme.sizeLg; font.weight: Theme.weightLarge
    }
    Text {
        x: 14; y: 25
        width: parent.width - 28
        text: root.note
        elide: Text.ElideRight
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.size2xs
    }
    Canvas {
        id: plot
        anchors { fill: parent; leftMargin: 1; rightMargin: 1; topMargin: 44; bottomMargin: 12 }
        readonly property color ink: Theme.accent
        onInkChanged: requestPaint()
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections {
            target: root
            function onSeriesChanged() { plot.requestPaint() }
        }
        function trace(c, s) {
            var step = width / (root.points - 1)
            c.beginPath()
            for (var i = 0; i < root.points; i++) {
                var n = s.length - root.points + i
                var v = n < 0 ? 0 : Math.max(0, Math.min(1, s[n] || 0))
                var y = height - 1 - v * (height - 3)
                if (i) c.lineTo(i * step, y); else c.moveTo(0, y)
            }
        }
        onPaint: {
            var c = getContext("2d")
            c.reset()
            c.save()
            trace(c, root.series)
            c.lineTo(width, height); c.lineTo(0, height); c.closePath()
            c.clip()
            c.fillStyle = Qt.rgba(ink.r, ink.g, ink.b, 0.16)
            for (var y = 0; y < height; y += 3) c.fillRect(0, y, width, 1)
            c.restore()
            c.strokeStyle = ink
            c.lineWidth = 1.2
            trace(c, root.series)
            c.stroke()
            if (root.second.length) {
                c.globalAlpha = 0.45
                c.lineWidth = 1
                trace(c, root.second)
                c.stroke()
            }
        }
    }
}
