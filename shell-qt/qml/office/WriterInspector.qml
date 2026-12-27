import QtQuick
import Symbiote

/* What the text at the caret is like, and the sheet it is on. */
Item {
    id: side
    property var paper: null
    property string tab: "text"
    signal asked(string what)
    readonly property var h: paper ? paper.here : ({})
    readonly property var sheet: paper ? paper.sheet : ({})
    readonly property bool inTable: h.table === true
    readonly property bool onPicture: h.picture === true

    Glass { radius: 18; clarity: 0.2; fixed: true }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: function (w) { w.accepted = true } }

    component Head: Text {
        width: parent ? parent.width : 0
        topPadding: 8
        color: Theme.accent
        font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Medium
    }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: Theme.rule }
    component Pair: Item {
        property string label: ""
        width: parent ? parent.width : 0
        height: 27
        Text { anchors { left: parent.left; verticalCenter: parent.verticalCenter }
               text: parent.label; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
    }
    component Tool: ToolButton { implicitWidth: 27; implicitHeight: 27 }

    HudSegmented {
        id: tabs
        anchors { top: parent.top; topMargin: 14; horizontalCenter: parent.horizontalCenter }
        options: [{ v: "text", t: "Text" }].concat(side.inTable ? [{ v: "table", t: "Table" }] : side.onPicture ? [{ v: "picture", t: "Picture" }] : [], [{ v: "page", t: "Page" }])
        current: side.tab === "table" && !side.inTable || side.tab === "picture" && !side.onPicture ? "text" : side.tab
        onPicked: function (v) { side.tab = v }
    }
    onOnPictureChanged: if (onPicture) tab = "picture"; else if (tab === "picture") tab = "text"

    Flickable {
        id: flick
        anchors { fill: parent; topMargin: 50; bottomMargin: 8; leftMargin: 16; rightMargin: 16 }
        contentHeight: col.height + 10
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: flick.width
            spacing: 8

            // ── text ───────────────────────────────────────────
            Column {
                visible: tabs.current === "text"
                width: parent.width
                spacing: 8
                Pair {
                    label: "Style"
                    HudDropdown { anchors.right: parent.right; width: 142; options: side.paper ? side.paper.styles : []; current: side.h.style || ""
                                  onPicked: function (v) { side.paper.act("style", v) } }
                }
                Item {
                    width: parent.width; height: 24
                    HudButton { anchors.right: parent.right; implicitHeight: Theme.ctrlHeightSm; variant: "ghost"; text: "Change the style to this"
                                onClicked: side.asked("matchStyle") }
                }
                Line {}
                Pair {
                    label: "Font"
                    HudDropdown {
                        anchors.right: parent.right; width: 142
                        options: { var o = [], f = side.paper ? side.paper.fonts() : []; for (var i = 0; i < f.length; i++) o.push({ v: f[i], t: f[i] }); return o }
                        current: side.h.font || ""
                        placeholder: side.h.font || "—"
                        onPicked: function (v) { side.paper.act("font", v) }
                    }
                }
                WriterStep { width: parent.width; label: "Size"; value: side.h.size || 0; least: 2; most: 400; digits: 1; unit: " pt"
                             onPicked: function (v) { side.paper.act("size", v) } }
                Row {
                    spacing: 2
                    Tool { glyph: "bold"; tip: "Bold  Ctrl+B"; on: side.h.bold === true; onClicked: side.paper.act("bold") }
                    Tool { glyph: "italic"; tip: "Italic  Ctrl+I"; on: side.h.italic === true; onClicked: side.paper.act("italic") }
                    Tool { glyph: "underline"; tip: "Underline  Ctrl+U"; on: side.h.underline === true; onClicked: side.paper.act("underline") }
                    Tool { glyph: "strike"; tip: "Strike through"; on: side.h.strike === true; onClicked: side.paper.act("strike") }
                    Tool { glyph: "raise"; tip: "Superscript  Ctrl+."; on: side.h.sup === true; onClicked: side.paper.act("sup") }
                    Tool { glyph: "lower"; tip: "Subscript  Ctrl+,"; on: side.h.sub === true; onClicked: side.paper.act("sub") }
                    Tool { glyph: "close"; tip: "Plain  Ctrl+Space"; onClicked: side.paper.act("plain") }
                }
                Head { text: "Colour" }
                WriterInks { current: side.h.color || ""; onPicked: function (v) { side.paper.act("color", v) } }
                Head { text: "Highlight" }
                WriterInks { behind: true; current: side.h.highlight || ""; onPicked: function (v) { side.paper.act("highlight", v) } }
                Line {}
                Head { text: "Paragraph"; topPadding: 2 }
                Row {
                    spacing: 2
                    Tool { glyph: "alignleft"; tip: "Left  Ctrl+L"; on: side.h.align === "left"; onClicked: side.paper.act("align", "left") }
                    Tool { glyph: "aligncenter"; tip: "Centre  Ctrl+E"; on: side.h.align === "center"; onClicked: side.paper.act("align", "center") }
                    Tool { glyph: "alignright"; tip: "Right  Ctrl+R"; on: side.h.align === "right"; onClicked: side.paper.act("align", "right") }
                    Tool { glyph: "justify"; tip: "Both edges  Ctrl+J"; on: side.h.align === "justify"; onClicked: side.paper.act("align", "justify") }
                    Item { width: 10; height: 1 }
                    Tool { glyph: "left"; tip: "Less indent"; onClicked: side.paper.act("indent", -1) }
                    Tool { glyph: "right"; tip: "More indent"; onClicked: side.paper.act("indent", 1) }
                }
                WriterStep { width: parent.width; label: "Lines"; value: side.h.line || 1; by: 0.1; least: 0.5; most: 5; digits: 2; unit: "×"
                             onPicked: function (v) { side.paper.act("line", v) } }
                WriterStep { width: parent.width; label: "Space before"; value: side.h.before || 0; most: 200; digits: 1; unit: " pt"; onPicked: function (v) { side.paper.act("before", v) } }
                WriterStep { width: parent.width; label: "Space after"; value: side.h.after || 0; most: 200; digits: 1; unit: " pt"; onPicked: function (v) { side.paper.act("after", v) } }
                WriterStep { width: parent.width; label: "Indent left"; value: side.h.left || 0; most: 400; by: 6; digits: 1; unit: " pt"; onPicked: function (v) { side.paper.act("left", v) } }
                WriterStep { width: parent.width; label: "Indent right"; value: side.h.right || 0; most: 400; by: 6; digits: 1; unit: " pt"; onPicked: function (v) { side.paper.act("right", v) } }
                WriterStep { width: parent.width; label: "First line"; value: side.h.first || 0; least: -200; most: 200; by: 6; digits: 1; unit: " pt"; onPicked: function (v) { side.paper.act("first", v) } }
                Pair { label: "Stay with the next"; HudToggle { anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                       on: side.h.keepNext === true; onToggled: side.paper.act("keepNext") } }
            }

            // ── table ──────────────────────────────────────────
            Column {
                visible: tabs.current === "table"
                width: parent.width
                spacing: 8
                Pair { label: "Lines"
                    HudDropdown { anchors.right: parent.right; width: 142; placeholder: "Choose"; options: [{ v: "grid", t: "All round" }, { v: "lines", t: "Between rows" }, { v: "plain", t: "None" }]
                                  onPicked: function (v) { side.paper.act("tableLook", v) } } }
                Pair { label: "First row is headings"; HudToggle { anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                       on: side.h.headers > 0; onToggled: side.paper.act("headers") } }
                Head { text: "Rows" }
                Flow {
                    width: parent.width; spacing: 6
                    HudButton { implicitHeight: 24; text: "Above"; onClicked: side.paper.act("rowAbove") }
                    HudButton { implicitHeight: 24; text: "Below"; onClicked: side.paper.act("rowBelow") }
                    HudButton { implicitHeight: 24; text: "Remove"; variant: "ghost"; onClicked: side.paper.act("deleteRow") }
                }
                Head { text: "Columns" }
                Flow {
                    width: parent.width; spacing: 6
                    HudButton { implicitHeight: 24; text: "Left"; onClicked: side.paper.act("colLeft") }
                    HudButton { implicitHeight: 24; text: "Right"; onClicked: side.paper.act("colRight") }
                    HudButton { implicitHeight: 24; text: "Remove"; variant: "ghost"; onClicked: side.paper.act("deleteColumn") }
                    HudButton { implicitHeight: 24; text: "Same width"; onClicked: side.paper.act("equal") }
                }
                Line {}
                Head { text: "Cells" }
                Flow {
                    width: parent.width; spacing: 6
                    HudButton { implicitHeight: 24; text: "Join"; enabled: side.h.cells === true; onClicked: side.paper.act("merge") }
                    HudButton { implicitHeight: 24; text: "Split"; enabled: side.h.spans === true; onClicked: side.paper.act("split") }
                }
                Pair { label: "Text at the"
                    HudSegmented { anchors.right: parent.right; options: [{ v: "top", t: "Top" }, { v: "middle", t: "Mid" }, { v: "bottom", t: "End" }]
                                   onPicked: function (v) { current = v; side.paper.act("cellAlign", v) } } }
                Head { text: "Fill" }
                WriterInks { behind: true; current: side.h.cellColor || ""; onPicked: function (v) { side.paper.act("cellColor", v) } }
                Item { width: 1; height: 4 }
                HudButton { implicitHeight: 24; text: "Remove the table"; onClicked: side.paper.act("deleteTable") }
            }

            // ── picture ────────────────────────────────────────
            Column {
                visible: tabs.current === "picture"
                width: parent.width
                spacing: 8
                readonly property real mm: 25.4 / 72
                WriterStep { width: parent.width; label: "Width"; value: (side.h.width || 1) * parent.mm; least: 3; most: 700; by: 5; unit: " mm"
                             onPicked: function (v) { var w = v / parent.mm; side.paper.resizePicture(w, w * side.h.height / side.h.width) } }
                WriterStep { width: parent.width; label: "Height"; value: (side.h.height || 1) * parent.mm; least: 3; most: 700; by: 5; unit: " mm"
                             onPicked: function (v) { var t = v / parent.mm; side.paper.resizePicture(t * side.h.width / side.h.height, t) } }
                Row {
                    spacing: 2
                    Tool { glyph: "alignleft"; tip: "Left"; on: side.h.align === "left"; onClicked: side.paper.act("align", "left") }
                    Tool { glyph: "aligncenter"; tip: "Centre"; on: side.h.align === "center"; onClicked: side.paper.act("align", "center") }
                    Tool { glyph: "alignright"; tip: "Right"; on: side.h.align === "right"; onClicked: side.paper.act("align", "right") }
                }
                Head { text: "In words, for who cannot see it" }
                HudField { width: parent.width; text: side.h.alt || ""; placeholder: "A map of the network"; onAccepted: function (t) { side.paper.act("alt", t) } }
            }

            // ── page ───────────────────────────────────────────
            Column {
                visible: tabs.current === "page"
                width: parent.width
                spacing: 8
                Text { visible: side.sheet.sections > 1; text: "Section " + side.sheet.section + " of " + side.sheet.sections
                       color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                Pair { label: "Paper"
                    HudDropdown { anchors.right: parent.right; width: 142; current: side.sheet.paper || ""
                                  placeholder: (side.sheet.width || 0) + " × " + (side.sheet.height || 0)
                                  options: [{ v: "A4", t: "A4" }, { v: "Letter", t: "Letter" }, { v: "Legal", t: "Legal" }, { v: "A5", t: "A5" }, { v: "A3", t: "A3" }]
                                  onPicked: function (v) { side.paper.act("paper", v) } } }
                Pair { label: "Lies"
                    HudSegmented { anchors.right: parent.right; options: [{ v: "t", t: "Upright" }, { v: "w", t: "Wide" }]; current: side.sheet.wide ? "w" : "t"
                                   onPicked: function (v) { side.paper.act("wide", v === "w") } } }
                Head { text: "Margins" }
                WriterStep { width: parent.width; label: "Top"; value: side.sheet.t || 0; most: 140; digits: 1; unit: " mm"; onPicked: function (v) { side.paper.act("margins", { t: v }) } }
                WriterStep { width: parent.width; label: "Bottom"; value: side.sheet.b || 0; most: 140; digits: 1; unit: " mm"; onPicked: function (v) { side.paper.act("margins", { b: v }) } }
                WriterStep { width: parent.width; label: "Left"; value: side.sheet.l || 0; most: 120; digits: 1; unit: " mm"; onPicked: function (v) { side.paper.act("margins", { l: v }) } }
                WriterStep { width: parent.width; label: "Right"; value: side.sheet.r || 0; most: 120; digits: 1; unit: " mm"; onPicked: function (v) { side.paper.act("margins", { r: v }) } }
                Line {}
                Head { text: "Head and foot" }
                Flow {
                    width: parent.width; spacing: 6
                    HudButton { implicitHeight: 24; text: "Write the head"; onClicked: { side.paper.act("header"); side.asked("focus") } }
                    HudButton { implicitHeight: 24; text: "Write the foot"; onClicked: { side.paper.act("footer"); side.asked("focus") } }
                }
                Pair { label: "First page differs"; HudToggle { anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                       on: side.sheet.firstDiffers === true; onToggled: side.paper.act("firstDiffers", !on) } }
                Pair { label: "Page numbers"
                    Row { anchors.right: parent.right; spacing: 2
                        Tool { glyph: "alignleft"; tip: "At the left"; onClicked: side.paper.act("pageNumbers", "left") }
                        Tool { glyph: "aligncenter"; tip: "In the middle"; onClicked: side.paper.act("pageNumbers", "center") }
                        Tool { glyph: "alignright"; tip: "At the right"; onClicked: side.paper.act("pageNumbers", "right") } } }
            }
        }
    }
    Scroller { flick: flick; anchors { right: parent.right; rightMargin: 3; top: flick.top; bottom: flick.bottom } }
}
