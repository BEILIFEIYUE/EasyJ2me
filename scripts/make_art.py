#!/usr/bin/env python3
"""Turn EasyJ2me capture BMPs into Store screenshots and listing art.

Inputs are the 1024x768 captures produced by the desktop preview, e.g.
    scripts/dev.sh run -- --size 1024x768 --lang zh --root <jars> --capture-dir build/captures --scenario <name>
(use build/preview/easy-j2me on Linux; set EASYJ2ME_JAVA to a JDK 21 java).
Outputs:
    store/screenshot-N-<name>.png   1024x768 PNG screenshots
    store/icon.png                  512x512 Store icon
    store/cover.jpg                 1920x1080 Store cover (16:9)
    store/icon-64.png, store/icon-128.png, store/cover-640x360.png previews

Requires Pillow (python -m pip install pillow).
"""
from __future__ import annotations

import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
STORE = ROOT / "store"
CAPTURES = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build" / "captures"
CAPTURES = CAPTURES.resolve()

SHOTS = [
    ("library", "screenshot-1-library.png"),
    ("menu", "screenshot-2-menu.png"),
    ("display_adv", "screenshot-3-display.png"),
    ("mapping", "screenshot-4-mapping.png"),
    ("game", "screenshot-5-game.png"),
    ("phone", "screenshot-6-phone.png"),
    ("about", "screenshot-7-about.png"),
]

AMBER = (255, 184, 77)
NAVY = (10, 19, 33)
NAVY2 = (26, 44, 70)
CREAM = (243, 240, 231)
MINT = (83, 216, 179)


def font(size: int, bold: bool = False):
    candidates = [
        ROOT / "assets" / "fonts" / "GizletSans-Regular.ttf",
        Path(r"D:\R36S\EasyMrp\.tools\runtime1\share\fonts") / ("GizletSans-Bold.ttf" if bold else "GizletSans-Regular.ttf"),
        Path("/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf"),
        Path(r"C:\Windows\Fonts\msyhbd.ttc" if bold else r"C:\Windows\Fonts\msyh.ttc"),
        Path(r"C:\Windows\Fonts\arialbd.ttf" if bold else r"C:\Windows\Fonts\arial.ttf"),
        Path("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf" if bold else "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"),
    ]
    for path in candidates:
        if path.is_file():
            try:
                return ImageFont.truetype(str(path), size)
            except OSError:
                continue
    return ImageFont.load_default()


def load_capture(name: str) -> Image.Image:
    bmp = CAPTURES / f"{name}.bmp"
    if not bmp.is_file():
        raise SystemExit(f"missing capture {bmp}; run the preview with --scenario {name}")
    return Image.open(bmp).convert("RGB")


def round_rect(draw: ImageDraw.ImageDraw, box, radius, fill=None, outline=None, width=1):
    draw.rounded_rectangle(box, radius=radius, fill=fill, outline=outline, width=width)


def make_icon() -> Image.Image:
    """The EasyJ2me icon.

    The hand-made `store/icon.png` (the user's orange coffee-cup icon, flattened
    to a full-bleed square by scripts/normalize_icon.py) is the single source of
    truth.  Earlier artwork from scripts/icon_design.py is only a fallback when
    no icon.png exists yet.
    """
    icon_path = STORE / "icon.png"
    if icon_path.is_file():
        return Image.open(icon_path).convert("RGB")
    import icon_design

    return icon_design.build()


def make_cover() -> Image.Image:
    """1920x1080 key art: copy column on the left, the running demo on the right."""
    w, h = 1920, 1080
    cover = Image.new("RGB", (w, h), NAVY)
    d = ImageDraw.Draw(cover)
    for y in range(h):
        t = y / h
        d.line([(0, y), (w, y)], fill=(int(8 + 22 * t), int(17 + 30 * t), int(31 + 44 * t)))
    for gy in range(0, h, 52):
        for gx in range(0, w, 52):
            d.point((gx, gy), fill=(60, 86, 120))
    glow = Image.new("RGB", (w, h), NAVY)
    gd = ImageDraw.Draw(glow)
    gd.ellipse((w - 760, -420, w + 220, 420), fill=(74, 82, 148))
    gd.ellipse((-300, h - 500, 420, h + 300), fill=(18, 60, 52))
    cover = Image.blend(cover, glow, 0.35)
    d = ImageDraw.Draw(cover)

    # Right: gameplay capture framed with an amber border.
    game = load_capture("game")
    gh = 900
    gw = int(game.width * gh / game.height)
    game = game.resize((gw, gh), Image.LANCZOS)
    # Fill the side letterbox of the capture with the cover's own navy so the
    # framed panel reads as a screen rather than a desktop window.
    panel = Image.new("RGB", game.size, (13, 26, 44))
    panel.paste(game.crop((int(game.width * 0.22), 0, int(game.width * 0.78), game.height)), (int(game.width * 0.22), 0))
    game = panel
    gx = w - gw - 56
    gy = (h - gh) // 2
    round_rect(d, (gx - 18, gy - 18, gx + gw + 18, gy + gh + 18), 38, fill=(26, 44, 70), outline=(0x52, 0x5A, 0xA0), width=6)
    cover.paste(game, (gx, gy))

    # Left copy column.
    margin = 100
    col_w = gx - margin - 70
    logo = make_icon().resize((96, 96), Image.LANCZOS)
    cover.paste(logo, (margin, 128))
    d.text((margin + 112, 140), "EasyJ2me", font=font(74, bold=True), fill=CREAM)
    d.text((margin + 120, 236), "掌机 J2ME 游戏库", font=font(40), fill=AMBER)
    d.text((margin, 340), "Your own J2ME games,", font=font(60, bold=True), fill=CREAM)
    d.text((margin, 412), "on the R36S handheld.", font=font(60, bold=True), fill=CREAM)
    d.text((margin, 512), "FreeJ2ME core  ·  shared OpenJDK 21", font=font(31), fill=(196, 212, 232))
    d.text((margin, 552), "Speed 1x-4x  ·  HD render", font=font(31), fill=(196, 212, 232))
    d.text((margin, 592), "Smooth filter  ·  key mapping", font=font(31), fill=(196, 212, 232))

    # Feature chips.
    chips = ["1x-4x speed", "HD render", "Smooth filter"]
    cx = margin
    cy = 756
    for label in chips:
        f = font(26, bold=True)
        tb = d.textbbox((0, 0), label, font=f)
        cw = tb[2] - tb[0] + 36
        round_rect(d, (cx, cy, cx + cw, cy + 48), 24, fill=(26, 44, 70), outline=(73, 100, 137), width=2)
        d.text((cx + 18 - tb[0], cy + 10 - tb[1]), label, font=f, fill=AMBER)
        cx += cw + 14

    # A strip of library thumbnails to echo the EasyMrp layout language.
    lib = load_capture("library")
    lh = 236
    lw = int(lib.width * lh / lib.height)
    lib = lib.resize((lw, lh), Image.LANCZOS)
    lx, ly = margin, 828
    round_rect(d, (lx - 10, ly - 10, lx + lw + 10, ly + lh + 10), 22, fill=(17, 31, 50), outline=(73, 100, 137), width=4)
    cover.paste(lib, (lx, ly))
    d.text((margin + 24, 300), "", font=font(16), fill=CREAM)
    return cover


def main() -> int:
    STORE.mkdir(parents=True, exist_ok=True)
    for name, out in SHOTS:
        img = load_capture(name)
        if img.size != (1024, 768):
            img = img.resize((1024, 768), Image.LANCZOS)
        img.save(STORE / out)
        print(f"{out}: {img.size}")
    if not (STORE / "icon.png").is_file():
        make_icon().resize((512, 512), Image.LANCZOS).save(STORE / "icon.png")
    icon = make_icon()
    icon.resize((64, 64), Image.LANCZOS).save(STORE / "icon-64.png")
    icon.resize((128, 128), Image.LANCZOS).save(STORE / "icon-128.png")
    cover = make_cover()
    cover.save(STORE / "cover.jpg", quality=92)
    cover.resize((640, 360), Image.LANCZOS).save(STORE / "cover-640x360.png")
    print("icon.png, cover.jpg written")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
