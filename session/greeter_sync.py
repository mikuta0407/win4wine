#!/usr/bin/env python3
"""Carry the prefix's logon settings to the host's logon machinery.

On genuine Windows 2000 these settings live in HKLM Winlogon and
winlogon itself reads them. Here the genuine applets still write
the prefix's registry -- that stays the settings' home -- and two
host components read other stores, so at session start the
supervisor mirrors the values across through the settings helper
(pkexec; greeter/win4wine-settings-helper.py):

- DisableCAD -> the drawn greeter's JSON (ctrl_alt_del). Takes
  effect at the next logon, exactly when winlogon would have
  applied it. An unreadable registry skips the mirror: the greeter
  keeps its previous value.
- AutoAdminLogon -> LightDM's autologin snippet (the helper's
  lightdm-autologin store), bound to this session's own Linux
  account and prefix. Takes effect at the next LightDM start.
  This one is an authorization, so it fails closed: a value that
  is absent, different, or unreadable revokes the managed snippet
  rather than preserving it. A boot-time reconcile
  (greeter/win4wine-autologin-reconcile.py) re-derives the same
  state before LightDM starts, so a change followed by a power
  loss is still honoured at the next boot.

Failures are reported on stderr and never block the session.
"""
import json
import os
from pathlib import Path
import pwd
import re
import shutil
import subprocess
import sys

HELPER = Path('/usr/local/lib/win4wine/win4wine-settings-helper')
GREETER_CONFIG = Path('/etc/win4wine/win2k-greeter.json')
WINLOGON = r'HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion\Winlogon'
# The autologin snippet's path and marker are the file-format
# contract of greeter/win4wine_autologin.py; the sync only reads
# them (to decide whether a helper call is needed at all).
AUTOLOGIN_SNIPPET = Path('/etc/lightdm/lightdm.conf.d/'
                         '96-win4wine-autologin.conf')
AUTOLOGIN_MARKER = '# win4wine managed autologin'


def current_autologon():
    path = Path(os.environ.get('WIN4WINE_AUTOLOGIN_SNIPPET',
                               AUTOLOGIN_SNIPPET))
    try:
        return path.read_text(errors='replace')
    except OSError:
        return None


def log(message):
    print(f'greeter-sync: {message}', file=sys.stderr, flush=True)


def parse_winlogon(stdout):
    """The Winlogon key's values from `wine reg query` output
    (bytes; the surrounding messages are localized). Returns a dict
    of name -> value for REG_SZ and REG_DWORD lines."""
    values = {}
    for line in stdout.splitlines():
        match = re.match(
            rb'\s+(\S+)\s+REG_(SZ|DWORD)\s+(.+?)\s*$', line)
        if not match:
            continue
        name = match.group(1).decode('ascii', errors='replace')
        raw = match.group(3)
        if match.group(2) == b'DWORD':
            try:
                values[name] = int(raw, 16)
            except ValueError:
                pass
        else:
            values[name] = raw.decode('utf-8', errors='replace')
    return values


def read_winlogon(prefix, wine, env):
    """The prefix's Winlogon values (32-bit view: the genuine
    applets are 32-bit), or None when the read itself failed --
    callers must not mistake that for 'values absent'."""
    try:
        result = subprocess.run(
            [str(wine), 'reg', 'query', WINLOGON, '/reg:32'],
            env=env, capture_output=True, timeout=60)
    except (OSError, subprocess.TimeoutExpired) as e:
        log(f'cannot read the Winlogon key: {e}')
        return None
    if result.returncode != 0:
        log('cannot read the Winlogon key: reg query failed')
        return None
    return parse_winlogon(result.stdout)


def desired_ctrl_alt_del(values):
    """DisableCAD 0 requires the key sequence; 1 and an absent
    value (the genuine default) do not."""
    return values.get('DisableCAD') == 0


def autologon_enabled(values):
    """Only the exact REG_SZ "1" the applet writes enables it."""
    return values.get('AutoAdminLogon') == '1'


def current_ctrl_alt_del(path):
    """The greeter file's current value, or None when the file is
    missing or unreadable (the helper will judge it then)."""
    try:
        config = json.loads(Path(path).read_text())
    except (OSError, ValueError):
        return None
    if not isinstance(config, dict):
        return None
    return bool(config.get('ctrl_alt_del', False))


def ask_helper(helper, env, request):
    """Run one request through pkexec. Returns True on success."""
    result = subprocess.run(['pkexec', str(helper)],
                            input=json.dumps(request), env=env,
                            capture_output=True, text=True,
                            timeout=120)
    if result.returncode != 0:
        log(f'settings helper refused: {result.stderr.strip()}')
        return False
    return True


def sync(prefix, wine, env):
    try:
        _sync(prefix, wine, env)
    except Exception as e:  # a settings mirror never blocks a logon
        log(f'failed: {e}')


def _sync(prefix, wine, env):
    config_path = Path(os.environ.get('WIN4WINE_GREETER_CONFIG',
                                      GREETER_CONFIG))
    helper = Path(os.environ.get('WIN4WINE_SETTINGS_HELPER', HELPER))
    values = read_winlogon(prefix, wine, env)
    usable = helper.is_file() and shutil.which('pkexec')
    if not usable:
        log('the settings helper is not installed; logon settings '
            'are not mirrored')
        return

    # Ctrl+Alt+Del: a display preference; skip on an unreadable
    # registry rather than guessing.
    if values is not None:
        desired = desired_ctrl_alt_del(values)
        if current_ctrl_alt_del(config_path) != desired:
            if ask_helper(helper, env,
                          {'store': 'win2k-greeter',
                           'values': {'ctrl_alt_del': desired}}):
                log('Ctrl+Alt+Del at logon is now '
                    f'{"required" if desired else "not required"}')

    # Automatic logon: an authorization; anything but a positively
    # read "enabled" revokes the managed snippet (the helper only
    # ever removes a file carrying win4wine's marker). The helper
    # is only called when the state actually has to change, so a
    # session start with nothing to do never prompts.
    account = pwd.getpwuid(os.getuid()).pw_name
    snippet = current_autologon()
    managed = (snippet is not None and snippet.startswith(AUTOLOGIN_MARKER + ': '))
    if values is not None and autologon_enabled(values):
        first = snippet.splitlines()[0] if managed else ''
        expected = f'{AUTOLOGIN_MARKER}: account={account} uid={os.getuid()} prefix={prefix}'
        if first != expected:
            request = {'store': 'lightdm-autologin',
                       'values': {'user': account,
                                  'prefix': str(prefix)}}
            if ask_helper(helper, env, request):
                log(f'automatic logon for {account} will take '
                    'effect at the next LightDM start')
    elif managed:
        if values is None:
            log('the Winlogon key could not be read; revoking '
                'managed autologon (fail closed)')
        ask_helper(helper, env, {'store': 'lightdm-autologin',
                                 'values': {'user': None}})
