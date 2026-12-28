import QtQuick
import QtQuick.Window
import Symbiote

/* The letters to choose from, each family written in itself.
 *
 * What was used last comes first, then the families by kind: nobody looks for
 * a typeface by its place in the alphabet unless they know its name, and then
 * they type it. Families for other scripts are only shown when looked for. */
Item {
    id: root
    property string current: ""
    /** Written on the button when it is not `current`, as "Headings". */
    property string label: ""
    property string placeholder: ""
    /** Entries of the document's own, before everything: [{ v, t, face }] */
    property var own: []
    signal picked(string v)

    implicitWidth: 142
    implicitHeight: Theme.ctrlHeight
    property bool open: false

    readonly property var kinds: [
        { t: "Plain", all: ["Inter", "Atkinson Hyperlegible", "Cantarell", "Carlito", "Karla", "Lato", "Liberation Sans", "Linux Biolinum O", "Montserrat", "Open Sans", "Quicksand", "Roboto"] },
        { t: "Book", all: ["Caladea", "EB Garamond", "GFS Didot", "Liberation Serif", "Linux Libertine O", "Vollkorn"] },
        { t: "Headline", all: ["Bebas Neue", "Comfortaa", "Dosis", "Inter Display", "League Spartan", "Montserrat Alternates", "Open Sans Condensed", "Roboto Condensed", "Yanone Kaffeesatz"] },
        { t: "Hand", all: ["Dancing Script", "Lobster Two"] },
        { t: "Even width", all: ["Cascadia Code", "Courier Prime", "Fira Code", "Hack", "Inconsolata", "JetBrains Mono", "Liberation Mono"] }
    ]
    /* A family and its weights come as many: "Lato", "Lato Black", "Lato Thin". */
    readonly property var weight: / (Thin|Hairline|UltraLight|Extra ?Light|ExLight|Light|Book|Regular|Medium|Semi ?Bold|Demi ?Bold|Bold|Extra ?Bold|Heavy|Black|Retina|Rg)$/i
    readonly property var hidden: /^(\.|Noto |Symbol|D050000L|Droid Sans Fallback|Karla Tamil|Standard Symbols|Linux Libertine (Initials|Mono)|Linux Biolinum Keyboard)/

    /** [{ v, t, face, head }], as the words in the box have it. `head` opens a group. */
    function list(words) {
        var have = Qt.fontFamilies(), there = {}, out = [], put = {}, group = "", i, k
        for (i = 0; i < have.length; i++) there[have[i]] = true
        var w = words.trim().toLowerCase()
        function add(f, kind, t, face) {
            if (put[f] || (w !== "" && (t || f).toLowerCase().indexOf(w) < 0)) return
            put[f] = true
            out.push({ v: f, t: t || f, face: face || f, head: kind !== group ? kind : "" })
            group = kind
        }
        for (i = 0; i < own.length; i++) add(own[i].v, "This document", own[i].t, own[i].face)
        if (w === "") {
            var last = Store.value("office/fonts", "").split("|")
            for (i = 0; i < last.length; i++) if (there[last[i]]) add(last[i], "Used last")
            put = {}
        }
        for (k = 0; k < kinds.length; k++)
            for (i = 0; i < kinds[k].all.length; i++) if (there[kinds[k].all[i]]) add(kinds[k].all[i], kinds[k].t)
        for (i = 0; i < have.length; i++)
            if (!hidden.test(have[i]) && !weight.test(have[i])) add(have[i], "Others")
        if (w !== "")
            for (i = 0; i < have.length; i++)
                if (have[i][0] !== ".") add(have[i], weight.test(have[i]) ? "Weights" : "Other scripts")
        return out
    }
    function take(v) {
        open = false
        var mine = own.some(function (o) { return o.v === v })
        if (!mine) {
            var last = Store.value("office/fonts", "").split("|").filter(function (f) { return f !== "" && f !== v })
            last.unshift(v)
            Store.setValue("office/fonts", last.slice(0, 4).join("|"))
        }
        if (v !== current) picked(v)
    }
    readonly property var mine: { for (var i = 0; i < own.length; i++) if (own[i].v === current) return own[i]; return null }

    activeFocusOnTab: true
    Keys.onSpacePressed: open = true
    Keys.onReturnPressed: open = true

    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: root.open ? Theme.tint(0.05) : "transparent"
        border.width: 1
        border.color: root.open || over.hovered || root.activeFocus ? Theme.accent : Theme.hairline
    }
    HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
    TapHandler { onTapped: root.open = !root.open }
    Text {
        id: what
        visible: root.label !== ""
        anchors { left: parent.left; leftMargin: 13; verticalCenter: parent.verticalCenter }
        text: root.label
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.size2xs
    }
    Text {
        anchors { left: what.visible ? what.right : parent.left; leftMargin: what.visible ? 8 : 13
                  right: turn.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
        horizontalAlignment: what.visible ? Text.AlignRight : Text.AlignLeft
        text: root.mine ? root.mine.t : root.current || root.placeholder || "—"
        color: Theme.accent
        elide: Text.ElideRight
        font.family: root.mine ? root.mine.face : root.current || root.placeholder || Theme.face
        font.pixelSize: Theme.sizeSm
    }
    GlyphIcon {
        id: turn
        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
        width: 11; height: 11
        glyph: "down"; stroke: Theme.textMuted
    }

    Item {
        id: overlay
        parent: root.Window.contentItem
        anchors.fill: parent
        visible: root.open
        z: 9000
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: root.open = false; onWheel: function (e) { e.accepted = true } }
        Item {
            id: sheet
            readonly property point at: root.open && overlay.parent ? root.mapToItem(overlay.parent, 0, 0) : Qt.point(0, 0)
            width: 264
            height: Math.min(overlay.height - 24, 400)
            x: Math.max(12, Math.min(overlay.width - width - 12, at.x + root.width - width))
            y: Math.max(12, Math.min(overlay.height - height - 12, at.y + root.height + 4))
            MouseArea { anchors.fill: parent }
            Glass { moves: true; fleeting: false; radius: 18; clarity: 0.12 }
            HudField {
                id: box
                x: 10; y: 10
                width: parent.width - 20
                placeholder: "Search fonts"
                onEscaped: root.open = false
                onAccepted: if (rows.count > 0) root.take(rows.model[Math.max(0, rows.currentIndex)].v)
                Keys.onDownPressed: rows.currentIndex = Math.min(rows.count - 1, rows.currentIndex + 1)
                Keys.onUpPressed: rows.currentIndex = Math.max(0, rows.currentIndex - 1)
            }
            Text {
                visible: rows.count === 0
                anchors.centerIn: rows
                text: "None by that name"
                color: Theme.textMuted
                font.family: Theme.face; font.pixelSize: Theme.sizeXs
            }
            ListView {
                id: rows
                anchors { fill: parent; margins: 6; topMargin: box.height + 18 }
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: root.open ? root.list(box.text) : []
                highlightMoveDuration: 0
                // At the one in use; when something is looked for, at the first found.
                onModelChanged: {
                    var at = 0
                    if (box.text === "") for (var i = 0; i < count; i++) if (model[i].v === root.current) at = i
                    currentIndex = at
                    positionViewAtIndex(at, ListView.Center)
                }
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property bool on: modelData.v === root.current
                    readonly property bool lit: under.hovered || ListView.isCurrentItem
                    width: ListView.view.width
                    height: 30 + lead
                    readonly property int lead: modelData.head ? 24 : 0
                    Text {
                        visible: row.lead > 0
                        x: 14; y: 7
                        text: row.modelData.head
                        color: Theme.textMuted
                        font.family: Theme.face; font.pixelSize: Theme.size2xs
                    }
                    Rectangle { anchors { fill: parent; topMargin: row.lead } radius: 10; color: row.lit ? Theme.accent : "transparent" }
                    Rectangle { visible: row.on; x: 5; width: 4; height: 4; y: row.lead + 13; color: row.lit ? Theme.paper : Theme.accent }
                    Text {
                        anchors { left: parent.left; leftMargin: 14; right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter; verticalCenterOffset: row.lead / 2 }
                        text: row.modelData.t
                        elide: Text.ElideRight
                        color: row.lit ? Theme.paper : Theme.accent
                        font.family: row.modelData.face; font.pixelSize: 15
                    }
                    HoverHandler { id: under; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.take(row.modelData.v) }
                }
            }
        }
    }
    onOpenChanged: if (open) { box.clear(); box.focusInput() }
    onVisibleChanged: if (!visible) open = false
    Component.onDestruction: open = false
}
