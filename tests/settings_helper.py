#!/usr/bin/env python3
"""session/settings.py with a stand-in for busctl: what it asks timedated for
the clock and the time zone, the Windows zone names it knows, and its exit
status. No D-Bus, no root.

    tests/settings_helper.py
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SETTINGS = ROOT / 'session/settings.py'
sys.path.insert(0, str(ROOT / 'session'))
import settings  # noqa: E402
import windows_zones  # noqa: E402

# busctl: notes its arguments, and fails when the file "fail" exists.
FAKE = '''#!/bin/sh
d=$(dirname "$0")
echo "$*" >> "$d/calls"
[ -e "$d/fail" ] && { echo "Call failed: Interactive authentication required." >&2; exit 1; }
exit 0
'''


class Settings(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        (self.dir / 'busctl').write_text(FAKE)
        (self.dir / 'busctl').chmod(0o755)

    def run_settings(self, *arguments):
        env = dict(os.environ, PATH=f'{self.dir}:{os.environ["PATH"]}')
        return subprocess.run([str(SETTINGS), *arguments], env=env, capture_output=True, text=True)

    def calls(self):
        try:
            return (self.dir / 'calls').read_text().splitlines()
        except FileNotFoundError:
            return []

    def test_time(self):
        self.assertEqual(self.run_settings('time', '1796534100.5000000').returncode, 0)
        self.assertEqual(self.calls(), ['call --allow-interactive-authorization=yes --timeout=120 '
                                        'org.freedesktop.timedate1 /org/freedesktop/timedate1 '
                                        'org.freedesktop.timedate1 SetTime xbb 1796534100500000 false true'])

    def test_timezone(self):
        self.assertEqual(self.run_settings('timezone', 'Tokyo Standard Time').returncode, 0)
        self.assertTrue(self.calls()[0].endswith('SetTimezone sb Asia/Tokyo true'), self.calls())

    def test_xp_zone_names(self):
        self.assertEqual(self.run_settings('timezone', 'Mexico Standard Time').returncode, 0)
        self.assertTrue(self.calls()[0].endswith('SetTimezone sb America/Mexico_City true'), self.calls())

    def test_renamed(self):
        self.assertEqual(self.run_settings('timezone', 'India Standard Time').returncode, 0)
        self.assertTrue(self.calls()[0].endswith('SetTimezone sb Asia/Kolkata true'), self.calls())

    def test_unknown_zone(self):
        done = self.run_settings('timezone', 'Nowhere Standard Time')
        self.assertEqual((done.returncode, self.calls()), (1, []))
        self.assertIn("no Linux time zone for 'Nowhere Standard Time'", done.stderr)

    def test_refused(self):
        (self.dir / 'fail').touch()
        done = self.run_settings('timezone', 'UTC')
        self.assertEqual(done.returncode, 1)
        self.assertIn('Interactive authentication required', done.stderr)

    def test_usage(self):
        self.assertEqual(self.run_settings('volume', '3').returncode, 2)
        self.assertEqual(self.calls(), [])

    def test_table(self):
        # Every zone CLDR names maps to a zone this system knows (tzdata).
        zoneinfo = Path('/usr/share/zoneinfo')
        if not zoneinfo.is_dir():
            self.skipTest('no /usr/share/zoneinfo')
        names = (*windows_zones.ZONES.values(), *settings.LEGACY.values())
        zones = [settings.RENAMED.get(zone, zone) for zone in names]
        missing = [zone for zone in zones if not (zoneinfo / zone).exists()]
        self.assertEqual(missing, [])


if __name__ == '__main__':
    unittest.main()
