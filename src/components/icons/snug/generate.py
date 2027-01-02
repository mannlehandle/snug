#!/usr/bin/env python3
"""Draw Snug's own icons over the stock ones.

The SVGs beside this script are Snug's artwork. Run from the repository root, after any
regeneration of listIcons.h / listIcons2x.h, then run ./bin/clang-format-fix -g:

    python3 src/components/icons/snug/generate.py

Requires: Node with Playwright (for Chromium) and Pillow.
"""

import json
import re
import subprocess
import tempfile
from pathlib import Path

from PIL import Image

HERE = Path(__file__).resolve().parent
ICONS = HERE.parent
THRESHOLD = 125

# SVG name -> (menu header base name, array prefix); these bitmaps are stored rotated.
MENU = {
    "folder": ("folder", "Folder"),
    "library": ("library", "Library"),
    "transfer": ("transfer", "Transfer"),
    "settings": ("settings2", "Settings2"),
    "recent": ("recent", "Recent"),
    "bookmark": ("bookmark", "Bookmark"),
    "wifi": ("wifi", "Wifi"),
    "book": ("book", "Book"),
    "blocks": ("blocks", "Blocks"),
    "radio-tower": ("hotspot", "Hotspot"),
}
LIST = ["folder", "file-text", "image", "book", "file", "wifi", "library", "blocks", "radio-tower", "bookmark", "usb",
        "settings", "book-open"]
SIZES = (24, 32, 72, 96)


def render(names):
    """Every SVG at every size, as 1-bit images."""
    row = max(SIZES) + 4
    html = '<body style="margin:0;background:#fff">'
    for i, name in enumerate(names):
        svg = (HERE / f"{name}.svg").read_text()
        for j, size in enumerate(SIZES):
            html += (f'<div style="position:absolute;left:{j * row}px;top:{i * row}px;'
                     f'width:{size}px;height:{size}px">{svg}</div>')
    with tempfile.TemporaryDirectory() as tmp:
        page, shot = Path(tmp, "page.html"), Path(tmp, "shot.png")
        page.write_text(html)
        subprocess.run(["node", "-e", f"""
const {{chromium}} = require('playwright');
(async () => {{
  const browser = await chromium.launch();
  const page = await browser.newPage({{viewport: {{width: {row * len(SIZES)}, height: {row * len(names)}}}}});
  await page.goto({json.dumps(page.as_uri())});
  await page.screenshot({{path: {json.dumps(str(shot))}}});
  await browser.close();
}})();"""], check=True)
        sheet = Image.open(shot).convert("L").point(lambda v: 0 if v < THRESHOLD else 255)
    return {(name, size): sheet.crop((j * row, i * row, j * row + size, i * row + size))
            for i, name in enumerate(names) for j, size in enumerate(SIZES)}


def pack(image):
    width, height = image.size
    pixels = image.load()
    data = []
    for y in range(height):
        for x in range(0, width, 8):
            data.append(sum((pixels[x + bit, y] != 0) << (7 - bit) for bit in range(8)))
    return ", ".join(f"0x{byte:02X}" for byte in data)


def centre(image):
    """The ink's mean row, as gen_icons.py computes it."""
    width, height = image.size
    pixels = image.load()
    rows = [y for y in range(height) for x in range(width) if pixels[x, y] == 0]
    return round(sum(rows) / len(rows))


def replace(text, pattern, value):
    text, count = re.subn(pattern, lambda m: m.group(1) + value + m.group(2), text, flags=re.S)
    assert count == 1, pattern
    return text


def main():
    art = render(sorted(set(MENU) | set(LIST)))
    for name, (header, prefix) in MENU.items():
        for size, suffix in ((32, ""), (96, "_96")):
            path = ICONS / f"{header}{suffix}.h"
            bits = pack(art[name, size].rotate(90))
            path.write_text(replace(path.read_text(), rf"({prefix}{suffix}Icon\[\] = \{{)[^}}]*(\}};)", bits))
    for path, sizes in ((ICONS / "listIcons.h", (24, 32)), (ICONS / "listIcons2x.h", (72, 96))):
        text = path.read_text()
        for name in LIST:
            for size in sizes:
                symbol = f"icon_{name.replace('-', '_')}_{size}"
                text = replace(text, rf"({symbol}_bits\[\] = \{{)[^}}]*(\}};)", pack(art[name, size]))
                text = replace(text, rf"(\b{symbol} = \{{{size}, {size}, )\d+(,)", str(centre(art[name, size])))
            text = re.sub(rf"// {name}  \((?:lucide: [^)]*|snug)\)", f"// {name}  (snug)", text)
        path.write_text(text)


main()
