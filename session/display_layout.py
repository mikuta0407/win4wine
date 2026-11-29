"""Remember X RandR layouts by the set of connected outputs."""

import json
import os
from pathlib import Path
import re
import select
import subprocess
import tempfile
import threading
import time

from Xlib import display, error
from Xlib.ext import randr


OUTPUT = re.compile(r'^(\S+) connected\b(?: (primary))?'
                    r'(?: (\d+x\d+)\+(-?\d+)\+(-?\d+)(?: (normal|left|right|inverted))?)?')
ROTATIONS = ('normal', 'left', 'right', 'inverted')
LOGIN_LAYOUTS = Path('/var/lib/win4wine/display-layout')


def path():
    return Path(os.environ.get('XDG_CONFIG_HOME') or Path.home() / '.config') / 'win4wine/display-layout.json'


def query(env, *, fresh=False):
    try:
        return subprocess.run(['xrandr', '--query' if fresh else '--current'], env=dict(env, LC_ALL='C'),
                              capture_output=True, text=True, timeout=5, check=True).stdout
    except (OSError, subprocess.SubprocessError):
        return ''


def snapshot(text):
    outputs, modes = {}, {}
    name = None
    for line in text.splitlines():
        if not line[:1].isspace():
            match = OUTPUT.match(line)
            name = None
            if match:
                name, primary, geometry, x, y, rotation = match.groups()
                outputs[name] = (dict(mode=geometry, position=f'{x}x{y}',
                                      rotation=rotation or 'normal', primary=bool(primary))
                                 if geometry else None)
                modes[name] = {}
        elif name:
            fields = line.split()
            if len(fields) < 2 or not re.fullmatch(r'\d+(?:\.\d+)?[*+]*', fields[1]):
                continue
            mode, *rates = fields
            modes[name][mode] = {rate.strip('*+') for rate in rates}
            for rate in rates:
                if '*' in rate and outputs[name] is not None:
                    outputs[name].update(mode=mode, rate=rate.strip('*+'))
                    break
    return outputs, modes


def read(env, *, fresh=False):
    return snapshot(query(env, fresh=fresh))[0]


def primary_geometry(text):
    outputs = [m for line in text.splitlines()
               if (m := OUTPUT.match(line)) and m[3]]
    if outputs:
        name, _, size, x, y, _ = next((m for m in outputs if m[2]), outputs[0]).groups()
        width, height = map(int, size.split('x'))
        return name, (int(x), int(y), width, height)


def load(target, key, kind):
    try:
        data = json.loads(target.read_text())[key]
    except (OSError, ValueError, KeyError, TypeError):
        return kind()
    return data if isinstance(data, kind) else kind()


def layouts():
    return [layout for layout in load(path(), 'layouts', list) if isinstance(layout, dict)]


def login_layout(uid):
    return LOGIN_LAYOUTS / str(uid) / 'layout.json'


def write_layouts(target, saved, mode=0o600):
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(mode='w', prefix='.display-', dir=target.parent,
                                         delete=False) as stream:
            temporary = Path(stream.name)
            json.dump({'layouts': saved}, stream, indent=2)
            stream.write('\n')
            os.fchmod(stream.fileno(), mode)
        temporary.replace(target)
    except OSError:
        return False
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    return True


def publish_login_layout(saved):
    target = login_layout(os.getuid())
    if target.parent.is_dir() and load(target, 'layouts', list) != saved:
        write_layouts(target, saved, mode=0o644)


def remember(outputs):
    if not any(outputs.values()):
        return False
    saved = layouts()
    previous = next((entry for entry in saved if entry.keys() == outputs.keys()), None)
    if previous != outputs:
        saved = [entry for entry in saved if entry.keys() != outputs.keys()] + [outputs]
        target = path()
        try:
            target.parent.mkdir(parents=True, exist_ok=True)
        except OSError:
            return False
        if not write_layouts(target, saved):
            return False
    publish_login_layout(saved)
    return True


def save(env):
    return remember(read(env))


def usable(layout, modes):
    if not isinstance(layout, dict):
        return False
    mode, position = layout.get('mode'), layout.get('position')
    return (isinstance(mode, str) and (not modes or mode in modes)
            and isinstance(position, str) and re.fullmatch(r'-?\d+x-?\d+', position)
            and layout.get('rotation') in ROTATIONS)


def active_primary(outputs):
    active = [name for name, layout in outputs.items() if layout]
    for name in active:
        if outputs[name]['primary']:
            return name
    return next((name for name in active if outputs[name]['position'] == '0x0'),
                active[0] if active else None)


def set_primary(env, outputs):
    primary = active_primary(outputs)
    if primary is None or outputs[primary]['primary']:
        return False
    return configure(env, ['xrandr', '--output', primary, '--primary'])


def configure(env, command):
    try:
        subprocess.run(command, env=env, capture_output=True, timeout=5, check=True)
    except (OSError, subprocess.SubprocessError):
        return False
    return True


def separate_default_clone(env):
    """Extend a mixed-size clone layout chosen by Xorg before login."""
    active = [m for line in query(env).splitlines() if (m := OUTPUT.match(line)) and m[3]]
    if (len({m.group(4, 5) for m in active}) != 1
            or len({m[3] for m in active}) < 2):
        return False
    active.sort(key=lambda match: not match[2])
    command = ['xrandr']
    x = 0
    for match in active:
        command += ['--output', match[1], '--pos', f'{x}x0']
        if x == 0:
            command.append('--primary')
        x += int(match[3].split('x')[0])
    return configure(env, command)


def apply(env, *, legacy=True, login_uid=None, fresh=False):
    current, modes = snapshot(query(env, fresh=fresh))
    candidates = layouts() if login_uid is None else load(login_layout(login_uid), 'layouts', list)
    saved = next((entry for entry in candidates if isinstance(entry, dict)
                  and entry.keys() == current.keys()), None)
    if saved is None:
        if not legacy:
            return False
        # Older releases stored only active outputs. An omitted output
        # conveys no preference and keeps its X server configuration.
        saved = load(path().with_name('display.json'), 'outputs', dict)
    target = dict(current)
    for name in current.keys() & saved.keys():
        layout = saved[name]
        if layout is None:
            target[name] = None
        elif usable(layout, modes[name]):
            target[name] = {key: layout[key] for key in ('mode', 'position', 'rotation')}
            target[name]['primary'] = layout.get('primary') is True
            rate = layout.get('rate')
            if isinstance(rate, str) and rate in modes[name].get(layout['mode'], ()):
                target[name]['rate'] = rate
    primary = next((name for name, layout in saved.items()
                    if isinstance(layout, dict) and layout.get('primary') is True
                    and target.get(name)), None) or active_primary(target)
    if primary is None:
        return False

    command = ['xrandr']
    for name, layout in target.items():
        before = current[name]
        if layout is None:
            if before is not None:
                command += ['--output', name, '--off']
            continue
        if before is None or any(before.get(key) != value for key, value in layout.items() if key != 'primary'):
            command += ['--output', name, '--mode', layout['mode'], '--pos', layout['position'],
                        '--rotate', layout['rotation']]
            if 'rate' in layout:
                command += ['--rate', layout['rate']]
    if not (current[primary] and current[primary]['primary']):
        command += ['--output', primary, '--primary']
    return len(command) > 1 and configure(env, command)


class Watcher:
    """Save mode changes from RandR events without polling the X server."""

    def __init__(self, env, ipc=None, *, fit_initial_taskbar=False):
        self.env = env
        self.ipc = ipc
        self.stop, self.writer = os.pipe()
        self.fit_initial_taskbar = fit_initial_taskbar
        before = query(env)
        self.thread = threading.Thread(target=self.run, args=(before,), daemon=True)
        self.thread.start()

    def close(self):
        self.stop_saving()
        self.thread.join()

    def stop_saving(self):
        if self.writer is not None:
            os.close(self.writer)
            self.writer = None

    def notify(self, connection, before, after, *, initial=False):
        old, new = primary_geometry(before), primary_geometry(after)
        if self.ipc is None or not (old and new):
            return
        # Explorer can move its taskbar back to the leftmost output when any
        # connector changes, including turning off a secondary display.
        relocate = initial or self.fit_initial_taskbar or old[0] != new[0]
        active = [m for line in after.splitlines() if (m := OUTPUT.match(line)) and m[3]]
        virtual_x = min(int(m[4]) for m in active) - new[1][0]
        virtual_y = min(int(m[5]) for m in active) - new[1][1]
        output = 0
        if self.fit_initial_taskbar:
            root = connection.screen().root
            output = root.xrandr_get_output_primary().output
            if not output:
                resources = root.xrandr_get_screen_resources_current()
                output = next((xid for xid in resources.outputs if
                               connection.xrandr_get_output_info(xid, resources.config_timestamp).name == new[0]), 0)
        fields = (time.monotonic_ns(), *old[1], *new[1], int(relocate), output, virtual_x, virtual_y)
        temporary = self.ipc / 'display.tmp'
        try:
            temporary.write_text(' '.join(map(str, fields)) + '\n')
            temporary.replace(self.ipc / 'display.tsv')
        except OSError:
            pass

    def run(self, before):
        previous = snapshot(before)[0]
        connection = None
        try:
            connection = display.Display(self.env.get('DISPLAY'))
            if not connection.has_extension('RANDR'):
                return
            mask = randr.RRScreenChangeNotifyMask | randr.RRCrtcChangeNotifyMask | randr.RROutputChangeNotifyMask
            connection.screen().root.xrandr_select_input(mask)
            connection.sync()
            if self.fit_initial_taskbar:
                self.notify(connection, before, before, initial=True)
            if not any(entry.keys() == previous.keys() for entry in layouts()):
                remember(previous)
            else:
                publish_login_layout(layouts())
            while True:
                while connection.pending_events():
                    connection.next_event()
                after = query(self.env)
                current = snapshot(after)[0]
                if select.select([self.stop], [], [], 0)[0]:
                    break
                if any(current.values()) and current != previous:
                    if current.keys() != previous.keys() and any(
                            entry.keys() == current.keys() for entry in layouts()):
                        if apply(self.env, legacy=False):
                            after = query(self.env)
                            current = snapshot(after)[0]
                    else:
                        if set_primary(self.env, current):
                            after = query(self.env)
                            current = snapshot(after)[0]
                        remember(current)
                    self.notify(connection, before, after)
                    before = after
                    previous = current
                if self.stop in select.select([self.stop, connection.fileno()], [], [])[0]:
                    break
        except (OSError, error.DisplayError, error.ConnectionClosedError, error.XError):
            pass
        finally:
            os.close(self.stop)
            if connection is not None:
                try:
                    connection.close()
                except (OSError, error.ConnectionClosedError):
                    pass
