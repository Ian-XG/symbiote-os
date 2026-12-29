#!/usr/bin/env python3
"""Render every icon and boot splash from one drawing.

    python3 branding/build.py        needs Pillow, numpy, scipy, potrace
                                    and the Inter fonts (fonts-inter)

branding/spider.png is the master: the spider, cut out, black on transparent.
Everything else with the mark on it is an output of this script. The previous
mark existed only as finished PNGs, one per size, so changing it meant editing
twenty files by hand and hoping none was missed.

The outputs are committed, so building the ISO does not need any of this.
"""
import shutil
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont
from scipy import ndimage

ROOT = Path(__file__).resolve().parent.parent
INTER = Path("/usr/share/fonts/opentype/inter")
BRANDING = ROOT / "branding"
CHROOT = ROOT / "distro/config/includes.chroot"
BINARY = ROOT / "distro/config/includes.binary"
CALAMARES = CHROOT / "etc/calamares/branding/symbiote"
HICOLOR = CHROOT / "usr/share/icons/hicolor"

MASTER = Image.open(BRANDING / "spider.png").convert("RGBA")
SIZES = (16, 24, 32, 48, 64, 96, 128, 256, 512)

# Below about 30px the legs of the real drawing are thinner than a pixel and
# the spider turns into a smudge with a body. This is the same animal drawn for
# the grid it has to live on. Left half only; the right is its mirror.
PIXELS = """
..X....
..X....
X..X...
.X..X.X
..XX.XX
....XXX
..XXXXX
.X...XX
X..XXXX
..X.XXX
.X..XXX
.X..XXX
.X...XX
......X
""".split()


def spider(height, thicken=0.0):
    """The spider at a given height. `thicken` is in output pixels."""
    w, h = MASTER.size
    pad = int(np.ceil(thicken * h / height)) + 2
    img = Image.new("RGBA", (w + 2 * pad, h + 2 * pad))
    img.paste(MASTER, (pad, pad))
    if thicken:
        a = np.asarray(img).copy()
        r = max(1, int(round(thicken * h / height)))
        y, x = np.ogrid[-r:r + 1, -r:r + 1]
        a[..., 3] = ndimage.grey_dilation(a[..., 3], footprint=x * x + y * y <= r * r)
        img = Image.fromarray(a)
    return img.resize((round(img.width * height / img.height), height), Image.LANCZOS)


def tile(size):
    """White rounded square. A black mark alone vanishes on a dark menu."""
    s = 8
    n = size * s
    img = Image.new("RGBA", (n, n))
    ImageDraw.Draw(img).rounded_rectangle((0, 0, n - 1, n - 1), n * 0.22, "white")
    return img.resize((size, size), Image.LANCZOS)


def icon(size):
    img = tile(size)
    if size <= 24:
        off = (size - len(PIXELS)) // 2
        for y, row in enumerate(PIXELS):
            for x, c in enumerate(row + row[::-1]):
                if c == "X":
                    img.putpixel((off + x, off + y), (0, 0, 0, 255))
        return img
    mark = spider(round(size * 0.84), 0.45 if size < 128 else 0.3)
    img.alpha_composite(mark, ((size - mark.width) // 2, (size - mark.height) // 2))
    return img


def shell_mark(size):
    """For the shell's launcher button: the bare mark, on glass."""
    mark = spider(size, 0.5)
    img = Image.new("RGBA", (size, size))
    img.alpha_composite(mark, ((size - mark.width) // 2, 0))
    return img


def svg():
    """Vector tile icon, traced from the master."""
    alpha = MASTER.split()[3]
    with tempfile.TemporaryDirectory() as tmp:
        # potrace traces black on white; the reflections stay as holes.
        flat = Image.new("L", MASTER.size, 255)
        flat.paste(MASTER.convert("L"), mask=alpha)
        flat.point(lambda v: 0 if v < 120 else 255).convert("1").save(f"{tmp}/s.pbm")
        subprocess.run(["potrace", "-s", "-t", "12", "-O", "0.6", "--flat",
                        f"{tmp}/s.pbm", "-o", f"{tmp}/s.svg"], check=True)
        text = Path(f"{tmp}/s.svg").read_text()
    group = text[text.index("<g "):text.index("</g>") + 4]
    w, h = MASTER.size
    k = 512 * 0.84 / h
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512">\n'
            '<rect width="512" height="512" rx="113" fill="#fff"/>\n'
            f'<g transform="translate({256 - w * k / 2:.2f} {256 - h * k / 2:.2f}) scale({k:.5f})">\n'
            f"{group}\n</g>\n</svg>\n")


def wordmark(height, colour):
    """Spider and name, transparent. `height` is the spider's."""
    font = ImageFont.truetype(str(INTER / "InterDisplay-Thin.otf"), round(height * 0.62))
    mark = spider(height, 0.4)
    if colour == "white":
        a = np.asarray(mark).copy()
        a[..., :3] = 255 - a[..., :3]
        mark = Image.fromarray(a)
    gap = round(height * 0.22)
    box = font.getbbox("symbiote os", anchor="ls")
    img = Image.new("RGBA", (mark.width + gap + box[2] + 2, height))
    img.alpha_composite(mark)
    # Centred on the x-height, so the ascenders do not push the word down.
    x = font.getbbox("x", anchor="ls")
    ImageDraw.Draw(img).text((mark.width + gap, height / 2 - x[1] / 2), "symbiote os",
                             font=font, fill=colour, anchor="ls")
    return img


def splash(width, height, mark_height, centre_y, quiet_below, vignette=False):
    """White ground with a television raster that bends around the spider.

    Nothing is drawn at full strength below `quiet_below`: that is where the
    boot menu puts its text, in black, and it has to be readable.
    """
    rng = np.random.default_rng(7)
    mark = spider(mark_height, 0.2)
    layer = Image.new("RGBA", (width, height))
    layer.alpha_composite(mark, ((width - mark.width) // 2, int(centre_y - mark.height / 2)))
    m = np.asarray(layer).astype(float) / 255
    ink = m[..., 3] * (1 - m[..., 0])

    y, x = np.mgrid[0:height, 0:width].astype(float)
    near = ndimage.gaussian_filter(m[..., 3], mark_height * 0.12)
    unit = max(1, round(height / 540))
    pitch = 5 * unit
    warped = y - near * mark_height * 0.09 * (1 + 0.6 * np.sin(x / mark_height * 6))
    d = np.abs((warped / pitch) % 1 - 0.5) * pitch
    fade = np.clip((quiet_below - y) / (height * 0.12), 0, 1)
    ground = np.clip(1 - d / unit, 0, 1) * (0.04 + 0.10 * fade + 0.45 * near)

    # One band of static through the spider, the way a badly tuned set tears.
    rows, cols = height // unit + 1, width // (6 * unit) + 1
    on = np.kron(rng.random((rows, cols)), np.ones((unit, 6 * unit)))[:height, :width]
    band = np.exp(-((y - centre_y) / (height * 0.018)) ** 2)
    ground = np.maximum(ground, (on > 1 - 0.38 * band) * 0.38 * band)

    if vignette:
        # For images placed on a white page: no visible edge.
        ground *= np.clip(np.minimum(np.minimum(x, width - 1 - x) / (width * 0.25),
                                     np.minimum(y, height - 1 - y) / (height * 0.25)), 0, 1)

    # Scan lines cut into the spider itself.
    ink = ink * np.where((y // unit) % 3 == 2, 0.72, 1.0)
    grey = (1 - ground * (1 - m[..., 3])) * (1 - ink)
    out = np.clip(grey * 255, 0, 255).astype("uint8")
    return Image.fromarray(out).convert("RGB")


def lock_screen(width, height):
    """What is behind the password field: the spider in the signal, no words.

    Drawn on the shell's own terms: scan lines three pixels apart, bending
    round the animal. The lock scales it to the monitor, so it is made at the
    size most monitors are.
    """
    dark = Image.new("L", (width, height))
    mark = spider(round(height * 0.24))
    dark.paste(mark.getchannel("A"), ((width - mark.width) // 2, round(height * 0.12)))
    ink = np.asarray(dark, float) / 255
    near = ndimage.gaussian_filter(ink, height / 22)
    near /= near.max()
    y, x = np.mgrid[0:height, 0:width].astype(float)
    bent = y - near * 30 + np.sin(x * 0.0035) * 5
    line = np.abs((bent / 5) % 1 - 0.5) * 5
    wave = 0.5 + 0.5 * np.sin(y * 0.009 + np.sin(x * 0.003))
    paper = 1 - np.clip(0.95 - line, 0, 1) * (0.05 + 0.10 * wave + near * 0.3)
    # The lines cross the spider too, as gaps: it is in the picture, not on it.
    gap = 1 - 0.55 * ((y % 3) == 2)
    out = paper * (1 - ink * gap)
    # Not fewer greys to save space: at sixteen the faint lines break into bands.
    return Image.fromarray((out * 255).round().astype("uint8"), "L")


# Show what is typed, and hide it again. GTK's own are SVG, which GTK 3 cannot
# read in the image, and it gives a picture named like these the ink of the text.
EYE = """
................
................
................
................
.....######.....
...##......##...
..#...####...#..
.#....####....#.
.#....####....#.
..#...####...#..
...##......##...
.....######.....
................
................
................
................
"""


def eye(shut):
    out = Image.new("RGBA", (16, 16))
    for y, row in enumerate(EYE.split()):
        for x, dot in enumerate(row):
            # A stroke across it, with a clear pixel on each side.
            off = abs(x + y - 15) if shut and 2 <= y <= 13 else 9
            if off == 0 or dot == "#" and off > 1:
                out.putpixel((x, y), (0, 0, 0, 255))
    return out


def save(img, *paths):
    for p in paths:
        p.parent.mkdir(parents=True, exist_ok=True)
        img.save(p, optimize=True)
        print(p.relative_to(ROOT))


def main():
    for s in SIZES:
        save(icon(s), BRANDING / f"symbiote-{s}.png",
             HICOLOR / f"{s}x{s}/apps/symbiote.png")
    vector = svg()
    for p in (BRANDING / "symbiote.svg", HICOLOR / "scalable/apps/symbiote.svg"):
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(vector)
        print(p.relative_to(ROOT))
    for s in (64, 128):
        save(shell_mark(s), ROOT / f"shell-qt/assets/symbiote-{s}.png")
    # isolinux is always 640x480 and starts its menu 12 rows of 16px down.
    save(splash(640, 480, 158, 98, 185),
         BRANDING / "splash-640.png", BINARY / "isolinux/splash.png")
    # grub crops this to the screen; its menu starts at 52% of the height.
    save(splash(1920, 1080, 400, 285, 520),
         BRANDING / "splash-1920.png", BINARY / "boot/grub/splash.png")
    save(wordmark(440, "black"), BRANDING / "wordmark.png")
    save(wordmark(440, "white"), BRANDING / "wordmark-dark.png")
    # GitHub shows the README on white or near-black, so it needs both.
    save(wordmark(180, "black"), ROOT / "docs/img/wordmark.png")
    save(wordmark(180, "white"), ROOT / "docs/img/wordmark-dark.png")
    save(icon(256), ROOT / "docs/img/logo.png", CALAMARES / "logo.png")
    save(splash(640, 300, 200, 150, 300, vignette=True), CALAMARES / "welcome.png")
    save(splash(1600, 900, 420, 330, 640, vignette=True), CALAMARES / "slide.png")
    for shut, name in ((False, "view-reveal"), (True, "view-conceal")):
        save(eye(shut), HICOLOR / f"16x16/actions/{name}-symbolic.symbolic.png")
    lock = lock_screen(1920, 1080)
    save(lock, CHROOT / "usr/share/symbiote/lock.png")
    # The same by night; #0a0a0a is the black in Theme.qml.
    save(lock.point(lambda v: 10 + (255 - v) * 245 // 255), CHROOT / "usr/share/symbiote/lock-dark.png")
    # The shell's own pictures for a dark desktop: the same shapes in white.
    for name in ("static", "symbiote-128", "spider/body", *(f"spider/leg-{i}" for i in range(3))):
        r, g, b, alpha = Image.open(ROOT / f"shell-qt/assets/{name}.png").convert("RGBA").split()
        flip = [c.point(lambda v: 255 - v) for c in (r, g, b)]
        save(Image.merge("RGBA", (*flip, alpha)), ROOT / f"shell-qt/assets/{name}-dark.png")
    # Drop-down arrow for the installer's stylesheet.
    arrow = Image.new("RGBA", (9, 5))
    for y in range(5):
        for x in range(y, 9 - y):
            arrow.putpixel((x, y), (0, 0, 0, 255))
    save(arrow, CALAMARES / "arrow.png")
    # Selection bar of the grub menu: centre, and side slices for padding.
    for part in "cwe":
        save(Image.new("RGB", (8, 8)), BINARY / f"boot/grub/symbiote/select_{part}.png")
    # The same menu for a system that is installed, all of it in one folder.
    theme = BINARY / "boot/grub/symbiote"
    menu = CHROOT / "usr/share/symbiote/boot-menu"
    menu.mkdir(exist_ok=True)
    for f in (theme.parent / "splash.png", *theme.glob("select_*.png")):
        shutil.copyfile(f, menu / f.name)
    (menu / "theme.txt").write_text(
        (theme / "theme.txt").read_text().split("\n\n", 1)[1]
        .replace("../splash.png", "splash.png"))


if __name__ == "__main__":
    main()
