#!/usr/bin/env python3
"""Check XKB detection with and without access to systemd-localed (session/keyboard.c).

    tests/keyboard.py [.local/bridge/keyboard]

A stand-in localectl in PATH reports a layout, or fails as without localed;
then /etc/default/keyboard's values count (--keyboard-file gives another)."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
PROGRAM = Path(sys.argv.pop(1) if len(sys.argv) > 1 else ROOT / '.local/bridge/keyboard')


class Keyboard(unittest.TestCase):
    def setUp(self):
        if not os.access(PROGRAM, os.X_OK):
            self.skipTest(f'{PROGRAM} is not built (bridge-wm/build.sh)')
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.directory = Path(temporary.name)

    def system(self, localectl, keyboard_file='/nonexistent'):
        """The settings and KLIDs it finds, with a localectl that runs LOCALECTL (shell)."""
        bin_ = self.directory / 'bin'
        bin_.mkdir(exist_ok=True)
        (bin_ / 'localectl').write_text(f'#!/bin/sh\necho "LC_ALL=$LC_ALL" > {self.directory}/env\n{localectl}\n')
        (bin_ / 'localectl').chmod(0o755)
        done = subprocess.run([str(PROGRAM), 'system', '--keyboard-file', str(keyboard_file)], capture_output=True,
                              text=True, check=True, env=dict(os.environ, PATH=f'{bin_}:{os.environ["PATH"]}'))
        return dict(line.split('=', 1) for line in done.stdout.splitlines())

    def test_offline_seed(self):
        config = self.directory / 'keyboard'
        config.write_text('XKBMODEL="pc105"\nXKBLAYOUT="de,us" # comment\nXKBVARIANT=",intl"\n'
                          'XKBOPTIONS="compose:ralt"\nBACKSPACE="guess"\n')
        self.assertEqual(self.system('exit 1', config), {'model': 'pc105', 'layout': 'de,us', 'variant': ',intl',
                                                         'options': 'compose:ralt',
                                                         'klids': '00000407,00020409'})

    def test_live_layout_takes_priority(self):
        settings = self.system(r"printf '  X11 Layout: gb\n  X11 Model: pc105\n  X11 Variant: n/a\n'")
        self.assertEqual((self.directory / 'env').read_text(), 'LC_ALL=C\n')
        self.assertEqual(settings['klids'], '00000809')
        self.assertEqual((settings['layout'], settings['model'], settings['variant']), ('gb', 'pc105', ''))


if __name__ == '__main__':
    unittest.main()
