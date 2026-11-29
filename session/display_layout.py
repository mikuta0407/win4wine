"""Keep active X RandR outputs in place across logins."""

import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


OUTPUT = re.compile(r'^(\S+) connected\b(?: (primary))?'
                    r'(?: (\d+x\d+)\+(-?\d+)\+(-?\d+)(?: (normal|left|right|inverted))?)?',
                    re.MULTILINE)


def path():
    return Path(os.environ.get('XDG_CONFIG_HOME') or Path.home() / '.config') / 'win4wine/display.json'


def query(env):
    try:
        return subprocess.run(['xrandr', '--query'], env=env, capture_output=True,
                              text=True, timeout=5, check=True).stdout
    except (OSError, subprocess.SubprocessError):
        return ''


def read(env):
    outputs = {}
    for name, primary, mode, x, y, rotation in OUTPUT.findall(query(env)):
        outputs[name] = (dict(mode=mode, position=f'{x}x{y}', rotation=rotation or 'normal',
                              primary=bool(primary)) if mode else None)
    return outputs


def save(env):
    active = {name: mode for name, mode in read(env).items() if mode}
    if not active:
        return False
    target = path()
    temporary = None
    try:
        target.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.NamedTemporaryFile(mode='w', prefix='.display-', dir=target.parent,
                                         delete=False) as stream:
            temporary = Path(stream.name)
            json.dump({'outputs': active}, stream, indent=2)
            stream.write('\n')
        temporary.replace(target)
    except OSError:
        return False
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    return True


def apply(env):
    try:
        saved = json.loads(path().read_text())['outputs']
    except (OSError, ValueError, KeyError, TypeError):
        return False
    if not isinstance(saved, dict) or not saved:
        return False
    current = read(env)
    command = ['xrandr']
    changed = False
    for name, layout in saved.items():
        if name not in current or not isinstance(layout, dict):
            continue
        if not all(isinstance(layout.get(key), str) for key in ('mode', 'position', 'rotation')):
            continue
        changed |= layout != current[name]
        command += ['--output', name, '--mode', layout['mode'], '--pos', layout['position'],
                    '--rotate', layout['rotation']]
        if layout.get('primary'):
            command.append('--primary')
    if not changed:
        return False
    try:
        subprocess.run(command, env=env, capture_output=True, timeout=5, check=True)
    except (OSError, subprocess.SubprocessError):
        return False
    return True
