#!/usr/bin/env python3
"""greeter/permission.c draws the permission prompt as the Python version
(greeter/permission.py) does: the dialog's states in each look, session
language and DPI setting, compared pixel for pixel.

    tests/permission_render.py ASSETS...

ASSETS are the shells' extracted files (extract/extract.py's for XP). It runs
.local/bridge/xp-permission --preview (bridge-wm/build.sh), or
$WIN4WINE_XP_PERMISSION, and needs python3-gi with Pango and cairo. Differing
images are kept in .local/permission-render/ for a look.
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
PROGRAM = os.environ.get('WIN4WINE_XP_PERMISSION', str(ROOT / '.local/bridge/xp-permission'))
DPIS = (96, 120, 144)
REQUESTS = {
    'plain': {'cookie': 'c', 'message': 'Authentication is required to start ‘bluetooth.service’.',
              'action': 'Manage system services or other units', 'program': 'systemctl',
              'users': [{'uid': 1000, 'name': 'anna', 'fullname': ''}, {'uid': 1001, 'name': 'ben', 'fullname': ''}]},
    'long': {'cookie': 'c', 'message': 'ユーザー アカウントを変更するには認証が必要です ' * 6 + '<b>markup</b> &amp; ' + 'W' * 80,
             'action': 'XP の [ユーザー アカウント] からユーザー アカウントを変更します ' * 3, 'program': 'User Accounts',
             'users': [{'uid': 1000, 'name': 'a-very-long-user-name-' * 4, 'fullname': ''}]},
    'odd': {'cookie': 'c', 'message': 'right‮to-left\nand\ta\x1b[31m control', 'action': 5, 'program': '',
            'users': [{'uid': 1, 'name': 'ユーザー', 'fullname': ''}]},
}
STATES = {
    'new': {},
    'typed': {'password': 'secret pw'},
    'long-password': {'password': 'x' * 60, 'caret': False},
    'not-ready': {'ready': False, 'password': 'abc'},
    'error': {'error': 'The password is not correct. Try again.', 'hover': 'ok'},
    'error-ja': {'error': 'パスワードが正しくありません。もう一度入力してください。' * 2, 'hover': 'cancel', 'pressed': 'cancel'},
    'checking': {'checking': True, 'password': 'abcdef', 'hover': 'ok', 'pressed': 'ok'},
    'user': {'user': 1, 'hover': 'user'},
    'user-pressed': {'hover': 'user', 'pressed': 'user'},
    'ok-pressed': {'hover': 'ok', 'pressed': 'ok', 'password': 'p'},
    'pressed-elsewhere': {'hover': 'cancel', 'pressed': 'ok'},
    'close': {'hover': 'close', 'pressed': 'close'},
}


def python_preview(permission, assets, request, state, dpi, path):
    dialog = permission.dialog(assets, dpi)
    prompt = permission.Prompt(permission.Request(json.dumps(request).encode() + b'\n'), dialog.layout)
    prompt.ready = True
    for name, value in state.items():
        if name == 'user':
            prompt.user = min(value, len(prompt.request.users) - 1)
        elif name == 'checking':
            prompt.checking = object() if value else None
        else:
            setattr(prompt, name, value)
    dialog.preview(prompt, path)


def compare(a, b):
    """(differing pixels, largest difference) of two PNG files."""
    one, two = (cairo.ImageSurface.create_from_png(str(p)) for p in (a, b))
    if (one.get_width(), one.get_height()) != (two.get_width(), two.get_height()):
        return -1, 255
    da, db = bytes(one.get_data()), bytes(two.get_data())
    if da == db:
        return 0, 0
    count = largest = 0
    for i in range(0, len(da), 4):
        if da[i:i + 3] != db[i:i + 3]:
            count += 1
            largest = max(largest, max(abs(p - q) for p, q in zip(da[i:i + 3], db[i:i + 3])))
    return count, largest


def one(root, language):
    """One look and language: fontconfig and FreeType are set up once in a process."""
    assert os.environ['LANG'].startswith(language), 'the language is the process\'s, from its start'
    import permission
    import welcome
    kept = ROOT / '.local/permission-render'
    failures = checks = 0
    with tempfile.TemporaryDirectory() as directory:
        directory = Path(directory)
        os.environ['XDG_CACHE_HOME'] = str(directory / 'cache')
        cache = directory / 'cache/win4wine/welcome'
        if permission.shell_of(root) in ('reactos', 'win7'):
            os.environ['FONTCONFIG_FILE'] = str(welcome.fontconfig(root / 'fonts', cache))
        else:
            welcome.use_fonts(root, cache)
        for request_name, request in REQUESTS.items():
            for state_name, state in STATES.items():
                for dpi in DPIS:
                    if request_name != 'plain' and dpi != 96 and state_name != 'new':
                        continue
                    label = f'{root.name} {language} {dpi} DPI {request_name} {state_name}'
                    python, c = directory / 'python.png', directory / 'c.png'
                    python_preview(permission, root, request, state, dpi, python)
                    done = subprocess.run([PROGRAM, '--assets', str(root), '--dpi', str(dpi), '--preview', str(c),
                                           '--state', json.dumps(state)], input=json.dumps(request) + '\n',
                                          capture_output=True, text=True)
                    checks += 1
                    if done.returncode or done.stdout or not c.exists():
                        print(f'FAIL {label}: {done.stdout.strip()} {done.stderr.strip()}')
                        failures += 1
                        continue
                    count, largest = compare(python, c)
                    c_copy = c.read_bytes()
                    c.unlink()
                    if count:
                        print(f'FAIL {label}: {count} pixels differ (by up to {largest})')
                        failures += 1
                        kept.mkdir(exist_ok=True)
                        stem = label.replace(' ', '-')
                        (kept / f'{stem}-python.png').write_bytes(python.read_bytes())
                        (kept / f'{stem}-c.png').write_bytes(c_copy)
    print(f'permission-render: {root.name} {language}: {checks} pictures, ' +
          ('PASS' if not failures else f'{failures} FAILED'))
    return 1 if failures else 0


def main(arguments):
    if not arguments:
        sys.exit(__doc__)
    if not os.access(PROGRAM, os.X_OK):
        sys.exit(f'{PROGRAM} is not built (bridge-wm/build.sh)')
    if arguments[0] == '--one':
        return one(Path(arguments[1]).resolve(), arguments[2])
    # The session's language is the process's locale from its start: Pango chooses fonts by it.
    codes = [subprocess.run([sys.executable, __file__, '--one', root, language],
                            env={**{n: v for n, v in os.environ.items() if not n.startswith('LC_')},
                                 'LANG': 'ja_JP.UTF-8' if language == 'ja' else 'en_US.UTF-8'}).returncode
             for root in arguments for language in ('en', 'ja')]
    return 1 if any(codes) else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
