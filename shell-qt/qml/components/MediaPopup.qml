import QtQuick
import Symbiote

/* Volume and brightness, as sliders you drag.
 *
 * There was no mute button. Muting was done by clicking the word VOLUME — an
 * undiscoverable gesture on a label that looks like a label, with nothing
 * anywhere saying it was possible. The tray icon changed colour to show the
 * state, which is not a state anyone can read: red-on-dark and green-on-dark
 * at 16px are the same icon to most people at a glance, and identical to
 * anyone colour-blind.
 */
Item {
    id: root
    signal dismissed()

    property string edge: "bottom"
    property real inset: 0
    onVisibleChanged: if (visible) Sound.look()

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: root.dismissed()
    }

    TraySheet {
        width: 300
        height: col.implicitHeight + 34
        edge: root.edge
        inset: root.inset
        shown: root.visible

        Column {
            id: col
            anchors { left: parent.left; right: parent.right; top: parent.top
                      leftMargin: 17; rightMargin: 17; topMargin: 17 }
            spacing: 18

            /* What plays, in whichever program. */
            Item {
                visible: Playing.there
                width: parent.width
                height: 36
                Column {
                    anchors { left: parent.left; right: keys.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    component Words: Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; font.family: Theme.face }
                    Words { text: Playing.title; color: Theme.accent; font.pixelSize: Theme.sizeSm }
                    Words { visible: text !== ""; text: Playing.by; color: Theme.textMuted; font.pixelSize: Theme.sizeXs }
                }
                MouseArea {
                    anchors { left: parent.left; right: keys.left; top: parent.top; bottom: parent.bottom }
                    enabled: Playing.canRaise
                    cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: { Playing.raise(); root.dismissed() }
                }
                Row {
                    id: keys
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    spacing: 2
                    component Key: Item {
                        id: key
                        property string glyph: ""
                        property bool can: true
                        signal pressed()
                        width: 30; height: 30
                        opacity: can ? 1 : 0.3
                        Rectangle { anchors.fill: parent; radius: 10; color: Theme.accent; opacity: over.hovered && key.can ? 0.08 : 0 }
                        GlyphIcon { anchors.centerIn: parent; width: 14; height: 14; glyph: key.glyph; stroke: Theme.accent }
                        HoverHandler { id: over; cursorShape: key.can ? Qt.PointingHandCursor : Qt.ArrowCursor }
                        TapHandler { enabled: key.can; onTapped: key.pressed() }
                    }
                    Key { glyph: "before"; can: Playing.canBack; onPressed: Playing.back() }
                    Key { glyph: Playing.playing ? "pause" : "play"; onPressed: Playing.toggle() }
                    Key { glyph: "next"; can: Playing.canNext; onPressed: Playing.next() }
                }
            }
            Rectangle { visible: Playing.there; width: parent.width; height: 1; color: Theme.rule }

            HudSlider {
                width: parent.width
                label: "Volume"
                value: Media.volume
                muted: Media.muted
                enabled: Media.audioAvailable
                absent: !Media.audioAvailable
                absentText: "no audio device"
                onMoved: function (v) { Media.setVolume(v) }

                /* The mute button, sitting in the slider's own label row where
                   the eye already is. Says which state it will put you in, not
                   which state you are in — a button labelled MUTE that means
                   "currently muted" is the classic way to make a control
                   unreadable. */
                HudButton {
                    text: Media.muted ? "Unmute" : "Mute"
                    danger: Media.muted
                    enabled: Media.audioAvailable
                    onClicked: Media.setMuted(!Media.muted)
                }
            }

            HudDropdown {
                // Only when there is something to choose.
                visible: Sound.outputs.length > 1
                width: parent.width
                options: Sound.outputs.map(function (o) { return { v: String(o.id), t: o.title } })
                current: { var l = Sound.outputs; for (var i = 0; i < l.length; i++) if (l[i].first) return String(l[i].id); return "" }
                onPicked: function (v) { Sound.use(Number(v)) }
            }

            HudSlider {
                width: parent.width
                label: Media.together ? "All the monitors" : "Brightness"
                value: Media.brightness
                enabled: Media.backlightAvailable
                absent: !Media.backlightAvailable
                absentText: "this screen has its own buttons"
                // 5% floor: a black panel hides the control that undoes it.
                minimum: 5
                onMoved: function (v) { Media.setBrightness(v) }
            }
            Repeater {
                model: Media.monitors
                HudSlider {
                    required property var modelData
                    width: parent ? parent.width : 0
                    label: modelData.name
                    value: Media.lights[modelData.id] || 0
                    minimum: 5
                    onMoved: function (v) { Media.setLight(modelData.id, v) }
                }
            }

            Rectangle { width: parent.width; height: 1; color: Theme.rule }

            /* The screen after dark. The rest of it is in Settings, under
               Night; these are the ones reached for with tired eyes. */
            component Choice: Item {
                property string label: ""
                default property alias control: holder.data
                width: parent.width
                height: Theme.ctrlHeight
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: parent.label
                    color: Theme.textBody
                    font.family: Theme.face
                    font.pixelSize: Theme.sizeXs
                }
                Item {
                    id: holder
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    width: childrenRect.width; height: childrenRect.height
                }
            }
            Choice {
                label: "Dark"
                HudToggle { on: Prefs.dark; onToggled: Prefs.setDark(!Prefs.dark) }
            }
            Choice {
                label: "Night shift"
                HudToggle {
                    on: Prefs.filterNow !== "off"
                    // Off means off now, whatever turned it on.
                    onToggled: {
                        if (Prefs.filterNow !== "off") { Prefs.filter = "off"; Prefs.nightMode = false }
                        else { Prefs.filter = "warm"; Prefs.filterWhen = "always" }
                    }
                }
            }
            Choice {
                label: "Night mode"
                HudToggle { on: Prefs.nightMode; onToggled: Prefs.nightMode = !Prefs.nightMode }
            }
        }
    }
}
