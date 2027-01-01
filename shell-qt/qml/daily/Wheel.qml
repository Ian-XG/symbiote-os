import QtQuick
import Symbiote

/* A number to turn with the wheel, the arrows or by typing it. */
Item {
    id: wheel
    property int value: 0
    property int most: 59
    property string word: ""
    /** Shown in place of the number, as 12 for 0. */
    property string shownAs: ""
    signal moved(int v)
    property string typed: ""
    width: 112; height: 104
    activeFocusOnTab: true
    function by(n) { typed = ""; moved(((value + n) % (most + 1) + most + 1) % (most + 1)) }
    Keys.onUpPressed: by(1)
    Keys.onDownPressed: by(-1)
    Keys.onPressed: function (e) {
        if (e.text >= "0" && e.text <= "9" && e.text !== "") {
            var t = Number(typed + e.text)
            typed = t > most || typed.length > 1 ? e.text : typed + e.text
            moved(Math.min(most, Number(typed)))
            e.accepted = true
        }
    }
    onActiveFocusChanged: typed = ""
    Rectangle { anchors { fill: parent; topMargin: 18; bottomMargin: 18 } radius: 14; color: wheel.activeFocus ? Theme.sunk : "transparent"; border { width: 1; color: wheel.activeFocus ? Theme.accent : Theme.line } }
    Row {
        anchors.centerIn: parent
        spacing: 4
        Huge { id: digits; text: wheel.shownAs || (wheel.value < 10 ? "0" : "") + wheel.value; font.pixelSize: 44 }
        Text { visible: text !== ""; anchors.baseline: digits.baseline; text: wheel.word; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
    }
    WheelHandler { onWheel: function (e) { wheel.by(e.angleDelta.y > 0 ? 1 : -1) } }
    TapHandler { onTapped: wheel.forceActiveFocus() }
    Step { glyph: "up"; anchors.top: parent.top; onHit: wheel.by(1) }
    Step { glyph: "down"; anchors.bottom: parent.bottom; onHit: wheel.by(-1) }
    component Step: Item {
        id: step
        property string glyph: ""
        signal hit()
        anchors.horizontalCenter: parent.horizontalCenter
        width: 60; height: 17
        GlyphIcon { anchors.centerIn: parent; width: 11; height: 11; glyph: step.glyph; stroke: hot.hovered ? Theme.accent : Theme.textMuted }
        HoverHandler { id: hot; cursorShape: Qt.PointingHandCursor }
        TapHandler { onPressedChanged: if (pressed) { step.hit(); rep.start() } else rep.stop() }
        Timer { id: rep; interval: 380; repeat: true; onTriggered: { interval = 70; step.hit() } onRunningChanged: if (!running) interval = 380 }
    }
    component Huge: Text {
        color: Theme.accent
        font.family: Theme.face; font.weight: Font.Thin
    }
}
