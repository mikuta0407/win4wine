#!/usr/bin/env python3
"""Check RandR layout round-tripping and restoring a connected disabled output."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'session'))
import display_layout


def main():
    old = ('eDP-1 connected primary 1920x1080+0+0 (normal left inverted right x axis y axis)\n'
           'HDMI-1 connected 1280x720+1920+0 right (normal left inverted right x axis y axis)\n'
           'DP-1 disconnected (normal left inverted right x axis y axis)\n')
    new = old.replace('1280x720+1920+0 right ', '')
    with tempfile.TemporaryDirectory() as directory, patch.dict(
            'os.environ', XDG_CONFIG_HOME=directory):
        with patch.object(display_layout, 'query', return_value=old):
            assert display_layout.save({})
        stored = json.loads(display_layout.path().read_text())['outputs']
        assert set(stored) == {'eDP-1', 'HDMI-1'}
        assert stored['HDMI-1'] == dict(mode='1280x720', position='1920x0', rotation='right', primary=False)

        with patch.object(display_layout, 'query', return_value=new), patch.object(subprocess, 'run') as run:
            assert display_layout.apply({})
            assert run.call_args.args[0] == [
                'xrandr', '--output', 'eDP-1', '--mode', '1920x1080', '--pos', '0x0',
                '--rotate', 'normal', '--primary', '--output', 'HDMI-1', '--mode', '1280x720',
                '--pos', '1920x0', '--rotate', 'right',
            ]
        with patch.object(display_layout, 'query', return_value=old), patch.object(subprocess, 'run') as run:
            assert not display_layout.apply({})
            run.assert_not_called()
    print('PASS: display layout')


if __name__ == '__main__':
    main()
