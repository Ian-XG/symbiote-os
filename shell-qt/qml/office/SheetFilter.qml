import QtQuick
import Symbiote

/* Which rows of a column to show: by what is in them, or by a condition. */
Item {
    id: root
    visible: false
    anchors.fill: parent
    property var grid
    property int column: 0
    property var now: ({ values: [] })
    property var off: ({})             // what is not to be shown
    property bool blanks: true
    property string op: ""
    readonly property var seen: now.values.filter(function (v) { return !what.text || v.text.toLowerCase().indexOf(what.text.toLowerCase()) >= 0 }).slice(0, 2000)
    signal done()

    function open(c, x, y) {
        column = c
        now = grid.filterOf(c)
        var o = {}
        for (var i = 0; i < now.values.length; i++) if (!now.values[i].on) o[now.values[i].text] = true
        off = o
        blanks = now.blanksOn
        op = now.op || ""
        than.text = now.value || ""
        what.text = ""
        card.x = Math.max(8, Math.min(width - card.width - 8, x - card.width / 2))
        card.y = Math.max(8, Math.min(height - card.height - 8, y + 6))
        visible = true
        what.focusInput()
    }
    function close() { visible = false; done() }
    function apply() {
        var q = {}
        if (op) q = { op: op, value: than.text }
        else {
            // What is searched for is what is wanted.
            var some = what.text !== "", values = []
            for (var i = 0; i < now.values.length; i++) {
                var t = now.values[i].text
                if (off[t] || (what.text && t.toLowerCase().indexOf(what.text.toLowerCase()) < 0)) some = true; else values.push(t)
            }
            if (some || !blanks) q = { values: values, blanks: blanks && !what.text }
        }
        grid.setFilter(column, q)
        close()
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: root.close(); onWheel: {} }
    Item {
        id: card
        width: 250
        height: body.height + 28
        MouseArea { anchors.fill: parent }
        Glass { radius: 16; clarity: 0.25 }
        Column {
            id: body
            x: 14; y: 14
            width: parent.width - 28
            spacing: 10
            Row {
                spacing: 6
                HudButton { width: (body.width - 6) / 2; text: "A to Z"; onClicked: { root.grid.sortFilter(root.column, false); root.close() } }
                HudButton { width: (body.width - 6) / 2; text: "Z to A"; onClicked: { root.grid.sortFilter(root.column, true); root.close() } }
            }
            HudDropdown {
                width: body.width
                current: root.op
                options: [{ v: "", t: "These values" }, { v: "equal", t: "Is" }, { v: "notEqual", t: "Is not" }, { v: "greaterThan", t: "More than" }, { v: "greaterThanOrEqual", t: "At least" }, { v: "lessThan", t: "Less than" }, { v: "lessThanOrEqual", t: "At most" }]
                onPicked: function (v) { root.op = v; if (v) than.focusInput() }
            }
            HudField { id: than; visible: root.op !== ""; width: body.width; placeholder: "A number, or a word with * in it"; onAccepted: root.apply(); onEscaped: root.close() }
            HudField { id: what; visible: root.op === ""; width: body.width; placeholder: "Find"; onAccepted: root.apply(); onEscaped: root.close() }
            Item {
                visible: root.op === ""
                width: body.width
                height: 180
                ListView {
                    id: values
                    anchors.fill: parent
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: root.seen
                    header: Item {
                        width: values.width; height: 26
                        readonly property bool all: Object.keys(root.off).length === 0
                        SheetTick { on: parent.all; text: "All"; onTapped: {
                            var o = {}
                            if (parent.all) for (var i = 0; i < root.now.values.length; i++) o[root.now.values[i].text] = true
                            root.blanks = !parent.all
                            root.off = o
                        } }
                    }
                    footer: Item {
                        width: values.width; height: visible ? 26 : 0
                        visible: root.now.blanks > 0 && !what.text
                        SheetTick { on: root.blanks; text: "Empty"; count: root.now.blanks || 0; onTapped: root.blanks = !root.blanks }
                    }
                    delegate: Item {
                        id: row
                        required property var modelData
                        width: values.width; height: 26
                        SheetTick { on: !root.off[row.modelData.text]; text: row.modelData.text; count: row.modelData.count
                                    onTapped: { var o = Object.assign({}, root.off); if (o[text]) delete o[text]; else o[text] = true; root.off = o } }
                    }
                }
            }
            Row {
                spacing: 6
                HudButton { width: (body.width - 6) / 2; variant: "ghost"; text: "Show all"; onClicked: { root.grid.setFilter(root.column, {}); root.close() } }
                HudButton { width: (body.width - 6) / 2; variant: "solid"; text: "Show these"; onClicked: root.apply() }
            }
        }
    }
}
