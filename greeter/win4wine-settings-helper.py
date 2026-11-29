#!/usr/bin/env python3
"""Apply win4wine system settings as root, for the settings surfaces.

win4wine's system settings live in root-owned stores (the greeter's
JSON today; other system stores join the table below as their
surfaces arrive). A session process cannot write them, so it asks
this helper through pkexec (org.win4wine.settings). The helper is
deliberately not a file writer: it takes one JSON request on stdin,

    {"store": "win2k-greeter", "values": {"ctrl_alt_del": true}}

validates the store, the keys and the value types against the table,
and applies the change through the store's own module (w2kconfig for
the greeter). Anything else -- an unknown store, an unknown key, a
wrong type, a corrupt store file -- is refused with a nonzero exit
and a message, and nothing is written.

A store file that does not exist is refused too: creating one is
install.sh's work, with the full key set; a partial file written
here would read as a broken install to the greeter.
"""
import json
import os
from pathlib import Path
import pwd
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
import w2kconfig
import win4wine_autologin

# The settings this helper may touch. Each key names its JSON type
# (or a tuple of types); a request may only set listed keys of a
# listed store. A store either names a JSON 'module' with the
# load/save discipline, or an 'apply' callable for a store whose
# lifecycle differs (the autologin snippet is created and removed,
# never edited in place).
STORES = {
    'win2k-greeter': {
        'path': Path('/etc/win4wine/win2k-greeter.json'),
        'path_env': 'WIN4WINE_GREETER_CONFIG',
        'keys': {'ctrl_alt_del': bool, 'tagline': (str, list, type(None))},
        'module': w2kconfig,
    },
    'plymouth': {'keys': {'style': str}, 'apply': None},
    'lightdm-autologin': {
        'keys': {'user': (str, type(None)),
                 'prefix': (str, type(None))},
        'apply': None,  # apply_autologin, below
    },
}


def caller_uid():
    """Who invoked the helper: PKEXEC_UID under pkexec, else the
    real uid (direct runs, as in tests)."""
    raw = os.environ.get('PKEXEC_UID')
    if raw is not None:
        try:
            return int(raw)
        except ValueError:
            fail('bad PKEXEC_UID')
    return os.getuid()


def apply_autologin(values):
    """The managed snippet grants autologin. Removing it revokes the grant."""
    user = values.get('user')
    prefix = values.get('prefix')
    try:
        if user is None:
            if prefix is not None:
                fail('prefix without a user makes no sense')
            with win4wine_autologin.locked():
                win4wine_autologin.apply(None)
            return
        try:
            account = pwd.getpwnam(user)
        except KeyError:
            fail(f'no such account: {user}')
        if account.pw_uid != caller_uid():
            fail('autologin can only be enabled for the caller\'s '
                 'own account')
        if account.pw_uid < 1000:
            fail('system accounts cannot be auto-logged-in')
        if prefix is None:
            fail('enabling autologin needs the prefix')
        snippet = win4wine_autologin.render(account.pw_name, account.pw_uid, prefix)
        if not win4wine_autologin.check_account_prefix(account, prefix):
            fail('the prefix must be a win2k prefix in the '
                 'account\'s home')
        with win4wine_autologin.locked():
            win4wine_autologin.apply(snippet)
    except (OSError, win4wine_autologin.AutologinError) as e:
        fail(str(e), 1)


STORES['lightdm-autologin']['apply'] = apply_autologin


def apply_plymouth(values):
    # Only an installed local theme from the fixed table may be selected.
    program = w2kconfig.plymouth_program()
    theme = w2kconfig.available_boot_styles().get(values.get('style'))
    if not theme or not program:
        fail('the requested Plymouth theme is not installed', 1)
    try:
        current = subprocess.check_output([program], text=True).strip()
        if current == theme:
            return
        result = subprocess.run([program, '-R', theme], check=False)
        if result.returncode != 0:
            if current and not current.startswith('-'):
                subprocess.run([program, current], check=False)
            fail('could not rebuild the boot image', 1)
    except (OSError, subprocess.SubprocessError) as error:
        fail(str(error), 1)


STORES['plymouth']['apply'] = apply_plymouth


def fail(message, code=2):
    print(f'win4wine-settings-helper: {message}', file=sys.stderr)
    raise SystemExit(code)


def main():
    try:
        request = json.load(sys.stdin)
    except ValueError as e:
        fail(f'bad request: {e}')
    if not isinstance(request, dict):
        fail('request is not an object')
    store_name = request.get('store')
    values = request.get('values')
    if not isinstance(store_name, str):
        fail('store is not a name')
    store = STORES.get(store_name)
    if store is None:
        fail(f'unknown store {store_name!r}')
    if not isinstance(values, dict) or not values:
        fail('values is not a non-empty object')
    for key, value in values.items():
        kind = store['keys'].get(key)
        if kind is None:
            fail(f'store {store_name} has no setting {key!r}')
        kinds = kind if isinstance(kind, tuple) else (kind,)
        if type(value) not in kinds:
            fail(f'{key} must be one of '
                 f'{[k.__name__ for k in kinds]}')
        if key == 'tagline' and not w2kconfig.valid_tagline(value):
            fail('invalid tagline or formatting')
    if store.get('apply') is not None:
        store['apply'](values)
        print(json.dumps({'ok': True, 'store': store_name,
                          'applied': values}))
        return
    path = Path(os.environ.get(store['path_env'], store['path']))
    if not path.is_file():
        fail(f'{path} does not exist; the store is created at install '
             'time, not by a settings change', 1)
    module = store['module']
    try:
        module.update(path, values)
    except module.ConfigError as e:
        fail(str(e), 1)
    except OSError as e:
        fail(f'{path}: {e}', 1)
    print(json.dumps({'ok': True, 'store': store_name,
                      'applied': values}))


if __name__ == '__main__':
    main()
