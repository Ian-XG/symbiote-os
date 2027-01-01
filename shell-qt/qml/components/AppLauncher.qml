import QtQuick
import Symbiote

/* The launcher: everything on the machine, in two drawers.
 *
 * It used to be one grid with four ad-hoc groups — SYSTEM, RECON, DEFENSE,
 * INSTALLED — derived from which drawn glyph an entry happened to have. That
 * held for the nine curated tools it was written for. It does not hold for a
 * few hundred desktop entries plus every command-line tool in the image: a text
 * editor and a password cracker landed in the same bucket, and INSTALLED became
 * a wall of identical tiles you scrolled past rather than searched.
 *
 * So: apps and tools are separate, and tools are divided by the phase of an
 * attack they serve, in words anyone doing this work already has. You look for "something that sniffs traffic", not for a program whose
 * name you would have to know in advance.
 *
 * Search still crosses both drawers. Knowing the name is the one case where
 * categories are in the way.
 */
Item {
    id: root
    signal launched(string id, string exec)
    /** A command-line tool: no window of its own, so the shell opens one. */
    signal launchedTool(string id, string title, string probe)
    signal dismissed()
    signal contextRequested(string id, real sx, real sy)
    /** What has a window open. */
    property var openIds: []

    property string query: ""

    /* Which corner the sheet grows from. The launcher button moves with the
       taskbar, and a panel that opens at the bottom left while its button is
       at the top right is a panel that came from nowhere. */
    property string edge: "bottom"
    property real inset: 0

    /** "apps" | "tools" */
    property string mode: "apps"
    property string category: ""

    // Everything, in one list, with the two axes already on each entry.
    // An installed system has nothing to install.
    readonly property var catalog: Prefs.apps.filter(function (a) {
        return a.id !== "install" || Apps.isInstalled(a.id)
    }).concat(Apps.discovered).concat(Apps.tools)

    function matches(app) {
        if (root.query === "")
            return true
        const q = root.query.toLowerCase()
        return app.title.toLowerCase().indexOf(q) !== -1
            || String(app.id).toLowerCase().indexOf(q) !== -1
            || String(app.category || "").toLowerCase().indexOf(q) !== -1
            // Keywords and GenericName off the desktop entry, so the terminal
            // answers to "terminal" and not only to "foot".
            || String(app.search || "").toLowerCase().indexOf(q) !== -1
    }

    readonly property bool searching: query !== ""

    // Search ignores the drawers; browsing respects them.
    readonly property var pool: {
        var out = []
        for (var i = 0; i < catalog.length; i++) {
            var a = catalog[i]
            if (!matches(a)) continue
            if (!root.searching) {
                var isTool = a.kind === "tool"
                if (root.mode === "tools" && !isTool) continue
                if (root.mode === "apps" && isTool) continue
                if (root.mode === "tools" && root.category !== ""
                    && a.category !== root.category) continue
            }
            out.push(a)
        }
        // What is called that goes before what only mentions it.
        if (root.searching) {
            var q = root.query.toLowerCase()
            var far = function (a) { var at = a.title.toLowerCase().indexOf(q); return at === 0 ? 0 : at > 0 ? 1 : 2 }
            out = out.map(function (a, i) { return { a: a, i: i, f: far(a) } })
                     .sort(function (x, y) { return x.f - y.f || x.i - y.i }).map(function (x) { return x.a })
        }
        return out
    }

    readonly property int toolCount: {
        var n = 0
        for (var i = 0; i < catalog.length; i++)
            if (catalog[i].kind === "tool") n++
        return n
    }
    readonly property int appCount: catalog.length - toolCount

    /* The categories with something in them, in the order of an attack. Computed from
       the merged catalogue rather than taken from the service: the curated
       tools live in QML and the service cannot see them. */
    readonly property var categories: {
        var counts = {}
        for (var i = 0; i < catalog.length; i++) {
            var a = catalog[i]
            if (a.kind !== "tool") continue
            if (root.searching && !matches(a)) continue
            var c = a.category || "Other"
            counts[c] = (counts[c] || 0) + 1
        }
        var order = Apps.categoryOrder
        var out = [{ v: "", t: "All tools", n: root.toolCount }]
        for (var j = 0; j < order.length; j++)
            if (counts[order[j]])
                out.push({ v: order[j], t: order[j], n: counts[order[j]] })
        return out
    }

    function canOpen(entry) {
        return entry.exec !== undefined || entry.bin !== undefined
            || entry.id === "settings" || Apps.isInstalled(entry.id)
    }
    function open(entry) {
        if (entry.bin !== undefined) launchedTool(entry.id, entry.title, entry.probe || "")
        else launched(entry.id, entry.exec || "")
    }

    // Only the tools drawer has anything to filter by.
    readonly property bool sidebarVisible: mode === "tools" && !searching

    onModeChanged: category = ""

    // click-away
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: root.dismissed()
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.veil
        opacity: root.visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
    }

    // ── the sheet ──────────────────────────────────────────────
    /* Sized to what is in it, up to a ceiling.
       A fixed 540 left the applications drawer as a mostly empty box with two
       rows of tiles floating at the top of it — the panel looked broken rather
       than roomy. Past the ceiling the grid scrolls, which is the point of
       having categories at all. */
    readonly property int sheetWidth: Math.min(720, width - 36)
    readonly property int gridWidth: sheetWidth - 36 - (sidebarVisible ? 184 : 0)
    readonly property int columns: Math.max(1, Math.floor(gridWidth / 104))
    readonly property int rowsNeeded: Math.max(1, Math.ceil(pool.length / columns))

    Item {
        id: sheet
        width: root.sheetWidth
        height: Math.min(500,
                         Math.max(root.sidebarVisible ? 372 : 232,
                                  124 + root.rowsNeeded * 84),
                         root.height - root.inset - 36)
        Behavior on height {
            enabled: Prefs.motionOn
            NumberAnimation { duration: Prefs.dur(Theme.durFast); easing.type: Theme.easeOut }
        }

        // Anchored to the corner the launcher button is actually in.
        // Down either side that is the top, beside the bar and not over it.
        x: root.edge === "right" ? root.width - width - root.inset - 12
         : root.edge === "left" ? root.inset + 12 : 18
        y: root.edge === "top" ? root.inset + 12
         : root.edge === "bottom" ? root.height - height - root.inset - 12 : 12

        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onWheel: function (wheel) { wheel.accepted = true }
        }

        opacity: root.visible ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Prefs.dur(Theme.durFast) } }
        transform: Translate {
            y: root.visible || !Prefs.motionMoves
               ? 0 : (root.edge === "bottom" ? Theme.slide : -Theme.slide)
            Behavior on y { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                              easing.type: Theme.easeOut } }
        }

        Glass { moves: true; clarity: Math.min(0.4, Prefs.clarity); radius: 22 }

        // ── header ─────────────────────────────────────────────
        Item {
            id: header
            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 18 }
            height: 74

            /* Two tabs, written out rather than repeated over a model.
               The rule below has to know where each one is, and reaching for
               a Repeater's delegates through the parent's `children` list
               depends on where the Repeater itself sits in that list — which
               is exactly the kind of thing that is right until somebody adds
               a sibling. Two named items cannot go wrong. */
            Row {
                id: modeTabs
                spacing: 0

                ModeTab {
                    id: appsTab
                    value: "apps"
                    label: "Applications"
                    count: root.appCount
                }
                ModeTab {
                    id: toolsTab
                    value: "tools"
                    label: "Tools"
                    count: root.toolCount
                }
            }

            /* One rule that slides between the two tabs. Two rules that each
               fade would say "something changed"; this says which way. */
            Rectangle {
                y: Theme.navRow - 4
                x: root.mode === "tools" ? toolsTab.x : appsTab.x
                // Under the words, not under the gap to the next tab.
                width: (root.mode === "tools" ? toolsTab.width : appsTab.width) - 24
                height: 1
                color: Theme.accent

                Behavior on x { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                                  easing.type: Theme.easeOut } }
                Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                                      easing.type: Theme.easeOut } }
            }

            Text {
                anchors { right: parent.right; top: parent.top; topMargin: 8 }
                text: root.pool.length + " of " + root.catalog.length
                    + (root.searching ? " matching" : " installed")
                color: Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.size2xs
            }

            HudField {
                id: search
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                label: "Search"
                placeholder: "apps and tools"
                onEdited: function (t) { root.query = t }
                // Type a name, press Enter: the first thing found that can run.
                onAccepted: {
                    var hit = root.searching ? root.pool.find(root.canOpen) : undefined
                    if (hit) root.open(hit)
                }
                // Escape reaches the window's own binding only when nothing has
                // keyboard focus, and the search box always does.
                onEscaped: root.dismissed()
            }
        }

        // ── category sidebar ───────────────────────────────────
        Item {
            id: sidebar
            anchors { left: parent.left; leftMargin: 18
                      top: header.bottom; topMargin: 14
                      bottom: parent.bottom; bottomMargin: 18 }
            width: root.sidebarVisible ? 180 : 0
            clip: true
            visible: width > 0
            Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durMed)
                                                  easing.type: Theme.easeOut } }

            Rectangle {
                anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
                width: 1
                color: Theme.line
            }

            ListView {
                anchors { fill: parent; rightMargin: 12 }
                clip: true
                model: root.categories
                interactive: contentHeight > height

                delegate: Item {
                    id: catRow
                    required property var modelData
                    width: ListView.view.width
                    height: Theme.navRow - 4

                    readonly property bool on: catRow.modelData.v === root.category

                    HoverHandler { id: catHover; cursorShape: Qt.PointingHandCursor }
                    TapHandler { onTapped: root.category = catRow.modelData.v }

                    ScanFill {
                        radius: 9
                        level: catRow.on ? 1 : catHover.hovered ? hint : 0
                        opacity: catRow.on ? 1 : hintOpacity
                        Behavior on level { NumberAnimation { duration: Prefs.dur(200) } }
                    }
                    Text {
                        anchors { left: parent.left; leftMargin: 10; right: catCount.left
                                  rightMargin: 6; verticalCenter: parent.verticalCenter }
                        text: catRow.modelData.t
                        color: catRow.on ? Theme.paper : Theme.textBody
                        font.family: Theme.face
                        font.pixelSize: Theme.navText
                        font.weight: Theme.navWeight
                        elide: Text.ElideRight
                    }
                    Text {
                        id: catCount
                        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: catRow.modelData.n
                        color: catRow.on ? Theme.paper : Theme.textMuted
                        font.family: Theme.face
                        font.pixelSize: Theme.sizeXs
                    }
                }
            }
        }

        // ── the grid ───────────────────────────────────────────
        GridView {
            id: grid
            anchors { left: sidebar.right; leftMargin: root.sidebarVisible ? 4 : 18
                      right: parent.right; rightMargin: 18
                      top: header.bottom; topMargin: 14
                      bottom: parent.bottom; bottomMargin: 18 }
            clip: true
            model: root.pool
            cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 104)))
            cellHeight: 84
            boundsBehavior: Flickable.StopAtBounds
            cacheBuffer: 400

            /* Tiles fade in where they land rather than the whole grid being
               replaced. Switching drawer or category otherwise reads as the
               panel blinking. */
            add: Transition {
                NumberAnimation { property: "opacity"; from: 0; to: 1
                                  duration: Prefs.dur(Theme.durFast) }
            }
            displaced: Transition {
                NumberAnimation { properties: "x,y"; duration: Prefs.dur(Theme.durFast)
                                  easing.type: Theme.easeOut }
            }

            delegate: Item {
                id: cell
                required property var modelData
                width: grid.cellWidth
                height: grid.cellHeight

                /* Discovered entries were checked against PATH when they were
                   read, and command-line tools likewise, so both are installed
                   by construction. Settings lives inside the shell and has no
                   binary to find. */
                readonly property bool installed: root.canOpen(cell.modelData)
                readonly property bool isOpen: root.openIds.indexOf(cell.modelData.id) !== -1

                Item {
                    id: tile
                    anchors { fill: parent; margins: 3 }

                    HoverHandler { id: tileHover; enabled: cell.installed
                                   cursorShape: Qt.PointingHandCursor }
                    TapHandler {
                        enabled: cell.installed
                        onTapped: {
                            Fx.burst(tile, 26)
                            root.open(cell.modelData)
                        }
                    }
                    TapHandler {
                        enabled: cell.installed
                        acceptedButtons: Qt.RightButton
                        onTapped: function (point) {
                            var g = tile.mapToItem(null, point.position.x, point.position.y)
                            root.contextRequested(cell.modelData.id, g.x, g.y)
                        }
                    }

                    // No box until it is pointed at: thirty outlined squares are
                    // thirty things to look at before the first icon.
                    ScanFill {
                        radius: 12
                        level: tileHover.hovered ? 1 : 0
                        Behavior on level { NumberAnimation { duration: Prefs.dur(200)
                                                              easing.type: Easing.InOutQuad } }
                    }

                    // Running, so the launcher does not offer to start what is
                    // already there.
                    Rectangle {
                        visible: cell.isOpen
                        anchors { right: parent.right; top: parent.top; margins: 7 }
                        width: 4; height: 4
                        color: tileHover.hovered ? Theme.paper : Theme.accent
                    }

                    Column {
                        anchors.centerIn: parent
                        spacing: 5
                        AppIcon {
                            width: 33; height: 33
                            anchors.horizontalCenter: parent.horizontalCenter
                            glyph: cell.modelData.glyph
                            source: cell.modelData.icon !== undefined
                                    ? cell.modelData.icon
                                    : (Prefs.iconPaths[cell.modelData.id] || "")
                            lit: tileHover.hovered || cell.installed
                            stroke: !cell.installed ? Theme.textMuted
                                  : tileHover.hovered ? Theme.paper : Theme.textBody
                        }
                        Text {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: tile.width - 10
                            horizontalAlignment: Text.AlignHCenter
                            text: cell.modelData.short || cell.modelData.title
                            color: !cell.installed ? Theme.textMuted
                                 : tileHover.hovered ? Theme.paper : Theme.textBody
                            font.family: Theme.face
                            font.pixelSize: Theme.sizeXs
                            font.weight: Theme.navWeight
                            elide: Text.ElideRight
                        }
                        // Where a tool sits, on the tile itself. When a search
                        // crosses both drawers this is the only thing that says
                        // what kind of result you are looking at.
                        Text {
                            visible: cell.installed && cell.modelData.kind === "tool"
                                     && (root.searching || root.category === "")
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: cell.modelData.category || "Tool"
                            color: tileHover.hovered ? Theme.paper : Theme.textMuted
                            font.family: Theme.face
                            font.pixelSize: Theme.size2xs
                        }
                        Text {
                            visible: !cell.installed
                            anchors.horizontalCenter: parent.horizontalCenter
                            text: "Not installed"
                            color: Theme.textMuted
                            font.family: Theme.face
                            font.pixelSize: Theme.size2xs
                        }
                    }
                }
            }
        }

        Text {
            visible: root.pool.length === 0
            anchors.centerIn: grid
            text: root.searching ? "No match — \"" + root.query + "\""
                                 : "Nothing in this category"
            color: Theme.textMuted
            font.family: Theme.face
            font.pixelSize: Theme.size2xs
        }
    }

    component ModeTab: Item {
        id: tab
        property string value: ""
        property string label: ""
        property int count: 0

        readonly property bool on: tab.value === root.mode

        width: tabRow.implicitWidth + 24
        height: Theme.navRow - 4

        HoverHandler { id: tabHover; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: root.mode = tab.value }

        Row {
            id: tabRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: tab.label
                color: tab.on ? Theme.accent
                     : tabHover.hovered ? Theme.textBody : Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.navText
                font.weight: Theme.navWeight
                Behavior on color { ColorAnimation { duration: Prefs.dur(Theme.durFast) } }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: tab.count
                color: Theme.textMuted
                font.family: Theme.face
                font.pixelSize: Theme.sizeXs
            }
        }
    }

    /** The window it is in just got the keyboard. */
    function takeKeys() { search.focusInput() }

    // Focus the search box whenever the launcher opens, and clear what was
    // typed last time — a stale filter looks like a launcher with no apps in it.
    onVisibleChanged: {
        if (visible) {
            search.clear()
            root.query = ""
            root.category = ""
            search.focusInput()
        }
    }
}
