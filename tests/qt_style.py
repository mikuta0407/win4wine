#!/usr/bin/env python3
"""Compare the Qt style with the real controls, control by control.

  tests/qt_style.py REFERENCE.png GALLERY.png [--diff OUT.png] [--limit PERCENT]

REFERENCE.png is a screenshot of tests/qt-style-reference.c, GALLERY.png is
qt-style-gallery's output. Prints how many pixels differ in each control of
tests/qt-style-items.h; fails when a control differs in more than --limit.
"""
import argparse
import pathlib
import re
import sys

from PIL import Image, ImageChops

parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument('reference')
parser.add_argument('gallery')
parser.add_argument('--diff')
parser.add_argument('--limit', type=float, default=100)
args = parser.parse_args()
reference = Image.open(args.reference).convert('RGB')
gallery = Image.open(args.gallery).convert('RGB').crop((0, 0) + reference.size)
items = (pathlib.Path(__file__).parent / 'qt-style-items.h').read_text()
failed = False
for kind, x, y, w, h, text in re.findall(r'ITEM\((\w+), (\d+), (\d+), (\d+), (\d+), "([^"]*)"', items):
    x, y, w, h = int(x), int(y), int(w), int(h)
    box = (x, y, x + w, y + h)
    pixels = ImageChops.difference(reference.crop(box), gallery.crop(box)).convert('L').tobytes()
    wrong = sum(p != 0 for p in pixels)
    percent = 100 * wrong / len(pixels)
    failed |= percent > args.limit
    print(f'{kind:10} {text[:18]!r:22} {wrong:6} px {percent:6.2f}%')
if args.diff:
    both = Image.new('RGB', (reference.width * 2, reference.height))
    both.paste(reference, (0, 0))
    both.paste(gallery, (reference.width, 0))
    both.save(args.diff)
sys.exit(failed)
