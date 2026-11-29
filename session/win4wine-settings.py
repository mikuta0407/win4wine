#!/usr/bin/env python3
"""Win4Wine preferences opened by the Control Panel applet."""

import configparser
import json
import os
from pathlib import Path
import pty
import select
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'greeter'))
import w2kconfig


HELPER = '/usr/local/lib/win4wine/win4wine-settings-helper'


def apply_system_setting(helper, request):
    """Give this applet's pkexec the same dialog used by the session."""
    master, slave = pty.openpty()
    ready, notify = os.pipe()
    agent = bridge = None
    try:
        agent = subprocess.Popen(
            ['setsid', '--ctty', 'pkttyagent', '--process', str(os.getpid()),
             '--notify-fd', str(notify)],
            stdin=slave, stdout=slave, stderr=slave, pass_fds=(notify,),
            env=dict(os.environ, LC_ALL='C'))
        os.close(notify)
        notify = None
        os.close(slave)
        slave = None
        bridge = subprocess.Popen([sys.executable, str(Path(__file__).with_name('polkit_agent.py')),
                                   str(master)], stdin=subprocess.DEVNULL, pass_fds=(master,))
        if not select.select([ready], [], [], 10)[0]:
            raise OSError('The authentication agent did not register.')
        return subprocess.run(['pkexec', '--disable-internal-agent', helper],
                              input=json.dumps(request), capture_output=True, text=True)
    finally:
        for descriptor in (ready, notify, master, slave):
            if descriptor is not None:
                os.close(descriptor)
        for process in (agent, bridge):
            if process is not None and process.poll() is None:
                process.terminate()
                try:
                    process.wait(timeout=2)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()


def encode(text):
    return text.encode('utf-16-be').hex()


def decode(text):
    return bytes.fromhex(text).decode('utf-16-be')


def pack_runs(runs):
    section = {'count': len(runs)}
    for index, (text, bold, italic) in enumerate(runs):
        section[f'text{index}'] = encode(text)
        section[f'bold{index}'] = int(bold)
        section[f'italic{index}'] = int(italic)
    return section


def snapshot(data, session, greeter, helper):
    data['window'] = {'snap': int(bool(w2kconfig.load(session).get('window_snap')))}
    ready = Path(helper).is_file() and all(shutil.which(cmd) for cmd in ('pkexec', 'pkttyagent', 'setsid'))
    runs = w2kconfig.tagline_runs(w2kconfig.load(greeter).get('tagline'))
    data['logon'] = {'enabled': int(ready and greeter.is_file()), **pack_runs(runs)}
    data['defaults'] = pack_runs(w2kconfig.DEFAULT_TAGLINE)

    styles = w2kconfig.available_boot_styles() if ready else {}
    program = w2kconfig.plymouth_program()
    active = ''
    if styles and program:
        try:
            result = subprocess.run([program], text=True, capture_output=True, timeout=3, check=True)
            active = next((style for style, theme in styles.items() if theme == result.stdout.strip()), '')
        except (OSError, subprocess.SubprocessError):
            pass
    data['boot'] = {'style': active, **{name: int(bool(program and name in styles))
                                       for name in w2kconfig.BOOT_STYLES}}


def apply(data, action, session, helper):
    if action == 'window':
        w2kconfig.update(session, {'window_snap': data['window'].getboolean('snap')})
        return
    if action == 'logon':
        group = data['logon']
        count = group.getint('count')
        if not 0 <= count <= 20:
            raise ValueError('Invalid number of text runs.')
        runs = []
        for index in range(count):
            text = decode(group[f'text{index}'])
            if text:
                runs.append(dict(text=text, bold=group.getboolean(f'bold{index}'),
                                 italic=group.getboolean(f'italic{index}')))
        if not w2kconfig.valid_tagline(runs):
            raise ValueError('The text is limited to 300 characters.')
        request = dict(store='win2k-greeter', values={'tagline': runs})
    elif action == 'boot':
        request = dict(store='plymouth', values={'style': data['boot']['style']})
    else:
        raise ValueError('Unknown settings page.')
    result = apply_system_setting(helper, request)
    if result.returncode:
        raise OSError(result.stderr.strip() or 'System settings were not changed.')


def main():
    action, filename = sys.argv[1:]
    path = Path(filename)
    data = configparser.ConfigParser(interpolation=None)
    try:
        session = Path(os.environ['WIN4WINE_SESSION_CONFIG'])
        greeter = Path(os.environ.get('WIN4WINE_GREETER_CONFIG', w2kconfig.PATH))
        helper = os.environ.get('WIN4WINE_SETTINGS_HELPER', HELPER)
        if action == 'read':
            snapshot(data, session, greeter, helper)
        else:
            with path.open(encoding='utf-16') as stream:
                data.read_file(stream)
            apply(data, action, session, helper)
    except (ValueError, OSError, KeyError, configparser.Error, w2kconfig.ConfigError) as error:
        data['result'] = {'code': 1, 'error': encode(str(error))}
        status = 1
    else:
        data['result'] = {'code': 0}
        status = 0
    with tempfile.NamedTemporaryFile(dir=path.parent, encoding='utf-16', mode='w',
                                     delete=False) as stream:
        temporary = Path(stream.name)
        try:
            data.write(stream, space_around_delimiters=False)
            stream.close()
            temporary.replace(path)
        finally:
            temporary.unlink(missing_ok=True)
    return status


if __name__ == '__main__':
    sys.exit(main())
