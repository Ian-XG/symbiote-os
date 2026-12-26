#!/usr/bin/python3 -I
"""Adwaita's folders and documents without their colour, as the icon theme
"Symbiote". Run while the image is built; anything not here comes from Adwaita."""
import re
from pathlib import Path

FROM = Path("/usr/share/icons/Adwaita/scalable")
TO = Path("/usr/share/icons/Symbiote")
FOLDERS = ("places", "mimetypes", "devices")


def gray(m):
    text = m.group(1)
    if len(text) == 3:
        text = "".join(c * 2 for c in text)
    r, g, b = (int(text[i:i + 2], 16) for i in (0, 2, 4))
    level = 0.2126 * r + 0.7152 * g + 0.0722 * b
    if max(r, g, b) - min(r, g, b) > 30:
        level *= 0.72       # what had a colour stays apart from the paper
    return "#" + "%02x" % round(level) * 3


for folder in FOLDERS:
    (TO / "scalable" / folder).mkdir(parents=True, exist_ok=True)
    for icon in (FROM / folder).glob("*.svg"):
        text = re.sub(r"#([0-9a-fA-F]{6}|[0-9a-fA-F]{3})\b(?=[\s\"';])", gray, icon.read_text())
        (TO / "scalable" / folder / icon.name).write_text(text)

lines = ["[Icon Theme]", "Name=Symbiote", "Comment=Adwaita in black and white",
         "Inherits=Adwaita,hicolor", "Directories=" + ",".join("scalable/" + f for f in FOLDERS)]
for folder in FOLDERS:
    lines += ["", f"[scalable/{folder}]", "Context=" + {"places": "Places", "mimetypes": "MimeTypes",
              "devices": "Devices"}[folder], "Size=128", "MinSize=8", "MaxSize=512", "Type=Scalable"]
(TO / "index.theme").write_text("\n".join(lines) + "\n")
