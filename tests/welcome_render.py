#!/usr/bin/env python3
"""greeter/welcome.c draws XP's Welcome screen as greeter/welcome.py does: every
state of the screen at several sizes and DPI settings, compared pixel for pixel,
and what is under the pointer.

    tests/welcome_render.py ASSETS... [--only WORD]

ASSETS are extract/extract.py's outputs (Japanese and English XP). It runs
.local/bridge/welcome-render (tests/welcome-render.c, bridge-wm/build.sh), or
$WIN4WINE_WELCOME_RENDER, and needs python3-gi with Pango and cairo. Differing
images are kept in .local/welcome-render/ for a look.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

import cairo

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'greeter'))
RENDER = os.environ.get('WIN4WINE_WELCOME_RENDER', str(ROOT / '.local/bridge/welcome-render'))
SIZES = ((1024, 768), (800, 600), (1280, 800))
DPIS = (96, 120, 144)
NAMES = (('Administrator', None, 'note one'), ('builder', 'The Builder', ''), ('taro', '山田 太郎 Taro', '2 programs'))

# name: the screen's attributes that differ from a new screen's.
STATES = {
    'list': {},
    'list-hover': {'hover': 1, 'power_hover': True},
    'list-selected': {'selected': 2, 'password': 'paß wörd', 'caret': True},
    'list-nocaret': {'selected': 0, 'password': 'abc', 'caret': False},
    'list-empty': {'selected': 1, 'hover': 0},
    'list-error': {'selected': 1, 'error': True},
    'list-noprompt': {'selected': 0, 'prompt': False},
    'list-nopower': {'power': False, 'hover': 2},
    'logon': {'mode': 'logon', 'selected': 1, 'status': 'Loading your personal settings...'},
    'logon-ja': {'mode': 'logon', 'selected': 2, 'status': '個人設定を読み込んでいます...'},
    'welcome': {'mode': 'welcome'},
    'status': {'mode': 'status', 'status': 'Logging off...'},
    'status-long': {'mode': 'status', 'status': 'Windows is saving your settings and shutting down, which takes a '
                                                'while on this computer. ログオフしています...'},
    'dialog': {'dialog': True},
    'dialog-hover': {'dialog': True, 'dialog_hover': 'restart', 'can_standby': True, 'selected': 1, 'error': True},
    'dialog-pressed': {'dialog': True, 'dialog_pressed': 'off', 'dialog_focus': 'standby', 'can_standby': True},
    'dialog-cancel': {'dialog': True, 'dialog_hover': 'cancel', 'dialog_focus': None},
    'dialog-cancel-pressed': {'dialog': True, 'dialog_pressed': 'cancel'},
    'dialog-tooltip': {'dialog': True, 'tooltip': ['off', 500, 300], 'dialog_hover': 'off'},
    'dialog-tooltip-standby': {'dialog': True, 'tooltip': ['standby', 420, 310], 'can_standby': True},
    'dialog-fade': {'dialog': True, 'fade': 0.4, 'hover': 0},
    'dialog-fade0': {'dialog': True, 'fade': 0.0},
}


def python_render(welcome, assets, users, state, width, height, dpi, points):
    """welcome.py's image of STATE, and what the pointer finds."""
    screen = welcome.Screen(assets, [welcome.User(*user[:3], note=user[3]) for user in users], dpi=dpi)
    fade = 1.0
    for name, value in state.items():
        if name == 'fade':
            fade = value
        elif name == 'tooltip':
            screen.tooltip = tuple(value)
        else:
            setattr(screen, name, value)
    surface = screen.render(width, height, fade)
    found = [screen.item_at(width, height, x, y) for x, y in points]
    rects = [list(screen.power_rect(width, height))]
    if screen.selected is not None:
        password = screen.password_rects(width, height)
        rects += [list(password['edit']), list(password['go'])]
    else:
        rects += [[0, 0, 0, 0]] * 2
    dialog = screen.dialog_rects(width, height)
    rects += [list(dialog[name]) for name in ('frame', 'standby', 'off', 'restart', 'cancel')]
    return surface, [-1 if i is None else i for i in found], rects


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


def main(arguments):
    import welcome
    only = None
    if '--only' in arguments:
        at = arguments.index('--only')
        only = arguments[at + 1]
        del arguments[at:at + 2]
    if not arguments:
        sys.exit(__doc__)
    if not os.access(RENDER, os.X_OK):
        sys.exit(f'{RENDER} is not built (bridge-wm/build.sh)')
    if len(arguments) > 1:
        # One process for each: fontconfig and FreeType are set up once, for the first fonts drawn.
        codes = [subprocess.run([sys.executable, __file__, root, *(['--only', only] if only else [])]).returncode
                 for root in arguments]
        return 1 if any(codes) else 0
    kept = ROOT / '.local/welcome-render'
    failures = checks = 0
    for root in map(Path, arguments):
        with tempfile.TemporaryDirectory() as directory:
            directory = Path(directory)
            # Each program writes its own fontconfig file; the fonts and rules are the same.
            welcome.use_fonts(root, directory / 'python-fonts')
            assets = welcome.Assets(root)
            pictures = [assets.pictures / 'beach.bmp', None, directory / 'does-not-exist.png']
            png = next((p for p in sorted(assets.pictures.glob('*.png')) + sorted(assets.pictures.glob('*.jpg'))), None)
            if png:
                pictures[1] = png
            users = [(name, display, str(picture) if picture else None, note)
                     for (name, display, note), picture in zip(NAMES, pictures)]
            for name, state in STATES.items():
                for dpi in DPIS:
                    for width, height in SIZES:
                        label = f'{root.name} {dpi} DPI {width}x{height} {name}'
                        if only and only not in label:
                            continue
                        if dpi == 144 and (width, height) != (1280, 800):
                            continue
                        points = [(x, y) for x in range(width // 2 - 40, width - 80, 37)
                                  for y in range(height // 2 - 170, height // 2 + 170, 23)]
                        python, found, rects = python_render(welcome, assets, users, state, width, height, dpi, points)
                        out = directory / 'c.png'
                        done = subprocess.run([RENDER, str(root), str(out), f'{width}x{height}', str(dpi),
                                               json.dumps(dict(state, users=users, points=points))],
                                              capture_output=True, text=True)
                        checks += 1
                        if done.returncode:
                            print(f'FAIL {label}: {done.stderr.strip()}')
                            failures += 1
                            continue
                        count, largest = compare(python, out)
                        lines = [json.loads(line) for line in done.stdout.splitlines()]
                        problems = []
                        if count:
                            problems.append(f'{count} pixels differ (by up to {largest})')
                            kept.mkdir(exist_ok=True)
                            stem = label.replace(' ', '-')
                            python.write_to_png(str(kept / f'{stem}-python.png'))
                            (kept / f'{stem}-c.png').write_bytes(out.read_bytes())
                        if lines[0] != found:
                            problems.append('the pointer finds other accounts')
                        if lines[1:] != rects:
                            problems.append(f'rectangles {lines[1:]} != {rects}')
                        if problems:
                            print(f'FAIL {label}: ' + '; '.join(problems))
                            failures += 1
    print(f'welcome-render: {arguments[0]}: {checks} states, ' + ('PASS' if not failures else f'{failures} FAILED'))
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
