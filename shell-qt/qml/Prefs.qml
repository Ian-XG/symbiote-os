pragma Singleton
import QtQuick

/* User preferences that affect how the shell looks and behaves.
 *
 * Kept apart from Theme: Theme is the design's vocabulary, this is what the
 * operator has chosen. Everything here drives something real — the toggles the
 * Electron build shipped with that only changed a label are not repeated. */
QtObject {
    id: prefs

    /* Loaded once at startup, then written through on every change.
     *
     * `loaded` guards the write-back: without it, assigning the stored values
     * during startup would immediately write each one straight back, and any
     * default that failed to load would overwrite the saved value with the
     * default. */
    property bool loaded: false

    Component.onCompleted: { load(); loaded = true }
    /* An app reads this again whenever the desktop has written it. */
    function load() {
        scanline   = Store.value("appearance/scanline",  scanline)
        spin       = Store.value("appearance/spin",      spin)
        scaleMode  = Store.value("appearance/scaleMode", scaleMode)
        spider     = Store.value("appearance/spider",    spider)
        effects    = Store.value("appearance/effects",   effects)
        look       = Store.value("appearance/look",      look)
        clock24    = Store.value("system/clock24",       clock24)
        seconds    = Store.value("system/seconds",       seconds)
        motion     = Store.value("appearance/motion",    motion)
        theme      = Store.value("appearance/theme",     theme)
        nightMode  = Store.value("night/mode",           nightMode)
        filter     = Store.value("night/filter",         filter)
        filterWhen = Store.value("night/when",           filterWhen)
        warmth     = Store.value("night/warmth",         warmth)
        dim        = Store.value("night/dim",            dim)
        nightFrom  = Store.value("night/from",           nightFrom)
        nightTo    = Store.value("night/to",             nightTo)
        idleLock   = Store.value("power/lock",           idleLock)
        idleScreen = Store.value("power/screen",         idleScreen)
        sleepBattery = Store.value("power/sleepBattery", sleepBattery)
        blackout   = Store.value("power/before", "") !== ""
        sleepMains = Store.value("power/sleepMains",     sleepMains)

        taskbarEdge = Store.value("layout/taskbarEdge", taskbarEdge)
        taskbarSize = Store.value("layout/taskbarSize", taskbarSize)
        taskbarLabels = Store.value("layout/taskbarLabels", taskbarLabels)

        var d = Store.value("layout/desktopIds", "")
        if (d) desktopIds = String(d).split(",")
        var t = Store.value("layout/taskbarIds", "")
        if (t) taskbarIds = String(t).split(",")
    }

    onScanlineChanged:   if (loaded) Store.setValue("appearance/scanline", scanline)
    onSpinChanged:       if (loaded) Store.setValue("appearance/spin", spin)
    onScaleModeChanged:  if (loaded) Store.setValue("appearance/scaleMode", scaleMode)
    onSpiderChanged:     if (loaded) Store.setValue("appearance/spider", spider)
    onEffectsChanged:    if (loaded) Store.setValue("appearance/effects", effects)
    onLookChanged:       if (loaded) Store.setValue("appearance/look", look)
    onClock24Changed:    if (loaded) Store.setValue("system/clock24", clock24)
    onSecondsChanged:    if (loaded) Store.setValue("system/seconds", seconds)
    onMotionChanged:     if (loaded) Store.setValue("appearance/motion", motion)
    onThemeChanged:      if (loaded) Store.setValue("appearance/theme", theme)
    onNightModeChanged:  if (loaded) Store.setValue("night/mode", nightMode)
    onFilterChanged:     if (loaded) Store.setValue("night/filter", filter)
    onFilterWhenChanged: if (loaded) Store.setValue("night/when", filterWhen)
    onWarmthChanged:     if (loaded) Store.setValue("night/warmth", warmth)
    onDimChanged:        if (loaded) Store.setValue("night/dim", dim)
    onNightFromChanged:  if (loaded) Store.setValue("night/from", nightFrom)
    onNightToChanged:    if (loaded) Store.setValue("night/to", nightTo)
    onIdleLockChanged:     if (loaded) Store.setValue("power/lock", idleLock)
    onIdleScreenChanged:   if (loaded) Store.setValue("power/screen", idleScreen)
    onSleepBatteryChanged: if (loaded) Store.setValue("power/sleepBattery", sleepBattery)
    onSleepMainsChanged:   if (loaded) Store.setValue("power/sleepMains", sleepMains)
    onDesktopIdsChanged: if (loaded) Store.setValue("layout/desktopIds", desktopIds.join(","))
    onTaskbarIdsChanged: if (loaded) Store.setValue("layout/taskbarIds", taskbarIds.join(","))
    onTaskbarEdgeChanged:   if (loaded) Store.setValue("layout/taskbarEdge", taskbarEdge)
    onTaskbarSizeChanged:   if (loaded) Store.setValue("layout/taskbarSize", taskbarSize)
    onTaskbarLabelsChanged: if (loaded) Store.setValue("layout/taskbarLabels", taskbarLabels)

    // Appearance
    /** "light" | "dark" | "auto", which is dark at night and light by day. */
    property string theme: "light"
    readonly property bool dark: nightMode || theme === "dark" || (theme === "auto" && isNight)

    function setDark(on) {
        theme = on ? "dark" : "light"
        if (!on) nightMode = false
    }

    /* ── the screen after dark ──────────────────────────────────
     *
     * `filter` is how much blue the screen gives off:
     *   "off"   all of it
     *   "warm"  night shift: as warm as `warmth` says, still white
     *   "low"   blue light filter: candle light, most of the blue gone
     *   "none"  no blue at all: amber on black
     * Night mode is the lot in one switch: dark, warm and dimmed. */
    property bool nightMode: false
    property string filter: "off"
    /** "always" | "night" */
    property string filterWhen: "always"
    property int warmth: 60      // 0..100
    property int dim: 0          // per cent of the light held back, 0..60
    /** Minutes after midnight. Night may well run past it. */
    property int nightFrom: 20 * 60
    property int nightTo: 7 * 60

    /* Minutes with nobody there; 0 is never. symbiote-idle reads them from the
       same file, and has the same ones for when there is none. */
    property int idleLock: 10
    property int idleScreen: 15
    property int sleepBattery: 30
    property int sleepMains: 0

    /** Dark, dim, slow and quiet while the power is out. What everything was
     *  before is kept in the file, so that it comes back after a restart too. */
    property bool blackout: false

    function minuteOf(d) { return d.getHours() * 60 + d.getMinutes() }
    /** Kept by the desktop's clock. */
    property int minuteNow: minuteOf(new Date())
    readonly property bool isNight: nightFrom <= nightTo
        ? minuteNow >= nightFrom && minuteNow < nightTo
        : minuteNow >= nightFrom || minuteNow < nightTo

    readonly property string filterNow:
        filter !== "off" && (filterWhen === "always" || isNight || nightMode) ? filter
        : nightMode ? "warm" : "off"
    readonly property int dimNow: nightMode ? Math.max(25, dim) : dim
    readonly property int kelvinNow: filterNow === "off" ? 6500
        : filterNow === "warm" ? 5600 - 28 * warmth : 2000

    /** The television signal: scan lines, static, grain. Off is plain white. */
    property bool scanline: true

    property bool spider: true
    /* Permission to move, not a command to. It still stops when something
       covers it. */
    property bool spin: true

    /* "auto" | "full" | "light". Light is what a machine with no GPU gets:
       translucent panels instead of refracting ones, and a still signal. Auto
       is right for the machines measured; exposed for the same reason as
       scaleMode, that a wrong guess should cost a click and not a rebuild.
       Full cannot conjure up shaders, so without a GPU it is still light. */
    property string effects: "auto"

    /* One choice instead of four sliders: how clear the glass is, how hard its
       edge bends, how strong the scan lines are and how much static there is. */
    property string look: "signal"
    readonly property var looks: ({
        clean:     { clarity: 0.95, refraction: 0.45, texture: 0.20, grain: 0.12 },
        signal:    { clarity: 0.82, refraction: 0.60, texture: 0.45, grain: 0.26 },
        broadcast: { clarity: 0.72, refraction: 0.80, texture: 0.85, grain: 0.60 },
        frosted:   { clarity: 0.15, refraction: 0.70, texture: 0.30, grain: 0.20 }
    })
    readonly property var lookNow: looks[look] || looks.signal
    readonly property real clarity: lookNow.clarity
    readonly property real refraction: lookNow.refraction
    readonly property real texture: lookNow.texture
    readonly property real grain: lookNow.grain

    /* "auto" defers to the density heuristic in main.cpp; a number overrides
       it. Exposed because a wrong guess on unseen hardware would otherwise
       mean rebuilding the image to read the screen. */
    property string scaleMode: "auto"

    /* Whether panels animate at all: "full" | "reduced" | "off".
     *
     * Reduced keeps the fades and drops the movement, which is what a
     * vestibular sensitivity needs and also what a machine rasterising every
     * frame in software wants. Off is instant. This is a real switch, not a
     * politeness: the transitions are the most expensive thing the shell draws
     * after the ground. */
    property string motion: "full"

    readonly property bool motionOn: motion !== "off"
    readonly property bool motionMoves: motion === "full"
    /** A duration, honouring the motion setting. Use everywhere instead of Theme.dur*. */
    function dur(ms) { return motion === "off" ? 0 : (motion === "reduced" ? Math.round(ms * 0.6) : ms) }

    /* ── the taskbar ────────────────────────────────────────────
     *
     * Which edge it lives on: "bottom" | "top" | "left" | "right".
     * Bottom by default, because that is where a taskbar has been on every
     * system most people have used, and a default that surprises is a bad
     * default however defensible. The other three exist because on a 16:9
     * laptop panel vertical pixels are the scarce ones, and a bar down the
     * side gives back 72 of them. */
    property string taskbarEdge: "bottom"

    readonly property bool taskbarVertical: taskbarEdge === "left" || taskbarEdge === "right"

    /** "compact" | "normal" | "large" — how thick the bar is. */
    property string taskbarSize: "normal"

    /* The band the icons live in. Kept apart from the label column, because
       the buttons are sized from this: sized from the whole bar instead, a
       vertical bar with labels turned on grew 97px icons with 50px of air
       between them.

       A vertical bar is deliberately slimmer than a horizontal one. Down the
       side it is a dock, not a taskbar: a strip of icons, closer to what a
       phone or a tiling desktop puts there than to the wide Windows bar. A
       horizontal bar carries the clock and the tray inline and needs the
       height; a vertical one stacks them and does not. */
    readonly property int taskbarBase: taskbarVertical
        ? (taskbarSize === "compact" ? 48 : taskbarSize === "large" ? 64 : 56)
        : (taskbarSize === "compact" ? 50 : taskbarSize === "large" ? 72 : 60)

    /* Extra width a vertical bar takes to write app and window names in.
       Narrower than before, and only when asked for: the labels are an option
       on the dock, not the reason it is as wide as it is. */
    readonly property int taskbarLabelWidth: (taskbarVertical && taskbarLabels) ? 76 : 0

    readonly property int taskbarThickness: taskbarBase + taskbarLabelWidth

    /* Window titles beside the icons, rather than icons alone. Off by default
       on the dock: a strip of icons is the point of putting the bar on its
       side, and the names widen it back towards the horizontal bar it was
       meant to be slimmer than. */
    property bool taskbarLabels: false

    /* The one catalogue. It used to be written out three times — desktop,
       taskbar, launcher — which is why nothing could be pinned or removed:
       there was no single list to edit.
     *
     * `kind` and `category` are what the launcher sorts on, and they mean the
     * same here as they do for a discovered entry: an app is something you
     * use, a tool is something you point at a target. The categories are
     * the attack phases in AppLauncher.cpp, so that a tool found here and a tool found on PATH land in the
     * same drawer. */
    readonly property var apps: [
        /* Without an iconName it is the system's own and is drawn. With one it
           is somebody else's program, and wears the icon it is known by. */
        { id: "files",    glyph: "files",    title: "File manager", short: "Files",    code: "FS_00",  kind: "app",  category: "", search: "folder browse disk" },
        { id: "terminal", glyph: "terminal", title: "Terminal",     short: "Terminal", code: "TTY_04", kind: "app",  category: "", search: "foot console shell" },
        { id: "browser",  glyph: "browser",  title: "Firefox",      short: "Firefox",  code: "NET_01", kind: "app",  category: "", search: "web internet", iconName: "firefox-esr" },
        { id: "settings", glyph: "settings", title: "Settings",     short: "Settings", code: "SYS_02", kind: "app",  category: "" },
        { id: "trash",    glyph: "trash",    title: "Trash",        short: "Trash",    code: "BIN_03", kind: "app",  category: "" },
        { id: "monitor",  glyph: "pulse",    title: "Monitor",      short: "Monitor",  code: "DEF_21", kind: "app",  category: "", search: "task manager processes cpu memory" },
        { id: "editor",   glyph: "edit",     title: "Text editor",  short: "Editor",   code: "TXT_05", kind: "app",  category: "", search: "notepad code write" },
        { id: "pictures", glyph: "picture",  title: "Pictures",     short: "Pictures", code: "IMG_06", kind: "app",  category: "", search: "photo image viewer" },
        { id: "calculator", glyph: "calc",   title: "Calculator",   short: "Calculator", code: "SUM_07", kind: "app", category: "", search: "hex binary bits math" },
        { id: "clock",    glyph: "clock",    title: "Clock",        short: "Clock",    code: "CLK_40", kind: "app",  category: "", search: "alarm timer stopwatch world time zones" },
        { id: "notes",    glyph: "note",     title: "Notes",        short: "Notes",    code: "NTE_41", kind: "app",  category: "", search: "list to do reminder sticky memo" },
        { id: "calendar", glyph: "calendar", title: "Calendar",     short: "Calendar", code: "CAL_42", kind: "app",  category: "", search: "calendar day month week event appointment agenda ics reminder date" },
        { id: "player",   glyph: "play",     title: "Player",       short: "Player",   code: "PLY_43", kind: "app",  category: "", search: "player video film movie music song audio sound mp3 mp4 media" },
        { id: "reader",   glyph: "book",     title: "Reader",       short: "Reader",   code: "RDR_44", kind: "app",  category: "", search: "pdf document book read djvu comic cbz sign form annotate highlight" },
        { id: "archive",  glyph: "archive",  title: "Archives",     short: "Archives", code: "ARC_45", kind: "app",  category: "", search: "zip rar 7z tar gz compress extract unpack password" },
        { id: "fonts",    glyph: "text",     title: "Fonts",        short: "Fonts",    code: "FNT_46", kind: "app",  category: "", search: "typeface ttf otf letters characters symbols install" },
        { id: "disks",    glyph: "drive",    title: "Disks",        short: "Disks",    code: "DSK_47", kind: "app",  category: "", search: "format erase usb stick drive partition image iso write burn smart health" },
        { id: "camera",   glyph: "camera",   title: "Camera",       short: "Camera",   code: "CAM_48", kind: "app",  category: "", search: "webcam photo picture video film selfie" },
        { id: "scanner",  glyph: "scanner",  title: "Paper Scanner", short: "Scanner", code: "PAP_53", kind: "app",  category: "", search: "scan scanner document paper pdf copy photocopy sane fax feeder" },
        { id: "movein",   glyph: "transit",  title: "Move in",      short: "Move in",  code: "MOV_49", kind: "app",  category: "", search: "windows mac macos icloud migrate transfer import documents bookmarks onedrive old computer" },
        { id: "maps",     glyph: "map",      title: "Maps",         short: "Maps",     code: "MAP_51", kind: "app",  category: "", search: "offline map gps navigation place street coordinates openstreetmap region" },
        { id: "survival", glyph: "ring",     title: "Survival",     short: "Survival", code: "SOS_50", kind: "app",  category: "", search: "blackout power cut emergency offline guide first aid water kit morse sos library wikipedia medicine off grid cyberdeck" },
        { id: "models",   glyph: "model",    title: "Models",       short: "Models",   code: "LLM_52", kind: "app",  category: "", search: "ai language model llm ollama gguf quantized local download llama qwen gemma mistral" },
        { id: "backup",   glyph: "backup",   title: "Backup",       short: "Backup",   code: "BAK_08", kind: "app",  category: "", search: "copy restore restic drive safe recover" },
        { id: "store",    glyph: "store",    title: "Store",        short: "Store",    code: "GET_09", kind: "app",  category: "", search: "install programs apps software download flathub flatpak discord spotify steam chrome games" },
        { id: "writer", glyph: "writer", title: "Writer", short: "Writer", code: "DOC_30", kind: "app", category: "", search: "word document letter docx office" },
        { id: "sheet", glyph: "sheet", title: "Sheet", short: "Sheet", code: "CAL_31", kind: "app", category: "", search: "spreadsheet table excel xlsx csv office" },
        { id: "slides", glyph: "slides", title: "Slides", short: "Slides", code: "PRS_32", kind: "app", category: "", search: "presentation powerpoint pptx keynote office" },
        { id: "install",  glyph: "install",  title: "Install system", short: "Install", code: "SYS_09", kind: "app", category: "", search: "calamares disk" },
        { id: "nmap",     glyph: "radar",    title: "nmap",         short: "nmap",     code: "REC_10", kind: "tool", category: "Reconnaissance", iconName: "nmap", search: "network scan ports" },
        { id: "scan",     glyph: "scan",     title: "Scan",         short: "Scan",     code: "REC_12", kind: "tool", category: "Reconnaissance", search: "nmap network ports zenmap" },
        { id: "vuln",     glyph: "bug",      title: "Lynis",        short: "Lynis",    code: "REC_11", kind: "tool", category: "Defense", iconName: "lynis", search: "vulnerability audit harden" },
        { id: "firewall", glyph: "shield",   title: "Firewall",     short: "Firewall", code: "DEF_20", kind: "tool", category: "Defense" },
        { id: "pentai",   glyph: "agent",    title: "PentAI",       short: "PentAI",   code: "AI_30",  kind: "tool", category: "Local AI" },
        { id: "hermes",   glyph: "agent",    title: "Hermes Agent", short: "Hermes",   code: "AI_31",  kind: "tool", category: "Local AI", search: "nous agent ai terminal" }
    ]

    /* Resolved once. Entries without an iconName, or whose icon the theme does
       not have, come back empty and fall through to the drawn glyph. */
    readonly property var iconPaths: {
        var out = {}
        for (var i = 0; i < apps.length; i++) {
            var a = apps[i]
            out[a.id] = a.iconName ? Apps.findIcon(a.iconName) : ""
        }
        return out
    }

    function appById(id) {
        for (var i = 0; i < apps.length; i++)
            if (apps[i].id === id) return apps[i]
        /* Anything in the launcher can be pinned, not only what is above. A
           program that has been removed since is simply not there. */
        if (String(id).indexOf(":") === -1) return null
        var all = Apps.discovered    // read, so that this is asked again when it changes
        var e = Apps.entry(id)
        return e.id ? e : null
    }

    // What the operator has chosen to keep where. Both are editable.
    property var desktopIds: ["files", "browser", "settings", "trash"]
    property var taskbarIds: ["files", "terminal", "browser", "monitor",
                              "nmap", "vuln", "firewall"]

    function toggleIn(listName, id) {
        var list = (listName === "desktop" ? desktopIds : taskbarIds).slice()
        var i = list.indexOf(id)
        if (i === -1) list.push(id); else list.splice(i, 1)
        if (listName === "desktop") desktopIds = list; else taskbarIds = list
    }

    // System
    property bool clock24: true
    property bool seconds: true
}
