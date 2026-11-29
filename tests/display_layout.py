#!/usr/bin/env python3
"""Check remembered and legacy X11 monitor layouts."""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'session'))
import display_layout


INTERNAL = ('eDP-1 connected primary 1920x1080+0+0 (normal left inverted right x axis y axis)\n'
            '   1920x1080     59.98*+  48.00\n')
EXTERNAL = ('HDMI-1 connected 720x1280+1920+32 right (normal left inverted right x axis y axis)\n'
            '   custom-720p     60.00+  59.94*\n'
            '   1024x768        60.00\n')
DISABLED = EXTERNAL.replace('720x1280+1920+32 right ', '').replace('59.94*', '59.94')
UNPLUGGED = 'HDMI-1 disconnected (normal left inverted right x axis y axis)\n'
PORTRAIT = dict(mode='custom-720p', rate='59.94', position='1920x32', rotation='right', primary=False)


def main():
    # Identical timings do not make two connectors interchangeable.
    before = INTERNAL + 'HDMI-1 connected 1920x1080+1920+0 (normal left inverted right x axis y axis)\n'
    after = before.replace('connected primary', 'connected', 1).replace('HDMI-1 connected', 'HDMI-1 connected primary', 1)
    assert display_layout.primary_geometry(before) == ('eDP-1', (0, 0, 1920, 1080))
    assert display_layout.primary_geometry(after) == ('HDMI-1', (1920, 0, 1920, 1080))
    clone = INTERNAL + 'HDMI-1 connected 1280x800+0+0 (normal left inverted right x axis y axis)\n'
    with patch.object(display_layout, 'query', return_value=clone), \
            patch.object(display_layout, 'configure', return_value=True) as configure:
        assert display_layout.separate_default_clone({})
        assert configure.call_args.args[1] == [
            'xrandr', '--output', 'eDP-1', '--pos', '0x0', '--primary',
            '--output', 'HDMI-1', '--pos', '1920x0',
        ]
    with tempfile.TemporaryDirectory() as directory, patch.dict(
            'os.environ', XDG_CONFIG_HOME=directory):
        with patch.object(display_layout, 'query', return_value=INTERNAL + EXTERNAL):
            assert display_layout.save({})
        assert display_layout.layouts()[0]['HDMI-1'] == PORTRAIT
        with patch.object(display_layout, 'query', return_value=INTERNAL + DISABLED), \
                patch.object(subprocess, 'run') as run:
            assert display_layout.apply({})
            assert run.call_args.args[0] == [
                'xrandr', '--output', 'HDMI-1', '--mode', 'custom-720p',
                '--pos', '1920x32', '--rotate', 'right', '--rate', '59.94',
            ]

        assert display_layout.remember(display_layout.snapshot(INTERNAL + DISABLED)[0])
        assert display_layout.remember(display_layout.snapshot(INTERNAL + UNPLUGGED)[0])
        assert len(display_layout.layouts()) == 2
        assert next(entry for entry in display_layout.layouts() if 'HDMI-1' in entry)['HDMI-1'] is None
        target = display_layout.path()
        assert target.stat().st_mode & 0o777 == 0o600
        saved_at = target.stat().st_mtime_ns
        with patch.object(display_layout, 'query', return_value=INTERNAL + DISABLED), \
                patch.object(subprocess, 'run') as run:
            assert display_layout.save({})
            assert target.stat().st_mtime_ns == saved_at
            assert not display_layout.apply({})
            run.assert_not_called()
        with patch.object(display_layout, 'query', return_value=INTERNAL + EXTERNAL), \
                patch.object(subprocess, 'run') as run:
            assert display_layout.apply({})
            assert run.call_args.args[0] == ['xrandr', '--output', 'HDMI-1', '--off']

        assert not display_layout.remember({'eDP-1': None})
        target.write_text(json.dumps({'layouts': [{'eDP-1': None}]}))
        with patch.object(display_layout, 'query', return_value=INTERNAL), \
                patch.object(subprocess, 'run') as run:
            assert not display_layout.apply({})
            run.assert_not_called()

        target.unlink()
        target.with_name('display.json').write_text(json.dumps({'outputs': {'HDMI-1': {
            **PORTRAIT, 'primary': True,
        }}}))
        with patch.object(display_layout, 'query', return_value=INTERNAL + EXTERNAL), \
                patch.object(subprocess, 'run') as run:
            assert display_layout.apply({})
            assert run.call_args.args[0] == ['xrandr', '--output', 'HDMI-1', '--primary']
            run.reset_mock()
            assert not display_layout.apply({}, legacy=False)
            run.assert_not_called()
        internal_off = INTERNAL.replace(' primary 1920x1080+0+0', '')
        with patch.object(display_layout, 'query', return_value=internal_off + EXTERNAL), \
                patch.object(subprocess, 'run') as run:
            assert display_layout.set_primary({}, display_layout.read({}))
            assert run.call_args.args[0] == ['xrandr', '--output', 'HDMI-1', '--primary']
        with patch.object(display_layout, 'LOGIN_LAYOUTS', Path(directory) / 'login'):
            login = display_layout.login_layout(os.getuid())
            login.parent.mkdir(parents=True)
            assert display_layout.remember(display_layout.snapshot(INTERNAL + DISABLED)[0])
            assert login.stat().st_mode & 0o777 == 0o644
            with patch.object(display_layout, 'query', return_value=INTERNAL + EXTERNAL), \
                    patch.object(subprocess, 'run') as run:
                assert display_layout.apply({}, legacy=False, login_uid=os.getuid())
                assert run.call_args.args[0] == ['xrandr', '--output', 'HDMI-1', '--off']
    print('PASS: active mode, rotation, refresh, connected disabled outputs, topology and legacy layout')


if __name__ == '__main__':
    main()
