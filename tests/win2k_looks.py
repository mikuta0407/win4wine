#!/usr/bin/env python3
"""win2k_looks.py WINDOWS_DIR WINE_DIR: the pictures of win2k-looks.c that differ,
with the number of pixels and their extent. Colours may differ by 9 of 255 (a
16-bit screen). Needs Pillow."""
import sys
from pathlib import Path

from PIL import Image

windows, wine = map(Path, sys.argv[1:3])
bad = 0
for path in sorted(windows.glob('*.bmp')):
    if not (wine / path.name).exists():
        print(f'{path.stem}: missing')
        bad += 1
        continue
    a, b = (Image.open(directory / path.name).convert('RGB') for directory in (windows, wine))
    if a.size != b.size:
        print(f'{path.stem}: size {a.size} {b.size}')
        bad += 1
        continue
    pixels = [(i % a.width, i // a.width)
              for i, (p, q) in enumerate(zip(a.getdata(), b.getdata()))
              if max(abs(s - t) for s, t in zip(p, q)) > 9]
    if pixels:
        xs, ys = zip(*pixels)
        print(f'{path.stem}: {len(pixels)} pixels, x {min(xs)}-{max(xs)}, y {min(ys)}-{max(ys)}')
        bad += 1
sys.exit(bool(bad))
