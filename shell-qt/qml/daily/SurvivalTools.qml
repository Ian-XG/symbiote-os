import QtQuick
import Symbiote

/* What can be worked out with nobody to ask. */
Column {
    id: tools
    property var core
    signal dark(string how, string signs)
    signal said(string text)
    spacing: 34

    component Words: Text {
        color: Theme.accent
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        font.family: Theme.face; font.pixelSize: 13; lineHeight: 1.35
    }
    component Head: Text { color: Theme.accent; font.family: Theme.face; font.pixelSize: 15; font.weight: Font.Medium }
    component Big: Text { color: Theme.accent; font.family: Theme.face; font.pixelSize: 30; font.weight: Font.Thin }
    /** A number to write, with its name over it. */
    component Ask: Column {
        id: ask
        property string name: ""
        property string key: ""
        property real start: 0
        readonly property real value: { var v = parseFloat(box.text.replace(",", ".")); return isNaN(v) ? 0 : v }
        spacing: 5
        Words { text: ask.name; color: Theme.textMuted; font.pixelSize: Theme.sizeXs }
        HudField { id: box; width: 104; maximumLength: 9; onEdited: function (t) { if (ask.key) Desk.remember("survival/" + ask.key, t) }; Component.onCompleted: text = ask.key ? Desk.recall("survival/" + ask.key, String(ask.start)) : String(ask.start) }
    }

    // ── power ──────────────────────────────────────────────────
    Column {
        width: parent.width
        spacing: 12
        Head { text: "How long a battery lasts" }
        Row {
            spacing: 14
            Ask { id: wh; name: "It holds, Wh"; key: "wh"; start: tools.core.battery.full ? Math.round(tools.core.battery.full) : 50 }
            Ask { id: watts; name: "It feeds, W"; key: "watts"; start: 10 }
            Ask { id: panel; name: "Solar panel, W"; key: "panel"; start: 100 }
        }
        Big { text: wh.value > 0 && watts.value > 0 ? time(wh.value * 0.85 / watts.value) : "—"
              function time(h) { return h >= 48 ? (h / 24).toFixed(1) + " days" : h >= 1 ? Math.floor(h) + " h " + Math.round(h % 1 * 60) + " min" : Math.round(h * 60) + " min" } }
        Words { width: parent.width; color: Theme.textMuted
                text: (panel.value > 0 && wh.value > 0 ? "The panel fills it in about " + (wh.value / (panel.value * 0.6)).toFixed(1) + " hours of full sun. " : "") + "An estimate: it counts 15 % lost on the way out of the battery, and a panel that gives 60 % of what its label says. The watts of a thing are on its label. Wh are ampere-hours times volts: 20 000 mAh at 3.7 V are 74 Wh." }
    }

    // ── water ─────────────────────────────────────────
    Column {
        width: parent.width
        spacing: 12
        Head { text: "Water to keep" }
        Row {
            spacing: 14
            Ask { id: people; name: "People"; key: "people"; start: 2 }
            Ask { id: days; name: "Days"; key: "days"; start: 7 }
        }
        Big { text: Math.round(people.value * days.value * 4) + " litres of water" }
        Words { width: parent.width; color: Theme.textMuted; text: "4 litres a day each, to drink and to wash, as Ready.gov recommends. In very hot weather the need can double." }
    }

    // ── sky ────────────────────────────────────────────────────
    Column {
        id: skies
        width: parent.width
        spacing: 12
        property date now: new Date()
        readonly property var sky: tools.core.sky(lat.value, lon.value, now)
        readonly property bool set: lat.value !== 0 || lon.value !== 0
        function clock(ms) { return isNaN(ms) ? "—" : Qt.formatTime(new Date(ms), Prefs.clock24 ? "HH:mm" : "h:mm ap") }
        function wind(a) { return ["north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"][Math.round(a / 45) % 8] }
        Timer { interval: 30000; running: true; repeat: true; onTriggered: skies.now = new Date() }
        Head { text: "Sun and moon" }
        Row {
            spacing: 14
            Ask { id: lat; name: "Latitude"; key: "lat"; start: 0 }
            Ask { id: lon; name: "Longitude"; key: "lon"; start: 0 }
        }
        Big { visible: skies.set; text: isNaN(skies.sky.rise) ? (skies.sky.up > 0 ? "The sun does not set today" : "The sun does not rise today") : skies.clock(skies.sky.rise) + " to " + skies.clock(skies.sky.set) }
        Words { width: parent.width; color: Theme.textMuted
                text: !skies.set ? "Write where you are, south and west with a minus. Maps says it, and so does a phone."
                    : "Light to walk by from " + skies.clock(skies.sky.dawn) + " to " + skies.clock(skies.sky.dusk) + ". The sun is highest at " + skies.clock(skies.sky.noon) + (skies.sky.up > 0 ? ", and now it stands in the " + skies.wind(skies.sky.at) + ", at " + Math.round(skies.sky.at) + "° from north." : ", and now it is under the horizon.") }
        Words { width: parent.width; color: Theme.textMuted; text: skies.sky.moon + ", " + Math.round(skies.sky.lit * 100) + " % of it lit." }
    }

    // ── morse ──────────────────────────────────────────────────
    Column {
        width: parent.width
        spacing: 12
        readonly property bool signs: /^[\s.\-·•_–—\/|]+$/.test(say.text) && say.text.trim() !== ""
        id: morse
        readonly property string out: signs ? say.text : tools.core.toMorse(say.text)
        Head { text: "Morse" }
        HudField { id: say; width: parent.width; placeholder: "Words, or dots and dashes"; maximumLength: 500; Component.onCompleted: text = "SOS" }
        Words { width: parent.width; text: morse.signs ? tools.core.fromMorse(say.text) : morse.out; font.family: "JetBrains Mono"; font.pixelSize: 15 }
        Row {
            spacing: 8
            HudButton { text: tools.core.sounding ? "Quiet" : "Sound it"; enabled: morse.out !== ""; onClicked: if (tools.core.sounding) tools.core.hush(); else tools.said(tools.core.sound(morse.out, 90, false)) }
            HudButton { text: "With the screen"; enabled: morse.out !== ""; onClicked: tools.dark("signs", morse.out) }
            HudButton { text: "Light"; onClicked: tools.dark("light", "") }
        }
    }

    // ── the heart ──────────────────────────────────────────────
    Column {
        width: parent.width
        spacing: 12
        Head { text: "A beat to push to" }
        Words { width: parent.width; color: Theme.textMuted; text: "110 a minute, for CPR. First aid says how." }
        HudButton { text: tools.core.sounding ? "Stop" : "Start"; onClicked: if (tools.core.sounding) tools.core.hush(); else tools.said(tools.core.beat()) }
    }

    // ── spelling ───────────────────────────────────────────────
    Column {
        width: parent.width
        spacing: 12
        Head { text: "To spell over the radio" }
        Grid {
            width: parent.width
            columns: Math.max(3, Math.floor(width / 130))
            columnSpacing: 0; rowSpacing: 7
            Repeater {
                model: "Alfa Bravo Charlie Delta Echo Foxtrot Golf Hotel India Juliett Kilo Lima Mike November Oscar Papa Quebec Romeo Sierra Tango Uniform Victor Whiskey Xray Yankee Zulu".split(" ")
                Words { required property string modelData; width: 130; text: modelData; lineHeight: 1 }
            }
        }
    }
}
