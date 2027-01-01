import QtQuick
import QtQuick.Window
import Symbiote
import Symbiote.Parts as Parts

/* Which file, or where to and under what name.
 * pick({ title, save, name, folder, only, then: function (path) }), and with
 * `where` it is a folder that is asked for. `yes` is what the button says. */
FocusScope {
    id: root
    visible: false
    property var q: ({})
    property string why: ""

    function pick(question) {
        // Before it is in the picture itself.
        Host.photograph(root.Window.window)
        q = question
        why = ""
        folder.only = q.only || []
        folder.path = q.folder && Desk.isFolder(q.folder) ? q.folder : Desk.home
        name.text = q.name || ""
        visible = true
        if (q.save) {
            name.focusInput()
            var dot = name.text.lastIndexOf(".")
            name.selectRange(0, dot > 0 ? dot : name.text.length)
        } else {
            list.forceActiveFocus()
        }
    }
    function done(path) { visible = false; q.then(path) }
    function open(row) {
        var it = folder.at(row)
        if (!it.path) return
        if (it.dir) folder.path = it.path
        else if (q.save) name.text = it.name
        else done(it.path)
    }
    function save() {
        if (!name.text.trim()) { why = "It needs a name"; return }
        if (name.text.indexOf("/") >= 0 && name.text[0] !== "/" && name.text[0] !== "~") {
            why = "A name cannot have a / in it"; return
        }
        var p = name.text[0] === "/" || name.text[0] === "~" ? Desk.toPath(name.text)
              : (folder.path === "/" ? "" : folder.path) + "/" + name.text
        if (Desk.isFolder(p)) { folder.path = p; name.text = ""; return }
        // Asked once, in the same place: a second press is the answer.
        if (Desk.exists(p) && why.indexOf("There is one") !== 0) {
            why = "There is one of that name. Press Save again to write over it"
            return
        }
        done(p)
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.veil
        MouseArea { anchors.fill: parent; hoverEnabled: true; onClicked: root.visible = false
                    onWheel: function (e) { e.accepted = true } }
    }
    Item {
        width: Math.min(root.width - 32, 560)
        height: Math.min(root.height - 32, 460)
        anchors.centerIn: parent
        Glass { radius: 20; clarity: 0.12 }
        MouseArea { anchors.fill: parent }

        Text {
            x: 20; y: 16
            text: root.q.title || ""
            color: Theme.accent
            font.family: Theme.face; font.pixelSize: Theme.sizeLg
        }
        Row {
            id: places
            x: 14; y: 46
            spacing: 2
            ToolButton { glyph: "up"; tip: "Up"; enabled: folder.path !== "/"; onClicked: folder.path = Desk.parentOf(folder.path) }
            Repeater {
                model: Desk.places
                ToolButton {
                    required property var modelData
                    visible: modelData.path !== "trash:"
                    glyph: modelData.glyph
                    tip: modelData.t
                    on: folder.path === modelData.path
                    onClicked: folder.path = modelData.path
                }
            }
        }
        Text {
            anchors { left: places.right; leftMargin: 10; right: parent.right; rightMargin: 20; verticalCenter: places.verticalCenter }
            text: folder.path
            textFormat: Text.PlainText
            elide: Text.ElideLeft
            horizontalAlignment: Text.AlignRight
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeXs
        }
        Rectangle { x: 20; y: 82; width: parent.width - 40; height: 1; color: Theme.line }

        Parts.Folder { id: folder; onFilled: list.currentIndex = 0 }
        ListView {
            id: list
            anchors { left: parent.left; right: parent.right; top: parent.top; bottom: foot.top
                      leftMargin: 14; rightMargin: 14; topMargin: 88; bottomMargin: 8 }
            clip: true
            model: folder
            boundsBehavior: Flickable.StopAtBounds
            keyNavigationEnabled: true
            Keys.onReturnPressed: root.open(currentIndex)
            Keys.onEnterPressed: root.open(currentIndex)
            Keys.onEscapePressed: root.visible = false
            Keys.onPressed: function (e) {
                if (e.key === Qt.Key_Backspace) { folder.path = Desk.parentOf(folder.path); e.accepted = true }
            }
            delegate: Item {
                id: row
                required property int index
                required property string name
                required property string glyph
                required property real when
                required property real size
                required property bool dir
                readonly property bool at: ListView.isCurrentItem && (list.activeFocus || over.containsMouse)
                width: list.width
                visible: dir || !root.q.where
                height: visible ? 28 : 0
                Rectangle { anchors.fill: parent; radius: 8; color: row.at ? Theme.accent : over.containsMouse ? Theme.tint(0.06) : "transparent" }
                GlyphIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; width: 11; height: 11
                            glyph: row.glyph; stroke: row.at ? Theme.paper : Theme.accent }
                Text {
                    anchors { left: parent.left; leftMargin: 32; right: side.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
                    text: row.name; textFormat: Text.PlainText; elide: Text.ElideMiddle
                    color: row.at ? Theme.paper : Theme.accent
                    font.family: Theme.face; font.pixelSize: Theme.sizeSm; font.weight: Font.Normal
                }
                Text {
                    id: side
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    text: row.dir ? "" : Desk.size(row.size)
                    color: row.at ? Theme.paper : Theme.textMuted
                    font.family: Theme.face; font.pixelSize: Theme.size2xs
                }
                MouseArea {
                    id: over
                    anchors.fill: parent
                    hoverEnabled: true
                    preventStealing: true
                    onClicked: { list.currentIndex = row.index
                                 if (root.q.save && !row.dir) name.text = row.name; else list.forceActiveFocus() }
                    onDoubleClicked: root.open(row.index)
                }
            }
        }
        Scroller { flick: list; anchors { right: parent.right; rightMargin: 4; top: list.top; bottom: list.bottom } }
        Text {
            anchors.centerIn: list
            visible: !folder.loading && folder.count === 0
            text: folder.error || "Nothing here"
            color: Theme.textMuted
            font.family: Theme.face; font.pixelSize: Theme.sizeSm
        }
        Item {
            id: foot
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 16 }
            height: Theme.ctrlHeight + (root.why ? 20 : 0)
            Text {
                visible: root.why !== ""
                text: root.why
                color: Theme.accent
                font.family: Theme.face; font.pixelSize: Theme.sizeXs; font.weight: Font.Medium
            }
            HudField {
                id: name
                visible: root.q.save === true
                anchors { left: parent.left; right: acts.left; rightMargin: 10; bottom: parent.bottom }
                label: "Name"
                onEdited: root.why = ""
                onAccepted: root.save()
                onEscaped: root.visible = false
            }
            Row {
                id: acts
                anchors { right: parent.right; bottom: parent.bottom }
                spacing: 8
                HudButton { text: "Cancel"; variant: "ghost"; onClicked: root.visible = false }
                HudButton {
                    text: root.q.yes || (root.q.save ? "Save" : root.q.where ? "Here" : "Open")
                    variant: "solid"
                    onClicked: root.q.save ? root.save() : root.q.where ? root.done(folder.path) : root.open(list.currentIndex)
                }
            }
        }
    }
}
