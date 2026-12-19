#!/usr/bin/env python3
"""EasyJ2me Store/launcher icon: Java coffee-cup mark + orange wordmark.

Layout follows EasyMrp's icon (one full-bleed rounded tile, glyph above, app
name underneath).  The glyph is the Java coffee cup (from the Java logo, minus
the "Java" word): orange steam above a light-blue cup and saucer.  The tile
keeps the J2ME Loader launcher colour (#525AA0, from
nikita36078/J2ME-Loader app/src/main/res/values/colors.xml
`ic_launcher_background`).

The icon is drawn full-bleed square: the Gizlet Store applies its own corner
rounding (check-project.py rejects pre-rounded icons).
"""
from __future__ import annotations

import sys

from PIL import Image, ImageDraw, ImageFont

SIZE = 512
SS = 3                          # supersampling factor
FRAME = (0x52, 0x5A, 0xA0)      # J2ME Loader ic_launcher_background
FRAME_TOP = (0x60, 0x69, 0xB6)
CUP = (0xE9, 0xEF, 0xFA)        # light blue-white cup on the purple tile
STEAM = (0xF3, 0x92, 0x1E)      # Java orange
WORD = (0xFF, 0x9A, 0x2B)       # orange "EasyJ2me" wordmark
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


def _bezier(p0, p1, p2, p3, steps: int = 48):
    pts = []
    for i in range(steps + 1):
        t = i / steps
        u = 1 - t
        x = u * u * u * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t * t * t * p3[0]
        y = u * u * u * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t * t * t * p3[1]
        pts.append((x, y))
    return pts


def _stroke(draw: ImageDraw.ImageDraw, pts, width: int, color) -> None:
    """Round-capped, round-jointed polyline stroke."""
    draw.line(pts, fill=color, width=width, joint="curve")
    r = width / 2
    for p in (pts[0], pts[-1]):
        draw.ellipse((p[0] - r, p[1] - r, p[0] + r, p[1] + r), fill=color)


def _draw_glyph(draw: ImageDraw.ImageDraw, k: float) -> None:
    """Java coffee-cup glyph, coordinates in 512-space multiplied by k."""
    def S(*vals):
        return tuple(v * k for v in vals)

    lw = max(2, int(round(13 * k)))          # base stroke width in 512-space
    steam_w = max(2, int(round(14 * k)))

    # --- steam: two wavy orange wisps above the cup -----------------------
    wisp1 = _bezier(S(253, 196), S(213, 166), S(253, 146), S(249, 118))
    wisp1 += _bezier(S(249, 118), S(247, 92), S(232, 74), S(240, 40))[1:]
    _stroke(draw, wisp1, steam_w, STEAM)
    wisp2 = _bezier(S(297, 186), S(281, 170), S(308, 150), S(300, 126))
    wisp2 += _bezier(S(300, 126), S(296, 107), S(287, 94), S(292, 76))[1:]
    _stroke(draw, wisp2, int(steam_w * 0.78), STEAM)

    # --- cup rim (upper ellipse, open at the bottom) ----------------------
    rx, ry = 110 * k, 25 * k
    cx, cy = 256 * k, 232 * k
    draw.arc((cx - rx, cy - ry, cx + rx, cy + ry), start=0, end=360, fill=CUP, width=lw)

    # --- cup body: U shape -------------------------------------------------
    body = _bezier(S(162, 240), S(170, 320), S(206, 330), S(256, 330))
    body += _bezier(S(256, 330), S(306, 330), S(342, 320), S(350, 240))[1:]
    _stroke(draw, body, lw, CUP)

    # inner shading line (gives the Java mark its layered look)
    inner = _bezier(S(196, 274), S(214, 296), S(240, 302), S(256, 302))
    inner += _bezier(S(256, 302), S(272, 302), S(298, 296), S(316, 274))[1:]
    _stroke(draw, inner, max(2, int(round(9 * k))), CUP)

    # --- handle: ear on the right -----------------------------------------
    handle = _bezier(S(350, 248), S(394, 244), S(402, 300), S(338, 300))
    _stroke(draw, handle, lw, CUP)

    # --- saucer: two wide flat arcs ---------------------------------------
    saucer = _bezier(S(120, 350), S(170, 378), S(342, 378), S(392, 350))
    _stroke(draw, saucer, lw, CUP)
    saucer2 = _bezier(S(154, 372), S(200, 390), S(312, 390), S(358, 372))
    _stroke(draw, saucer2, max(2, int(round(9 * k))), CUP)


def build() -> Image.Image:
    big = SIZE * SS
    icon = _gradient(big, FRAME_TOP, FRAME)
    draw = ImageDraw.Draw(icon)
    k = big / 512.0
    _draw_glyph(draw, k)
    label = font(int(78 * k), bold=True)
    text = "EasyJ2me"
    tb = draw.textbbox((0, 0), text, font=label)
    draw.text(((big - (tb[2] - tb[0])) / 2 - tb[0], 414 * k - tb[1]), text, font=label, fill=WORD)
    return icon.resize((SIZE, SIZE), Image.LANCZOS)


if __name__ == "__main__":
    target = sys.argv[1] if len(sys.argv) > 1 else "store/icon.png"
    build().save(target)
    print(target)
