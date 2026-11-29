#!/usr/bin/env python3
"""The Windows 2000 greeter's settings file, read and written in one place.

/etc/win4wine/win2k-greeter.json is the store: install.sh writes it at
install time and win2k-greeter.py reads it at start. A settings surface
(the Control Panel applet of problems.md H52) changes individual keys
through here, so key updates have exactly one implementation:
other keys are preserved as they are, a write happens only when the
caller commits, and a corrupt file or a failed write is an error the
caller must show, never a silent success.

The greeter's own read stays strict (w2kdialog.setup): a file that
does not parse costs the drawn logon screen and falls back, which is
the behaviour this module's ConfigError mirrors for writers.
"""
import fcntl
import json
import os
from pathlib import Path
import re
import tempfile

PATH = Path('/etc/win4wine/win2k-greeter.json')
PLYMOUTH = Path('/usr/share/plymouth/themes')
BOOT_STYLES = {'standard': 'win4wine', 'blackwingcat': 'win4wine-blackwingcat'}


def tagline_runs(value, resource=None):
    """Use the configured runs, or the formatting from the local resource."""
    if isinstance(value, str):
        value = [{'text': value}]
    if isinstance(value, list) and all(isinstance(run, dict) and isinstance(run.get('text'), str)
                                       for run in value):
        runs = []
        for run in value:
            text = run['text'].replace('\n', ' ').replace('\r', ' ').replace('\0', '')
            if text:
                runs.append((text, run.get('bold') is True, run.get('italic') is True))
        return tuple(runs)
    runs = []
    bold = italic = False
    for part in re.split(r'(</?[bi]>)', resource or '', flags=re.IGNORECASE):
        tag = part.lower()
        if tag in ('<b>', '</b>'):
            bold = tag == '<b>'
        elif tag in ('<i>', '</i>'):
            italic = tag == '<i>'
        elif part:
            runs.append((part, bold, italic))
    return tuple(runs)


class ConfigError(Exception):
    """The settings file exists but is not a JSON object."""


def load(path=PATH):
    """The settings as a dict; a missing file means the defaults ({})."""
    try:
        text = Path(path).read_text()
    except FileNotFoundError:
        return {}
    try:
        config = json.loads(text)
    except ValueError as e:
        raise ConfigError(f'{path}: {e}') from e
    if not isinstance(config, dict):
        raise ConfigError(f'{path}: not a JSON object')
    return config


def save(path, config):
    """Write the settings atomically, in install.sh's one-line style.

    The temporary file lives beside the target so os.replace stays on
    one filesystem; a failure anywhere leaves the old file intact.
    """
    path = Path(path)
    data = json.dumps(config) + '\n'
    fd, temporary = tempfile.mkstemp(dir=path.parent,
                                     prefix=path.name + '.')
    try:
        with os.fdopen(fd, 'w') as f:
            f.write(data)
        if path.exists():
            os.chmod(temporary, path.stat().st_mode & 0o777)
        os.replace(temporary, path)
    except BaseException:
        try:
            os.unlink(temporary)
        except OSError:
            pass
        raise


def ctrl_alt_del(config):
    """Whether the logon screen asks for Ctrl+Alt+Del (the greeter's
    own reading: the key's truth value, absent means no)."""
    return bool(config.get('ctrl_alt_del', False))


def available_boot_styles():
    return {style: theme for style, theme in BOOT_STYLES.items()
            if (PLYMOUTH / theme / f'{theme}.plymouth').is_file()
            and (style != 'blackwingcat' or (PLYMOUTH / theme / '.local/art-top.png').is_file())}


def plymouth_program():
    return next((path for path in (Path('/usr/bin/plymouth-set-default-theme'),
                                  Path('/usr/sbin/plymouth-set-default-theme'))
                 if path.is_file()), None)


def valid_tagline(value):
    def plain_text(text):
        return isinstance(text, str) and all(ord(char) >= 32 and char not in '\x7f\u2028\u2029' for char in text)

    if value is None:
        return True
    if isinstance(value, str):
        return len(value) <= 300 and plain_text(value)
    if not isinstance(value, list) or len(value) > 20:
        return False
    return all(isinstance(run, dict) and set(run) <= {'text', 'bold', 'italic'}
               and plain_text(run.get('text'))
               and all(type(run.get(key, False)) is bool for key in ('bold', 'italic')) for run in value) \
        and sum(len(run['text']) for run in value) <= 300


def update(path, values):
    path = Path(path)
    directory = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY)
    try:
        fcntl.flock(directory, fcntl.LOCK_EX)
        config = load(path)
        for key, value in values.items():
            if value is None:
                config.pop(key, None)
            else:
                config[key] = value
        save(path, config)
    finally:
        os.close(directory)
    return config


def set_ctrl_alt_del(path, value):
    """Set only the ctrl_alt_del key of the file at path; returns the
    new settings. Raises ConfigError or OSError without touching the
    file when it cannot be read or written."""
    return update(path, {'ctrl_alt_del': bool(value)})
