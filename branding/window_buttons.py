#!/usr/bin/env python3
"""Draw the minimise, maximise and close buttons of every window.

    python3 branding/window_buttons.py       needs nothing but Python

Same eleven by eleven grid as the shell's own icons (shell-qt/src/PixelIcons.h),
so the cross on a terminal is the cross on the Settings window. labwc paints
these on the title bars it draws; the GTK stylesheets point at the same files
for the programs that insist on drawing their own.

One cell is one pixel and the canvas is exactly the size of the button, so
nothing is scaled and nothing blurs.
"""
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / \
    "distro/config/includes.chroot/usr/share/themes/Symbiote/labwc"

SIDE = 27               # window.button.width and .height in themerc
GRID = 11
RADIUS = 9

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


for name, drawing in ICONS.items():
    rows = drawing.split()
    assert len(rows) == GRID and all(len(r) == GRID for r in rows), name
    for state, ink in (("active", "#000000"), ("inactive", "#8c8c8c")):
        (OUT / f"{name}-{state}.svg").write_text(svg(rows, ink))
        # Pointed at: printed white on black, as on every button in the shell.
        (OUT / f"{name}_hover-{state}.svg").write_text(svg(rows, "#ffffff", "#000000"))
