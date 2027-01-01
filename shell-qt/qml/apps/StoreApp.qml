import QtQuick
import Symbiote
import Symbiote.Parts as Parts

/* Programs that do not come with the system. See src/apps/Shop.h. */
AppWindow {
    id: win
    width: 940
    height: 660
    minimumWidth: 620
    minimumHeight: 440

    /** "explore" or "mine" */
    property string page: "explore"
    /** The one being looked at, or "". */
    property string one: ""
    readonly property var it: { shop.count; return one ? shop.item(one) : null }
    readonly property bool searching: box.text.trim() !== ""
    /** An installer for another system that was opened: what it is called. */
    property string foreign: ""
    readonly property string file: Host.args[0] || ""
    /** A file that nothing here opens: what does is looked for. */
    property string orphan: ""
    readonly property bool debian: /\.deb$/i.test(foreign)
    readonly property bool windows: /\.(exe|msi)$/i.test(foreign)

    Parts.Shop {
        id: shop
        onDone: function (id, name, what) {
            var t = what === "install" ? name + " is installed" : what === "remove" ? name + " is gone" : name ? name + " is up to date" : "Everything is up to date"
            win.say(t, what === "install" ? "Open" : "", function () { if (win.orphan) shop.run(id, win.file); else win.start(id) })
            if (!win.active) Host.say(t)
        }
        onFailed: function (id, name, why) { win.say((name ? name + ": " : "") + why); if (!win.active) Host.complain((name ? name + ": " : "") + why) }
        onChanged: win.meet()
        onAltered: Host.shell("programs")
        onBusyChanged: if (win.leave && !shop.busy) win.close()
    }
    Component.onCompleted: {
        shop.open()
        if (!file) return
        var name = file.split("/").pop()
        // What the button of a page on Flathub gives: it names the program.
        if (/\.flatpakref$/i.test(name)) { named = name.slice(0, -11); return }
        if (!/\.(exe|msi|deb|rpm|dmg|msix|appx|appimage)$/i.test(name)) { orphan = name; shop.forFile(file); return }
        foreign = name
        filled = shop.meant(file)
        box.text = filled
        shop.search(box.text)
    }

    property string named: ""
    /** What the window wrote in the box itself. */
    property string filled: "-"
    onNamedChanged: meet()
    function meet() { if (named && shop.count && shop.item(named).id !== undefined) { look(named); named = "" } }

    function start(id) { if (shop.listed(id)) Host.shell("start:xdg:" + id); else shop.run(id) }
    function look(id) { one = id; shop.weigh(id); sheet.contentY = -sheet.topMargin }
    function back() { one = "" }
    function take(id) {
        var w = shop.weight
        if (one === id && w.known && w.room < (w.disk || 0) * 1.1)
            return say("It needs " + Desk.size(w.disk) + " and there is " + Desk.size(w.room))
        shop.install(id)
    }
    function drop(id, name) {
        ask({ title: "Remove " + name + "?", text: "What it kept for itself, such as its settings and who was signed in, can stay for when it comes back.",
              buttons: [{ t: "With its data", a: "data" }, { t: "Remove", a: "remove", solid: true }],
              then: function (a) { if (a) shop.remove(id, a === "data") } })
    }
    property bool leave: false
    onClosing: function (e) {
        if (!shop.busy || leave) return
        e.accepted = false
        ask({ title: "Stop what it is doing?", text: "What came down so far is not lost: the next time it goes on from there. This window can also be put away while it works.",
              buttons: [{ t: "Stop", a: "stop", solid: true }],
              then: function (a) { if (a) { win.leave = true; shop.stopAll() } } })
    }

    component Words: Text {
        textFormat: Text.PlainText
        color: Theme.textMuted
        font.family: Theme.face; font.pixelSize: Theme.sizeSm
        wrapMode: Text.Wrap
        lineHeight: 1.35
    }
    component Headline: Text {
        textFormat: Text.PlainText
        color: Theme.accent
        font.family: Theme.face; font.pixelSize: 22; font.weight: Font.Light
        elide: Text.ElideRight
    }
    component Face: Item {
        id: face
        property string path: ""
        property int side: 40
        width: side; height: side
        Image {
            id: pic
            anchors.fill: parent
            source: face.path ? "file://" + encodeURI(face.path).replace(/#/g, "%23").replace(/\?/g, "%3F") : ""
            sourceSize: Qt.size(128, 128)
            asynchronous: true; smooth: true; mipmap: true
            fillMode: Image.PreserveAspectFit
        }
        GlyphIcon { anchors.centerIn: parent; visible: pic.status !== Image.Ready && pic.status !== Image.Loading; width: face.side * 0.55; height: width; glyph: "app" }
    }
    /** Get, how far it is, or Open. */
    component Act: Item {
        id: act
        property string app: ""
        property bool big: false
        readonly property var job: shop.jobs[app] || null
        readonly property bool have: { shop.mine; return shop.has(app) }
        /** The pointer is on it: what it lies on leaves a click alone. */
        readonly property bool hot: on.hovered
        width: job ? 64 : get.width; height: Theme.ctrlHeight
        HoverHandler { id: on }
        HudButton {
            id: get
            visible: !act.job
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            implicitHeight: act.big ? Theme.ctrlHeight : Theme.ctrlHeightSm + 2
            text: act.have ? "Open" : "Get"
            variant: act.big ? "solid" : "outline"
            onClicked: !act.have ? win.take(act.app) : win.orphan ? shop.run(act.app, win.file) : win.start(act.app)
        }
        Item {
            visible: !!act.job
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            width: 64; height: 22
            Rectangle { anchors.fill: parent; radius: 11; color: "transparent"; border.width: 1; border.color: Theme.hairline }
            Rectangle { x: 2; y: 2; height: parent.height - 4; radius: 9; width: Math.max(18, (parent.width - 4) * (act.job ? act.job.portion : 0)); color: Theme.tint(0.14)
                        Behavior on width { NumberAnimation { duration: Prefs.dur(Theme.durMed) } } }
            Text { anchors.centerIn: parent; text: !act.job ? "" : over.hovered ? "Stop" : act.job.waits ? "Waiting" : act.job.portion > 0 ? Math.round(act.job.portion * 100) + "%" : "…"
                   color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.size2xs; font.weight: Font.Normal }
            HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: shop.stop(act.app) }
        }
    }
    component Card: Item {
        id: card
        property var app: ({})
        height: 62
        Rectangle { anchors.fill: parent; radius: 12; color: on.hovered ? Theme.tint(0.045) : "transparent" }
        Face { id: f; x: 10; anchors.verticalCenter: parent.verticalCenter; path: card.app.icon || "" }
        Column {
            anchors { left: f.right; leftMargin: 11; right: a.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
            spacing: 2
            Text { width: parent.width; text: card.app.name || ""; textFormat: Text.PlainText; elide: Text.ElideRight; color: Theme.accent
                   font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Medium }
            Text { width: parent.width; text: card.app.summary || ""; textFormat: Text.PlainText; elide: Text.ElideRight; wrapMode: Text.Wrap; maximumLineCount: 2
                   color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs; lineHeight: 1.15 }
        }
        HoverHandler { id: on; cursorShape: Qt.PointingHandCursor }
        TapHandler { onTapped: if (!a.hot) win.look(card.app.id) }
        Act { id: a; app: card.app.id || ""; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } }
    }
    component Shelf: Column {
        id: shelf
        property string name: ""
        property var apps: []
        width: parent ? parent.width : 0
        visible: apps.length > 0
        readonly property int across: Math.max(1, Math.floor(width / 285))
        spacing: 4
        Row {
            visible: shelf.name !== ""
            width: parent.width; height: 26; spacing: 12
            Text { id: t; text: shelf.name; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs; anchors.verticalCenter: parent.verticalCenter }
            Rectangle { width: parent.width - t.width - 12; height: 1; color: Theme.line; anchors.verticalCenter: parent.verticalCenter }
        }
        Grid {
            width: parent.width
            columns: shelf.across
            Repeater { model: shelf.apps; delegate: Card { required property var modelData; app: modelData; width: Math.floor(shelf.width / shelf.across) } }
        }
    }

    /* What most people ask for first. Only those that are in the list are shown. */
    readonly property var shelves: [
        { t: "Talk", ids: ["com.discordapp.Discord", "org.telegram.desktop", "com.rtosta.zapzap", "org.signal.Signal", "us.zoom.Zoom", "com.slack.Slack"] },
        { t: "Browse", ids: ["com.google.Chrome", "com.brave.Browser", "com.microsoft.Edge"] },
        { t: "Play", ids: ["com.valvesoftware.Steam", "com.heroicgameslauncher.hgl", "net.lutris.Lutris", "org.prismlauncher.PrismLauncher"] },
        { t: "Listen and watch", ids: ["com.spotify.Client", "org.videolan.VLC", "com.stremio.Stremio"] },
        { t: "Everyday", ids: ["org.mozilla.thunderbird", "org.gnome.Calendar", "org.gnome.Snapshot", "org.gnome.clocks", "org.gnome.SoundRecorder", "org.gnome.Notes", "com.github.maoschanz.drawing", "com.github.johnfactotum.Foliate", "org.gnome.Weather"] },
        { t: "Work", ids: ["com.visualstudio.code", "org.libreoffice.LibreOffice", "org.onlyoffice.desktopeditors", "md.obsidian.Obsidian", "com.bitwarden.desktop", "org.remmina.Remmina"] },
        { t: "Make", ids: ["org.gimp.GIMP", "org.kde.krita", "org.inkscape.Inkscape", "com.obsproject.Studio", "org.kde.kdenlive", "org.blender.Blender", "org.audacityteam.Audacity"] },
        { t: "Programs made for Windows", ids: ["com.usebottles.bottles"] }
    ]
    function row(ids) {
        shop.count
        return ids.map(function (i) { return shop.item(i) }).filter(function (a) { return a.id !== undefined })
    }

    // ── over the page ──────────────────────────────────────────
    chrome: Item {
        anchors.fill: parent
        Row {
            anchors { left: parent.left; leftMargin: 12; top: parent.top; topMargin: 12 }
            spacing: 8
            ToolButton { visible: win.one !== ""; glyph: "left"; tip: "Back"; onClicked: win.back() }
            HudField {
                id: box
                width: 230
                glass: true
                placeholder: shop.count ? "Search " + Number(shop.count).toLocaleString(Qt.locale("en_US"), "f", 0) + " programs" : "Search"
                enabled: shop.count > 0
                // Ready to type in as soon as there is something to find.
                onEnabledChanged: if (enabled) focusInput()
                onEdited: function (t) { if (t === win.filled) return; win.foreign = ""; win.orphan = ""; win.back(); win.page = "explore"; wait.restart() }
                onEscaped: { if (win.one) win.back(); else { text = ""; shop.search("") } }
            }
            HudSegmented {
                options: [{ v: "explore", t: "Explore" }, { v: "mine", t: shop.newer ? "Installed · " + shop.newer : "Installed" }]
                current: win.page
                onPicked: function (v) { win.back(); win.page = v }
            }
        }
    }
    Timer { id: wait; interval: 140; onTriggered: { shop.search(box.text); results.contentY = -results.topMargin } }

    // ── no list yet ────────────────────────────────────────────
    Column {
        visible: shop.count === 0 && win.page === "explore"
        anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: 14 }
        width: Math.min(390, win.width - 80)
        spacing: 14
        GlyphIcon { anchors.horizontalCenter: parent.horizontalCenter; width: 44; height: 44; glyph: "store" }
        Headline { width: parent.width; horizontalAlignment: Text.AlignHCenter
                   text: !shop.here ? "flatpak is not installed" : shop.state === "fetching" ? "Getting the list" : shop.state === "reading" ? "One moment" : "Programs for everything else" }
        Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; visible: shop.state !== "reading"
                text: !shop.here ? "It is what brings the programs. In a terminal: sudo apt install flatpak"
                    : shop.state === "fetching" ? "A few dozen megabytes, with the names, the pictures and what each one does. After this, searching stays on this machine."
                    : "Discord, Spotify, Steam, Chrome and a few thousand more, from Flathub. Each goes into your own folder, in a box that says what it may reach, and needs no administrator.\n\nThe list has to come down first. Nothing is asked of the network until you say so." }
        Text { visible: text !== ""; text: shop.error; textFormat: Text.PlainText; width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
               color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal }
        Item { visible: shop.state === "fetching" || shop.state === "reading"; width: parent.width; height: 3; ScanFill { radius: 0; level: 1; portion: 1 } }
        HudButton { visible: shop.here && shop.state === "none"; anchors.horizontalCenter: parent.horizontalCenter; variant: "solid"; text: shop.error ? "Try again" : "Get the list"; onClicked: shop.open(true) }
    }

    // ── to choose from ─────────────────────────────────────────
    Flickable {
        id: results
        visible: shop.count > 0 && win.page === "explore" && win.one === ""
        anchors { fill: parent; leftMargin: 20; rightMargin: 20 }
        topMargin: win.top + 8; bottomMargin: 20
        contentHeight: pile.height
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: pile
            width: results.width
            spacing: 14
            Column {
                visible: win.orphan !== ""
                width: parent.width
                spacing: 4
                Headline { width: parent.width; text: shop.found.length ? "These open it" : "Nothing in the list opens that" }
                Words { width: parent.width
                        readonly property string kind: win.orphan ? shop.kindOf(win.file) : ""
                        text: "“" + win.orphan + "”" + (kind ? ": " + kind + "." : " is of no kind that is known here.")
                              + (shop.found.length ? " Nothing on this machine opens it yet. Take one, and it is opened from here or from Files:" : " It may be damaged, or belong to one program alone.") }
            }
            Column {
                visible: win.foreign !== ""
                width: parent.width
                spacing: 4
                Headline { width: parent.width; text: shop.found.length ? "You do not need that file" : win.debian ? "A package for the system" : "That is not for this system" }
                Words { width: parent.width
                        text: win.debian ? "“" + win.foreign + "” goes into the system itself, with rights over all of it, and nothing brings it up to date afterwards. "
                                           + (shop.found.length ? "From here it comes in a box of its own, and stays new:" : "There is nothing by that name here. Only install it if you trust where it came from.")
                            : "“" + win.foreign + "” is an installer for another system. " + (shop.found.length ? "This is the program made for this one:"
                            : win.windows ? "There is nothing by that name here. Many programs made for Windows run in Bottles:" : "There is nothing by that name here.") }
                Row {
                    topPadding: 6; spacing: 8
                    HudButton { visible: win.debian; text: "Install the file anyway"; onClicked: shop.system(win.file) }
                    HudButton { visible: { shop.mine; return win.windows && shop.has("com.usebottles.bottles") } text: "Open it in Bottles"; onClicked: shop.run("com.usebottles.bottles", win.file) }
                }
            }
            Shelf { apps: win.searching || win.orphan ? shop.found : [] }
            Shelf { apps: win.windows && !shop.found.length ? win.row(["com.usebottles.bottles"]) : [] }
            Column {
                visible: win.searching && win.foreign === "" && win.orphan === "" && shop.found.length === 0
                width: parent.width; topPadding: 90; spacing: 8
                Headline { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: "Nothing by that name" }
                Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: "Try what it does: “video”, “notes”, “pdf”." }
            }
            Words { visible: shop.forgets && !win.searching; width: parent.width; font.pixelSize: Theme.sizeXs
                    text: "Started from a stick with nowhere to keep things: what is installed here takes up memory and is gone at the next start. Installing the system, or giving the stick storage in Settings, changes that." }
            Repeater {
                model: win.searching || win.orphan ? [] : win.shelves
                delegate: Shelf { required property var modelData; name: modelData.t; apps: win.row(modelData.ids) }
            }
        }
    }
    Scroller { flick: results.visible ? results : null; anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 6 } }

    // ── one of them ────────────────────────────────────────────
    Flickable {
        id: sheet
        visible: win.one !== "" && !!win.it && win.it.id !== undefined
        anchors { fill: parent; leftMargin: 28; rightMargin: 28 }
        topMargin: win.top + 14; bottomMargin: 26
        contentHeight: about.height
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: about
            width: sheet.width
            spacing: 18
            readonly property var a: win.it || ({})
            readonly property var w: shop.weight.id === win.one ? shop.weight : ({})
            Item {
                width: parent.width; height: 76
                Face { id: big; side: 72; path: about.a.icon || "" }
                Column {
                    anchors { left: big.right; leftMargin: 18; right: go.left; rightMargin: 14; verticalCenter: big.verticalCenter }
                    spacing: 4
                    Headline { width: parent.width; text: about.a.name || "" }
                    Words { width: parent.width; text: about.a.summary || ""; elide: Text.ElideRight; maximumLineCount: 2 }
                }
                Row {
                    id: go
                    anchors { right: parent.right; verticalCenter: big.verticalCenter }
                    spacing: 8
                    HudButton { visible: { shop.mine; return shop.has(win.one) && !shop.jobs[win.one] } text: "Remove…"; onClicked: win.drop(win.one, about.a.name) }
                    Act { app: win.one; big: true }
                }
            }
            Flow {
                width: parent.width
                spacing: 26
                Repeater {
                    model: {
                        var w = about.w, a = about.a
                        var size = w.known ? (w.download ? Desk.size(w.download) : "?") : w.why ? "?" : "…"
                        var out = [{ t: "To download", v: size }]
                        if (w.known && w.shared) out.push({ t: "Shared parts, the first time", v: Desk.size(w.shared) + " or more" })
                        if (w.known && w.disk) out.push({ t: "On the disk", v: Desk.size(w.disk) })
                        if (a.version) out.push({ t: "Version", v: a.version })
                        if (a.maker) out.push({ t: a.verified ? "From its makers" : "By", v: a.maker })
                        out.push({ t: "Licence", v: /proprietary/i.test(a.licence || "") ? "Closed source" : (a.licence || "Not said") })
                        return out
                    }
                    delegate: Column {
                        required property var modelData
                        spacing: 3
                        Text { text: parent.modelData.t; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs }
                        Text { text: parent.modelData.v; textFormat: Text.PlainText; width: Math.min(implicitWidth, 240); elide: Text.ElideRight; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal }
                    }
                }
            }
            Text { visible: !!about.w.why; text: about.w.why || ""; textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal }
            Words { visible: !about.a.verified; width: parent.width; font.pixelSize: Theme.sizeXs
                    text: "Put together for Flathub by somebody other than its makers, or by them without having proved it." }
            ListView {
                visible: count > 0
                width: parent.width; height: 210
                orientation: ListView.Horizontal
                spacing: 10; clip: true
                boundsBehavior: Flickable.StopAtBounds
                model: win.one ? (about.a.shots || []) : []
                delegate: Rectangle {
                    required property string modelData
                    width: shot.status === Image.Ready ? Math.round(shot.implicitWidth * 210 / Math.max(1, shot.implicitHeight)) : 330
                    height: 210; radius: 10; color: Theme.sunk; clip: true
                    Image { id: shot; anchors.fill: parent; source: parent.modelData; asynchronous: true; smooth: true; mipmap: true; fillMode: Image.PreserveAspectFit }
                }
            }
            Column {
                visible: !!about.w.known
                width: parent.width; spacing: 7
                Text { text: "It may"; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.sizeXs }
                Repeater {
                    model: about.w.may && about.w.may.length ? about.w.may : ["Reach nothing of yours unless you hand it over"]
                    delegate: Row {
                        required property string modelData
                        spacing: 10
                        Rectangle { width: 5; height: 5; color: Theme.accent; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: parent.modelData; textFormat: Text.PlainText; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal }
                    }
                }
            }
            Words { width: Math.min(parent.width, 680); text: about.a.about || ""; lineHeight: 1.45 }
        }
    }
    Scroller { flick: sheet.visible ? sheet : null; anchors { right: parent.right; rightMargin: 3; top: parent.top; topMargin: win.top; bottom: parent.bottom; bottomMargin: 6 } }

    // ── what is installed ──────────────────────────────────────
    Column {
        visible: win.page === "mine" && win.one === "" && shop.mine.length === 0
        anchors.centerIn: parent
        width: 360; spacing: 8
        Headline { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: "Nothing from here yet" }
        Words { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: "What came with the system is in Applications, and is brought up to date in Settings." }
    }
    Item {
        id: head
        visible: win.page === "mine" && win.one === "" && shop.mine.length > 0
        anchors { left: parent.left; right: parent.right; top: parent.top; topMargin: win.top + 6; leftMargin: 24; rightMargin: 20 }
        height: 42
        readonly property var job: shop.jobs["*"] || null
        Headline { anchors { left: parent.left; right: every.left; rightMargin: 12; verticalCenter: parent.verticalCenter }
                   text: head.job ? "Updating, " + head.job.words.toLowerCase() : shop.newer === 0 ? "Everything is up to date" : shop.newer === 1 ? "1 update" : shop.newer + " updates" }
        HudButton { id: every; anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    variant: shop.newer && !head.job ? "solid" : "outline"
                    text: head.job ? "Stop" : shop.newer ? "Update all" : "Look"
                    onClicked: head.job ? shop.stop("*") : shop.newer ? shop.updateAll() : shop.open(true) }
    }
    ListView {
        id: mine
        visible: head.visible
        anchors { left: parent.left; right: parent.right; top: head.bottom; bottom: parent.bottom; margins: 12; topMargin: 8 }
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: shop.mine
        delegate: Item {
            id: line
            required property var modelData
            width: mine.width; height: 54
            Rectangle { anchors.fill: parent; radius: 12; color: at.hovered ? Theme.tint(0.045) : "transparent" }
            Face { id: small; x: 12; side: 32; anchors.verticalCenter: parent.verticalCenter; path: line.modelData.icon }
            Column {
                anchors { left: small.right; leftMargin: 12; right: does.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                spacing: 2
                Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: line.modelData.name; color: Theme.accent; font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Medium }
                Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; color: Theme.textMuted; font.family: Theme.face; font.pixelSize: Theme.size2xs
                       text: (line.modelData.version ? line.modelData.version + "   ·   " : "") + Desk.size(line.modelData.size) + (line.modelData.newer ? "   ·   there is a newer one" : "") }
            }
            HoverHandler { id: at; cursorShape: Qt.PointingHandCursor }
            TapHandler { onTapped: if (!hands.hovered && shop.item(line.modelData.id).id !== undefined) win.look(line.modelData.id) }
            Row {
                id: does
                anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                spacing: 8
                HoverHandler { id: hands }
                HudButton { anchors.verticalCenter: parent.verticalCenter; visible: at.hovered && !shop.jobs[line.modelData.id]; implicitHeight: Theme.ctrlHeightSm + 2; text: "Remove…"; onClicked: win.drop(line.modelData.id, line.modelData.name) }
                HudButton { anchors.verticalCenter: parent.verticalCenter; visible: line.modelData.newer && !shop.jobs[line.modelData.id] && !head.job; implicitHeight: Theme.ctrlHeightSm + 2; variant: "solid"; text: "Update"; onClicked: shop.update(line.modelData.id) }
                Act { app: line.modelData.id; anchors.verticalCenter: parent.verticalCenter }
            }
        }
    }
    Scroller { flick: mine.visible ? mine : null; anchors { right: parent.right; rightMargin: 3; top: mine.top; bottom: mine.bottom } }
}
