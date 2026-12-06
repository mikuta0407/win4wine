#!/usr/bin/env python3
"""session/settings.py with stand-ins for busctl, xinput and xset: what it asks
timedated for the clock and the time zone, the Windows zone names it knows,
the mouse and keyboard settings for X and for labwc's rc.xml, standby
and hibernation, and its exit status. No D-Bus, no X, no root.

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


# xinput: two devices, a mouse (8) and a tablet (9) without a speed; notes set-prop.
XINPUT = '''#!/bin/sh
d=$(dirname "$0")
case "$1" in
list) printf '8\\n9\\n' ;;
list-props)
    if [ "$2" = 8 ]; then
        printf '\\tlibinput Accel Speed (259):\\t0.000000\\n'
        printf '\\tlibinput Accel Profile Enabled (262):\\t1, 0, 0\\n'
    fi
    printf '\\tlibinput Left Handed Enabled (270):\\t0\\n' ;;
set-prop) shift; echo "xinput $*" >> "$d/calls" ;;
esac
'''
XSET = '''#!/bin/sh
echo "xset $*" >> "$(dirname "$0")/calls"
'''
SYSTEMCTL = '''#!/bin/sh
echo "systemctl $*" >> "$(dirname "$0")/calls"
[ -e "$(dirname "$0")/fail" ] && { echo "Failed to hibernate system: Not enough suitable swap space" >&2; exit 1; }
exit 0
'''


class Settings(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        for name, text in (('busctl', FAKE), ('xinput', XINPUT), ('xset', XSET), ('systemctl', SYSTEMCTL)):
            (self.dir / name).write_text(text)
            (self.dir / name).chmod(0o755)

    def run_settings(self, *arguments, **extra):
        env = dict(os.environ, PATH=f'{self.dir}:{os.environ["PATH"]}', DISPLAY=':99', XDG_RUNTIME_DIR=str(self.dir))
        env.pop('WIN4WINE_LABWC_RC', None)
        env.update(extra)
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
        self.assertEqual(self.run_settings('input-prefix').returncode, 2)
        self.assertEqual(self.calls(), [])

    def test_input_x(self):
        done = self.run_settings('input', 'speed=16', 'accel=0', 'swap=1', 'delay=3', 'rate=0', 'seq=5')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.calls(), [
            'xinput 8 libinput Accel Speed 0.60', 'xinput 8 libinput Accel Profile Enabled 0 1 0',
            'xinput 8 libinput Left Handed Enabled 1', 'xinput 9 libinput Left Handed Enabled 1',
            'xset r rate 1000 2'])

    def test_input_order(self):
        """An older change that comes late is left out."""
        self.run_settings('input', 'swap=0', 'seq=20')
        (self.dir / 'calls').unlink()
        self.assertEqual(self.run_settings('input', 'swap=1', 'seq=10').returncode, 0)
        self.assertEqual(self.calls(), [])
        self.run_settings('input', 'swap=1', 'seq=30')
        self.assertIn('xinput 9 libinput Left Handed Enabled 1', self.calls())

    def test_input_wrong(self):
        self.assertEqual(self.run_settings('input', 'speed=fast').returncode, 2)
        self.assertEqual(self.run_settings('input', 'volume=3').returncode, 2)

    def test_input_labwc(self):
        rc = self.dir / 'rc.xml'
        rc.write_text('<labwc_config><keyboard><keybind key="A-F4"><action name="Close" /></keybind></keyboard>'
                      '</labwc_config>')
        done = self.run_settings('input', 'speed=1', 'accel=1', 'swap=0', 'delay=0', 'rate=31',
                                 WIN4WINE_LABWC_RC=str(rc))
        self.assertEqual(done.returncode, 0, done.stderr)
        text = rc.read_text()
        for part in ('<keybind key="A-F4">', '<repeatRate>30</repeatRate>', '<repeatDelay>250</repeatDelay>',
                     '<device category="default">', '<pointerSpeed>-0.90</pointerSpeed>',
                     '<accelProfile>adaptive</accelProfile>', '<leftHanded>no</leftHanded>'):
            self.assertIn(part, text)
        self.assertEqual(self.calls(), [])

    def test_input_prefix(self):
        prefix = self.dir / 'prefix'
        prefix.mkdir()
        (prefix / 'user.reg').write_text('WINE REGISTRY Version 2\n\n'
                                         '[Control Panel\\\\Keyboard] 1\n"KeyboardDelay"="2"\n"KeyboardSpeed"="15"\n\n'
                                         '[Control Panel\\\\Mouse] 1\n"MouseSensitivity"="20"\n"MouseSpeed"="0"\n'
                                         '"SwapMouseButtons"="1"\n')
        self.assertEqual(self.run_settings('input-prefix', str(prefix)).returncode, 0)
        self.assertEqual(self.calls(), [
            'xinput 8 libinput Accel Speed 1.00', 'xinput 8 libinput Accel Profile Enabled 0 1 0',
            'xinput 8 libinput Left Handed Enabled 1', 'xinput 9 libinput Left Handed Enabled 1',
            'xset r rate 750 16'])

    def test_sleep(self):
        self.assertEqual(self.run_settings('sleep', 'suspend').returncode, 0)
        self.assertEqual(self.calls(), ['systemctl suspend'])
        self.assertEqual(self.run_settings('sleep', 'reboot').returncode, 2)
        (self.dir / 'fail').touch()
        done = self.run_settings('sleep', 'hibernate')
        self.assertEqual(done.returncode, 1)
        self.assertIn('swap space', done.stderr)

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
