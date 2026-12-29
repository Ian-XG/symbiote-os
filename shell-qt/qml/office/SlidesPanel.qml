import QtQuick
import Symbiote

/* What is selected, and all that can be changed about it. Nothing is shown
   that would do nothing. */
Item {
    id: root
    property var deck
    property var win
    property var canvas
    readonly property var s: deck.sel
    readonly property var p: deck.slide
    readonly property bool any: (s.n || 0) > 0
    readonly property bool one: s.n === 1
    readonly property string kind: s.kind || ""
    signal themes()
    signal layouts()
    signal numbers()
    signal groundWanted()

    Glass { radius: 18; clarity: 0.4; fixed: true }

    component Head: Text { color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Medium; topPadding: 4 }
    component Note: Text { color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
    component Rule: Rectangle { width: parent ? parent.width : 0; height: 1; color: Theme.rule }
    component Num: Item {
        id: num
        property string label: ""
        property real value: 0
        property string suffix: ""
        property int places: 0
        property real step: 1
        signal given(real v)
        height: 26
        Rectangle { anchors.fill: parent; radius: 8; color: Theme.sunk; border.width: input.activeFocus ? 1 : 0; border.color: Theme.accent }
        Text { id: tag; x: 8; anchors.verticalCenter: parent.verticalCenter; text: num.label; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
        TextInput {
            id: input
            anchors { left: tag.right; right: parent.right; leftMargin: 4; rightMargin: 8; verticalCenter: parent.verticalCenter }
            horizontalAlignment: Text.AlignRight
            clip: true
            selectByMouse: true
            color: Theme.accent; selectionColor: Theme.accent; selectedTextColor: Theme.paper
            font.family: Theme.face; font.pixelSize: Theme.sizeXs
            property string was: Number(num.value.toFixed(num.places)) + num.suffix
            text: was
            onWasChanged: if (!activeFocus) text = was
            onActiveFocusChanged: { if (activeFocus) selectAll(); else { give(); text = Qt.binding(function () { return was }) } }
            function give() {
                var v = parseFloat(text.replace(",", "."))
                if (!isNaN(v) && Math.abs(v - Number(num.value.toFixed(num.places))) > 0.0001) num.given(v)
            }
            Keys.onReturnPressed: { give(); root.canvas.forceActiveFocus() }
            Keys.onEnterPressed: { give(); root.canvas.forceActiveFocus() }
            Keys.onEscapePressed: { text = was; root.canvas.forceActiveFocus() }
            Keys.onUpPressed: function (e) { num.given(num.value + num.step * (e.modifiers & Qt.ShiftModifier ? 10 : 1)) }
            Keys.onDownPressed: function (e) { num.given(num.value - num.step * (e.modifiers & Qt.ShiftModifier ? 10 : 1)) }
        }
        WheelHandler { enabled: input.activeFocus; onWheel: function (e) { num.given(num.value + (e.angleDelta.y > 0 ? num.step : -num.step)) } }
    }
    component Pick: Rectangle {              // as wide as the panel, whatever the words
        id: pick
        property var options: []
        property string current: ""
        signal picked(string v)
        height: 27; radius: 9
        color: Theme.sunk
        Row {
            anchors { fill: parent; margins: 2 }
            Repeater {
                model: pick.options
                Rectangle {
                    id: way
                    required property var modelData
                    readonly property bool on: pick.current === modelData.v
                    width: (pick.width - 4) / pick.options.length; height: 23; radius: 7
                    color: on ? Theme.accent : aim.hovered ? Theme.tint(0.08) : "transparent"
                    Text { anchors.centerIn: parent; text: way.modelData.t; color: way.on ? Theme.paper : Theme.accent; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                    HoverHandler { id: aim; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: pick.picked(way.modelData.v) }
                }
            }
        }
    }
    component Tool: ToolButton { implicitWidth: 27; implicitHeight: 27 }
    component Swatches: SlidesColours {
        deck: root.deck
        width: col.width
        onWanted: { var it = this; root.win.ask({ title: "A colour of your own", field: "As #rrggbb", value: it.shown || "#000000", buttons: [{ t: "Use it", a: "y", solid: true }],
                    then: function (a, t) { if (!a) return ""; if (!/^#?[0-9a-fA-F]{6}$/.test(t)) return "Six digits, like #1a2b3c"; it.chosen(t[0] === "#" ? t : "#" + t); return "" } }) }
    }

    Flickable {
        id: flick
        anchors { fill: parent; margins: 1; topMargin: 6; bottomMargin: 6 }
        contentHeight: col.height + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // Another thing is another panel: seen from its top.
        property string what: root.kind + (root.s.writing ? "w" : "")
        onWhatChanged: contentY = 0

        Column {
            id: col
            x: 14
            width: root.width - 30
            spacing: 9

            // ── the slide ──
            Column {
                visible: !root.any
                width: parent.width
                spacing: 9
                Head { text: root.p.picks > 1 ? root.p.picks + " slides" : "Slide" }
                Row {
                    spacing: 6
                    HudButton { text: "Layout"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.layouts() }
                    HudButton { text: "Theme"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.themes() }
                }
                Rule {}
                Swatches { label: "Background"; none: true; value: root.p.groundInk || ""; shown: root.p.grounded ? root.p.ground : ""; onChosen: function (v) { root.deck.setSlide("ground", v) } }
                /* From the page's own colour towards each of the theme's, never so
                   far that what is written on it is lost. */
                Flow {
                    id: blends
                    width: parent.width
                    spacing: 4
                    readonly property var all: {
                        var c = root.p.colours || [], out = [], seen = {}
                        if (c.length < 10) return out
                        function mix(a, b, k) { return String(Qt.rgba(a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, 1)) }
                        for (var i = 0; i < 7; i++) {
                            var to = i ? mix(Qt.color(c[0]), Qt.color(c[i + 3]), 0.4) : c[2]
                            if (!seen[to] && to !== c[0]) { seen[to] = true; out.push({ a: String(c[0]), b: String(to) }) }
                        }
                        return out
                    }
                    Repeater {
                        model: blends.all
                        Rectangle {
                            id: blend
                            required property var modelData
                            readonly property string v: "blend:45:" + modelData.a + ":" + modelData.b
                            readonly property bool on: root.p.groundIs === v
                            width: 28; height: 20; radius: 6
                            border.width: on ? 2 : 1
                            border.color: on ? Theme.accent : under.hovered ? Theme.accent : Theme.tint(0.22)
                            gradient: Gradient {
                                orientation: Gradient.Horizontal
                                GradientStop { position: 0; color: blend.modelData.a }
                                GradientStop { position: 1; color: blend.modelData.b }
                            }
                            HoverHandler { id: under; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: root.deck.setSlide("ground", blend.v) }
                        }
                    }
                }
                Row {
                    spacing: 6
                    HudButton { text: "Picture…"; variant: "outline"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.groundWanted() }
                    HudButton { visible: root.deck.count > 1; text: "On all slides"; variant: "outline"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.deck.setSlide("ground", root.p.groundIs || "", true) }
                }
                Rule {}
                Head { text: "Fonts of the presentation" }
                FontPicker { width: parent.width; label: "Headings"; current: root.p.headFont || ""; onPicked: function (v) { root.deck.setFonts(v, "") } }
                FontPicker { width: parent.width; label: "Text"; current: root.p.bodyFont || ""; onPicked: function (v) { root.deck.setFonts("", v) } }
                Rule {}
                Head { text: "How it comes in" }
                Pick {
                    width: parent.width
                    options: [{ v: "cut", t: "Cut" }, { v: "fade", t: "Fade" }, { v: "push", t: "Push" }, { v: "morph", t: "Morph" }]
                    current: root.p.pass_kind || "cut"
                    onPicked: function (v) { root.deck.setSlide("transition", v) }
                }
                Note { visible: root.p.pass_kind === "morph"; width: parent.width; wrapMode: Text.Wrap; text: "What is on both slides moves from its old place to its new one. Duplicate a slide and move things about." }
                HudSlider {
                    visible: root.p.pass_kind !== "cut"
                    width: parent.width
                    label: "Takes"; suffix: " ms"; minimum: 100; maximum: 2000; step: 50
                    value: root.p.pass_ms || 0
                    onMoved: function (v) { root.deck.setSlide("ms", v) }
                }
                HudDropdown {
                    visible: root.p.pass_kind === "push"
                    width: parent.width
                    options: [{ v: "0", t: "From the right" }, { v: "1", t: "From below" }, { v: "2", t: "From the left" }, { v: "3", t: "From above" }]
                    current: String(root.p.pass_from || 0)
                    onPicked: function (v) { root.deck.setSlide("from", parseInt(v)) }
                }
                Num { width: parent.width; label: "Goes on by itself after"; suffix: " s"; places: 1; value: root.p.pass_after > 0 ? root.p.pass_after / 1000 : 0; onGiven: function (v) { root.deck.setSlide("after", v) } }
                HudButton { visible: root.deck.count > 1; text: "The same for all slides"; variant: "outline"; implicitHeight: Theme.ctrlHeightSm
                            onClicked: { var k = root.p; root.deck.setSlide("transition", k.pass_kind, true); if (k.pass_kind !== "cut") root.deck.setSlide("ms", k.pass_ms, true); root.deck.setSlide("from", k.pass_from, true) } }
                Rule {}
                Row {
                    width: parent.width
                    Note { text: "Shown in the show"; width: parent.width - onShow.width; anchors.verticalCenter: parent.verticalCenter }
                    HudToggle { id: onShow; on: !root.p.hidden; onToggled: root.deck.hideSlides(!root.p.hidden) }
                }
            }

            // ── text ──
            Column {
                visible: root.any && root.s.text === true
                width: parent.width
                spacing: 9
                Head { text: root.s.writing ? (root.s.marked ? "Marked text" : "Text") : "Text" }
                FontPicker {
                    width: parent.width
                    own: [{ v: "+mj-lt", t: "Headings: " + (root.p.headFont || ""), face: root.p.headFont || "" },
                          { v: "+mn-lt", t: "Text: " + (root.p.bodyFont || ""), face: root.p.bodyFont || "" }]
                    current: root.s.fontIs || "+mn-lt"
                    placeholder: root.s.font || ""
                    onPicked: function (v) { root.deck.set("font", v) }
                }
                Row {
                    spacing: 2
                    Num { width: 58; label: ""; value: root.s.size || 0; places: 1; onGiven: function (v) { root.deck.set("size", v) } }
                    Tool { glyph: "minus"; tip: "Smaller  Ctrl+<"; onClicked: root.deck.set("smaller", 1) }
                    Tool { glyph: "plus"; tip: "Larger  Ctrl+>"; onClicked: root.deck.set("bigger", 1) }
                    Item { width: 6; height: 1 }
                    Tool { glyph: "bold"; tip: "Bold"; on: root.s.bold === true; onClicked: root.deck.set("bold", !root.s.bold) }
                    Tool { glyph: "italic"; tip: "Italic"; on: root.s.italic === true; onClicked: root.deck.set("italic", !root.s.italic) }
                    Tool { glyph: "underline"; tip: "Underline"; on: root.s.under === true; onClicked: root.deck.set("under", !root.s.under) }
                }
                Row {
                    spacing: 2
                    Repeater {
                        model: [["alignleft", "Left"], ["aligncenter", "Centre"], ["alignright", "Right"], ["justify", "Justified"]]
                        Tool { required property var modelData; required property int index; glyph: modelData[0]; tip: modelData[1]; on: root.s.align === index; onClicked: root.deck.set("align", index) }
                    }
                    Item { width: 6; height: 1 }
                    Tool { glyph: "bullets"; tip: "Points"; on: root.s.marks === 1; onClicked: root.deck.set("marks", root.s.marks === 1 ? 0 : 1) }
                    Tool { glyph: "numbers"; tip: "Numbers"; on: root.s.marks === 2; onClicked: root.deck.set("marks", root.s.marks === 2 ? 0 : 2) }
                    Tool { glyph: "right"; tip: "One level in  Tab"; onClicked: root.deck.set("level", 1) }
                }
                Row {
                    spacing: 2
                    Repeater {
                        model: [["attop", "At the top"], ["atmiddle", "In the middle"], ["atbottom", "At the bottom"]]
                        Tool { required property var modelData; required property int index; visible: root.s.anchor !== undefined; glyph: modelData[0]; tip: modelData[1]; on: root.s.anchor === index; onClicked: root.deck.set("anchor", index) }
                    }
                    Item { width: 6; height: 1 }
                    Tool { glyph: "strike"; tip: "Struck out"; on: root.s.strike === true; onClicked: root.deck.set("strike", !root.s.strike) }
                    Tool { glyph: "link"; tip: "Link"; on: !!root.s.url; onClicked: root.link(true) }
                    HudButton { text: "AA"; implicitHeight: 27; variant: root.s.caps ? "solid" : "ghost"; onClicked: root.deck.set("caps", !root.s.caps) }
                }
                Swatches { label: "Colour"; none: false; value: root.s.inkIs || ""; shown: root.s.ink || ""; onChosen: function (v) { root.deck.set("ink", v) } }
                Row {
                    spacing: 6
                    Num { width: (col.width - 6) / 2; label: "Lines"; places: 2; step: 0.05; value: root.s.spacing > 0 ? root.s.spacing : 1; onGiven: function (v) { root.deck.set("spacing", v) } }
                    Num { width: (col.width - 6) / 2; label: "Letters"; places: 1; step: 0.1; value: root.s.letters || 0; onGiven: function (v) { root.deck.set("letters", v) } }
                }
                Row {
                    spacing: 6
                    Num { width: (col.width - 6) / 2; label: "Before"; places: 1; value: root.s.before < 0 ? -root.s.before : 0; onGiven: function (v) { root.deck.set("before", v) } }
                    Num { width: (col.width - 6) / 2; label: "After"; places: 1; value: root.s.after < 0 ? -root.s.after : 0; onGiven: function (v) { root.deck.set("after", v) } }
                }
                HudDropdown {
                    visible: root.kind === "shape" && root.s.fit !== undefined
                    width: parent.width
                    options: [{ v: "0", t: "Text may run over" }, { v: "1", t: "Text shrinks to fit" }, { v: "2", t: "Box grows with text" }]
                    current: String(root.s.fit || 0)
                    onPicked: function (v) { root.deck.set("fit", parseInt(v)) }
                }
                Rule {}
            }

            // ── a table ──
            Column {
                visible: root.kind === "table"
                width: parent.width
                spacing: 9
                Head { text: "Table" }
                Row {
                    spacing: 6
                    HudButton { text: "Row"; implicitHeight: Theme.ctrlHeightSm; variant: "outline"; onClicked: root.deck.table("rowBelow") }
                    HudButton { text: "Column"; implicitHeight: Theme.ctrlHeightSm; variant: "outline"; onClicked: root.deck.table("colRight") }
                    HudButton { visible: root.s.oneCell === false && root.s.writing === true; text: "Merge"; implicitHeight: Theme.ctrlHeightSm; variant: "outline"; onClicked: root.deck.table("merge") }
                    HudButton { visible: root.s.merged === true && root.s.oneCell !== false; text: "Split"; implicitHeight: Theme.ctrlHeightSm; variant: "outline"; onClicked: root.deck.table("split") }
                }
                Pick {
                    width: parent.width
                    options: [{ v: "lines", t: "Lines" }, { v: "bands", t: "Bands" }, { v: "grid", t: "Grid" }, { v: "bare", t: "Bare" }]
                    onPicked: function (v) { root.deck.table("look:" + v) }
                }
                Row {
                    width: parent.width
                    Note { text: "First row is a heading"; width: parent.width - headed.width; anchors.verticalCenter: parent.verticalCenter }
                    HudToggle { id: headed; on: root.s.head === true; onToggled: root.deck.table("head") }
                }
                Swatches { label: root.s.writing ? "Behind these cells" : "Behind all cells"; value: root.s.fillInk || ""; shown: root.s.fill || ""; onChosen: function (v) { root.deck.set("fill", v) } }
                Rule {}
            }

            // ── a chart ──
            Column {
                visible: root.kind === "chart"
                width: parent.width
                spacing: 9
                Head { text: "Chart" }
                HudButton { text: "Edit the numbers"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.numbers() }
                HudDropdown {
                    width: parent.width
                    options: [{ v: "columns", t: "Columns" }, { v: "bars", t: "Bars" }, { v: "lines", t: "Lines" }, { v: "area", t: "Area" }, { v: "pie", t: "Pie" }, { v: "ring", t: "Ring" }, { v: "scatter", t: "Points" }]
                    current: root.s.chart || "columns"
                    onPicked: function (v) { root.deck.chart("kind", v) }
                }
                Pick {
                    visible: ["columns", "bars", "area"].indexOf(root.s.chart) >= 0
                    width: parent.width
                    options: [{ v: "0", t: "Beside" }, { v: "1", t: "Stacked" }, { v: "2", t: "To 100 %" }]
                    current: String(root.s.stack || 0)
                    onPicked: function (v) { root.deck.chart("stack", parseInt(v)) }
                }
                component Switch: Row {
                    id: sw
                    property string label
                    property string what
                    width: parent ? parent.width : 0
                    Note { text: sw.label; width: sw.width - t.width; anchors.verticalCenter: parent.verticalCenter }
                    HudToggle { id: t; on: root.s[sw.what] === true; onToggled: root.deck.chart(sw.what, !root.s[sw.what]) }
                }
                Switch { label: "Names of the colours"; what: "legend" }
                Switch { label: "Numbers on it"; what: "labels" }
                Switch { visible: root.s.chart !== "pie" && root.s.chart !== "ring"; label: "Lines across"; what: "grid" }
                Switch { visible: root.s.chart === "lines"; label: "Smooth"; what: "smooth" }
                HudField { width: parent.width; settles: true; label: "Title"; text: root.s.title || ""; onAccepted: function (t) { root.deck.chart("title", t); root.canvas.forceActiveFocus() } }
                Rule {}
            }

            // ── how it looks ──
            Column {
                visible: root.any && root.s.styled === true
                width: parent.width
                spacing: 9
                Row {
                    visible: root.kind === "picture" && root.one
                    spacing: 6
                    HudButton { text: root.canvas.cropping ? "Done" : "Crop"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.canvas.cropping = !root.canvas.cropping }
                    HudButton { visible: root.s.cropped === true; text: "All of it"; variant: "outline"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.deck.set("crop", 0) }
                    Note { text: root.s.pixels || ""; anchors.verticalCenter: parent.verticalCenter }
                }
                Swatches { visible: root.kind !== "line" && root.kind !== "picture"; label: "Fill"; value: root.s.fillInk || ""; shown: root.s.fill || ""; onChosen: function (v) { root.deck.set("fill", v) } }
                Swatches { visible: !!root.s.fill2; label: "Into"; value: ""; shown: root.s.fill2 || ""; onChosen: function (v) { root.deck.set("fill2", v) } }
                HudButton { visible: !root.s.fill2 && !!root.s.fill && root.kind === "shape"; text: "Fade into another"; variant: "outline"; implicitHeight: Theme.ctrlHeightSm; onClicked: root.deck.set("fill2", "t:0") }
                HudSlider { visible: !!root.s.fill2; width: parent.width; label: "Direction"; suffix: "°"; minimum: 0; maximum: 360; step: 15; value: Math.round(root.s.fillAngle || 0); onMoved: function (v) { root.deck.set("fillAngle", v) } }
                Swatches { label: "Line"; none: root.kind !== "line"; value: root.s.lineInk || ""; shown: root.s.line || ""; onChosen: function (v) { root.deck.set("line", v) } }
                Row {
                    visible: !!root.s.line
                    spacing: 6
                    Num { width: (col.width - 6) / 2; label: "Width"; places: 2; step: 0.5; value: root.s.lineWidth || 0; onGiven: function (v) { root.deck.set("lineWidth", v) } }
                    HudDropdown {
                        implicitWidth: (col.width - 6) / 2
                        width: (col.width - 6) / 2
                        implicitHeight: 26
                        options: [{ v: "", t: "Solid" }, { v: "dash", t: "Dashes" }, { v: "sysDot", t: "Dots" }, { v: "lgDashDot", t: "Both" }]
                        current: root.s.dash || ""
                        onPicked: function (v) { root.deck.set("dash", v) }
                    }
                }
                Row {
                    visible: root.kind === "line"
                    spacing: 6
                    readonly property var ends: [{ v: "0", t: "Plain" }, { v: "1", t: "Open arrow" }, { v: "2", t: "Arrow" }, { v: "3", t: "Sharp" }, { v: "4", t: "Diamond" }, { v: "5", t: "Dot" }]
                    HudDropdown { width: (col.width - 6) / 2; options: parent.ends; current: String(root.s.head || 0); onPicked: function (v) { root.deck.set("head", parseInt(v)) } }
                    HudDropdown { width: (col.width - 6) / 2; options: parent.ends; current: String(root.s.tail || 0); onPicked: function (v) { root.deck.set("tail", parseInt(v)) } }
                }
                HudSlider {
                    visible: root.s.canRound === true && root.one
                    width: parent.width
                    label: "Corners"; suffix: " pt"; minimum: 0; maximum: Math.max(1, Math.round(Math.min(root.s.w || 0, root.s.h || 0) / 2)); step: 1
                    value: Math.round(root.s.radius || 0)
                    onMoved: function (v) { root.deck.set("radius", v) }
                }
                Row {
                    width: parent.width
                    Note { text: "Shadow"; width: parent.width - shade.width; anchors.verticalCenter: parent.verticalCenter }
                    HudToggle { id: shade; on: root.s.shadow === true; onToggled: root.deck.set("shadow", !root.s.shadow) }
                }
                Row {
                    visible: root.s.shadow === true
                    spacing: 6
                    Num { width: (col.width - 6) / 2; label: "Soft"; value: root.s.shadowBlur || 0; onGiven: function (v) { root.deck.set("shadowBlur", v) } }
                    Num { width: (col.width - 6) / 2; label: "Away"; value: root.s.shadowDist || 0; onGiven: function (v) { root.deck.set("shadowDist", v) } }
                }
                HudSlider { width: parent.width; label: "Opacity"; minimum: 0; maximum: 100; step: 5; value: Math.round((root.s.opacity === undefined ? 1 : root.s.opacity) * 100); onMoved: function (v) { root.deck.set("opacity", v / 100) } }
                Rule {}
            }

            // ── where it is ──
            Column {
                visible: root.any && !root.s.writing
                width: parent.width
                spacing: 9
                Head { text: root.s.n > 1 ? root.s.n + " things" : "Place" }
                Grid {
                    visible: root.one
                    columns: 2
                    spacing: 6
                    Num { width: (col.width - 6) / 2; label: "X"; places: 1; value: root.s.x || 0; onGiven: function (v) { root.deck.set("x", v) } }
                    Num { width: (col.width - 6) / 2; label: "Y"; places: 1; value: root.s.y || 0; onGiven: function (v) { root.deck.set("y", v) } }
                    Num { width: (col.width - 6) / 2; label: "Width"; places: 1; value: root.s.w || 0; onGiven: function (v) { root.deck.set("w", v) } }
                    Num { width: (col.width - 6) / 2; label: "Height"; places: 1; value: root.s.h || 0; onGiven: function (v) { root.deck.set("h", v) } }
                    Num { width: (col.width - 6) / 2; label: "Turned"; suffix: "°"; places: 1; value: root.s.angle || 0; onGiven: function (v) { root.deck.set("angle", v) } }
                    Row {
                        spacing: 2
                        Tool { glyph: "flip"; tip: "Mirror"; onClicked: root.deck.set("flipH", 1) }
                        Tool { glyph: root.s.locked ? "lock" : "unlock"; tip: root.s.locked ? "Unlock" : "Lock where it is"; on: root.s.locked === true; onClicked: root.deck.lock(!root.s.locked) }
                        Tool { glyph: "link"; tip: "Link, for the show"; on: !!root.s.link; onClicked: root.link(false) }
                    }
                }
                Row {
                    spacing: 1
                    Repeater {
                        model: [["atleft", "left", "Left"], ["atcentre", "centre", "Centre"], ["atright", "right", "Right"], ["attop", "top", "Top"], ["atmiddle", "middle", "Middle"], ["atbottom", "bottom", "Bottom"]]
                        Tool { required property var modelData; glyph: modelData[0]; tip: modelData[2]; onClicked: root.deck.align(modelData[1]) }
                    }
                }
                Row {
                    spacing: 1
                    Tool { glyph: "tofront"; tip: "To the front  Ctrl+Shift+]"; onClicked: root.deck.order(2) }
                    Tool { glyph: "toback"; tip: "To the back  Ctrl+Shift+["; onClicked: root.deck.order(-2) }
                    Tool { visible: root.s.n > 1; glyph: "group"; tip: "Group  Ctrl+G"; onClicked: root.deck.group() }
                    Tool { visible: root.s.group === true; glyph: "group"; on: true; tip: "Ungroup  Ctrl+Shift+G"; onClicked: root.deck.ungroup() }
                    Tool { visible: root.s.n > 2; glyph: "evenx"; tip: "Even gaps across"; onClicked: root.deck.align("across") }
                    Tool { visible: root.s.n > 2; glyph: "eveny"; tip: "Even gaps down"; onClicked: root.deck.align("down") }
                    Tool { glyph: "trash"; tip: "Delete"; onClicked: root.deck.removeSelected() }
                }
                HudField { visible: root.one && (root.kind === "picture" || root.kind === "chart"); width: parent.width; settles: true; label: "In words"; placeholder: "for who cannot see it"; text: root.s.alt || ""
                           onAccepted: function (t) { root.deck.set("alt", t); root.canvas.forceActiveFocus() } }
            }
        }
    }
    Scroller { flick: flick; anchors { right: parent.right; rightMargin: 3; top: flick.top; bottom: flick.bottom; topMargin: 8; bottomMargin: 8 } }

    function link(text) {
        var now = text ? s.url || "" : s.link || ""
        win.ask({ title: "A link", text: "An address, or the number of a slide.", field: "https://… or 3", value: now.indexOf("slide:") === 0 ? "" : now,
                  buttons: (now ? [{ t: "Remove", a: "no" }] : []).concat([{ t: "Link", a: "y", solid: true }]),
                  then: function (a, t) {
                      if (!a) return ""
                      if (a === "no") t = ""
                      else if (/^\d+$/.test(t)) { t = root.deck.slideLink(parseInt(t) - 1); if (!t) return "There is no slide of that number" }
                      else if (t && t.indexOf(":") < 0) t = t.indexOf("@") > 0 ? "mailto:" + t : "https://" + t
                      root.deck.set(text ? "url" : "link", t)
                      return ""
                  } })
    }
}
