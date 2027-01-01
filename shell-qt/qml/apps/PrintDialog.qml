import QtQuick
import Symbiote

/* On paper: which printer, how many, which pages.
 *
 * begin({ title, pages, landscape, pdf, send })
 *   pages      false for something with only one
 *   pdf        a function that exports it instead, or nothing
 *   send       function (how): hands it over, and returns why not or "" */
FocusScope {
    id: root
    visible: false
    property var job: ({})
    property string printer: ""
    property int copies: 1
    property bool both: false
    property bool grey: false
    property string why: ""
    readonly property bool ready: Printing.state === "on" && Printing.list.length > 0

    signal said(string text)

    function begin(j) {
        job = j
        copies = 1
        which.text = ""
        why = ""
        Printing.look()
        visible = true
        forceActiveFocus()
    }
    function go() {
        if (!ready) return
        if (which.text.trim() !== "" && Printing.pages(which.text) === "") { why = "Pages are written like 1-3, 5"; return }
        var no = job.send({ printer: printer, copies: copies, pages: which.text, both: both, grey: grey, landscape: job.landscape === true })
        if (no) { why = no; return }
        visible = false
        said("Sent to " + title(printer))
    }
    function title(name) {
        for (var i = 0; i < Printing.list.length; i++) if (Printing.list[i].name === name) return Printing.list[i].title
        return name
    }
    // The one used last, if it is there; else the one it is set up for.
    function choose() {
        var l = Printing.list
        if (!l.some(function (p) { return p.name === root.printer })) printer = l.length ? l[0].name : ""
    }
    Connections { target: Printing; function onListChanged() { root.choose() } }

    component Line: Item {
        property alias t: word.text
        width: parent.width; height: 34
        Text { id: word; anchors.verticalCenter: parent.verticalCenter; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.veil
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true
                    onWheel: function (e) { e.accepted = true }
                    onClicked: root.visible = false }
    }
    Keys.onEscapePressed: visible = false
    Keys.onReturnPressed: go()
    Keys.onEnterPressed: go()

    Item {
        width: Math.min(root.width - 32, 400)
        height: col.implicitHeight + 40
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.round((parent.height - height) * 0.42)
        Glass { radius: 20; clarity: 0.3 }
        MouseArea { anchors.fill: parent }
        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 10
            Text { width: parent.width; text: root.ready ? "Print" : Printing.state !== "on" ? "Printing is off" : Printing.looking ? "Looking for printers" : "No printer answers"
                   color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeLg }
            Text { width: parent.width; text: root.ready ? (root.job.title || "") : Printing.state !== "on" ? "It is turned on once, in Settings, and finds the printers by itself."
                                            : Printing.looking ? "It takes a few seconds to hear them all." : "Is it switched on, and on the same network or plugged in? One can also be added by hand in Settings."
                   textFormat: Text.PlainText; elide: Text.ElideMiddle; wrapMode: root.ready ? Text.NoWrap : Text.Wrap; lineHeight: 1.2
                   color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeSm }
            Column {
                visible: root.ready
                width: parent.width
                Line { t: "Printer"
                    HudDropdown { anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                                  options: Printing.list.map(function (p) { return { v: p.name, t: p.title } })
                                  current: root.printer
                                  onPicked: function (v) { root.printer = v } } }
                Line { t: "Copies"
                    Row {
                        anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                        spacing: 10
                        HudButton { text: "−"; implicitWidth: 32; enabled: root.copies > 1; onClicked: root.copies-- }
                        Text { width: 26; horizontalAlignment: Text.AlignHCenter; anchors.verticalCenter: parent.verticalCenter; text: root.copies
                               color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeMd }
                        HudButton { text: "+"; implicitWidth: 32; enabled: root.copies < 99; onClicked: root.copies++ }
                    } }
                Line { t: "Pages"; visible: root.job.pages !== false
                    HudField { id: which; width: 150; placeholder: "All, or 1-3, 5"; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                               onEdited: root.why = ""; onAccepted: root.go(); onEscaped: root.visible = false } }
                Line { t: "On both sides"; visible: root.job.pages !== false
                    HudToggle { on: root.both; onToggled: root.both = !root.both; anchors { right: parent.right; verticalCenter: parent.verticalCenter } } }
                Line { t: "Without colour"
                    HudToggle { on: root.grey; onToggled: root.grey = !root.grey; anchors { right: parent.right; verticalCenter: parent.verticalCenter } } }
            }
            Text { visible: root.why !== ""; width: parent.width; text: root.why; textFormat: Text.PlainText; wrapMode: Text.Wrap
                   color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Medium }
            Row {
                anchors.right: parent.right
                spacing: 8
                HudButton { text: "Cancel"; variant: "ghost"; onClicked: root.visible = false }
                HudButton { visible: !!root.job.pdf; text: "As PDF…"; onClicked: { root.visible = false; root.job.pdf() } }
                HudButton { visible: !root.ready; text: "Settings"; variant: "solid"; onClicked: { root.visible = false; Host.shell("settings:PRINTERS") } }
                HudButton { visible: root.ready; text: "Print"; variant: "solid"; onClicked: root.go() }
            }
        }
    }
}
