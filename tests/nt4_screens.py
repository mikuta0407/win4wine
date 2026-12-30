#!/usr/bin/env python3
"""Windows NT 4.0's and 3.51's dialogs without X: Windows NT Security, Logoff, Shutdown,
the locked workstation (greeter/w2kdialog.c) and the permission prompt
(greeter/permission-w2k.c), drawn from the CD's msgina.dll.

    tests/nt4_screens.py ASSETS [OUTDIR]   (`w4w extract-nt4`'s or `w4w extract-nt351`'s output)

It runs .local/bridge/{win2k-security,shell-lock,xp-permission}
(bridge-wm/build.sh) and needs the Python module PIL.
"""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from PIL import Image

BRIDGE = Path(__file__).resolve().parents[1] / '.local/bridge'
ASSETS = OUT = None
NT351 = False
TEAL, NAVY, FACE, WHITE = (0, 128, 128), (0, 0, 128), (192, 192, 192), (255, 255, 255)


class Screens(unittest.TestCase):
    def draw(self, name, program, *arguments, request=None, output='--render'):
        path = Path(OUT) / f'{name}.png'
        with tempfile.TemporaryDirectory() as home:
            done = subprocess.run([str(BRIDGE / program), *arguments, '--assets', str(ASSETS), output, str(path)],
                                  input=request, capture_output=True, text=True, timeout=60,
                                  env=dict(os.environ, HOME=home, XDG_CACHE_HOME=home + '/cache'))
        self.assertEqual(done.returncode, 0, f'{name}: {done.stderr}')
        return Image.open(path).convert('RGB')

    def check(self, name, picture):
        """The desktop's teal, a grey dialog (NT 3.51: white) with a caption of one navy, and no gradient."""
        self.assertEqual(picture.getpixel((0, 0)), TEAL, name)
        width, height = picture.size
        column = [picture.getpixel((width // 2, y)) for y in range(height)]
        top = next(y for y, pixel in enumerate(column) if pixel != TEAL)
        # (the caption's text is at its left)
        row = [picture.getpixel((x, top + 6)) for x in range(width)]
        caption = [x for x, pixel in enumerate(row) if pixel == NAVY]
        self.assertGreater(len(caption), 200, name)
        colors = dict((color, count) for count, color in picture.getcolors(1 << 24))
        self.assertGreater(colors.get(WHITE if NT351 else FACE, 0), 10000, name)
        self.assertGreater(colors.get((0, 0, 0), 0), 100, name)

    def test_security(self):
        pictures = {}
        for page in ('security', 'logoff', 'shutdown'):
            pictures[page] = self.draw(page, 'win2k-security', '--lang', 'en', '--size', '1024x768', '--page', page,
                                       '--logon-time', '1797000000')
            self.check(page, pictures[page])
        self.assertEqual(len({p.tobytes() for p in pictures.values()}), 3)

    def test_lock(self):
        pictures = {}
        for state in ('locked', 'unlock', 'wrong'):
            pictures[state] = self.draw(state, 'shell-lock', '--shell', 'win2k', '--lang', 'en', '--size', '1024x768',
                                        '--state', state)
            self.check(state, pictures[state])
        self.assertEqual(len({p.tobytes() for p in pictures.values()}), 3)

    def test_permission(self):
        request = {'cookie': 'c', 'message': 'Authentication is required', 'action': 'org.example',
                   'program': '/usr/bin/example', 'users': [{'uid': 1000, 'name': 'anna', 'fullname': ''}]}
        self.check('permission', self.draw('permission', 'xp-permission', request=json.dumps(request) + '\n',
                                           output='--preview'))


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    ASSETS = Path(sys.argv[1]).resolve()
    NT351 = (ASSETS / 'resources/winsrv.dll').is_file()
    with tempfile.TemporaryDirectory() as directory:
        OUT = sys.argv[2] if len(sys.argv) == 3 else directory
        Path(OUT).mkdir(parents=True, exist_ok=True)
        unittest.main(argv=sys.argv[:1])
