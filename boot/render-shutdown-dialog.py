#!/usr/bin/env python3
"""Render the shutdown dialog from the installed Windows 2000 resources."""

import argparse
from pathlib import Path
import sys

import cairo

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'greeter'))
import w2kdialog


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('image', type=Path)
    parser.add_argument('font_cache', type=Path)
    parser.add_argument('--config', type=Path, default=w2kdialog.CONFIG)
    args = parser.parse_args()
    _, assets = w2kdialog.setup(args.font_cache, args.config)
    if assets.winlogon is None:
        parser.error('the Windows 2000 winlogon resource file is missing')
    screen = w2kdialog.Screen(assets)
    dialog = w2kdialog.status_surface(screen, w2kdialog.shutdown_text(assets))
    strip, top = w2kdialog.status_strip(screen, dialog)
    width, height = strip.get_width(), strip.get_height()
    # Two copies let Plymouth crop a continuous loop. Transparent rows preserve
    # the strip's measured offset from the top of the dialog.
    wave = cairo.ImageSurface(cairo.FORMAT_ARGB32, 2 * width, top + height)
    cr = cairo.Context(wave)
    cr.set_source_surface(strip, 0, top)
    cr.get_source().set_extend(cairo.EXTEND_REPEAT)
    cr.rectangle(0, top, 2 * width, height)
    cr.fill()
    wave.write_to_png(str(args.image.with_name('shutdown-wave.png')))
    dialog.write_to_png(str(args.image))


if __name__ == '__main__':
    main()
