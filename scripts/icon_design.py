#!/usr/bin/env python3
"""Designs of the EasyJ2me Store icon and cover.

The icon follows EasyMrp's layout (store/icon.png there): one rounded tile, a
dark glyph block centred above, the app name under it in the dark ink colour.
Here the glyph is the J2ME phone mark and the name is "EasyJ2me"; the tile uses
the J2ME Loader launcher colour (#525AA0, from
nikita36078/J2ME-Loader app/src/main/res/values/colors.xml
`ic_launcher_background`) as the outer frame.

Usage: python scripts/icon_design.py [OUTPUT.png]
Then: scripts/make_art.py picks up the icon for cover/icon variants.
"""
from __future__ import annotations

import sys

from PIL import Image, ImageDraw, ImageFont

SIZE = 512
RADIUS = 112                      # matches EasyMrp's tile corner
FRAME = (0x52, 0x5A, 0xA0)        # J2ME Loader ic_launcher_background
FRAME_TOP = (0x63, 0x6C, 0xB8)    # gentle gradient toward the tile top
INK = (0x0D, 0x1A, 0x2C)          # dark navy, like the EasyMrp glyph block
CREAM = (0xFF, 0xEF, 0xC8)
MINT = (0x53, 0xD8, 0xB3)         # compatibility with the old corner badge
FONT_CANDIDATES = (
    r"D:\R36S\EasyMrp\.tools\runtime1\share\fonts\GizletSans-Bold.ttf",
    r"D:\R36S\EasyMrp\.tools\runtime1\share\fonts\GizletSans-Regular.ttf",
    r"C:\Windows\Fonts\msyhbd.ttc",
    r"C:\Windows\Fonts\arialbd.ttf",
)


def font(size: int, bold: bool = True):
    for path in FONT_CANDIDATES:
        try:
            return ImageFont.truetype(path, size)
        except OSError:
            continue
    return ImageFont.load_default()


def _gradient(size: int, top, bottom) -> Image.Image:
    column = Image.new("RGB", (1, size))
    for y in range(size):
        t = y / (size - 1)
        column.putpixel((0, y), tuple(int(top[i] + (bottom[i] - top[i]) * t) for i in range(3)))
    return column.resize((size, size), Image.BILINEAR)


def _phone(draw: ImageDraw.ImageDraw, cx: float, top: float, width: float, height: float) -> None:
    left, right, bottom = cx - width / 2, cx + width / 2, top + height
    draw.rounded_rectangle((left, top, right, bottom), radius=width * 0.22, fill=INK)
    screen = (left + width * 0.13, top + height * 0.11, right - width * 0.13, top + height * 0.44)
    draw.rounded_rectangle(screen, radius=width * 0.08, fill=CREAM)
    label = font(int(width * 0.27), bold=True)
    tb = draw.textbbox((0, 0), "J2ME", font=label)
    draw.text((cx - (tb[2] - tb[0]) / 2 - tb[0],
               screen[1] + ((screen[3] - screen[1]) - (tb[3] - tb[1])) / 2 - tb[1]),
              "J2ME", font=label, fill=INK)
    dot = width * 0.062
    for row in range(3):
        for col in range(4):
            dx = cx + (col - 1.5) * width * 0.205
            dy = top + height * (0.60 + row * 0.125)
            draw.ellipse((dx - dot, dy - dot, dx + dot, dy + dot), fill=CREAM)
    bx = right - width * 0.16
    by = bottom - height * 0.10
    br = width * 0.235
    draw.ellipse((bx - br, by - br, bx + br, by + br), fill=CREAM, outline=FRAME, width=int(width * 0.035))
    draw.ellipse((bx - br * 0.82, by - br * 0.82, bx + br * 0.82, by + br * 0.82), fill=MINT)
    tri = br * 0.38
    draw.polygon([(bx - tri * 0.55, by - tri), (bx - tri * 0.55, by + tri), (bx + tri, by)], fill=INK)


def build() -> Image.Image:
    icon = _gradient(SIZE, FRAME_TOP, FRAME)
    draw = ImageDraw.Draw(icon)
    _phone(draw, SIZE * 0.5, SIZE * 0.075, SIZE * 0.365, SIZE * 0.50)
    label = font(int(SIZE * 0.150), bold=True)
    text = "EasyJ2me"
    tb = draw.textbbox((0, 0), text, font=label)
    draw.text(((SIZE - (tb[2] - tb[0])) / 2 - tb[0], SIZE * 0.755 - tb[1]), text, font=label, fill=INK)
    # Full-bleed square: the Store and the launcher apply their own corner
    # rounding (check-project.py rejects icons that pre-round themselves), so
    # the tile fills the canvas edge to edge like EasyMrp's does.
    return icon


if __name__ == "__main__":
    target = sys.argv[1] if len(sys.argv) > 1 else "store/icon.png"
    build().save(target)
    print(target)
