#!/usr/bin/env python3
"""Checks for greeter/w2kconfig.py, the win2k greeter settings store.

Run: python3 tests/w2kconfig.py (no greeter, no root needed).
"""
import json
import os
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'greeter'))
import w2kconfig

checks = 0


def check(label, condition):
    global checks
    checks += 1
    if not condition:
        raise SystemExit(f'FAIL: {label}')
    print(f'ok: {label}')


with tempfile.TemporaryDirectory() as td:
    path = Path(td) / 'win2k-greeter.json'

    # A missing file reads as the defaults and reports CAD off.
    config = w2kconfig.load(path)
    check('missing file loads as {}', config == {})
    check('missing key means CAD off', w2kconfig.ctrl_alt_del(config) is False)

    # Setting CAD on a missing file creates it with only that key.
    config = w2kconfig.set_ctrl_alt_del(path, True)
    check('set returns the new settings', config == {'ctrl_alt_del': True})
    check('file created with the key',
          json.loads(path.read_text()) == {'ctrl_alt_del': True})
    check('CAD now on', w2kconfig.ctrl_alt_del(w2kconfig.load(path)) is True)

    # Other keys and their order survive a set, in install.sh's style.
    path.write_text('{"assets": "/x/win2k", "lang": "ja", '
                    '"ctrl_alt_del": false, "fallback": "lightdm-gtk-greeter"}\n')
    mode_before = path.stat().st_mode & 0o777
    w2kconfig.set_ctrl_alt_del(path, True)
    text = path.read_text()
    check('other keys preserved',
          json.loads(text) == {'assets': '/x/win2k', 'lang': 'ja',
                               'ctrl_alt_del': True,
                               'fallback': 'lightdm-gtk-greeter'})
    check('key order preserved',
          list(json.loads(text)) == ['assets', 'lang', 'ctrl_alt_del',
                                     'fallback'])
    check('one-line style with trailing newline',
          text == '{"assets": "/x/win2k", "lang": "ja", '
                  '"ctrl_alt_del": true, "fallback": "lightdm-gtk-greeter"}\n')
    check('file mode preserved', (path.stat().st_mode & 0o777) == mode_before)

    # Turning it back off writes false, not a removed key.
    w2kconfig.set_ctrl_alt_del(path, False)
    check('off writes false',
          json.loads(path.read_text())['ctrl_alt_del'] is False)

    # A corrupt file is an error and stays byte-identical.
    path.write_text('{not json')
    before = path.read_bytes()
    try:
        w2kconfig.set_ctrl_alt_del(path, True)
        raised = None
    except w2kconfig.ConfigError as e:
        raised = e
    check('corrupt file raises ConfigError', raised is not None)
    check('corrupt file untouched', path.read_bytes() == before)
    try:
        w2kconfig.load(path)
        raised = None
    except w2kconfig.ConfigError as e:
        raised = e
    check('load of corrupt file raises too', raised is not None)

    # A non-object JSON document is an error too.
    path.write_text('[1, 2]\n')
    try:
        w2kconfig.load(path)
        raised = None
    except w2kconfig.ConfigError as e:
        raised = e
    check('non-object JSON raises ConfigError', raised is not None)

    # A write into a read-only directory fails loudly, no success.
    # (Root bypasses directory permissions, so this part cannot be
    # exercised as root.)
    if not (hasattr(os, 'geteuid') and os.geteuid() == 0):
        path.write_text('{"ctrl_alt_del": false}\n')
        Path(td).chmod(0o555)
        try:
            w2kconfig.set_ctrl_alt_del(path, True)
            raised = None
        except OSError as e:
            raised = e
        finally:
            Path(td).chmod(0o755)
        check('unwritable directory raises OSError', raised is not None)
        check('failed write left the old value',
              json.loads(path.read_text()) == {'ctrl_alt_del': False})
        check('no temporary file left behind',
              [p.name for p in Path(td).iterdir()] == ['win2k-greeter.json'])
    else:
        print('skip: unwritable-directory checks (running as root)')

print(f'{checks} checks passed')
