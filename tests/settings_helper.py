#!/usr/bin/env python3
"""Checks for the settings helper, the greeter sync and the
autologin reconcile (H52 phases 1-2, H66).

Run: python3 tests/settings_helper.py (no root, no Wine needed).
The helper runs as a subprocess against temporary stores; the
sync runs against a stand-in wine and a stand-in pkexec.
"""
import importlib.util
import json
import os
from pathlib import Path
import pwd
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'session'))
sys.path.insert(0, str(ROOT / 'greeter'))
import greeter_sync
import w2kconfig
import win4wine_autologin

spec = importlib.util.spec_from_file_location(
    'reconcile', ROOT / 'greeter/win4wine-autologin-reconcile.py')
reconcile = importlib.util.module_from_spec(spec)
spec.loader.exec_module(reconcile)

checks = 0


def check(label, condition):
    global checks
    checks += 1
    if not condition:
        raise SystemExit(f'FAIL: {label}')
    print(f'ok: {label}')


HELPER = ROOT / 'greeter/win4wine-settings-helper.py'
ME = pwd.getpwuid(os.getuid()).pw_name


def run_helper(env_extra, request):
    env = dict(os.environ, **env_extra)
    return subprocess.run([sys.executable, str(HELPER)],
                          input=json.dumps(request), env=env,
                          capture_output=True, text=True)


# --- the greeter JSON store -------------------------------------

check('greeter: media determines default tagline and formatting',
      w2kconfig.tagline_runs(None, 'A <B>test</B> <i>label</i>') ==
      (('A ', False, False), ('test', True, False), (' ', False, False), ('label', False, True)))
check('greeter: configured plain text and hiding override the media',
      w2kconfig.tagline_runs('<B>custom</B>', 'media') == (('<B>custom</B>', False, False),)
      and w2kconfig.tagline_runs([], 'media') == ())

with tempfile.TemporaryDirectory() as td:
    path = Path(td) / 'win2k-greeter.json'
    path.write_text('{"assets": "/x/win2k", "lang": "ja", '
                    '"ctrl_alt_del": false, "fallback": "g"}\n')
    env = {'WIN4WINE_GREETER_CONFIG': str(path)}

    r = run_helper(env, {'store': 'win2k-greeter',
                         'values': {'ctrl_alt_del': True}})
    check('greeter: valid request exits 0', r.returncode == 0)
    check('greeter: value applied, others preserved',
          json.loads(path.read_text()) ==
          {'assets': '/x/win2k', 'lang': 'ja', 'ctrl_alt_del': True,
           'fallback': 'g'})

    runs = [{'text': 'NT 技術　', 'bold': True}, {'text': 'Technology', 'italic': True}]
    r = run_helper(env, {'store': 'win2k-greeter', 'values': {'tagline': runs}})
    settings = json.loads(path.read_text())
    check('greeter: formatted tagline saves with existing settings',
          r.returncode == 0 and settings['tagline'] == runs and settings['ctrl_alt_del'] is True)

    before = path.read_bytes()
    for label, request in (
            ('unknown store', {'store': 'nope',
                               'values': {'ctrl_alt_del': True}}),
            ('unknown key', {'store': 'win2k-greeter',
                             'values': {'assets': '/evil'}}),
            ('wrong type', {'store': 'win2k-greeter',
                            'values': {'ctrl_alt_del': 1}}),
            ('wrong formatting type', {'store': 'win2k-greeter',
                                       'values': {'tagline': [{'text': 'NT', 'bold': 1}]}}),
            ('newline in tagline', {'store': 'win2k-greeter',
                                    'values': {'tagline': 'line\nline'}}),
            ('empty values', {'store': 'win2k-greeter',
                              'values': {}}),
            ('not an object', ['win2k-greeter'])):
        r = run_helper(env, request)
        check(f'greeter: {label} refused',
              r.returncode != 0 and r.stderr != '')
    check('greeter: refusals wrote nothing',
          path.read_bytes() == before)

    missing = Path(td) / 'absent.json'
    r = run_helper({'WIN4WINE_GREETER_CONFIG': str(missing)},
                   {'store': 'win2k-greeter',
                    'values': {'ctrl_alt_del': True}})
    check('greeter: missing store refused', r.returncode != 0)
    check('greeter: missing store not created', not missing.exists())

    path.write_text('{broken')
    before = path.read_bytes()
    r = run_helper(env, {'store': 'win2k-greeter',
                         'values': {'ctrl_alt_del': True}})
    check('greeter: corrupt store refused', r.returncode != 0)
    check('greeter: corrupt store untouched',
          path.read_bytes() == before)

# --- the autologin store -----------------------------------------

with tempfile.TemporaryDirectory() as td, \
        tempfile.TemporaryDirectory(dir=Path.home()) as home_td:
    td = Path(td)
    snippet = td / '96-win4wine-autologin.conf'
    env = {'WIN4WINE_AUTOLOGIN_SNIPPET': str(snippet)}
    prefix = Path(home_td) / 'prefix-win2k'
    prefix.mkdir()
    (prefix / 'win2k-shell.json').write_text('{}')

    if os.getuid() >= 1000:
        # The full subprocess path needs a real non-system account
        # (this VM runs as root; fedora runs it in full).
        r = run_helper(env, {'store': 'lightdm-autologin',
                             'values': {'user': ME,
                                        'prefix': str(prefix)}})
        check('autologin: enable exits 0', r.returncode == 0)
        text = snippet.read_text()
        check('autologin: snippet carries marker, user, session, '
              'timeout',
              text.startswith('# win4wine managed autologin')
              and f'autologin-user={ME}\n' in text
              and 'autologin-session=win2k-shell\n' in text
              and 'autologin-user-timeout=0\n' in text)
        check('autologin: authorization recorded in the snippet',
              win4wine_autologin.authorization(text) == (ME, os.getuid(), str(prefix)))
        r = run_helper(env, {'store': 'lightdm-autologin',
                             'values': {'user': None}})
        check('autologin: disable exits 0', r.returncode == 0)
        check('autologin: disable removed the snippet',
              not snippet.exists())

    # The same apply logic at module level, with a fake account, so
    # the identity checks and the snippet lifecycle are covered in
    # every environment.
    spec2 = importlib.util.spec_from_file_location(
        'settings_helper', HELPER)
    helper = importlib.util.module_from_spec(spec2)
    spec2.loader.exec_module(helper)
    fake = pwd.struct_passwd((ME + '-fake', 'x', 1000, 1000, '',
                              str(Path(home_td)), '/bin/sh'))
    real_getpwnam = pwd.getpwnam
    helper.pwd.getpwnam = lambda name: fake
    helper.caller_uid = lambda: 1000
    # The actual registry reader is exercised separately below.
    check_account_prefix = win4wine_autologin.check_account_prefix
    win4wine_autologin.check_account_prefix = lambda *args, **kwargs: True
    for key, value in env.items():
        os.environ[key] = value
    try:
        snippet.write_text('[Seat:*]\nautologin-user=admin\n')
        try:
            helper.apply_autologin({'user': fake.pw_name,
                                    'prefix': str(prefix)})
            blocked = False
        except SystemExit:
            blocked = True
        check('autologin: unmanaged file blocks enable (module)',
              blocked)
        check('autologin: unmanaged file intact (module)',
              snippet.read_text()
              == '[Seat:*]\nautologin-user=admin\n')
        snippet.unlink()
        helper.apply_autologin({'user': fake.pw_name,
                                'prefix': str(prefix)})
        check('autologin: enable writes a complete grant',
              win4wine_autologin.authorization(snippet.read_text()) ==
              (fake.pw_name, fake.pw_uid, str(prefix)))
        helper.apply_autologin({'user': None})
        check('autologin: disable removes the snippet (module)',
              not snippet.exists())
        legacy = td / 'autologin.json'
        legacy.write_text(json.dumps({'account': fake.pw_name, 'uid': fake.pw_uid,
                                      'prefix': str(prefix)}))
        with patch.dict(os.environ, {'WIN4WINE_AUTOLOGIN_BINDING': str(legacy)}), \
                patch.object(win4wine_autologin, 'check_account_prefix') as reader:
            reconcile.main()
        check('reconcile: an old binding cannot resurrect a revoked grant',
              not snippet.exists() and not reader.called)

        text = win4wine_autologin.render(fake.pw_name, fake.pw_uid, str(prefix))
        snippet.write_text(text)
        reconcile.main()
        check('reconcile: a valid grant is restored', snippet.read_text() == text)
        snippet.write_text(text)
        with patch.object(win4wine_autologin, 'check_account_prefix', return_value=False):
            reconcile.main()
        check('reconcile: a failed registry check revokes the grant', not snippet.exists())
        snippet.write_text(text + 'autologin-user=other\n')
        reconcile.main()
        check('reconcile: a modified managed grant is revoked', not snippet.exists())
    finally:
        helper.pwd.getpwnam = real_getpwnam
        win4wine_autologin.check_account_prefix = check_account_prefix
        for key in env:
            del os.environ[key]
        snippet.unlink(missing_ok=True)

    for label, values in (
            ('another account', {'user': 'root',
                                 'prefix': str(prefix)}),
            ('unknown account', {'user': 'w4w-no-such-user',
                                 'prefix': str(prefix)}),
            ('prefix outside home', {'user': ME,
                                     'prefix': str(td)}),
            ('prefix without marker', {'user': ME,
                                       'prefix': str(home_td)}),
            ('no prefix', {'user': ME})):
        r = run_helper(env, {'store': 'lightdm-autologin',
                             'values': values})
        check(f'autologin: {label} refused', r.returncode != 0)
    check('autologin: refusals left no snippet',
          not snippet.exists())

    snippet.write_text('[Seat:*]\nautologin-user=admin\n')
    r = run_helper(env, {'store': 'lightdm-autologin',
                         'values': {'user': ME,
                                    'prefix': str(prefix)}})
    check('autologin: unmanaged file blocks enable',
          r.returncode != 0)
    r = run_helper(env, {'store': 'lightdm-autologin',
                         'values': {'user': None}})
    check('autologin: unmanaged file blocks disable',
          r.returncode != 0)
    check('autologin: unmanaged file intact',
          snippet.read_text() == '[Seat:*]\nautologin-user=admin\n')

# --- the registry parsing and the value mapping ------------------

KEY_OUT = (b'\r\nHKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\'
           b'Windows NT\\CurrentVersion\\Winlogon\r\n'
           b'    AutoAdminLogon    REG_SZ    1\r\n'
           b'    DefaultUserName    REG_SZ    testuser\r\n'
           b'    DisableCAD    REG_DWORD    0x0\r\n'
           b'reg: \x8e\x77\x82\xb3\r\n')
values = greeter_sync.parse_winlogon(KEY_OUT)
check('parser reads the whole key',
      values == {'AutoAdminLogon': '1', 'DefaultUserName': 'testuser',
                 'DisableCAD': 0})
check('CAD: DisableCAD 0 -> required',
      greeter_sync.desired_ctrl_alt_del(values) is True)
check('CAD: DisableCAD 1 -> not required',
      greeter_sync.desired_ctrl_alt_del({'DisableCAD': 1}) is False)
check('CAD: absent -> not required',
      greeter_sync.desired_ctrl_alt_del({}) is False)
check('autologon: exact "1" enables',
      greeter_sync.autologon_enabled(values) is True)
check('autologon: "0" does not',
      greeter_sync.autologon_enabled({'AutoAdminLogon': '0'})
      is False)
check('autologon: absent does not',
      greeter_sync.autologon_enabled({}) is False)
check('autologon: DWORD 1 does not (the applet writes REG_SZ)',
      greeter_sync.autologon_enabled({'AutoAdminLogon': 1}) is False)

# --- the reconcile's system.reg reading ---------------------------

SEC32 = ('[Software\\\\Wow6432Node\\\\Microsoft\\\\Windows NT'
         '\\\\CurrentVersion\\\\Winlogon] 123\n')
SEC64 = ('[Software\\\\Microsoft\\\\Windows NT\\\\CurrentVersion'
         '\\\\Winlogon] 123\n')
check('reconcile: 32-bit "1" enables',
      win4wine_autologin.autologon_in_system_reg(
          SEC32 + '"AutoAdminLogon"="1"\n') is True)
check('reconcile: 64-bit "1" alone does not',
      win4wine_autologin.autologon_in_system_reg(
          SEC64 + '"AutoAdminLogon"="1"\n') is False)
check('reconcile: 32-bit "0" does not',
      win4wine_autologin.autologon_in_system_reg(
          SEC32 + '"AutoAdminLogon"="0"\n') is False)
check('reconcile: a later section does not leak in',
      win4wine_autologin.autologon_in_system_reg(
          SEC32 + '"Something"="x"\n[Other\\\\Key] 1\n'
          '"AutoAdminLogon"="1"\n') is False)

with tempfile.TemporaryDirectory() as td:
    home = Path(td)
    prefix = home / 'prefix-win2k'
    prefix.mkdir()
    (prefix / 'win2k-shell.json').write_text('{}')
    registry = prefix / 'system.reg'
    registry.write_text(SEC32 + '"AutoAdminLogon"="1"\n')
    check('reconcile: reads an ordinary registry belonging to the account',
          win4wine_autologin.check_prefix(home, prefix, registry=True))
    saved = home / 'saved.reg'
    registry.rename(saved)
    registry.symlink_to(saved)
    check('reconcile: refuses symlinks',
          not win4wine_autologin.check_prefix(home, prefix, registry=True))
    registry.unlink()
    os.mkfifo(registry)
    check('reconcile: refuses a pipe without blocking',
          not win4wine_autologin.check_prefix(home, prefix, registry=True))
    try:
        win4wine_autologin.render('test', 1000, str(prefix) + '\n[Seat:*]')
        blocked = False
    except win4wine_autologin.AutologinError:
        blocked = True
    check('autologin: refuses a line break in the prefix', blocked)

# --- the sync end to end, with stand-in wine and pkexec -----------

with tempfile.TemporaryDirectory() as td:
    td = Path(td)
    config = td / 'win2k-greeter.json'
    config.write_text('{"assets": "/x/win2k", '
                      '"ctrl_alt_del": false}\n')
    snippet = td / 'snippet.conf'
    seen = td / 'seen'
    seen.mkdir()
    fakebin = td / 'bin'
    fakebin.mkdir()
    (fakebin / 'wine').write_text(
        '#!/bin/sh\ncat "$FAKE_WINE_OUT"\n')
    (fakebin / 'pkexec').write_text(
        '#!/bin/sh\n'
        'n=$(ls ' + str(seen) + ' | wc -l)\n'
        'cat > ' + str(seen) + '/$n.json\n'
        'exit 0\n')
    for f in ('wine', 'pkexec'):
        (fakebin / f).chmod(0o755)
    keyout = td / 'keyout.bin'
    os.environ['WIN4WINE_GREETER_CONFIG'] = str(config)
    os.environ['WIN4WINE_SETTINGS_HELPER'] = str(HELPER)
    os.environ['WIN4WINE_AUTOLOGIN_SNIPPET'] = str(snippet)
    os.environ['FAKE_WINE_OUT'] = str(keyout)
    os.environ['PATH'] = f'{fakebin}:{os.environ["PATH"]}'
    env = dict(os.environ)
    prefix = td / 'prefix'

    def run_sync():
        for f in seen.iterdir():
            f.unlink()
        greeter_sync.sync(prefix, fakebin / 'wine', env)
        return [json.loads(f.read_text())
                for f in sorted(seen.iterdir())]

    # CAD on + autologon on: two requests.
    keyout.write_bytes(KEY_OUT)
    requests = run_sync()
    check('sync: CAD request sent',
          {'store': 'win2k-greeter',
           'values': {'ctrl_alt_del': True}} in requests)
    check('sync: autologon request sent',
          {'store': 'lightdm-autologin',
           'values': {'user': ME, 'prefix': str(prefix)}}
          in requests)

    # CAD already mirrored and the snippet already ours for this
    # account and prefix: nothing is sent (no prompt at logon).
    config.write_text('{"assets": "/x/win2k", '
                      '"ctrl_alt_del": true}\n')
    snippet.write_text(win4wine_autologin.render(
        ME, os.getuid(), str(prefix)))
    check('sync: in-sync state sends nothing', run_sync() == [])

    # Autologon off with our snippet present: exactly the revoke.
    keyout.write_bytes(b'    DisableCAD    REG_DWORD    0x0\r\n')
    requests = run_sync()
    check('sync: revoke sent when disabled',
          requests == [{'store': 'lightdm-autologin',
                        'values': {'user': None}}])

    # Read failure (fake wine exits 1) with our snippet present:
    # fail closed -- the same revoke, and no CAD guess.
    (fakebin / 'wine').write_text('#!/bin/sh\nexit 1\n')
    requests = run_sync()
    check('sync: read failure revokes and sends no CAD request',
          requests == [{'store': 'lightdm-autologin',
                        'values': {'user': None}}])

    # Read failure with no snippet: nothing to revoke, no calls.
    snippet.unlink()
    check('sync: read failure without a snippet sends nothing',
          run_sync() == [])

print(f'{checks} checks passed')
