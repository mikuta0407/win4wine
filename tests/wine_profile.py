#!/usr/bin/env python3
"""Run under xvfb-run with the common and Win2k Wine installation paths."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('common', type=Path)
    parser.add_argument('win2k', type=Path)
    args = parser.parse_args()
    common = args.common.resolve() / 'bin'
    win2k = args.win2k.resolve() / 'bin'
    env = dict(os.environ, WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=')
    for name in ('WIN4WINE_EXTERNAL_SHELL', 'WIN4WINE_SHELL', 'WINEARCH', 'WINESERVER'):
        env.pop(name, None)

    with tempfile.TemporaryDirectory(prefix='win4wine-profile-') as temp:
        prefix = Path(temp) / 'outside'
        env['WINEPREFIX'] = str(prefix)
        subprocess.run([win2k / 'wine', '--version'], env=env, check=True, timeout=15)
        for settings in ({}, {'WIN4WINE_SHELL': 'win2k'},
                         {'WIN4WINE_EXTERNAL_SHELL': '1'},
                         {'WIN4WINE_EXTERNAL_SHELL': '1', 'WIN4WINE_SHELL': 'win7'},
                         {'WIN4WINE_EXTERNAL_SHELL': '1', 'WIN4WINE_SHELL': 'reactos'}):
            testcase = dict(env, **settings)
            for command in ([win2k / 'wine', 'cmd', '/c', 'echo wrong-profile'],
                            [win2k / 'wineserver', '--version']):
                result = subprocess.run(command, env=testcase, timeout=15, capture_output=True, text=True)
                assert result.returncode and 'Windows 2000 session' in result.stderr, result
                assert not prefix.exists(), prefix

        for name, path, flags in (
            ('common', common, {}),
            ('win2k', win2k, {'WIN4WINE_EXTERNAL_SHELL': '1', 'WIN4WINE_SHELL': 'win2k'}),
        ):
            current = dict(env, WINEPREFIX=str(Path(temp) / name), **flags)
            try:
                result = subprocess.run([path / 'wine', 'cmd', '/c', 'echo profile-ok'], env=current,
                                        capture_output=True, text=True, check=True, timeout=300)
                assert 'profile-ok' in result.stdout, result
            finally:
                subprocess.run([path / 'wineserver', '-w'], env=current, check=True, timeout=60)
    print('PASS: shared Wine works without opt-in and the Win2k runtime requires its own session')


if __name__ == '__main__':
    main()
