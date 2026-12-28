import QtQuick
import Symbiote

/* How the chosen cells look, or the chosen chart. Comes and goes at the side. */
Item {
    id: root
    property var grid
    property var win
    readonly property var look: grid ? grid.look : ({})
    readonly property bool chart: !!grid && grid.chart >= 0
    readonly property var c: chart ? grid.chartLook : ({ lines: [] })
    readonly property int inner: width - 32
    signal done()
    function set(what, v) { grid.setLook(what, v); done() }
    width: 252
    readonly property real wants: flick.contentHeight + 2

    readonly property var greys: ["", "#111111", "#4d4d4d", "#8a8a8a", "#bdbdbd", "#e4e4e4", "#f4f4f4", "#ffffff"]
    readonly property var hues: ["#c0392b", "#d9741a", "#c79a06", "#2e8b57", "#178f9e", "#2f6fde", "#7a52c7", "#c2478d"]
    readonly property var pale: ["#f8dcd8", "#fbe6d2", "#faf0c8", "#d9efe1", "#d5eef1", "#dbe6fb", "#e8dff7", "#f7deec"]

    component Head: Text { color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs; topPadding: 4 }
    component Line: Rectangle { width: root.inner; height: 1; color: Theme.line }
    component Swatches: Grid {
        id: sw
        property var all: []
        property var now
        signal picked(var v)
        columns: 8
        spacing: 7
        Repeater {
            model: sw.all
            Item {
                id: dot
                required property string modelData
                readonly property bool here: modelData === "" ? !sw.now : !!sw.now && Qt.colorEqual(sw.now, modelData)
                width: 21; height: 21
                Rectangle { anchors.fill: parent; radius: 11; color: "transparent"; border.width: dot.here ? 1.5 : 0; border.color: Theme.accent }
                Rectangle {
                    anchors.centerIn: parent
                    width: 15; height: 15; radius: 8
                    color: dot.modelData || "transparent"
                    border.width: 1; border.color: Theme.hairline
                    Rectangle { visible: dot.modelData === ""; anchors.centerIn: parent; width: 13; height: 1; rotation: -45; color: Theme.accent }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                TapHandler { onTapped: sw.picked(dot.modelData === "" ? null : dot.modelData) }
            }
        }
    }
    component Toggle: Item {
        id: tg
        property string text: ""
        property bool on: false
        signal toggled()
        width: root.inner; height: 24
        Text { anchors.verticalCenter: parent.verticalCenter; text: tg.text; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
        HudToggle { anchors { right: parent.right; verticalCenter: parent.verticalCenter } on: tg.on; onToggled: tg.toggled() }
    }

    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: function (w) { flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - w.angleDelta.y * 0.5)) } }
    // It stays while other things come and go over it, so it does not look through.
    Rectangle { anchors.fill: parent; radius: 18; color: Theme.paper }
    Glass { radius: 18; clarity: 0.3; fixed: true }
    Flickable {
        id: flick
        anchors { fill: parent; margins: 1 }
        clip: true
        interactive: false
        contentHeight: (root.chart ? ofChart : ofCells).height + 28

        // ── cells ───────────────────────────────────────────────
        Column {
            id: ofCells
            visible: !root.chart
            x: 15; y: 13
            width: root.inner
            spacing: 9
            Head { text: "Text"; topPadding: 0 }
            Item {
                width: root.inner; height: 30
                Row {
                    spacing: 1
                    ToolButton { glyph: "bold"; tip: "Bold   Ctrl+B"; on: !!root.look.bold; onClicked: root.set("bold", !on) }
                    ToolButton { glyph: "italic"; tip: "Italic   Ctrl+I"; on: !!root.look.italic; onClicked: root.set("italic", !on) }
                    ToolButton { glyph: "underline"; tip: "Underline   Ctrl+U"; on: !!root.look.underline; onClicked: root.set("underline", !on) }
                    ToolButton { glyph: "strike"; tip: "Strike through   Ctrl+5"; on: !!root.look.strike; onClicked: root.set("strike", !on) }
                }
                Row {
                    anchors.right: parent.right
                    ToolButton { glyph: "minus"; tip: "Smaller"; onClicked: root.set("size", root.look.size - 1) }
                    Text { width: 24; height: 30; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; text: Math.round((root.look.size || 0) * 10) / 10; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                    ToolButton { glyph: "plus"; tip: "Larger"; onClicked: root.set("size", root.look.size + 1) }
                }
            }
            Item {
                width: root.inner; height: 30
                Row {
                    spacing: 1
                    ToolButton { glyph: "alignleft"; tip: "Left"; on: root.look.h === "left"; onClicked: root.set("h", "left") }
                    ToolButton { glyph: "aligncenter"; tip: "Middle"; on: root.look.h === "center"; onClicked: root.set("h", "center") }
                    ToolButton { glyph: "alignright"; tip: "Right"; on: root.look.h === "right"; onClicked: root.set("h", "right") }
                    ToolButton { glyph: "rows"; tip: "Wrap long text"; on: !!root.look.wrap; onClicked: root.set("wrap", !on) }
                }
                HudDropdown {
                    anchors.right: parent.right
                    width: 86
                    current: root.look.v || "bottom"
                    options: [{ v: "top", t: "Top" }, { v: "middle", t: "Middle" }, { v: "bottom", t: "Bottom" }]
                    onPicked: function (v) { root.set("v", v) }
                }
            }
            Line {}
            FontPicker { width: root.inner; current: root.look.font || "Inter"; onPicked: function (v) { root.set("font", v) } }
            Head { text: "Number" }
            HudDropdown {
                id: format
                width: root.inner
                readonly property var known: [{ v: "", t: "Automatic" }, { v: "#,##0", t: "1,234" }, { v: "#,##0.00", t: "1,234.50" }, { v: "0%", t: "12%" }, { v: "0.0%", t: "12.3%" },
                    { v: "[$$]#,##0.00", t: "$1,234.50" }, { v: "#,##0.00\\ [$€]", t: "1,234.50 €" }, { v: "[$£]#,##0.00", t: "£1,234.50" }, { v: "0.00E+00", t: "1.23E+03" }, { v: "yyyy-mm-dd", t: "2025-03-09" }, { v: "d mmm yyyy", t: "9 Mar 2025" },
                    { v: "dddd", t: "Sunday" }, { v: "h:mm", t: "14:05" }, { v: "yyyy-mm-dd h:mm", t: "2025-03-09 14:05" }, { v: "[h]:mm", t: "Hours, 27:30" }, { v: "@", t: "As typed" }]
                readonly property bool own: !!root.look.format && !known.some(function (k) { return k.v === root.look.format })
                options: known.concat(own ? [{ v: root.look.format, t: root.look.format }] : [], [{ v: "own", t: "Another…" }])
                current: root.look.format || ""
                onPicked: function (v) {
                    if (v !== "own") return root.set("format", v)
                    root.win.ask({ title: "Number format", text: "0 is a digit that is always there, # one that is there if needed. Like #,##0.00 or d mmm yyyy", field: "Format", value: root.look.format || "", buttons: [{ t: "Use it", a: "y", solid: true }],
                                   then: function (a, t) { if (a) root.set("format", t.trim()); return "" } })
                }
            }
            Item {
                width: root.inner; height: 28
                Text { anchors.verticalCenter: parent.verticalCenter; text: "Digits after the point"; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                Row { anchors.right: parent.right
                    ToolButton { glyph: "minus"; tip: "Fewer"; onClicked: { root.grid.setPlaces(-1); root.done() } }
                    ToolButton { glyph: "plus"; tip: "More"; onClicked: { root.grid.setPlaces(1); root.done() } } }
            }
            Line {}
            Head { text: "Fill" }
            Swatches { all: root.greys.concat(root.pale, root.hues); now: root.look.fill; onPicked: function (v) { root.set("fill", v) } }
            Head { text: "Colour of the text" }
            Swatches { all: root.greys.concat(root.hues); now: root.look.ink; onPicked: function (v) { root.set("ink", v) } }
            Line {}
            Head { text: "Lines" }
            Row {
                spacing: 6
                component Frame: Item {
                    id: fr
                    property string where: ""
                    property int kind: 1
                    property var sides: [0, 0, 0, 0]       // left, top, right, bottom
                    property bool cross: false
                    property string tip: ""
                    width: 30; height: 30
                    Rectangle { anchors.fill: parent; radius: 9; color: over.hovered ? Theme.tint(0.09) : "transparent" }
                    Item {
                        anchors.centerIn: parent; width: 15; height: 15
                        Rectangle { anchors.fill: parent; color: "transparent"; border.width: 1; border.color: Theme.tint(0.2) }
                        Rectangle { visible: fr.cross; x: 7; width: 1; height: 15; color: Theme.accent }
                        Rectangle { visible: fr.cross; y: 7; height: 1; width: 15; color: Theme.accent }
                        Rectangle { width: fr.sides[0]; height: 15; color: Theme.accent }
                        Rectangle { height: fr.sides[1]; width: 15; color: Theme.accent }
                        Rectangle { x: 15 - width; width: fr.sides[2]; height: 15; color: Theme.accent }
                        Rectangle { y: 15 - height; height: fr.sides[3]; width: 15; color: Theme.accent }
                    }
                    HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: { root.grid.setBorders(fr.where, fr.kind, "transparent"); root.done() } }
                }
                Frame { where: "none"; kind: 0 }
                Frame { where: "all"; sides: [1, 1, 1, 1]; cross: true }
                Frame { where: "outer"; sides: [1, 1, 1, 1] }
                Frame { where: "outer"; kind: 2; sides: [2, 2, 2, 2] }
                Frame { where: "bottom"; sides: [0, 0, 0, 1] }
                Frame { where: "top"; sides: [0, 1, 0, 0] }
            }
            Line {}
            Head { text: "Depending on the value" }
            Repeater {
                model: root.chart || !root.grid ? [] : (root.grid.look, root.grid.rules())
                Item {
                    id: rule
                    required property var modelData
                    required property int index
                    width: root.inner; height: 26
                    Rectangle { id: spot; width: 13; height: 13; radius: 7; anchors.verticalCenter: parent.verticalCenter; color: rule.modelData.fill || "transparent"; border.width: 1; border.color: Theme.hairline }
                    Text { anchors { left: spot.right; leftMargin: 8; right: gone.left; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; textFormat: Text.PlainText
                           text: rule.modelData.where + "  " + rule.modelData.words; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                    ToolButton { id: gone; anchors.right: parent.right; implicitHeight: 24; glyph: "close"; tip: "Forget it"; onClicked: { root.grid.removeRule(rule.index); root.done() } }
                }
            }
            HudDropdown {
                id: rule
                width: root.inner
                placeholder: "Add one…"
                current: ""
                property string kind: ""
                options: [{ v: "greaterThan", t: "More than…" }, { v: "lessThan", t: "Less than…" }, { v: "equal", t: "Equal to…" }, { v: "contains", t: "Contains…" }, { v: "top", t: "Highest ten" }, { v: "low", t: "Lowest ten" },
                          { v: "above", t: "Above average" }, { v: "twice", t: "There more than once" }, { v: "bar", t: "Bars" }, { v: "scale", t: "Shades" }, { v: "formula", t: "A formula is true…" }]
                onPicked: function (v) { rule.kind = v; if (["greaterThan", "lessThan", "equal", "contains", "formula"].indexOf(v) >= 0) than.focusInput(); else add("#d9d9d9") }
                function add(fill) {
                    var k = kind, q = { kind: k, a: than.text, fill: fill }
                    if (k === "top" || k === "low") q = { kind: "top", a: 10, bottom: k === "low", fill: fill }
                    if (k === "above") q = { kind: "average", fill: fill }
                    if (k === "bar") q.fill = "#b8b8b8"
                    if (k === "scale") q.fill = "#9a9a9a"
                    q.bold = k !== "bar" && k !== "scale"
                    kind = ""; than.text = ""
                    root.grid.addRule(q); root.done()
                }
            }
            HudField { id: than; visible: rule.kind !== ""; width: root.inner; placeholder: rule.kind === "contains" ? "A word" : rule.kind === "formula" ? "=A1>B1" : "A number, or =B1"; onEscaped: { rule.kind = ""; root.done() } }
            Swatches { visible: rule.kind !== ""; all: ["#d9d9d9", "#a6a6a6"].concat(root.pale.slice(0, 6)); onPicked: function (v) { if (than.text) rule.add(v) } }
            Text { visible: rule.kind !== ""; width: root.inner; wrapMode: Text.Wrap; text: "Then press the fill it should have"; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
        }

        // ── a chart ─────────────────────────────────────────────
        Column {
            id: ofChart
            visible: root.chart
            x: 15; y: 13
            width: root.inner
            spacing: 9
            function put(what, v) { root.grid.setChart(what, v) }
            readonly property int kind: root.c.kind === undefined ? 0 : root.c.kind
            readonly property bool round: kind === 4 || kind === 5
            Head { text: "Chart"; topPadding: 0 }
            HudDropdown { width: root.inner; current: String(ofChart.kind); options: root.grid ? root.grid.chartKinds().map(function (k) { return { v: String(k.v), t: k.t } }) : []; onPicked: function (v) { ofChart.put("kind", parseInt(v)) } }
            HudField { width: root.inner; settles: true; placeholder: "Title"; text: root.c.title || ""; onAccepted: function (t) { ofChart.put("title", t) } onEscaped: root.done() }
            Row {
                visible: !ofChart.round
                spacing: 6
                HudField { width: (root.inner - 6) / 2; settles: true; placeholder: "Below"; text: root.c.xTitle || ""; onAccepted: function (t) { ofChart.put("xTitle", t) } }
                HudField { width: (root.inner - 6) / 2; settles: true; placeholder: "Beside"; text: root.c.yTitle || ""; onAccepted: function (t) { ofChart.put("yTitle", t) } }
            }
            Line {}
            Head { text: "Names" }
            HudSegmented { current: root.c.legend || ""; options: [{ v: "", t: "None" }, { v: "t", t: "Top" }, { v: "r", t: "Right" }, { v: "b", t: "Below" }]; onPicked: function (v) { ofChart.put("legend", v) } }
            Toggle { text: ofChart.round ? "Numbers, not percent" : "Numbers on it"; on: !!root.c.labels; onToggled: ofChart.put("labels", !on) }
            Toggle { visible: !ofChart.round; text: "Lines behind"; on: !!root.c.grid; onToggled: ofChart.put("grid", !on) }
            Toggle { visible: !ofChart.round && ofChart.kind !== 6 && root.c.lines.length > 1; text: "On top of each other"; on: !!root.c.stacked; onToggled: ofChart.put("stacked", !on) }
            Toggle { visible: !ofChart.round && ofChart.kind !== 6 && root.c.lines.length > 1; text: "As parts of the whole"; on: !!root.c.percent; onToggled: ofChart.put("percent", !on) }
            Toggle { visible: ofChart.kind === 2 || ofChart.kind === 6; text: "Smooth"; on: !!root.c.smooth; onToggled: ofChart.put("smooth", !on) }
            Toggle { visible: ofChart.kind === 2; text: "Dots"; on: !!root.c.marks; onToggled: ofChart.put("marks", !on) }
            Toggle { visible: ofChart.kind === 6; text: "Joined"; on: !!root.c.joined; onToggled: ofChart.put("joined", !on) }
            Line { visible: !ofChart.round }
            Repeater {
                model: ofChart.round ? [] : (root.c.lines || []).slice(0, 8)
                Column {
                    id: one
                    required property var modelData
                    required property int index
                    spacing: 6
                    Text { width: root.inner; elide: Text.ElideRight; textFormat: Text.PlainText; text: one.modelData.name || "Row " + (one.index + 1); color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                    Swatches { all: [""].concat(root.hues.slice(0, 7)); now: one.modelData.color; onPicked: function (v) { ofChart.put("color" + one.index, v) } }
                }
            }
            HudButton { width: root.inner; variant: "outline"; text: "Delete the chart"; onClicked: { root.grid.removeChart(); root.done() } }
        }
    }
}
