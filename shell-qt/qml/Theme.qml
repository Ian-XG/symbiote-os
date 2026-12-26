pragma Singleton
import QtQuick

/* The design tokens, one source for the whole shell.
   Everything drawn reads its colour, size and timing from here. */
QtObject {
    id: theme

    /* White paper, black ink, nothing else.
     *
     * There used to be an accent, a second accent, an amber and a red. States
     * are told apart by shape now: something that wants attention is printed
     * white on a black bar (StateTag), which nobody has to be able to see
     * colours to read. `alert` is kept as a name because "this is the
     * dangerous one" is still worth saying in the code; it is the same ink. */
    // ── surfaces ───────────────────────────────────────────────
    readonly property color bgVoid:    "#ffffff"
    readonly property color line:      Qt.rgba(0, 0, 0, 0.13)
    readonly property color hairline:  Qt.rgba(0, 0, 0, 0.30)
    readonly property color rule:      Qt.rgba(0, 0, 0, 0.07)   // between rows
    readonly property color sunk:      Qt.rgba(0, 0, 0, 0.035)  // under a field
    readonly property color veil:      Qt.rgba(1, 1, 1, 0.45)   // over the desktop, under a dialogue
    readonly property color halo:      Qt.rgba(1, 1, 1, 0.75)   // round text laid straight on the signal
    readonly property int radius: 18
    readonly property int radiusSm: 9

    // ── ink ────────────────────────────────────────────────────
    readonly property color accent:    "#000000"
    readonly property color paper:  "#ffffff"
    readonly property color alert:     "#000000"
    readonly property color textBody:  "#000000"
    readonly property color textMuted: "#666666"    // 5.7:1 on white

    // ── type ───────────────────────────────────────────────────
    /* Inter stands in for Helvetica Neue, which cannot be shipped. Thin type
       needs size and contrast to survive, so nothing is set below ten pixels
       and the lightest cut is kept for the large sizes. */
    readonly property string face: "Inter"
    readonly property int weight: Font.Light
    readonly property int weightLarge: Font.ExtraLight
    readonly property int size2xs: 10
    readonly property int sizeXs:  11
    readonly property int sizeSm:  12
    readonly property int sizeMd:  14
    readonly property int sizeLg:  17


    // ── spacing ────────────────────────────────────────────────
    readonly property int space2: 4
    readonly property int space3: 8
    readonly property int space4: 12
    readonly property int space5: 16
    readonly property int space6: 20
    readonly property int space7: 28

    /* ── control metrics ────────────────────────────────────────
       Every control in Settings was sized by hand where it was written: 26 high
       here, 28 there, 20 for a toggle. At a glance the column of controls
       looked ragged, and it was — nothing shared a height. */
    readonly property int ctrlHeight: 27
    readonly property int ctrlHeightSm: 22
    readonly property int rowHeight: 50

    /* Anything that is a list of places to go: the taskbar, the launcher's
       tabs and phases, the sections of Settings. One icon size, one letter
       size and one row height between them, so learning one is learning all. */
    readonly property int navIcon: 22          // two pixels to a cell, see GlyphIcon
    readonly property int navText: 12
    readonly property int navWeight: Font.Normal
    readonly property int navRow: 34
    readonly property int navGap: 10           // icon to its name

    // ── motion ─────────────────────────────────────────────────
    /* Four durations, not a number picked per animation.
     *
     * The shell had two, and everything that was neither a hover nor a panel
     * fade guessed. Motion that does not share a scale reads as several
     * interfaces stapled together: a tab that takes 400ms next to a toggle
     * that takes 90 looks broken rather than deliberate. */
    readonly property int durInstant: 90     // state on a control under the cursor
    readonly property int durFast: 120       // hover, focus, small state
    readonly property int durMed: 280        // a panel arriving or leaving
    readonly property int durSlow: 420       // something moving across the screen
    readonly property int durPulse: 3200

    /* One easing curve for anything entering, one for anything leaving. Things
       arrive quickly and settle; things go away without ceremony. */
    readonly property int easeOut: Easing.OutCubic
    readonly property int easeIn: Easing.InCubic
    readonly property int easeStandard: Easing.InOutCubic

    // How far a panel travels while fading in. Enough to read as a direction.
    readonly property int slide: 10

    /** The ink at an arbitrary strength: washes, tracks, quiet outlines. */
    function tint(a) { return Qt.rgba(accent.r, accent.g, accent.b, a) }
}
