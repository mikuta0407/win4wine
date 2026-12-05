#!/usr/bin/env python3
"""greeter/xp-lock.c draws the lock screen as greeter/welcome.py draws it:
the same states at several sizes and DPI settings, compared pixel for pixel.

    tests/lock_render.py ASSETS...

ASSETS are extract/extract.py's outputs (Japanese and English XP). It runs
.local/bridge/xp-lock --render (bridge-wm/build.sh), or $WIN4WINE_XP_LOCK, and
needs python3-gi with Pango and cairo. Differing images are kept in
.local/lock-render/ for a look.
"""
import os
from pathlib import Path
import pwd
import subprocess
import sys
import tempfile

import cairo

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'greeter'))
LOCK = os.environ.get('WIN4WINE_XP_LOCK', str(ROOT / '.local/bridge/xp-lock'))
STATES = ('list', 'note', 'one', 'hover', 'empty', 'password', 'caret', 'error')
SIZES = ('1024x768', '800x600', '1280x800')
DPIS = (96, 120)


def python_render(welcome, assets, config, state, size, dpi, picture=None):
    """welcome.py's image of STATE, set up as the Python lock screen did."""
    entry = pwd.getpwuid(os.getuid())
    full_name = entry.pw_gecos.split(',')[0]
    picture = picture or next((p for p in (Path('/var/lib/AccountsService/icons') / entry.pw_name, Path(entry.pw_dir) / '.face')
                    if p.is_file() and os.access(p, os.R_OK)), welcome.default_picture(config, assets))
    screen = welcome.Screen(assets, [welcome.User(entry.pw_name, full_name or None, picture)], dpi=dpi)
    screen.power = False
    screen.prompt = False
    account = screen.users[0]

    def note(count):
        account.note = assets.string('logonui', 29 if count == 1 else 30).replace('%d', str(count))
    if state == 'note':
        note(2)
    elif state == 'one':
        note(1)
    elif state == 'hover':
        note(3)
        screen.hover = 0
    elif state in ('password', 'caret', 'empty', 'error'):
        screen.selected, screen.prompt = 0, True
        if state in ('password', 'caret'):
            screen.password = 'paß wörd'
            screen.caret = state == 'caret'
        screen.error = state == 'error'
    width, height = map(int, size.split('x'))
    return screen.render(width, height)


def compare(python, path):
    """(differing pixels, largest difference) of two RGB images."""
    c = cairo.ImageSurface.create_from_png(str(path))
    if (c.get_width(), c.get_height()) != (python.get_width(), python.get_height()):
        return -1, 255
    a, b = bytes(python.get_data()), bytes(c.get_data())
    stride, width = python.get_stride(), python.get_width()
    count = largest = 0
    for y in range(python.get_height()):
        ra, rb = a[y * stride:y * stride + 4 * width], b[y * stride:y * stride + 4 * width]
        if ra == rb:
            continue
        for x in range(width):
            pa, pb = ra[4 * x:4 * x + 3], rb[4 * x:4 * x + 3]
            if pa != pb:
                count += 1
                largest = max(largest, max(abs(p - q) for p, q in zip(pa, pb)))
    return count, largest


def main(roots):
    import welcome
    failures = 0
    keep = ROOT / '.local/lock-render'
    with tempfile.TemporaryDirectory() as directory:
        # A picture of the user's own that is no BMP: scaled to 48x48, with alpha.
        own = Path(directory) / 'face.png'
        surface = cairo.ImageSurface(cairo.FORMAT_ARGB32, 96, 80)
        cr = cairo.Context(surface)
        cr.set_source_rgba(0.9, 0.3, 0.1, 0.6)
        cr.arc(40, 40, 36, 0, 6.3)
        cr.fill()
        cr.set_source_rgb(0.1, 0.4, 0.9)
        cr.rectangle(50, 10, 40, 60)
        cr.fill()
        surface.write_to_png(str(own))
        for root in roots:
            config, assets = welcome.setup(Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache')
                                           / 'win4wine/welcome', root)
            for dpi in DPIS:
                for size in SIZES:
                    for state in STATES + ('picture',):
                        out = Path(directory) / 'c.png'
                        extra = ['--picture', str(own)] if state == 'picture' else []
                        subprocess.run([LOCK, '--assets', str(root), '--dpi', str(dpi), '--render', str(out),
                                        '--size', size, '--state', state, *extra], check=True)
                        python = python_render(welcome, assets, config, state, size, dpi,
                                               own if state == 'picture' else None)
                        count, largest = compare(python, out)
                        what = f'{Path(root).name} {dpi} DPI {size} {state}'
                        if count:
                            failures += 1
                            keep.mkdir(parents=True, exist_ok=True)
                            name = what.replace(' ', '-')
                            python.write_to_png(str(keep / f'{name}-python.png'))
                            out.replace(keep / f'{name}-c.png')
                            print(f'FAILED {what}: {count} pixels differ, by {largest} at most', flush=True)
                        else:
                            print(f'ok {what}', flush=True)
    print('lock-render:', 'PASS' if not failures else f'{failures} FAILED')
    return 1 if failures else 0


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    if len(sys.argv) > 2:
        # One process for each: fontconfig reads its fonts once, at the first text.
        sys.exit(max(subprocess.run([sys.executable, __file__, root]).returncode for root in sys.argv[1:]))
    sys.exit(main(sys.argv[1:]))
