#!/usr/bin/env python3
"""session/settings.c with stand-ins for busctl, xinput and xset: what it asks
timedated for the clock and the time zone, the Windows zone names it knows,
the mouse, scrolling and keyboard settings for X and for labwc's rc.xml, standby
and hibernation, the outputs' modes it records and sets again (xrandr), the
host name and the description it asks hostnamed for, a connection's TCP/IP
settings it reads from and gives NetworkManager (nmcli), network time
synchronization (timedated, timesyncd), and its exit status. No D-Bus, no X,
no root.

    tests/settings_helper.py [.local/bridge/settings]
"""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import time
import unittest
from xml.etree import ElementTree

ROOT = Path(__file__).resolve().parents[1]
SETTINGS = Path(sys.argv.pop(1) if len(sys.argv) > 1 else ROOT / '.local/bridge/settings')

# busctl: notes its arguments, and fails when the file "fail" exists.
FAKE = '''#!/bin/sh
d=$(dirname "$0")
# timedated's current zone, from the file "timezone" (not noted as a call).
case "$*" in *get-property*timedate1*Timezone*)
    [ -e "$d/timezone" ] && { printf '{"type":"s","data":"%s"}\\n' "$(cat "$d/timezone")"; exit 0; }
    exit 1 ;;
esac
echo "$*" >> "$d/calls"
[ -e "$d/fail" ] && { echo "Call failed: Interactive authentication required." >&2; exit 1; }
exit 0
'''


# xinput: a mouse (8), a tablet (9) without a speed or a wheel, a touchpad (10), whose
# directions are in "natural-N", speeds in "speed-N" (0 without the file) and its taps in "tap", and a
# keyboard (11); notes set-prop.
XINPUT = '''#!/bin/sh
d=$(dirname "$0")
natural() {
    printf '\\tlibinput Natural Scrolling Enabled (280):\\t%s\\n' "$(cat "$d/natural-$1" 2>/dev/null || echo 0)"
    printf '\\tlibinput Natural Scrolling Enabled Default (281):\\t0\\n'
}
case "$1" in
list) cat "$d/devices" 2>/dev/null || printf '8\\n9\\n10\\n11\\n' ;;
list-props)
    case "$2" in
    8|10)
        printf '\\tlibinput Accel Speed (259):\\t%s\\n' "$(cat "$d/speed-$2" 2>/dev/null || echo 0.000000)"
        printf '\\tlibinput Accel Profile Enabled (262):\\t1, 0, 0\\n'
        natural "$2" ;;
    esac
    [ "$2" = 10 ] && printf '\\tlibinput Tapping Enabled (290):\\t%s\\n' "$(cat "$d/tap" 2>/dev/null || echo 0)"
    [ "$2" = 11 ] || printf '\\tlibinput Left Handed Enabled (270):\\t0\\n' ;;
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

# xrandr: prints the file "screen" for --current and for a probe (no
# arguments, which it notes as "xrandr"), notes anything else.
XRANDR = '''#!/bin/sh
d=$(dirname "$0")
if [ -z "$*" ]; then echo xrandr >> "$d/calls"; cat "$d/screen" 2>/dev/null; exit 0; fi
if [ "$*" = --current ]; then cat "$d/screen"; else echo "xrandr $*" >> "$d/calls"; fi
'''
SCREEN = '''Screen 0: minimum 320 x 200, current 2304 x 768, maximum 8192 x 8192
eDP-1 connected primary 1024x768+0+0 (normal left inverted right x axis y axis) 300mm x 190mm
   1280x800      59.91 +  74.99
   1024x768      60.00*   75.03
   800x600       60.32
HDMI-1 connected 1280x720+1024+0 (normal left inverted right x axis y axis) 520mm x 290mm
   1920x1080     60.00 +  50.00
   1280x720      60.00*   50.00
   1920x1080i    60.00
DP-1 disconnected (normal left inverted right x axis y axis)
VGA-1 connected (normal left inverted right x axis y axis)
   1024x768      60.00
'''

# nmcli: "connection show" prints the file "profile" (the -g fields, one a
# line); anything else is noted, and fails when the file "fail" exists.
NMCLI = '''#!/bin/sh
d=$(dirname "$0")
case "$*" in
*"connection show"*) cat "$d/profile" ;;
*) echo "nmcli $*" >> "$d/calls"
   [ -e "$d/fail" ] && { echo "Error: Failed to modify connection: Insufficient privileges" >&2; exit 1; }
   case "$*" in *"device reapply"*) [ -e "$d/no-reapply" ] && exit 1 ;; esac ;;
esac
exit 0
'''
UUID = '5afde7de-9245-4b3f-8a9e-5251b61297bb'
# ipv4.method … GENERAL.STATE, as ipv4-get asks for them.
PROFILE = '''manual
192.168.50.10/24, 10.0.0.5/8
192.168.50.1
1.1.1.1,8.8.8.8
yes
example.com
-1
0.0.0.0/0 192.168.50.2 50, 10.9.0.0/16 192.168.50.3
dummy0
activated
'''

# busctl for network time: get-property answers from the file "props.json"
# (the property's name -> its value; a missing one fails); anything else is
# noted, and fails when the file "fail" exists.
BUSCTL_PROPERTIES = """#!/usr/bin/env python3
import json, os, sys
d = os.path.dirname(sys.argv[0])
arguments = sys.argv[1:]
with open(os.path.join(d, 'calls'), 'a') as calls:
    calls.write(' '.join(arguments) + '\\n')
if arguments[0] == 'get-property':
    with open(os.path.join(d, 'props.json')) as props:
        value = json.load(props).get(arguments[-1])
    if value is None:
        sys.exit(1)
    print(json.dumps({'type': 'x', 'data': value}))
    sys.exit(0)
sys.exit(1 if os.path.exists(os.path.join(d, 'fail')) else 0)
"""


class Settings(unittest.TestCase):
    def setUp(self):
        if not os.access(SETTINGS, os.X_OK):
            self.skipTest(f'{SETTINGS} is not built (bridge-wm/build.sh)')
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.dir = Path(temporary.name)
        for name, text in (('busctl', FAKE), ('xinput', XINPUT), ('xset', XSET), ('systemctl', SYSTEMCTL),
                           ('xrandr', XRANDR), ('nmcli', NMCLI)):
            (self.dir / name).write_text(text)
            (self.dir / name).chmod(0o755)
        self.extra = {}

    def run_settings(self, *arguments, **extra):
        env = dict(os.environ, PATH=f'{self.dir}:{os.environ["PATH"]}', DISPLAY=':99', XDG_RUNTIME_DIR=str(self.dir),
                   XDG_STATE_HOME=str(self.dir / 'state'))
        env.pop('WIN4WINE_LABWC_RC', None)
        env.update(self.extra)
        env.update(extra)
        return subprocess.run([str(SETTINGS), *arguments], env=env, capture_output=True, text=True)

    def calls(self):
        try:
            return (self.dir / 'calls').read_text().splitlines()
        except FileNotFoundError:
            return []

    def test_time(self):
        self.ntp({'NTP': False})
        self.assertEqual(self.run_settings('time', '1796534100.5000000').returncode, 0)
        self.assertEqual(self.calls()[1:], ['call --allow-interactive-authorization=yes --timeout=120 '
                                            'org.freedesktop.timedate1 /org/freedesktop/timedate1 '
                                            'org.freedesktop.timedate1 SetTime xbb 1796534100500000 false true'])

    def test_time_ntp(self):
        # timedated refuses a time while NTP is on: it goes off first (exit 2)
        self.ntp({'NTP': True})
        self.assertEqual(self.run_settings('time', '1796534100.5000000').returncode, 2)
        self.assertEqual([call.split()[-4:] for call in self.calls()[1:]],
                         [['SetNTP', 'bb', 'false', 'true'], ['xbb', '1796534100500000', 'false', 'true']])

    def test_time_ntp_refused(self):
        # NTP cannot be turned off (the prompt is cancelled): the time is not set
        self.ntp({'NTP': True})
        (self.dir / 'fail').touch()
        self.assertEqual(self.run_settings('time', '1796534100.5000000').returncode, 1)
        self.assertEqual([call.split()[-4:] for call in self.calls()[1:]], [['SetNTP', 'bb', 'false', 'true']])

    def test_timezone(self):
        self.assertEqual(self.run_settings('timezone', 'Tokyo Standard Time').returncode, 0)
        self.assertTrue(self.calls()[0].endswith('SetTimezone sb Asia/Tokyo true'), self.calls())

    def test_timezone_same_clock(self):
        # Sofia is "FLE Standard Time", whose table entry is Kyiv: kept.
        (self.dir / 'timezone').write_text('Europe/Sofia')
        self.assertEqual(self.run_settings('timezone', 'FLE Standard Time').returncode, 0)
        self.assertEqual(self.calls(), [])

    def test_timezone_other_clock(self):
        (self.dir / 'timezone').write_text('Europe/Sofia')
        self.assertEqual(self.run_settings('timezone', 'Israel Standard Time').returncode, 0)
        self.assertTrue(self.calls()[0].endswith('SetTimezone sb Asia/Jerusalem true'), self.calls())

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

    def test_display_record(self):
        (self.dir / 'screen').write_text(SCREEN)
        self.assertEqual(self.run_settings('display').returncode, 0)
        saved = json.loads((self.dir / 'state/win4wine/displays.json').read_text())
        self.assertEqual(saved, {
            'eDP-1': {'mode': '1024x768', 'rate': '60.00', 'position': '0,0', 'primary': True, 'rotation': 'normal'},
            'HDMI-1': {'mode': '1280x720', 'rate': '60.00', 'position': '1024,0', 'primary': False,
                       'rotation': 'normal'}})
        # Set again as recorded: nothing to do but the probe.
        self.assertEqual(self.run_settings('display-restore').returncode, 0)
        self.assertEqual(self.calls(), ['xrandr'])

    def test_display_restore(self):
        (self.dir / 'screen').write_text(SCREEN)
        (self.dir / 'state/win4wine').mkdir(parents=True)
        (self.dir / 'state/win4wine/displays.json').write_text(json.dumps({
            'eDP-1': {'mode': '1280x800', 'rate': '74.99', 'position': '0,0', 'primary': True},
            'HDMI-1': {'mode': '1280x720', 'rate': '60.00', 'position': '1024,0', 'primary': False},
            'DP-1': {'mode': '1920x1080', 'rate': '60.00', 'position': '1280,0', 'primary': False},
            'VGA-1': {'mode': '640x480', 'rate': '60.00', 'position': '0,0', 'primary': False}}))
        self.assertEqual(self.run_settings('display-restore').returncode, 0)
        # Unchanged HDMI-1, disconnected DP-1 and VGA-1 without the mode are left alone.
        self.assertEqual(self.calls(), ['xrandr', 'xrandr --output eDP-1 --mode 1280x800 --pos 0x0 --rate 74.99 '
                                                  '--rotate normal --primary'])

    def test_display_new_monitor(self):
        # The X server duplicates the outputs it has no places for, at one common mode.
        (self.dir / 'screen').write_text('''Screen 0: minimum 320 x 200, current 1280 x 800, maximum 8192 x 8192
eDP-1 connected primary 1280x800+0+0 (normal left inverted right x axis y axis) 300mm x 190mm
   1280x800      59.91 +  74.99*
   1024x768      60.00    75.03
HDMI-1 connected 1280x800+0+0 (normal left inverted right x axis y axis) 520mm x 290mm
   1920x1080     60.00 +  50.00
   1280x800      74.99*
''')
        path = self.dir / 'state/win4wine/displays.json'
        path.parent.mkdir(parents=True)
        record = {'eDP-1': {'mode': '1024x768', 'rate': '60.00', 'position': '0,0', 'primary': True}}
        path.write_text(json.dumps(record))
        self.assertEqual(self.run_settings('display-restore').returncode, 0)
        # Beside the recorded one, not partly under it.
        self.assertEqual(self.calls(), ['xrandr', 'xrandr --output eDP-1 --mode 1024x768 --pos 0x0 --rate 60.00 '
                                                  '--rotate normal --primary --output HDMI-1 --auto --right-of eDP-1'])
        # Still a duplicate with the recorded mode: left so.
        record['eDP-1'].update(mode='1280x800', rate='74.99')
        path.write_text(json.dumps(record))
        (self.dir / 'calls').unlink()
        self.assertEqual(self.run_settings('display-restore').returncode, 0)
        self.assertFalse(any('HDMI-1' in call for call in self.calls()), self.calls())

    def hotplug(self, screen, *plugged):
        """The xrandr commands of display-hotplug with these outputs."""
        (self.dir / 'screen').write_text(screen)
        (self.dir / 'calls').unlink(missing_ok=True)
        done = self.run_settings('display-hotplug', str(self.dir / 'before.json'), *plugged)
        self.assertEqual(done.returncode, 0, done.stderr)
        return self.calls()

    def test_display_hotplug(self):
        rest = ' (normal left inverted right x axis y axis) 300mm x 190mm\n'
        panel, off = '   1366x768      60.00*+\n', '   1366x768      60.00 +\n'
        monitor, dark = '   1920x1080     60.00*+  50.00\n', '   1920x1080     60.00 +  50.00\n'
        alone = 'eDP-1 connected primary 1366x768+0+0' + rest + panel
        # New: lit to the right of the others.
        self.assertEqual(self.hotplug(alone + 'HDMI-1 connected' + rest + dark, 'HDMI-1'),
                         ['xrandr --output HDMI-1 --auto --right-of eDP-1'])
        # Off, but not just connected (switched off by the user), or lit by another program: left alone.
        self.assertEqual(self.hotplug(alone + 'HDMI-1 connected' + rest + dark), [])
        self.assertEqual(self.hotplug(alone + 'HDMI-1 connected 1920x1080+0+0' + rest + monitor, 'HDMI-1'), [])
        # The primary monitor, on the left, pulled out: the panel moves to 0,0 and is the primary one.
        gone = ('eDP-1 connected 1366x768+1920+0' + rest + panel +
                'HDMI-1 disconnected primary 1920x1080+0+0' + rest)
        self.assertEqual(self.hotplug(gone), ['xrandr --output HDMI-1 --off --output eDP-1 --pos 0x0 --primary'])
        # Back in: as it was before.
        self.assertEqual(self.hotplug(alone + 'HDMI-1 connected' + rest + dark, 'HDMI-1'),
                         ['xrandr --output eDP-1 --mode 1366x768 --pos 1920x0 --rate 60.00 --rotate normal '
                          '--output HDMI-1 --mode 1920x1080 --pos 0x0 --rotate normal --primary'])
        self.assertFalse((self.dir / 'before.json').exists())
        # The only one (a monitor switched off may say so): kept.
        self.assertEqual(self.hotplug('HDMI-1 disconnected primary 1920x1080+0+0' + rest), [])
        # Recorded: as recorded.
        path = self.dir / 'state/win4wine/displays.json'
        path.write_text(json.dumps({
            'HDMI-1': {'mode': '1920x1080', 'rate': '50.00', 'position': '0,0', 'primary': False},
            'eDP-1': {'mode': '1366x768', 'rate': '60.00', 'position': '0,1080', 'primary': True}}))
        self.assertEqual(self.hotplug(alone + 'HDMI-1 connected' + rest + dark, 'HDMI-1'),
                         ['xrandr --output HDMI-1 --mode 1920x1080 --pos 0x0 --rate 50.00 --rotate normal '
                          '--output eDP-1 --mode 1366x768 --pos 0x1080 --rate 60.00 --rotate normal --primary'])
        # At logon without it, the panel starts at the top left.
        (self.dir / 'screen').write_text('eDP-1 connected primary 1366x768+0+0' + rest + off.replace('60.00 ', '60.00*'))
        (self.dir / 'calls').unlink()
        self.assertEqual(self.run_settings('display-restore').returncode, 0)
        self.assertEqual([c for c in self.calls() if '1080' in c], [])

    def test_display_rotation(self):
        # HDMI-1 turned to portrait: its mode keeps its name, the place shows it turned.
        (self.dir / 'screen').write_text(SCREEN.replace('HDMI-1 connected 1280x720+1024+0 (',
                                                        'HDMI-1 connected 720x1280+1024+0 left ('))
        self.assertEqual(self.run_settings('display').returncode, 0)
        path = self.dir / 'state/win4wine/displays.json'
        saved = json.loads(path.read_text())
        self.assertEqual(saved['HDMI-1'], {'mode': '1280x720', 'rate': '60.00', 'position': '1024,0',
                                           'primary': False, 'rotation': 'left'})
        self.assertEqual(self.run_settings('display-restore').returncode, 0)
        self.assertEqual(self.calls(), ['xrandr'])
        # Turned back at logon.
        (self.dir / 'screen').write_text(SCREEN)
        (self.dir / 'calls').unlink()
        self.assertEqual(self.run_settings('display-restore').returncode, 0)
        self.assertEqual(self.calls(), ['xrandr', 'xrandr --output HDMI-1 --mode 1280x720 --pos 1024x0 --rate 60.00 '
                                                  '--rotate left'])

    def test_display_logoff(self):
        path = self.dir / 'state/win4wine/displays.json'
        path.parent.mkdir(parents=True)
        recorded = {
            'eDP-1': {'mode': '1280x800', 'rate': '74.99', 'position': '0,0', 'primary': True},
            'DP-1': {'mode': '1920x1080', 'rate': '60.00', 'position': '1024,0', 'primary': False}}
        path.write_text(json.dumps(recorded))
        # Nothing turned: a mode that a program set and did not keep is not recorded.
        (self.dir / 'screen').write_text(SCREEN)
        self.assertEqual(self.run_settings('display-logoff').returncode, 0)
        self.assertEqual(json.loads(path.read_text()), recorded)
        # Turned from Linux: the rotation and the places, not the mode; disconnected DP-1 kept.
        (self.dir / 'screen').write_text(SCREEN.replace('eDP-1 connected primary 1024x768+0+0 (',
                                                        'eDP-1 connected primary 768x1024+0+0 right (')
                                               .replace('HDMI-1 connected 1280x720+1024+0 (',
                                                        'HDMI-1 connected 720x1280+768+0 inverted ('))
        self.assertEqual(self.run_settings('display-logoff').returncode, 0)
        self.assertEqual(json.loads(path.read_text()), {
            'eDP-1': {'mode': '1280x800', 'rate': '74.99', 'position': '0,0', 'primary': True, 'rotation': 'right'},
            'HDMI-1': {'mode': '1280x720', 'rate': '60.00', 'position': '768,0', 'primary': False,
                       'rotation': 'inverted'},
            'DP-1': {'mode': '1920x1080', 'rate': '60.00', 'position': '1024,0', 'primary': False,
                     'rotation': 'normal'}})
        self.assertEqual(self.calls(), [])

    def test_display_none(self):
        # The outputs are probed (their EDID for Wine) also when nothing was recorded.
        self.assertEqual(self.run_settings('display-restore').returncode, 0)
        self.assertEqual(self.calls(), ['xrandr'])
        self.assertEqual(self.run_settings('display', WIN4WINE_LABWC_RC=str(self.dir / 'rc.xml')).returncode, 1)
        self.assertFalse((self.dir / 'state/win4wine/displays.json').exists())

    def test_input_x(self):
        done = self.run_settings('input', 'speed=16', 'accel=0', 'swap=1', 'delay=3', 'rate=0', 'seq=5')
        self.assertEqual(done.returncode, 0, done.stderr)
        # The scrolling direction is not touched.
        self.assertEqual(self.calls(), [
            'xinput 8 libinput Accel Speed 0.60', 'xinput 8 libinput Accel Profile Enabled 0 1 0',
            'xinput 8 libinput Left Handed Enabled 1', 'xinput 9 libinput Left Handed Enabled 1',
            'xinput 10 libinput Accel Speed 0.60', 'xinput 10 libinput Accel Profile Enabled 0 1 0',
            'xinput 10 libinput Left Handed Enabled 1', 'xset r rate 1000 2'])

    def test_input_one(self):
        """Only what is given changes; the rest stays as the Linux system has it."""
        self.assertEqual(self.run_settings('input', 'swap=1', 'seq=5').returncode, 0)
        self.assertEqual(self.calls(), [f'xinput {n} libinput Left Handed Enabled 1' for n in (8, 9, 10)])
        (self.dir / 'calls').unlink()
        self.run_settings('input', 'delay=3', 'rate=0', 'seq=6')
        self.assertEqual(self.calls(), ['xset r rate 1000 2'])
        self.assertEqual(self.run_settings('input', 'delay=3').returncode, 2)
        # An older change of another value is not lost.
        (self.dir / 'calls').unlink()
        self.run_settings('input', 'speed=16', 'seq=4')
        self.assertEqual(self.calls(), [f'xinput {n} libinput Accel Speed 0.60' for n in (8, 10)])

    def test_input_speed_between(self):
        """A speed between two of Windows' stays when Windows has the nearest."""
        (self.dir / 'speed-8').write_text('-0.370000')
        self.run_settings('input', 'speed=16', 'seq=1')
        (self.dir / 'calls').unlink()
        for seq in (2, 3):  # read when Mouse Properties opens, and Cancel
            self.run_settings('input', 'speed=6', f'seq={seq}')
            self.assertEqual(self.calls(), ['xinput 10 libinput Accel Speed -0.40'] * (seq - 1))
        # One step from what Windows had set is a change.
        self.run_settings('input', 'speed=5', 'seq=4')
        (self.dir / 'speed-8').write_text('-0.500000')
        (self.dir / 'calls').unlink()
        self.run_settings('input', 'speed=6', 'seq=5')
        self.assertIn('xinput 8 libinput Accel Speed -0.40', self.calls())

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
            'xinput 10 libinput Accel Speed 1.00', 'xinput 10 libinput Accel Profile Enabled 0 1 0',
            'xinput 10 libinput Left Handed Enabled 1', 'xinput 10 libinput Tapping Enabled 1', 'xset r rate 750 16'])

    NATURAL = 'libinput Natural Scrolling Enabled'

    def test_scroll_x(self):
        """Each kind of device alone; nothing else changes."""
        self.assertEqual(self.run_settings('scroll', 'touchpad=1').returncode, 0)
        self.assertEqual(self.calls(), [f'xinput 10 {self.NATURAL} 1'])
        (self.dir / 'calls').unlink()
        self.assertEqual(self.run_settings('scroll', 'touchpad=0', 'mouse=1').returncode, 0)
        self.assertEqual(self.calls(), [f'xinput 8 {self.NATURAL} 1', f'xinput 10 {self.NATURAL} 0'])

    def test_scroll_wrong(self):
        for arguments in ((), ('touchpad=2',), ('touchpad=',), ('tap=2',), ('wheel=1',), ('mouse=1', 'x')):
            self.assertEqual(self.run_settings('scroll', *arguments).returncode, 2, arguments)
        self.assertEqual(self.calls(), [])

    def status(self, **extra):
        answer = self.dir / 'answer'
        self.assertEqual(self.run_settings('scroll-status', str(answer), **extra).returncode, 0)
        self.pointer = answer.read_text().split('tap=')[1].split('\n', 1)[1]
        return answer.read_text().removesuffix(self.pointer)

    def test_pointer_status(self):
        """The speed, precision and swap, where all the devices agree."""
        self.status()
        self.assertEqual(self.pointer, 'speed=10\naccel=1\nswap=0\n')
        (self.dir / 'speed-8').write_text('-0.500000')
        self.status()
        self.assertEqual(self.pointer, 'speed=none\naccel=1\nswap=0\n')
        (self.dir / 'speed-10').write_text('-0.500000')
        self.status()
        self.assertEqual(self.pointer, 'speed=6\naccel=1\nswap=0\n')
        # Windows' own, when that is what they have.
        self.run_settings('input', 'speed=5', 'seq=1')
        self.status()
        self.assertEqual(self.pointer, 'speed=5\naccel=1\nswap=0\n')

    def test_scroll_status_x(self):
        self.assertEqual(self.status(), 'touchpad=0\nmouse=0\ntap=0\n')
        (self.dir / 'natural-10').write_text('1')
        self.assertEqual(self.status(), 'touchpad=1\nmouse=0\ntap=0\n')
        (self.dir / 'tap').write_text('1')
        self.assertEqual(self.status(), 'touchpad=1\nmouse=0\ntap=1\n')
        (self.dir / 'devices').write_text('8\n9\n')
        self.assertEqual(self.status(), 'touchpad=none\nmouse=0\ntap=none\n')

    TAPPING = 'libinput Tapping Enabled'

    def taps(self):
        return [call for call in self.calls() if self.TAPPING in call]

    def test_tap_x(self):
        """Taps alone; a change of the direction leaves them."""
        for value in '01':
            self.assertEqual(self.run_settings('scroll', f'tap={value}').returncode, 0)
            self.assertEqual(self.calls(), [f'xinput 10 {self.TAPPING} {value}'])
            (self.dir / 'calls').unlink()
        self.run_settings('scroll', 'touchpad=1')
        self.assertEqual(self.taps(), [])

    def test_tap_prefix(self):
        """At logon taps click unless the page turned them off, and so for a device connected later."""
        for values, wanted in (('', 1), ('"TapToClick"=dword:00000001\n', 1), ('"TapToClick"=dword:00000000\n', 0)):
            for command in (('input-prefix', self.registry(values)), ('input-again',)):
                self.assertEqual(self.run_settings(*command).returncode, 0)
                self.assertEqual(self.taps(), [f'xinput 10 {self.TAPPING} {wanted}'])
                (self.dir / 'calls').unlink()
        # Turned on in the session; then a change of the pointer keeps it.
        self.run_settings('scroll', 'tap=1')
        self.run_settings('input', 'speed=16')
        (self.dir / 'calls').unlink()
        self.run_settings('input-again')
        self.assertEqual(self.taps(), [f'xinput 10 {self.TAPPING} 1'])

    def test_tap_labwc(self):
        rc = self.dir / 'rc.xml'
        rc.write_text('<labwc_config />')
        wayland = {'WIN4WINE_LABWC_RC': str(rc)}
        # labwc has taps on by itself.
        self.run_settings('input-prefix', self.registry(''), **wayland)
        self.assertEqual(set(self.devices(rc)), {'default'})
        self.run_settings('scroll', 'tap=0', **wayland)
        devices = self.devices(rc)
        self.assertEqual(devices, {'default': devices['default'], 'touchpad': {**devices['default'], 'tap': 'no'}})
        self.run_settings('scroll', 'tap=1', **wayland)
        self.assertEqual(self.devices(rc)['touchpad']['tap'], 'yes')
        self.run_settings('input-prefix', self.registry('"TapToClick"=dword:00000000\n'), **wayland)
        self.assertEqual(self.devices(rc)['touchpad']['tap'], 'no')

    def registry(self, scroll):
        prefix = self.dir / 'prefix'
        prefix.mkdir(exist_ok=True)
        (prefix / 'user.reg').write_text('WINE REGISTRY Version 2\n\n'
                                         '[Control Panel\\\\Mouse] 1\n"MouseSensitivity"="10"\n"MouseSpeed"="1"\n\n'
                                         f'[Software\\\\win4wine\\\\Input] 1\n{scroll}')
        return str(prefix)

    def naturals(self):
        return [call for call in self.calls() if self.NATURAL in call]

    def test_scroll_prefix(self):
        """At logon a kind with a value gets it, the other is left alone."""
        self.assertEqual(self.run_settings('input-prefix', self.registry('"NaturalScrollTouchpad"=dword:00000001\n'))
                         .returncode, 0)
        self.assertEqual(self.naturals(), [f'xinput 10 {self.NATURAL} 1'])
        (self.dir / 'calls').unlink()
        self.run_settings('input-prefix', self.registry('"NaturalScrollMouse"=dword:00000000\n'))
        self.assertEqual(self.naturals(), [f'xinput 8 {self.NATURAL} 0'])
        (self.dir / 'calls').unlink()
        self.run_settings('input-prefix', self.registry(''))
        self.assertEqual(self.naturals(), [])

    def test_input_again(self):
        """What was applied last, for a device connected later."""
        self.assertEqual(self.run_settings('input-again').returncode, 0)
        self.assertEqual(self.calls(), [])
        self.run_settings('input-prefix', self.registry('"NaturalScrollTouchpad"=dword:00000001\n'))
        self.run_settings('input', 'speed=16', 'accel=1', 'swap=1', 'delay=0', 'rate=31', 'seq=7')
        self.run_settings('scroll', 'mouse=1')
        (self.dir / 'calls').unlink()
        self.assertEqual(self.run_settings('input-again').returncode, 0)
        self.assertEqual(self.calls(), [
            'xinput 8 libinput Accel Speed 0.60', 'xinput 8 libinput Accel Profile Enabled 1 0 0',
            'xinput 8 libinput Left Handed Enabled 1', f'xinput 8 {self.NATURAL} 1',
            'xinput 9 libinput Left Handed Enabled 1',
            'xinput 10 libinput Accel Speed 0.60', 'xinput 10 libinput Accel Profile Enabled 1 0 0',
            'xinput 10 libinput Left Handed Enabled 1', f'xinput 10 {self.NATURAL} 1',
            'xinput 10 libinput Tapping Enabled 1', 'xset r rate 250 30'])
        # Wine's order (seq) stays as it was.
        (self.dir / 'calls').unlink()
        self.run_settings('input', 'swap=0', 'seq=6')
        self.assertEqual(self.calls(), [])
        # The next logon forgets the session before it.
        self.run_settings('input-prefix', self.registry(''))
        (self.dir / 'calls').unlink()
        self.run_settings('input-again')
        self.assertEqual(self.naturals(), [])

    def devices(self, rc):
        """rc.xml's <device> elements: category -> {setting: text}."""
        found = ElementTree.parse(rc).getroot().findall('libinput/device')
        self.assertEqual(len(found), len({d.get('category') for d in found}))
        return {d.get('category'): {e.tag: e.text for e in d} for d in found}

    def test_scroll_labwc(self):
        """labwc uses one category for a device: each has the pointer's settings too."""
        rc = self.dir / 'rc.xml'
        rc.write_text('<labwc_config><core /></labwc_config>')
        wayland = {'WIN4WINE_LABWC_RC': str(rc)}
        self.run_settings('input', 'speed=1', 'accel=0', 'swap=1', **wayland)
        pointer = {'pointerSpeed': '-0.90', 'accelProfile': 'flat', 'leftHanded': 'yes'}
        self.assertEqual(self.devices(rc), {'default': pointer})
        self.assertEqual(self.run_settings('scroll', 'touchpad=1', **wayland).returncode, 0)
        self.assertEqual(self.devices(rc), {'default': pointer, 'touchpad': {**pointer, 'naturalScroll': 'yes'}})
        # Off is written: labwc leaves what is missing as it was.
        self.run_settings('scroll', 'touchpad=0', 'mouse=1', **wayland)
        self.run_settings('input', 'speed=16', 'accel=1', 'swap=0', **wayland)
        pointer = {'pointerSpeed': '0.60', 'accelProfile': 'adaptive', 'leftHanded': 'no'}
        self.assertEqual(self.devices(rc), {'default': pointer, 'touchpad': {**pointer, 'naturalScroll': 'no'},
                                            'non-touch': {**pointer, 'naturalScroll': 'yes'}})
        self.assertEqual(self.calls(), [])

    def test_scroll_labwc_logon(self):
        rc = self.dir / 'rc.xml'
        rc.write_text('<labwc_config />')
        self.assertEqual(self.run_settings('input-prefix', self.registry('"NaturalScrollMouse"=dword:00000001\n'),
                                           WIN4WINE_LABWC_RC=str(rc)).returncode, 0)
        devices = self.devices(rc)
        self.assertEqual(set(devices), {'default', 'non-touch'})
        self.assertEqual(devices['non-touch'], {**devices['default'], 'naturalScroll': 'yes'})

    def test_scroll_status_labwc(self):
        rc, udev = self.dir / 'rc.xml', self.dir / 'udev'
        rc.write_text('<labwc_config />')
        udev.mkdir()
        (udev / 'c13:64').write_text('N:input/event0\nE:ID_INPUT=1\nE:ID_INPUT_MOUSE=1\n')
        (udev / 'b8:0').write_text('I:1\nE:ID_INPUT_TOUCHPAD=1\n')
        wayland = {'WIN4WINE_LABWC_RC': str(rc), 'WIN4WINE_UDEV_DATA': str(udev)}
        self.assertEqual(self.status(**wayland), 'touchpad=none\nmouse=0\ntap=none\n')
        (udev / 'c13:65').write_text('I:1\nE:ID_INPUT_TOUCHPAD=1\n')
        self.run_settings('scroll', 'touchpad=1', **wayland)
        self.assertEqual(self.status(**wayland), 'touchpad=1\nmouse=0\ntap=1\n')
        self.run_settings('scroll', 'tap=0', **wayland)
        self.assertEqual(self.status(**wayland), 'touchpad=1\nmouse=0\ntap=0\n')

    def test_sleep(self):
        self.assertEqual(self.run_settings('sleep', 'suspend').returncode, 0)
        self.assertEqual(self.calls(), ['systemctl suspend'])
        self.assertEqual(self.run_settings('sleep', 'reboot').returncode, 2)
        (self.dir / 'fail').touch()
        done = self.run_settings('sleep', 'hibernate')
        self.assertEqual(done.returncode, 1)
        self.assertIn('swap space', done.stderr)

    def test_hostname(self):
        self.assertEqual(self.run_settings('hostname', 'kitchen-pc').returncode, 0)
        self.assertEqual(self.calls(), ['call --allow-interactive-authorization=yes --timeout=120 '
                                        'org.freedesktop.hostname1 /org/freedesktop/hostname1 '
                                        'org.freedesktop.hostname1 SetStaticHostname sb kitchen-pc true'])

    def test_hostname_same(self):
        self.assertEqual(self.run_settings('hostname', socket.gethostname()).returncode, 0)
        self.assertEqual(self.calls(), [])

    def test_hostname_invalid(self):
        for name in ('bad_name', '-start', 'end-', 'a' * 65, 'two words', ''):
            self.assertEqual(self.run_settings('hostname', name).returncode, 3, name)
        self.assertEqual(self.calls(), [])
        # Dots separate labels, as a DNS name.
        self.assertEqual(self.run_settings('hostname', 'pc.example').returncode, 0)

    def test_hostname_refused(self):
        (self.dir / 'fail').touch()
        self.assertEqual(self.run_settings('hostname', 'kitchen-pc').returncode, 1)

    def test_description(self):
        self.assertEqual(self.run_settings('description', "Kitchen PC's box").returncode, 0)
        self.assertTrue(self.calls()[0].endswith("SetPrettyHostname sb Kitchen PC's box true"), self.calls())
        (self.dir / 'fail').touch()
        self.assertEqual(self.run_settings('description', 'x').returncode, 1)

    def test_ipv4_get(self):
        (self.dir / 'profile').write_text(PROFILE)
        done = self.run_settings('ipv4-get', UUID)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(done.stdout.splitlines(), [
            'method=manual', 'address=192.168.50.10/24', 'address=10.0.0.5/8', 'gateway=192.168.50.1',
            'gateway=192.168.50.2/50', 'dns=1.1.1.1', 'dns=8.8.8.8', 'dns-auto=0', 'search=example.com', 'metric=-1',
            'device=dummy0', 'active=1'])

    def test_ipv4_set(self):
        # ipv4-set reads the routes, the state and the device.
        (self.dir / 'profile').write_text('0.0.0.0/0 192.168.50.2 50, 10.9.0.0/16 192.168.50.3\nactivated\ndummy0\n')
        done = self.run_settings('ipv4-set', UUID, 'method=manual', 'address=192.168.50.20/24', 'gateway=192.168.50.1',
                                 'gateway=192.168.50.4/20', 'dns=9.9.9.9', 'dns=8.8.4.4', 'dns-auto=0', 'search=lan',
                                 'metric=10')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.calls(), [
            f'nmcli connection modify uuid {UUID} ipv4.method manual ipv4.addresses 192.168.50.20/24 '
            'ipv4.gateway 192.168.50.1 ipv4.routes 10.9.0.0/16 192.168.50.3,0.0.0.0/0 192.168.50.4 20 '
            'ipv4.dns 9.9.9.9,8.8.4.4 ipv4.ignore-auto-dns yes ipv4.dns-search lan ipv4.route-metric 10',
            'nmcli --wait 10 device reapply dummy0'])

    def test_ipv4_dhcp(self):
        """DHCP drops the addresses and the gateways, as XP does; the DNS servers may stay."""
        (self.dir / 'profile').write_text('0.0.0.0/0 192.168.50.2 50\ndeactivated\n\n')
        self.assertEqual(self.run_settings('ipv4-set', UUID, 'method=auto', 'address=192.168.50.20/24',
                                           'gateway=192.168.50.1', 'dns=9.9.9.9', 'dns-auto=0').returncode, 0)
        self.assertEqual(self.calls(), [
            f'nmcli connection modify uuid {UUID} ipv4.method auto ipv4.addresses  ipv4.gateway  ipv4.routes  '
            'ipv4.dns 9.9.9.9 ipv4.ignore-auto-dns yes ipv4.dns-search  ipv4.route-metric -1'])

    def test_ipv4_reactivate(self):
        """When the device cannot take the settings as it is, the connection comes up again."""
        (self.dir / 'profile').write_text('\nactivating\ndummy0\n')
        (self.dir / 'no-reapply').touch()
        self.assertEqual(self.run_settings('ipv4-set', UUID, 'method=auto').returncode, 0)
        for _ in range(50):
            if len(self.calls()) == 3:
                break
            time.sleep(0.05)
        self.assertEqual(self.calls()[1:], ['nmcli --wait 10 device reapply dummy0', f'nmcli connection up uuid {UUID}'])

    def test_adapters(self):
        """Ethernet and wireless interfaces in index order, with their profiles' settings."""
        net = self.dir / 'net'
        for name, index, kind, extra in (('wlan0', 5, '1', 'wireless'), ('lo', 1, '772', None),
                                          ('enp1s0', 2, '1', None), ('br0', 3, '1', 'bridge'),
                                          ('eth9', 7, '1', None)):
            (net / name).mkdir(parents=True)
            (net / name / 'ifindex').write_text(f'{index}\n')
            (net / name / 'type').write_text(f'{kind}\n')
            if extra:
                (net / name / extra).mkdir()
        (self.dir / 'udevadm').write_text("""#!/bin/sh
case "$*" in *enp1s0*) echo ID_VENDOR_FROM_DATABASE=Intel Corporation; echo ID_MODEL_FROM_DATABASE=I211 ;; esac
""")
        (self.dir / 'nmcli').write_text(f"""#!/bin/sh
case "$*" in
*"-f UUID,DEVICE connection show") echo {UUID}:enp1s0; echo 11111111-2222-3333-4444-555555555555: ;;
*"-g connection.uuid,connection.interface-name,ipv4.method,"*",GENERAL.STATE connection show uuid {UUID} uuid 1111"*)
    printf '{UUID}\\n\\n'; cat "$(dirname "$0")/profile"
    printf '\\n11111111-2222-3333-4444-555555555555\\nwlan0\\nauto\\n\\n\\n\\nno\\n\\n-1\\n\\nwlan0\\n' ;;
esac
""")
        for name in ('udevadm', 'nmcli'):
            (self.dir / name).chmod(0o755)
        (self.dir / 'profile').write_text(PROFILE)
        done = self.run_settings('adapters', str(self.dir / 'adapters'), WIN4WINE_SYS_NET=str(net))
        self.assertEqual(done.returncode, 0, done.stderr)
        blocks = [block.splitlines() for block in (self.dir / 'adapters').read_text().split('\n\n')]
        self.assertEqual(blocks, [
            ['index=2', 'name=enp1s0', 'model=Intel Corporation I211', f'uuid={UUID}', 'wireless=0',
             'method=manual', 'address=192.168.50.10/24', 'address=10.0.0.5/8', 'gateway=192.168.50.1',
             'gateway=192.168.50.2/50', 'dns=1.1.1.1', 'dns=8.8.8.8', 'dns-auto=0', 'search=example.com',
             'metric=-1', 'active=1'],
            ['index=5', 'name=wlan0', 'model=', 'uuid=11111111-2222-3333-4444-555555555555', 'wireless=1',
             'method=auto', 'dns-auto=1', 'metric=-1', 'active=0'],
            ['index=7', 'name=eth9', 'model=', 'uuid=', 'wireless=0']])

    def test_ipv4_wrong(self):
        (self.dir / 'profile').write_text('\nactivated\ndummy0\n')
        for arguments in (('method=manual',), ('method=manual', 'address=300.1.1.1/24'), ('method=static',),
                          ('method=auto', 'gateway=10.0.0.1/0'), ('method=auto', 'search=bad name'),
                          ('method=auto', 'volume=3'), ('method=manual', 'address=10.0.0.1')):
            self.assertEqual(self.run_settings('ipv4-set', UUID, *arguments).returncode, 3, arguments)
        self.assertEqual(self.run_settings('ipv4-set', 'not a uuid', 'method=auto').returncode, 2)
        self.assertEqual(self.calls(), [])

    def test_device(self):
        """A connection's Enable, Disable and the Repair's renewed lease: its device connects or disconnects."""
        for action in ('up', 'down', 'renew'):
            self.assertEqual(self.run_settings('device', 'vtest', action).returncode, 0, action)
        self.assertEqual(self.calls(), ['nmcli device connect vtest', 'nmcli device disconnect vtest',
                                        'nmcli device connect vtest'])
        for arguments in (('device', 'a/b', 'up'), ('device', 'vtest', 'off'), ('device', 'x' * 16, 'up'),
                          ('neigh-flush', 'a b')):
            self.assertNotEqual(self.run_settings(*arguments).returncode, 0, arguments)
        self.assertEqual(len(self.calls()), 3)

    def test_neigh_flush_without_helper(self):
        """Without the root helper (session/account-setup.c) the Repair's ARP flush fails."""
        done = self.run_settings('neigh-flush', 'vtest', WIN4WINE_NETWORK_HELPER=str(self.dir / 'missing'))
        self.assertEqual(done.returncode, 1)
        self.assertIn('is not installed', done.stderr)

    def test_ipv4_refused(self):
        (self.dir / 'profile').write_text('\nactivated\ndummy0\n')
        (self.dir / 'fail').touch()
        done = self.run_settings('ipv4-set', UUID, 'method=auto')
        self.assertEqual(done.returncode, 1)
        self.assertIn('Insufficient privileges', done.stderr)

    def ntp(self, props, clock=None):
        """Network time with these properties of timedated and timesyncd, and
        timesyncd's clock file touched at CLOCK (seconds since 1970) or none."""
        (self.dir / 'busctl').write_text(BUSCTL_PROPERTIES)
        (self.dir / 'props.json').write_text(json.dumps(props))
        path = self.dir / 'clock'
        if clock is not None:
            path.touch()
            os.utime(path, (clock, clock))
        self.extra['WIN4WINE_TIMESYNC_CLOCK'] = str(path)

    def ntp_status(self):
        out = self.dir / 'status'
        self.assertEqual(self.run_settings('ntp-status', str(out)).returncode, 0)
        return dict(line.split('=', 1) for line in out.read_text().splitlines())

    def test_ntp_status(self):
        self.ntp({'CanNTP': True, 'NTP': True, 'NTPSynchronized': True, 'ServerName': 'ntp.example.org',
                  'PollIntervalUSec': 2048000000}, clock=1796600000)
        self.assertEqual(self.ntp_status(), {'can': '1', 'enabled': '1', 'synchronized': '1',
                                             'server': 'ntp.example.org', 'last': '1796600000', 'poll': '2048'})

    def test_ntp_status_servers(self):
        # Not yet connected: the first server it is given.
        self.ntp({'CanNTP': True, 'NTP': True, 'NTPSynchronized': False, 'ServerName': '',
                  'SystemNTPServers': [], 'FallbackNTPServers': ['0.debian.pool.ntp.org', '1.debian.pool.ntp.org']})
        self.assertEqual(self.ntp_status(), {'can': '1', 'enabled': '1', 'synchronized': '0',
                                             'server': '0.debian.pool.ntp.org', 'last': '0', 'poll': '0'})

    def test_ntp_status_off(self):
        # Off: no server, and timesyncd is not asked for one (D-Bus would start
        # it); the last synchronization stays.
        self.ntp({'CanNTP': True, 'NTP': False, 'NTPSynchronized': True, 'ServerName': 'ntp.example.org',
                  'PollIntervalUSec': 2048000000}, clock=1796600000)
        self.assertEqual(self.ntp_status(), {'can': '1', 'enabled': '0', 'synchronized': '1', 'server': '',
                                             'last': '1796600000', 'poll': '0'})
        self.assertFalse([call for call in self.calls() if 'timesync1' in call], self.calls())

    def test_ntp_on_off(self):
        self.assertEqual(self.run_settings('ntp', 'off').returncode, 0)
        self.assertEqual(self.run_settings('ntp', 'on').returncode, 0)
        self.assertEqual(self.calls(), [f'call --allow-interactive-authorization=yes --timeout=120 '
                                        f'org.freedesktop.timedate1 /org/freedesktop/timedate1 '
                                        f'org.freedesktop.timedate1 SetNTP bb {on} true' for on in ('false', 'true')])
        self.assertEqual(self.run_settings('ntp', 'maybe').returncode, 2)
        (self.dir / 'fail').touch()
        self.assertEqual(self.run_settings('ntp', 'on').returncode, 1)

    def test_ntp_sync(self):
        # systemd-timesyncd: restarted, one request for polkit.
        self.ntp({'NTP': True, 'PollIntervalUSec': 32000000}, clock=time.time() + 60)
        self.assertEqual(self.run_settings('ntp-sync').returncode, 0)
        changes = [call for call in self.calls() if call.startswith('call ')]
        self.assertEqual(changes, ['call --allow-interactive-authorization=yes --timeout=120 '
                                   'org.freedesktop.systemd1 /org/freedesktop/systemd1 '
                                   'org.freedesktop.systemd1.Manager RestartUnit ss systemd-timesyncd.service replace'])

    def test_ntp_sync_other_client(self):
        # Another client: off and on through timedated.
        self.ntp({'NTP': True, 'NTPSynchronized': True})
        self.assertEqual(self.run_settings('ntp-sync').returncode, 0)
        changes = [call.split()[-3:] for call in self.calls() if call.startswith('call ')]
        self.assertEqual(changes, [['bb', 'false', 'true'], ['bb', 'true', 'true']])

    def test_ntp_sync_off(self):
        self.ntp({'NTP': False})
        self.assertEqual(self.run_settings('ntp-sync').returncode, 1)
        self.assertFalse([call for call in self.calls() if call.startswith('call ')])

    def test_table(self):
        # Every zone CLDR names maps to a zone this system knows (tzdata).
        zoneinfo = Path('/usr/share/zoneinfo')
        if not zoneinfo.is_dir():
            self.skipTest('no /usr/share/zoneinfo')
        zones = self.run_settings('zones').stdout.split()
        self.assertGreater(len(zones), 100)
        missing = [zone for zone in zones if not (zoneinfo / zone).exists()]
        self.assertEqual(missing, [])


if __name__ == '__main__':
    unittest.main()
