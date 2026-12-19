#!/usr/bin/env python3
"""Convert an EasyJ2me frame.raw (240x320 RGB565 LE) capture to PNG."""
from __future__ import annotations

import sys
from pathlib import Path

from PIL import Image

WIDTH = 240
HEIGHT = 320


def convert(raw_path: Path, png_path: Path) -> None:
    data = raw_path.read_bytes()
    if len(data) < WIDTH * HEIGHT * 2:
        raise SystemExit(f"{raw_path} is shorter than one {WIDTH}x{HEIGHT} frame")
    image = Image.new("RGB", (WIDTH, HEIGHT))
    pixels = image.load()
    for y in range(HEIGHT):
        row = y * WIDTH * 2
        for x in range(WIDTH):
            lo = data[row + x * 2]
            hi = data[row + x * 2 + 1]
            value = lo | (hi << 8)
            r = (value >> 11) & 0x1F
            g = (value >> 5) & 0x3F
            b = value & 0x1F
            pixels[x, y] = (r * 255 // 31, g * 255 // 63, b * 255 // 31)
    image.save(png_path)


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: frame_to_png.py FRAME.RAW OUT.PNG", file=sys.stderr)
        return 2
    convert(Path(sys.argv[1]), Path(sys.argv[2]))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
