import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Maps that are on this computer, and bringing others while there is a
 * connection. */
AppWindow {
    id: win
    width: 1040
    height: 700
    minimumWidth: 620
    minimumHeight: 440
    covered: true
    extra: picking.visible

    /** "" | "found" | "maps" | "pins" */
    property string side: ""
    /** Choosing what to download */
    property bool cutting: false
    property bool measuring: false
    property var line: []
    /** What was pressed: { name, kind, lon, lat, pin } */
    property var spot: null
    property string near: ""
    property int detail: 15
    property bool goneOnline: false
    readonly property bool empty: core.files.length === 0 && !goneOnline
    property bool follow: false
    property bool opening: false
    readonly property bool going: ["coming", "checking"].indexOf(core.job.state || "") >= 0

    Parts.Maps {
        id: core
        onSaid: function (what) { win.say(what) }
        onCame: view.again()
        // One that somebody opened is shown; one that was downloading does not move what they look at now.
        onAdded: function (file) {
            if (!win.opening) return
            win.opening = false
            var m = mine.filter(function (m) { return m.file === file })[0]
            if (m) win.showMap(m)
        }
        onPlanChanged: {
            var l = plan.sizes || []
            if (l.length && !l.some(function (s) { return s.to === win.detail })) win.detail = l[l.length - 1].to
        }
    }
    Parts.Gps {
        id: gps
        onChanged: if (win.follow && at.lat !== undefined) { win.follow = false; view.go(at.lon, at.lat, Math.max(view.zoom, 15)) }
    }

    Component.onCompleted: {
        goneOnline = Desk.recall("maps/online", "") === "1"
        if (goneOnline) core.look(true)
        Qt.callLater(win.begin)
    }
    onClosing: { Desk.remember("maps/lon", view.lon); Desk.remember("maps/lat", view.lat); Desk.remember("maps/zoom", view.zoom) }
    function begin() {
        var z = Number(Desk.recall("maps/zoom", 0))
        if (z > 0) view.go(Number(Desk.recall("maps/lon", 0)), Number(Desk.recall("maps/lat", 0)), z)
        else if (core.mine.length) win.showMap(core.mine[0])
        else view.go(0, 25, 1.4)
        view.forceActiveFocus()
        var a = (Host.args[0] || "")
        if (a.indexOf("geo:") === 0) {
            var c = core.coordinates(decodeURIComponent(a.slice(4).split(/[;?]/)[0]))
            if (c.lat !== undefined) { view.go(c.lon, c.lat, 15); win.spot = { name: "", kind: "", lon: c.lon, lat: c.lat } }
        } else if (a) win.bring(a)
    }
    function showMap(m) { view.show(m.west, m.south, m.east, m.north) }
    function goOnline(on) { Desk.remember("maps/online", on ? "1" : ""); goneOnline = on; core.look(on) }
    function bring(p) {
        if (!p) return
        var no = /\.gpx$/i.test(p) ? core.readGpx(p) : core.take(p)
        win.side = /\.gpx$/i.test(p) ? "pins" : "maps"
        if (no) win.say(no)
        else if (win.side === "maps") win.opening = true
    }

    function far(m) { return m < 1000 ? Math.round(m) + " m" : m < 20000 ? (m / 1000).toFixed(2) + " km" : m < 200000 ? (m / 1000).toFixed(1) + " km" : Math.round(m / 1000).toLocaleString(Qt.locale("en_US"), "f", 0) + " km" }
    function towards(d) { return Math.round(d) % 360 + "° " + ["N", "NE", "E", "SE", "S", "SW", "W", "NW"][Math.round(d / 45) % 8] }
    function where(lon, lat) { return Math.abs(lat).toFixed(5) + "° " + (lat < 0 ? "S" : "N") + ", " + Math.abs(lon).toFixed(5) + "° " + (lon < 0 ? "W" : "E") }
    function plain(lon, lat) { return lat.toFixed(6) + ", " + lon.toFixed(6) }
    function pick(s) { win.spot = s; if (s) { var p = view.toScreen(s.lon, s.lat); if (p.x < 320 || p.y < 60 || p.x > view.width - 40 || p.y > view.height - 60) view.go(s.lon, s.lat, view.zoom) } }
    function fly(r) {
        var z = { country: 5, region: 7, state: 7, city: 12, town: 13, village: 14, neighbourhood: 15, suburb: 14 }[r.kind] || 16
        win.spot = { name: r.name, kind: r.kind, lon: r.lon, lat: r.lat }
        view.go(r.lon, r.lat, z)
    }
    function measure(lon, lat) { win.measuring = true; win.line = lon === undefined ? [] : [{ lon: lon, lat: lat }]; win.spot = null; win.cutting = false }
    function total() { var t = 0; for (var i = 1; i < line.length; i++) t += core.metres(line[i - 1].lon, line[i - 1].lat, line[i].lon, line[i].lat); return t }
    function cut() {
        if (!goneOnline) { win.ask({ title: "Look at the map online?", text: "To choose what to download, the map is shown from the network: the pieces that you look at are asked of build.protomaps.com. Once an area is here, nothing is asked.", buttons: [{ t: "Look online", a: "y", solid: true }], then: function (a) { if (a) { win.goOnline(true); win.cut() } } }); return }
        win.measuring = false; win.spot = null; win.side = ""; win.opening = false; win.cutting = true; asks.restart()
    }
    function search(t) { win.near = ""; win.side = t ? "found" : ""; core.find(t, view.lon, view.lat) }
    function closest(k) { win.near = k; win.side = "found"; var me = gps.at.lat !== undefined ? gps.at : { lon: view.lon, lat: view.lat }; core.near(k, me.lon, me.lat) }

    property var acts: []
    function menu(item, x, y, entries) {
        win.acts = entries.map(function (e) { return e.run || null })
        win.popup(item, x, y, entries.map(function (e, i) { return e.separator ? { separator: true } : { label: e.label, action: String(i), enabled: e.enabled !== false } }))
    }
    onPicked: function (a) { var f = win.acts[Number(a)]; if (f) f() }

    component Key: Shortcut { enabled: !win.modal }
    Key { sequences: ["Ctrl+W"]; onActivated: win.close() }
    Key { sequences: ["Ctrl+F"]; onActivated: box.focusInput() }
    Key { sequences: ["Escape"]; onActivated: { if (win.spot) win.spot = null; else if (win.measuring) { win.measuring = false; win.line = [] } else if (win.cutting) { win.cutting = false; core.forgetPlan() } else win.side = "" } }

    component Words: Text {
        color: Theme.accent
        textFormat: Text.PlainText
        font.family: Theme.face; font.pixelSize: 13
    }
    component Small: Words { color: Theme.textMuted; font.pixelSize: Theme.sizeXs }

    // ── the map ────────────────────────────────────────────────
    Parts.MapView {
        id: view
        anchors.fill: parent
        files: core.files
        live: core.live
        ink: Theme.accent
        paper: Theme.paper
        face: Theme.face
        radius: win.filling ? 0 : 16
        layer.enabled: !softwareRender && radius > 0
        layer.effect: ShaderEffect { property var source; property size size: Qt.size(view.width, view.height); property real radius: view.radius; fragmentShader: "qrc:/shaders/round.frag.qsb" }
        onMissing: function (t) { if (win.goneOnline) core.want(t) }
        onMoved: if (win.cutting) asks.restart()
        Keys.onPressed: function (e) {
            var by = 90
            if (e.key === Qt.Key_Left) pan(by, 0); else if (e.key === Qt.Key_Right) pan(-by, 0); else if (e.key === Qt.Key_Up) pan(0, by); else if (e.key === Qt.Key_Down) pan(0, -by)
            else if (e.key === Qt.Key_Plus || e.key === Qt.Key_Equal) zoomAt(0.5, width / 2, height / 2)
            else if (e.key === Qt.Key_Minus) zoomAt(-0.5, width / 2, height / 2)
            else if (e.key === Qt.Key_Backspace && win.measuring) win.line = win.line.slice(0, -1)
            else return
            e.accepted = true
        }
        PinchHandler { target: null; property real last: 1; onActiveChanged: last = 1; onActiveScaleChanged: { view.zoomAt(Math.log2(activeScale / last), centroid.position.x, centroid.position.y); last = activeScale } }
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            property point last
            property bool far: false
            cursorShape: win.measuring ? Qt.CrossCursor : pressed && far ? Qt.ClosedHandCursor : Qt.ArrowCursor
            onPressed: function (m) { view.forceActiveFocus(); last = Qt.point(m.x, m.y); far = false }
            onPositionChanged: function (m) {
                if (!(m.buttons & Qt.LeftButton)) return
                if (!far && Math.abs(m.x - last.x) + Math.abs(m.y - last.y) < 5) return
                far = true
                view.pan(m.x - last.x, m.y - last.y)
                last = Qt.point(m.x, m.y)
            }
            onWheel: function (w) { view.zoomAt((w.pixelDelta.y ? w.pixelDelta.y / 160 : w.angleDelta.y / 300), w.x, w.y) }
            onDoubleClicked: function (m) { if (!win.measuring) view.zoomAt(1, m.x, m.y) }
            onClicked: function (m) {
                if (far) return
                var p = view.toPlace(m.x, m.y)
                if (m.button === Qt.RightButton) {
                    win.menu(view, m.x, m.y, [
                        { label: win.where(p.x, p.y), enabled: false },
                        { separator: true },
                        { label: "Pin this place", run: function () { core.pin("", p.x, p.y); win.say("Pinned") } },
                        { label: "Measure from here", run: function () { win.measure(p.x, p.y) } },
                        { label: "Copy the coordinates", run: function () { Desk.putText(win.plain(p.x, p.y)); win.say("Copied") } }])
                    return
                }
                if (win.measuring) { win.line = win.line.concat([{ lon: p.x, lat: p.y }]); return }
                if (win.cutting) return
                var l = view.at(m.x, m.y)
                win.spot = l.lat !== undefined ? l : null
            }
        }

        // where this computer is
        Item {
            id: me
            readonly property var at: gps.at
            readonly property point p: (view.step, at.lat !== undefined ? view.toScreen(at.lon, at.lat) : Qt.point(-99, -99))
            visible: at.lat !== undefined
            x: p.x; y: p.y
            Rectangle { readonly property real r: me.visible ? Math.max(11, me.at.error / view.metre) : 0; x: -r; y: -r; width: 2 * r; height: 2 * r; radius: r; color: Theme.tint(0.08); border { width: 1; color: Theme.tint(0.35) } }
            Rectangle { x: -7; y: -7; width: 14; height: 14; radius: 7; color: Theme.accent; border { width: 3; color: Theme.paper } }
        }

        // the line that is measured
        Repeater {
            model: win.measuring ? win.line : []
            Item {
                id: point
                required property var modelData
                required property int index
                readonly property point p: (view.step, view.toScreen(modelData.lon, modelData.lat))
                readonly property point q: index > 0 ? (view.step, view.toScreen(win.line[index - 1].lon, win.line[index - 1].lat)) : p
                Rectangle {
                    x: point.q.x; y: point.q.y - 1
                    width: Math.hypot(point.p.x - point.q.x, point.p.y - point.q.y); height: 2
                    color: Theme.accent; antialiasing: true
                    transformOrigin: Item.Left
                    rotation: Math.atan2(point.p.y - point.q.y, point.p.x - point.q.x) * 180 / Math.PI
                }
                Rectangle { x: point.p.x - 5; y: point.p.y - 5; width: 10; height: 10; radius: 5; color: Theme.paper; border { width: 2; color: Theme.accent } }
            }
        }

        // pins
        Repeater {
            model: core.pins
            Item {
                id: pin
                required property var modelData
                readonly property point p: (view.step, view.toScreen(modelData.lon, modelData.lat))
                visible: p.x > -40 && p.y > -40 && p.x < view.width + 40 && p.y < view.height + 40
                x: p.x; y: p.y
                Rectangle { x: -13; y: -32; width: 26; height: 26; radius: 13; color: Theme.accent; border { width: 1; color: Theme.paper }
                            GlyphIcon { anchors.centerIn: parent; width: 11; height: 11; glyph: "pin"; stroke: Theme.paper } }
                Rectangle { x: -1; y: -6; width: 2; height: 6; color: Theme.accent }
                Rectangle { visible: name.text !== "" && view.zoom > 8; x: 16; y: -29; width: name.width + 12; height: 20; radius: 10; color: Theme.paper; border { width: 1; color: Theme.hairline }
                            Words { id: name; anchors.verticalCenter: parent.verticalCenter; x: 6; font.pixelSize: 11; text: pin.modelData.name; width: Math.min(implicitWidth, 160); elide: Text.ElideRight } }
                MouseArea { x: -13; y: -32; width: 26; height: 32; enabled: !win.measuring; cursorShape: Qt.PointingHandCursor; onClicked: win.spot = { name: pin.modelData.name, kind: "pin", lon: pin.modelData.lon, lat: pin.modelData.lat, pin: pin.modelData.id } }
            }
        }
        // what was pressed
        Rectangle {
            readonly property point p: (view.step, win.spot ? view.toScreen(win.spot.lon, win.spot.lat) : Qt.point(-99, -99))
            visible: !!win.spot && !win.spot.pin
            x: p.x - 11; y: p.y - 11; width: 22; height: 22; radius: 11; color: "transparent"; border { width: 2; color: Theme.accent }
        }

        // what would be downloaded
        Item {
            id: frame
            visible: win.cutting
            anchors { fill: parent; leftMargin: 60; rightMargin: 60; topMargin: 74; bottomMargin: 190 }
            Rectangle { anchors.fill: parent; color: "transparent"; border { width: 2; color: Theme.accent } radius: 4 }
        }
        Repeater {
            // Everything else a little further away
            model: win.cutting ? [[0, 0, view.width, frame.y], [0, frame.y + frame.height, view.width, view.height - frame.y - frame.height], [0, frame.y, frame.x, frame.height], [frame.x + frame.width, frame.y, view.width - frame.x - frame.width, frame.height]] : []
            Rectangle { required property var modelData; x: modelData[0]; y: modelData[1]; width: modelData[2]; height: modelData[3]; color: Theme.paper; opacity: 0.55 }
        }
    }
    DropArea { anchors.fill: parent; keys: ["text/uri-list"]; onDropped: function (d) { d.accept(Qt.CopyAction); win.bring(Desk.toPaths(d.urls)[0]) } }

    Timer {
        id: asks
        interval: 700
        onTriggered: {
            if (!win.cutting) return
            var a = view.toPlace(frame.x, frame.y), b = view.toPlace(frame.x + frame.width, frame.y + frame.height)
            // Across the far side of the world, all of it
            if (view.metre * frame.width > 20000000 || b.x <= a.x) { a.x = -180; b.x = 180 }
            core.ask(a.x, b.y, b.x, a.y)
            if (!called.typed) called.text = view.metre * frame.width > 12000000 ? "The world" : view.title(frame.x, frame.y, frame.width, frame.height) || "Map"
        }
    }

    // ── over it ────────────────────────────────────────────────
    chrome: Item {
        anchors.fill: parent
        HudField {
            id: box
            x: 12; y: 12
            width: 250
            glass: true
            placeholder: core.files.length ? "Search a place or coordinates" : "Coordinates, as 19.43, -99.13"
            onEdited: function (t) { wait.restart() }
            onEscaped: { clear(); win.search(""); view.forceActiveFocus() }
            onAccepted: if (core.found.length) win.fly(core.found[0])
            Timer { id: wait; interval: 160; onTriggered: win.search(box.text) }
        }
        Capsule {
            x: box.x + box.width + 8; y: 10
            ToolButton { glyph: "download"; on: win.cutting; tip: "Download an area"; onClicked: { if (win.cutting) { win.cutting = false; core.forgetPlan() } else win.cut() } }
            ToolButton { glyph: "map"; on: win.side === "maps"; tip: "Maps here"; onClicked: win.side = win.side === "maps" ? "" : "maps" }
            ToolButton { glyph: "pin"; on: win.side === "pins"; tip: "Pins"; onClicked: win.side = win.side === "pins" ? "" : "pins" }
            ToolButton { glyph: "ruler"; on: win.measuring; tip: "Measure in a straight line"; onClicked: { if (win.measuring) { win.measuring = false; win.line = [] } else win.measure() } }
            ToolButton { glyph: "cross"; on: win.near !== "" && win.side === "found"; tip: "What is close"; enabled: core.files.length > 0
                         onClicked: win.menu(this, 0, height + 4, [["hospital", "Hospitals and doctors"], ["pharmacy", "Pharmacies"], ["water", "Drinking water"], ["food", "Food shops"], ["fuel", "Fuel"], ["shelter", "Shelters and meeting points"], ["police", "Police"], ["fire", "Fire stations"]].map(function (k) { return { label: k[1], run: function () { win.closest(k[0]) } } })) }
        }

        // ── the panel ──────────────────────────────────────────
        Item {
            id: panel
            visible: win.side !== "" && !win.cutting
            x: 12; y: 58
            width: 300
            height: Math.min(parent.height - 120, list.height + 24)
            Glass { radius: 16; clarity: 0.12; fixed: true }
            Rectangle { anchors.fill: parent; radius: 16; color: "transparent"; border { width: 1; color: Theme.hairline } }
            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: function (w) { w.accepted = true } }
            Flickable {
                id: sheet
                anchors { fill: parent; margins: 12 }
                contentHeight: list.height; contentWidth: width
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: list
                    width: sheet.width
                    spacing: 2

                    // what was found
                    Words { visible: win.side === "found" && !core.found.length; width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.3; color: Theme.textMuted
                            text: core.looking ? "Looking…" : !core.files.length ? "Names are found in the maps that are here: download one first" : win.near ? "None in the maps that are here. What is not in OpenStreetMap is not here either" : box.text.length < 2 ? "" : "Nothing by that name in the maps that are here" }
                    Repeater {
                        model: win.side === "found" ? core.found : []
                        Rectangle {
                            id: hit
                            required property var modelData
                            width: list.width; height: 42; radius: 9
                            color: over.hovered ? Theme.tint(0.08) : "transparent"
                            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: win.fly(hit.modelData) }
                            Column {
                                anchors { left: parent.left; right: parent.right; margins: 8; verticalCenter: parent.verticalCenter }
                                spacing: 2
                                Words { width: parent.width; elide: Text.ElideRight; text: hit.modelData.name || hit.modelData.kind.charAt(0).toUpperCase() + hit.modelData.kind.slice(1) }
                                Small { width: parent.width; elide: Text.ElideRight; text: (hit.modelData.name ? hit.modelData.kind + "  ·  " : "") + win.far(hit.modelData.away) + (win.near && gps.at.lat !== undefined ? " from you" : " from the middle") }
                            }
                        }
                    }

                    // the maps
                    Words { visible: win.side === "maps" && !core.mine.length && !core.job.state; text: "None yet"; color: Theme.textMuted; bottomPadding: 8 }
                    Column {
                        visible: win.side === "maps" && !!core.job.state
                        width: parent.width
                        spacing: 6
                        bottomPadding: 12
                        Words { width: parent.width; elide: Text.ElideRight; text: core.job.title || "" }
                        Small { width: parent.width; wrapMode: Text.WordWrap
                                text: { var j = core.job; return j.state === "coming" ? j.error || Desk.size(j.had) + " of " + Desk.size(j.size) + (j.speed ? "  ·  " + Desk.size(j.speed) + "/s" : "") : j.state === "checking" ? "Checking it and listing its places, " + Math.floor(j.had / 10) + " %" : j.state === "stopped" ? "Stopped. " + Desk.size(j.had) + " of " + Desk.size(j.size) + " are kept" : j.error || "" } }
                        Item { visible: win.going; width: parent.width; height: 8
                               Rectangle { anchors.fill: parent; radius: 4; color: "transparent"; border { width: 1; color: Theme.hairline } }
                               ScanFill { level: 1; portion: core.job.size ? Math.min(1, core.job.had / core.job.size) : 0 } }
                        Row {
                            spacing: 6
                            HudButton { visible: core.job.state === "coming"; text: "Stop"; onClicked: core.stop() }
                            HudButton { visible: !win.going; text: "Go on"; variant: "solid"; onClicked: core.goOn() }
                            HudButton { visible: !win.going; text: "Throw away"; onClicked: core.throwAway() }
                        }
                    }
                    Repeater {
                        model: win.side === "maps" ? core.mine : []
                        Rectangle {
                            id: one
                            required property var modelData
                            width: list.width; height: 46; radius: 9
                            color: oneOver.hovered ? Theme.tint(0.08) : "transparent"
                            HoverHandler { id: oneOver; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: win.showMap(one.modelData) }
                            Column {
                                anchors { left: parent.left; leftMargin: 8; right: dots.left; verticalCenter: parent.verticalCenter }
                                spacing: 2
                                Words { width: parent.width; elide: Text.ElideRight; text: one.modelData.title }
                                Small { width: parent.width; elide: Text.ElideRight; text: Desk.size(one.modelData.size) + "  ·  " + win.much(one.modelData.to) + (one.modelData.date ? "  ·  " + one.modelData.date : "") }
                            }
                            ToolButton { id: dots; anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter } glyph: "more"; tip: "More"
                                         onClicked: win.menu(this, 0, height, [
                                             { label: "Rename…", run: function () { win.ask({ title: "Name of the map", field: "Name", value: one.modelData.title, buttons: [{ t: "Rename", a: "y", solid: true }], then: function (a, t) { if (a && t) { var no = core.rename(one.modelData.file, t); if (no) win.say(no) } } }) } },
                                             { label: "Show the file", run: function () { Desk.app("files", [one.modelData.file]) } },
                                             { label: "Delete…", run: function () { win.ask({ title: "Delete “" + one.modelData.title + "”?", text: "It gives back " + Desk.size(one.modelData.size) + ". It can be downloaded again while there is a connection.", buttons: [{ t: "Delete", a: "y", solid: true }], then: function (a) { if (a) { var no = core.remove(one.modelData.file); if (no) win.say(no) } } }) } }]) }
                        }
                    }
                    Row {
                        visible: win.side === "maps"
                        topPadding: 8
                        spacing: 6
                        HudButton { text: "Download…"; variant: "solid"; onClicked: win.cut() }
                        HudButton { text: "From a file…"; onClicked: picking.pick({ title: "Choose a .pmtiles file", only: ["pmtiles"], folder: Desk.home, then: function (p) { win.bring(p) } }) }
                    }
                    Row {
                        visible: win.side === "maps"
                        topPadding: 14
                        width: parent.width
                        spacing: 10
                        Column {
                            width: parent.width - 66
                            spacing: 3
                            Words { text: "Look online" }
                            Small { width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.25; text: core.liveError || "What is not here is asked of build.protomaps.com, which can tell where you look" }
                        }
                        HudToggle { on: win.goneOnline; onToggled: win.goOnline(!win.goneOnline) }
                    }

                    // the pins
                    Words { visible: win.side === "pins" && !core.pins.length; width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.3; color: Theme.textMuted; bottomPadding: 6; text: "None yet. Press the map with the other button to pin a place" }
                    Repeater {
                        model: win.side === "pins" ? core.pins : []
                        Rectangle {
                            id: mark
                            required property var modelData
                            width: list.width; height: 42; radius: 9
                            color: markOver.hovered ? Theme.tint(0.08) : "transparent"
                            HoverHandler { id: markOver; cursorShape: Qt.PointingHandCursor }
                            TapHandler { onTapped: { view.go(mark.modelData.lon, mark.modelData.lat, Math.max(view.zoom, 14)); win.spot = { name: mark.modelData.name, kind: "pin", lon: mark.modelData.lon, lat: mark.modelData.lat, pin: mark.modelData.id } } }
                            Column {
                                anchors { left: parent.left; right: parent.right; margins: 8; verticalCenter: parent.verticalCenter }
                                spacing: 2
                                Words { width: parent.width; elide: Text.ElideRight; text: mark.modelData.name || "No name" }
                                Small { width: parent.width; elide: Text.ElideRight; text: win.where(mark.modelData.lon, mark.modelData.lat) }
                            }
                        }
                    }
                    Row {
                        visible: win.side === "pins"
                        topPadding: 8
                        spacing: 6
                        HudButton { visible: core.pins.length > 0; text: "Save as GPX…"; onClicked: picking.pick({ title: "Save the pins in", folder: Desk.home, save: true, name: "pins.gpx", then: function (p) { var no = core.writeGpx(p); win.say(no || "Saved") } }) }
                        HudButton { text: "From a GPX…"; onClicked: picking.pick({ title: "Choose a .gpx file", only: ["gpx"], folder: Desk.home, then: function (p) { win.bring(p) } }) }
                    }
                }
            }
            Scroller { flick: sheet; anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: 10; bottom: parent.bottom; bottomMargin: 10 } }
        }

        // ── what was pressed ───────────────────────────────────
        Item {
            visible: !!win.spot && !win.cutting
            anchors { right: parent.right; rightMargin: 12; top: parent.top; topMargin: 58 }
            width: 268; height: about.height + 28
            Glass { radius: 16; clarity: 0.12; fixed: true }
            Rectangle { anchors.fill: parent; radius: 16; color: "transparent"; border { width: 1; color: Theme.hairline } }
            MouseArea { anchors.fill: parent }
            Column {
                id: about
                x: 14; y: 14; width: parent.width - 28
                spacing: 5
                Words { width: parent.width; wrapMode: Text.WordWrap; maximumLineCount: 3; elide: Text.ElideRight; font.pixelSize: 15; font.weight: Font.Medium; text: win.spot ? win.spot.name || (win.spot.pin ? "No name" : win.spot.kind.charAt(0).toUpperCase() + win.spot.kind.slice(1)) || "This place" : "" }
                Small { visible: text !== ""; text: win.spot && win.spot.name ? win.spot.kind : "" }
                Small { text: win.spot ? win.where(win.spot.lon, win.spot.lat) : "" }
                Small { visible: !!win.spot && gps.at.lat !== undefined; text: visible ? win.far(core.metres(gps.at.lon, gps.at.lat, win.spot.lon, win.spot.lat)) + " in a straight line, towards " + win.towards(core.bearing(gps.at.lon, gps.at.lat, win.spot.lon, win.spot.lat)) : "" }
                Flow {
                    width: parent.width
                    topPadding: 6
                    spacing: 6
                    HudButton { visible: !!win.spot && !win.spot.pin; text: "Pin"; onClicked: { core.pin(win.spot.name, win.spot.lon, win.spot.lat); win.spot = null; win.say("Pinned") } }
                    HudButton { visible: !!win.spot && !!win.spot.pin; text: "Rename"; onClicked: { var s = win.spot; win.ask({ title: "Name of the pin", field: "Name", value: s.name, buttons: [{ t: "Rename", a: "y", solid: true }], then: function (a, t) { if (a) { core.namePin(s.pin, t || ""); win.spot = Object.assign({}, s, { name: t || "" }) } } }) } }
                    HudButton { visible: !!win.spot && !!win.spot.pin; text: "Unpin"; onClicked: { core.unpin(win.spot.pin); win.spot = null } }
                    HudButton { text: "Measure"; onClicked: win.measure(win.spot.lon, win.spot.lat) }
                    HudButton { text: "Copy"; onClicked: { Desk.putText(win.plain(win.spot.lon, win.spot.lat)); win.say("Coordinates copied") } }
                }
            }
        }

        // ── measuring ──────────────────────────────────────────
        Item {
            visible: win.measuring
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 18 }
            width: how.width + 32; height: 52
            Glass { radius: 18; clarity: 0.12; fixed: true }
            Rectangle { anchors.fill: parent; radius: 18; color: "transparent"; border { width: 1; color: Theme.hairline } }
            Row {
                id: how
                x: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 14
                Words { anchors.verticalCenter: parent.verticalCenter; font.pixelSize: 17; text: win.far(win.total()) }
                Small { anchors.verticalCenter: parent.verticalCenter
                        text: win.line.length < 2 ? "Press the places, one after another" : "in a straight line" + (win.line.length > 2 ? " from each to the next" : ", towards " + win.towards(core.bearing(win.line[0].lon, win.line[0].lat, win.line[1].lon, win.line[1].lat))) }
                HudButton { visible: win.line.length > 0; text: "Back"; onClicked: win.line = win.line.slice(0, -1) }
                HudButton { text: "Done"; onClicked: { win.measuring = false; win.line = [] } }
            }
        }

        // ── choosing what to download ──────────────────────────
        Item {
            id: cutter
            visible: win.cutting
            readonly property var sizes: core.plan.sizes || []
            readonly property var now: { for (var i = 0; i < sizes.length; i++) if (sizes[i].to === win.detail) return sizes[i]; return null }
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 18 }
            width: Math.min(parent.width - 40, 620); height: cuts.height + 32
            Glass { radius: 18; clarity: 0.12; fixed: true }
            Rectangle { anchors.fill: parent; radius: 18; color: "transparent"; border { width: 1; color: Theme.hairline } }
            MouseArea { anchors.fill: parent; onWheel: function (w) { w.accepted = true } }
            Column {
                id: cuts
                x: 18; y: 16; width: parent.width - 36
                spacing: 10
                Words { width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.3; color: Theme.textMuted; text: "What is inside the frame. Move the map under it, and come closer or go further." }
                Row {
                    spacing: 8
                    HudField { id: called; property bool typed: false; width: cuts.width - what.width - 8; placeholder: "Name"; maximumLength: 80; onEdited: function (t) { typed = t !== "" } }
                    HudDropdown {
                        id: what
                        width: 236
                        enabled: cutter.sizes.length > 0
                        placeholder: core.plan.asking ? "Asking how large it is…" : "—"
                        options: cutter.sizes.filter(function (s) { return [6, 10, 12, 14, 15].indexOf(s.to) >= 0 || s.to === core.plan.most }).reverse().map(function (s) { return { v: String(s.to), t: win.much(s.to) + ", " + Desk.size(s.size) } })
                        current: cutter.sizes.length ? String(win.detail) : ""
                        onPicked: function (v) { win.detail = Number(v) }
                    }
                }
                Row {
                    width: parent.width
                    spacing: 8
                    Small { width: parent.width - goes.width - no.width - 16; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.WordWrap
                            text: core.plan.error || (core.plan.most !== undefined && core.plan.most < 15 ? "It is too large to have every street in one piece: come closer for that. " : "") + Desk.size(core.room()) + " free on the disk. Map of " + (core.plan.date || "…") }
                    HudButton { id: no; text: "Cancel"; onClicked: { win.cutting = false; core.forgetPlan() } }
                    HudButton { id: goes; text: cutter.now ? "Download " + Desk.size(cutter.now.size) : "Download"; variant: "solid"; enabled: !!cutter.now && !win.going; busy: !!core.plan.asking
                                onClicked: { var no = core.get(called.text, win.detail); if (no) { win.say(no); return } called.typed = false; win.cutting = false; core.forgetPlan(); win.side = "maps" } }
                }
            }
        }

        // ── nothing yet ────────────────────────────────────────
        Item {
            visible: win.empty && !core.job.state && win.side === ""
            anchors.centerIn: parent
            width: 420; height: hello.height + 48
            Glass { radius: 20; clarity: 0.12; fixed: true }
            Rectangle { anchors.fill: parent; radius: 20; color: "transparent"; border { width: 1; color: Theme.hairline } }
            Column {
                id: hello
                x: 24; y: 24; width: parent.width - 48
                spacing: 12
                Text { text: "No maps here yet"; color: Theme.accent; font.family: Theme.face; font.pixelSize: 24; font.weight: Font.Thin }
                Words { width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.35; color: Theme.textMuted; text: "Download the area where you live, and those where you go, while there is a connection: they then work without one. A city takes from 15 to 250 MB, and a whole country such as Mexico or Spain about 3 GB. To choose, the map is looked at online, and build.protomaps.com is asked for the pieces you see." }
                Row { spacing: 8
                      HudButton { text: "Look online"; variant: "solid"; onClicked: win.goOnline(true) }
                      HudButton { text: "From a file…"; onClicked: picking.pick({ title: "Choose a .pmtiles file", only: ["pmtiles"], folder: Desk.home, then: function (p) { win.bring(p) } }) } }
            }
        }

        // ── at the foot ────────────────────────────────────────
        Capsule {
            id: zoomer
            visible: !win.cutting
            anchors { right: parent.right; rightMargin: 12; bottom: parent.bottom; bottomMargin: 14 }
            ToolButton { glyph: "radar"; on: gps.on; tip: gps.on ? gps.word || "Where I am" : "Where I am, with a GPS receiver"
                         onClicked: { if (!gps.on) { win.follow = true; gps.on = true; told.restart() } else if (gps.at.lat !== undefined) view.go(gps.at.lon, gps.at.lat, Math.max(view.zoom, 15)); else gps.on = false } }
            ToolButton { glyph: "minus"; tip: "Further  -"; onClicked: view.zoomAt(-0.7, view.width / 2, view.height / 2) }
            ToolButton { glyph: "plus"; tip: "Closer  +"; onClicked: view.zoomAt(0.7, view.width / 2, view.height / 2) }
        }
        Timer { id: told; interval: 1500; onTriggered: if (gps.on && gps.word) win.say(gps.word) }
        Rectangle { visible: foot.visible; x: foot.x - 8; y: foot.y - 4; width: foot.width + 16; height: foot.height + 8; radius: 8; color: Theme.paper; opacity: 0.8 }
        Row {
            id: foot
            anchors { left: parent.left; leftMargin: 20; bottom: parent.bottom; bottomMargin: 16 }
            spacing: 14
            visible: !win.cutting
            Column {
                id: ruler
                readonly property real most: view.metre * 110
                readonly property real round: { var p = Math.pow(10, Math.floor(Math.log10(most))), r = most / p; return (r >= 5 ? 5 : r >= 2 ? 2 : 1) * p }
                spacing: 2
                Small { text: win.scale(ruler.round); color: Theme.accent }
                Rectangle { width: ruler.round / view.metre; height: 2; color: Theme.accent }
            }
            Small { anchors.bottom: parent.bottom; text: "© OpenStreetMap"; color: link.containsMouse ? Theme.accent : Theme.textMuted
                    MouseArea { id: link; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Host.page("https://www.openstreetmap.org/copyright") } }
            Small { anchors.bottom: parent.bottom; visible: view.rough && view.zoom > 3 && !win.empty; text: win.goneOnline ? core.liveError || "Asking for the rest…" : "There is less detail here: this area is not downloaded" }
        }
    }
    function scale(m) { return m >= 1000 ? m / 1000 + " km" : m + " m" }
    /** What there is with so much detail. */
    function much(z) { return z >= 15 ? "Everything" : z >= 14 ? "Every street" : z >= 12 ? "Main streets" : z >= 8 ? "Roads" : "Cities" }

    front: [ FilePicker { id: picking; anchors.fill: parent } ]
}
