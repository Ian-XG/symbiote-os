import QtQuick
import Symbiote

/* Books to have before they are needed. */
Column {
    id: books
    property var shelf
    property var app
    property var picker
    property string words: ""
    property string lang: Desk.recall("survival/lang", "")
    readonly property var mine: shelf.mine
    spacing: 26
    Component.onCompleted: { shelf.search("", lang); if (!shelf.since) shelf.ask() }

    component Words: Text {
        color: Theme.accent
        textFormat: Text.PlainText
        font.family: Theme.face; font.pixelSize: 13
    }
    component Head: Text { color: Theme.accent; font.family: Theme.face; font.pixelSize: 15; font.weight: Font.Medium }

    function get(b) {
        var go = function () { var no = shelf.get(b.id); if (no) app.say(no) }
        if (b.size > 5e9) app.ask({ title: "Download " + Desk.size(b.size) + "?", text: b.title + " takes that on the disk, where there are " + Desk.size(shelf.room()) + " free. It can be stopped and goes on from where it was.",
                                    buttons: [{ t: "Download", a: "y", solid: true }], then: function (a) { if (a) go() } })
        else go()
    }
    function remove(f, title) { app.ask({ title: "Delete “" + title + "”?", text: "It can be downloaded again while there is a connection.", buttons: [{ t: "Delete", a: "y", solid: true }], then: function (a) { if (a) app.say(shelf.remove(f)) } }) }

    Column {
        width: parent.width
        spacing: 8
        Text { text: "Library"; color: Theme.accent; font.family: Theme.face; font.pixelSize: 30; font.weight: Font.Thin }
        Words { width: parent.width; wrapMode: Text.WordWrap; lineHeight: 1.35; color: Theme.textMuted; text: "Whole books and encyclopedias, kept here and read with no connection. " + Desk.size(shelf.room()) + " free." }
    }

    Column {
        visible: books.mine.length > 0
        width: parent.width
        spacing: 2
        Head { text: "Here"; bottomPadding: 6 }
        Repeater {
            model: books.mine
            Item {
                id: own
                required property var modelData
                width: parent.width; height: 40
                Words { anchors { left: parent.left; right: ownSize.left; rightMargin: 12; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: own.modelData.title }
                Words { id: ownSize; anchors { right: ownKeys.left; rightMargin: 14; verticalCenter: parent.verticalCenter } text: Desk.size(own.modelData.size); color: Theme.textMuted }
                Row {
                    id: ownKeys
                    anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                    spacing: 6
                    HudButton { text: "Read"; variant: "solid"; onClicked: { books.app.say("Opening it in the browser"); books.shelf.read(own.modelData.file) } }
                    HudButton { text: "Delete"; onClicked: books.remove(own.modelData.file, own.modelData.title) }
                }
            }
        }
    }

    Column {
        width: parent.width
        spacing: 10
        Row {
            spacing: 10
            HudField { id: look; width: Math.max(160, books.width - langs.width - take.width - 20); placeholder: "Search all the books"; onEdited: function (t) { books.words = t; books.shelf.search(t, books.lang) } onEscaped: { clear(); books.words = ""; books.shelf.search("", books.lang) } }
            HudSegmented { id: langs; options: [{ v: "", t: "All" }, { v: "eng", t: "English" }, { v: "spa", t: "Español" }]; current: books.lang; onPicked: function (v) { books.lang = v; Desk.remember("survival/lang", v); books.shelf.search(books.words, v) } }
            HudButton { id: take; text: "From a file"; onClicked: books.picker.pick({ title: "Choose a .zim file", only: ["zim"], folder: Desk.home, then: function (p) { var no = books.shelf.take(p); if (no) books.app.say(no) } }) }
        }
        Words { visible: text !== ""; width: parent.width; wrapMode: Text.WordWrap; color: Theme.textMuted
                text: books.shelf.asking ? "Bringing the list…" : books.shelf.error || (!books.shelf.found.length && books.shelf.since ? "Nothing by that name" : "") }
        HudButton { visible: !books.shelf.asking && (books.shelf.error !== "" || !books.shelf.since); text: "Try again"; onClicked: books.shelf.ask() }
    }

    Column {
        width: parent.width
        spacing: 4
        Repeater {
            model: books.shelf.found
            Item {
                id: book
                required property var modelData
                required property int index
                readonly property var job: books.shelf.jobs[modelData.id] || null
                readonly property bool going: !!job && ["waiting", "coming", "checking"].indexOf(job.state) >= 0
                readonly property bool first: modelData.kind !== "" && (index === 0 || books.shelf.found[index - 1].kind !== modelData.kind)
                width: parent.width; height: inside.y + inside.height + 14
                Head { visible: book.first; y: 10; text: book.modelData.kind }
                Column {
                    id: inside
                    y: (book.first ? 36 : 0) + 8
                    width: parent.width - keys.width - 20
                    spacing: 4
                    Words { width: parent.width; elide: Text.ElideRight; text: book.modelData.title + (book.modelData.flavour === "nopic" ? ", without pictures" : book.modelData.flavour === "mini" ? ", only the beginnings" : "") }
                    Words { width: parent.width; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight; color: Theme.textMuted; font.pixelSize: Theme.sizeSm; text: book.modelData.about }
                    Words {
                        width: parent.width; elide: Text.ElideRight; color: Theme.textMuted; font.pixelSize: Theme.sizeXs
                        text: {
                            var j = book.job, d = book.modelData
                            if (!j) return Desk.size(d.size) + "  ·  " + d.date.slice(0, 7) + (d.part > 0 ? "  ·  " + Desk.size(d.part) + " are here already" : "")
                            if (j.state === "waiting") return "Waiting for the one before"
                            if (j.state === "checking") return "Seeing that it came whole"
                            if (j.state === "coming") return j.error || Desk.size(j.had) + " of " + Desk.size(j.size) + (j.speed ? "  ·  " + Desk.size(j.speed) + "/s" : "") + (j.left > 60 ? "  ·  " + books.app.hours(Math.round(j.left / 60)) + " left" : "")
                            return j.state === "stopped" ? "Stopped. " + Desk.size(j.had) + " are kept" : j.error
                        }
                    }
                    Item { visible: book.going; width: parent.width; height: 8
                           Rectangle { anchors.fill: parent; radius: 4; color: "transparent"; border { width: 1; color: Theme.hairline } }
                           ScanFill { level: 1; portion: book.job && book.job.size ? Math.min(1, book.job.had / book.job.size) : 0 } }
                }
                Row {
                    id: keys
                    anchors { right: parent.right; top: inside.top }
                    spacing: 6
                    HudButton { visible: !book.going && !book.modelData.here; text: book.modelData.part > 0 ? "Go on" : "Download"; onClicked: books.get(book.modelData) }
                    HudButton { visible: book.going; text: "Stop"; onClicked: books.shelf.stop(book.modelData.id) }
                    HudButton { visible: !book.going && !book.modelData.here && book.modelData.part > 0; text: "Throw away"; onClicked: books.shelf.forget(book.modelData.id) }
                    HudButton { visible: book.modelData.here; text: "Read"; onClicked: { books.app.say("Opening it in the browser"); books.shelf.read(book.modelData.file) } }
                }
            }
        }
    }
    Words { visible: books.shelf.found.length > 0; width: parent.width; wrapMode: Text.WordWrap; color: Theme.textMuted; font.pixelSize: Theme.sizeXs; text: "From the library of Kiwix, list of " + books.shelf.since + ". Each book says inside who wrote it and under which licence." }
}
