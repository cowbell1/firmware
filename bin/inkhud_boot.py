#!/usr/bin/env python3
"""Put an InkHUD boot image into userPrefs.jsonc.

Usage: bin/inkhud_boot.py NAME   (uses bin/inkhud_boot/NAME.png: black pixels are drawn)
"""
import pathlib
import re
import sys

from PIL import Image

root = pathlib.Path(__file__).resolve().parent.parent
name = sys.argv[1]
if not re.fullmatch(r"[a-z0-9_-]+", name):
    sys.exit(f"bad boot image name: {name}")
img = Image.open(root / "bin" / "inkhud_boot" / f"{name}.png").convert("L")
w, h = img.size
px = img.load()
row_bytes = (w + 7) // 8
data = []
for y in range(h):
    for bx in range(row_bytes):
        byte = 0
        for bit in range(8):  # XBM: least significant bit is the leftmost pixel
            x = bx * 8 + bit
            if x < w and px[x, y] < 128:
                byte |= 1 << bit
        data.append(byte)
prefs = root / "userPrefs.jsonc"
text = prefs.read_text()
array = "{ " + ", ".join(f"0x{b:02X}" for b in data) + " }"
for key, value in (("USERPREFS_OEM_IMAGE_WIDTH", str(w)), ("USERPREFS_OEM_IMAGE_HEIGHT", str(h)), ("USERPREFS_OEM_IMAGE_DATA", array)):
    text, n = re.subn(rf'"{key}":\s*"[^"]*"', f'"{key}": "{value}"', text)
    if n != 1:
        sys.exit(f"{key} not found once in userPrefs.jsonc")
prefs.write_text(text)
print(f"boot image {name}: {w}x{h}")
