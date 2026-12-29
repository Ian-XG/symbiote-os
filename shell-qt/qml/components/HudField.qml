import QtQuick
import Symbiote

/* A text field: the search box, the Wi-Fi passphrase, the pairing PIN.
   Three hand-built copies of this existed, and only one of them showed a
   placeholder, which is why the Wi-Fi password box was an unlabelled empty
   rectangle unless you already knew what it was for. */
Item {
    id: field

    property string label: ""
    property string placeholder: ""
    property alias text: input.text
    property bool password: false
    property bool enabled: true
    /** On a piece of glass of its own, for one that floats over a page. */
    property bool glass: false
    /** Digits only — a Bluetooth passkey, which BlueZ will not take otherwise. */
    property bool numeric: false
    property int maximumLength: 32767
    /** What is written is kept on leaving with Tab, as with Enter. */
    property bool settles: false

    signal accepted(string text)
    signal edited(string text)
    /* Escape, forwarded. A focused TextInput consumes the key before the
       window's own Shortcut sees it, which is why the launcher could only be
       closed with the mouse once you had clicked in the search box. */
    signal escaped()

    function clear() { input.text = "" }
    function focusInput() { input.forceActiveFocus() }
    function selectRange(a, b) { input.select(a, b) }

    implicitHeight: Theme.ctrlHeight
    height: implicitHeight

    Loader {
        anchors.fill: parent
        active: field.glass
        sourceComponent: Item { Glass { radius: height / 2; clarity: 0.45; fixed: true } }
    }
    Rectangle {
        anchors.fill: parent
        radius: height / 2
        color: field.glass ? "transparent" : Theme.sunk
        border.width: 1
        border.color: field.glass && !input.activeFocus && !hover.hovered ? "transparent"
                    : !field.enabled ? Theme.line
                    : input.activeFocus ? Theme.accent
                    : hover.hovered ? Theme.hairline : Theme.line
        Behavior on border.color { ColorAnimation { duration: Prefs.dur(Theme.durFast) } }
    }

    HoverHandler { id: hover; enabled: field.enabled; cursorShape: Qt.IBeamCursor }
    TapHandler { enabled: field.enabled; onTapped: input.forceActiveFocus() }

    /* The prompt, and it must not look like content.
     *
     * It was drawn in the input's own colour, size and family, so
     * the launcher's box read as though someone had already typed "search"
     * into it, with the placeholder trailing after the caret. A field that
     * appears to hold text you did not enter is a field you have to clear
     * before you trust it. Muted, smaller, and fenced off with a
     * rule: unmistakably part of the frame rather than part of the value. */
    Text {
        id: tag
        visible: field.label !== ""
        anchors { left: parent.left; leftMargin: 13; verticalCenter: parent.verticalCenter }
        text: field.label
        color: Theme.textMuted
        font.family: Theme.face
        font.pixelSize: Theme.size2xs
    }

    Rectangle {
        id: tagRule
        visible: tag.visible
        anchors { left: tag.right; leftMargin: 9; verticalCenter: parent.verticalCenter }
        width: 1
        height: Math.round(field.height * 0.5)
        color: Theme.line
    }

    TextInput {
        id: input
        enabled: field.enabled
        anchors { left: tag.visible ? tagRule.right : parent.left
                  leftMargin: tag.visible ? 9 : 13
                  right: parent.right; rightMargin: 13
                  verticalCenter: parent.verticalCenter }
        echoMode: field.password ? TextInput.Password : TextInput.Normal
        color: Theme.accent
        selectionColor: Theme.accent
        selectedTextColor: Theme.paper
        font.family: Theme.face
        font.pixelSize: Theme.sizeSm
        maximumLength: field.maximumLength
        validator: field.numeric ? digits : null
        clip: true
        onTextChanged: field.edited(text)
        onAccepted: field.accepted(text)
        Keys.onEscapePressed: field.escaped()
        activeFocusOnTab: true
        Keys.onTabPressed: function (event) {
            event.accepted = false
            if (!field.settles) return
            field.accepted(text)
            event.accepted = !activeFocus
        }
    }

    IntValidator { id: digits; bottom: 0; top: 999999 }

    Text {
        visible: input.text === ""
        // Clear of the caret, which stood on its first letter.
        anchors { left: input.left; leftMargin: input.activeFocus ? 4 : 0
                  right: input.right; verticalCenter: parent.verticalCenter }
        elide: Text.ElideRight
        text: field.placeholder
        color: Theme.textMuted
        font.family: Theme.face
        font.pixelSize: Theme.sizeSm
    }
}
