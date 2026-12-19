#!/usr/bin/env python3
"""Turns the hand-made EasyJ2me icon into the Store's full-bleed 512x512 icon.

The source art (assets/icon-user.png) is a 512x512 RGBA tile with rounded
corners.  Gizlet OS and the Gizlet Store round launcher icons themselves (and
check-project.py rejects icons that already carry their own rounded corners),
so this script fills the transparent corner pixels with the orange gradient of
the nearest opaque pixel in the same row, producing an opaque square.

Usage: python scripts/normalize_icon.py [SOURCE.png] [OUTPUT.png]
"""
from __future__ import annotations

import sys

from PIL import Image


def normalize(source: Image.Image) -> Image.Image:
    src = source.convert("RGBA")
    w, h = src.size
    px = src.load()
    out = Image.new("RGB", (w, h), (240, 146, 47))
    dst = out.load()

    filled_rows: dict[int, list[tuple[int, int, int]]] = {}
    for y in range(h):
        solid = [x for x in range(w) if px[x, y][3] >= 250]
        if not solid:
            continue
        row = [None] * w
        first, last = solid[0], solid[-1]
        left = px[first, y][:3]
        right = px[last, y][:3]
        for x in range(w):
            if px[x, y][3] >= 250:
                row[x] = px[x, y][:3]
            elif x < first:
                row[x] = left
            elif x > last:
                row[x] = right
            else:
                # partially transparent edge inside the opaque span: use the
                # nearest solid pixel's colour so the edge stays orange.
                row[x] = px[max(first, min(last, x - 1 if x - 1 >= first else first)), y][:3]
        filled_rows[y] = row
        for x in range(w):
            dst[x, y] = row[x]

    # Rows with no solid pixels (extreme corners) copy the nearest filled row.
    rows = sorted(filled_rows)
    for y in range(h):
        if y in filled_rows:
            continue
        nearest = min(rows, key=lambda r: abs(r - y))
        for x in range(w):
            dst[x, y] = filled_rows[nearest][x]
    return out


def main() -> int:
    src = sys.argv[1] if len(sys.argv) > 1 else "assets/icon-user.png"
    dst = sys.argv[2] if len(sys.argv) > 2 else "store/icon.png"
    image = normalize(Image.open(src))
    image.save(dst)
    print(f"{dst}: {image.size[0]}x{image.size[1]} opaque square icon ({image.mode})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
