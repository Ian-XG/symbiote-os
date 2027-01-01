#!/usr/bin/env python3
"""Draw the minimise, maximise and close buttons of every window.

    python3 branding/window_buttons.py       needs nothing but Python

It also writes everything else that exists once for light and once for dark:
the labwc theme and the GTK stylesheets of Symbiote-Dark are the light ones
with their colours exchanged. Edit the light ones and run this again.

Same eleven by eleven grid as the shell's own icons (shell-qt/src/PixelIcons.h),
so the cross on a terminal is the cross on the Settings window. labwc paints
these on the title bars it draws; the GTK stylesheets point at the same files
for the programs that insist on drawing their own.

One cell is one pixel and the canvas is exactly the size of the button, so
nothing is scaled and nothing blurs.
"""
import re
from pathlib import Path

SHARE = Path(__file__).resolve().parent.parent / "distro/config/includes.chroot/usr/share"
LIGHT = SHARE / "themes/Symbiote/labwc"
DARK = SHARE / "themes/Symbiote-Dark/labwc"

SIDE = 27               # window.button.width and .height in themerc
GRID = 11
RADIUS = 13.5           # round, as in the windows the shell draws

ICONS = {
    "iconify": """
...........
...........
...........
...........
...........
...........
...........
...........
...........
.XXXXXXXXX.
...........
""",
    "max": """
...........
.XXXXXXXXX.
.X.......X.
.X.......X.
.X.......X.
.X.......X.
.X.......X.
.X.......X.
.X.......X.
.XXXXXXXXX.
...........
""",
    "max_toggled": """
...........
...XXXXXXX.
...X.....X.
.XXXXXXX.X.
.X.....X.X.
.X.....X.X.
.X.....X.X.
.X.....XXX.
.X.....X...
.XXXXXXX...
...........
""",
    "close": """
...........
.X.......X.
..X.....X..
...X...X...
....X.X....
.....X.....
....X.X....
...X...X...
..X.....X..
.X.......X.
...........
""",
}


def svg(rows, ink, plate=None):
    off = (SIDE - GRID) // 2
    cells = "".join(f"M{off + x} {off + y}h1v1h-1z"
                    for y, row in enumerate(rows) for x, c in enumerate(row) if c == "X")
    back = f'<rect width="{SIDE}" height="{SIDE}" rx="{RADIUS}" fill="{plate}"/>' if plate else ""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{SIDE}" height="{SIDE}" '
            f'viewBox="0 0 {SIDE} {SIDE}">{back}'
            f'<path d="{cells}" fill="{ink}" shape-rendering="crispEdges"/></svg>\n')


# Light on the left. Theme.qml has the same pairs.
SWAP = {
    "#ffffff": "#0a0a0a",   # paper
    "#000000": "#ffffff",   # ink
    "#f7f7f7": "#161616",   # a field
    "#666666": "#9c9c9c",   # quiet text
    "#8c8c8c": "#7a7a7a",   # the name of a window at the back
    "#a6a6a6": "#5c5c5c",   # the edge of something you can press
    "#d9d9d9": "#333333",   # the edge of a window at the back
    "#dedede": "#333333",   # a rule
    "#e6e6e6": "#2b2b2b",   # a fainter one
}


def darken(text):
    def swap(m):
        # Eight digits are a colour and how much of it.
        base, alpha = m.group(0)[:7], m.group(0)[7:]
        if alpha and "shadow" in text[text.rfind("\n", 0, m.start()) + 1:m.start()]:
            return base + "%02x" % min(255, int(alpha, 16) * 3)     # a shadow stays black
        return SWAP[base] + alpha
    out = re.sub(r"#[0-9a-f]{8}\b|#[0-9a-f]{6}\b", swap, text)
    return out.replace("/themes/Symbiote/", "/themes/Symbiote-Dark/")


DARK.mkdir(parents=True, exist_ok=True)
for name, drawing in ICONS.items():
    rows = drawing.split()
    assert len(rows) == GRID and all(len(r) == GRID for r in rows), name
    for state, ink in (("active", "#000000"), ("inactive", "#8c8c8c")):
        for out, turn in ((LIGHT, str), (DARK, darken)):
            (out / f"{name}-{state}.svg").write_text(turn(svg(rows, ink)))
            # Pointed at: printed white on black, as on every button in the shell.
            (out / f"{name}_hover-{state}.svg").write_text(turn(svg(rows, "#ffffff", "#000000")))

NOTE = "Made from the light one by branding/window_buttons.py. Edit that."
(DARK / "themerc").write_text(f"# {NOTE}\n#\n" + darken((LIGHT / "themerc").read_text()))
for sheet in (SHARE / "symbiote/gtk").glob("*-light.css"):
    sheet.with_name(sheet.name.replace("light", "dark")).write_text(
        f"/* {NOTE} */\n" + darken(sheet.read_text()))
