"""session/screen.c through ctypes, with the names tests/screen_guard.py uses."""
from collections import namedtuple
import ctypes
import os
import signal

from c_build import build

HIDE_WAIT = 2
Settings = namedtuple('Settings', 'saver timeout secure')
Power = namedtuple('Power', 'video sleep action')


lib = build(['screen.c'])
if isinstance(lib, str):
    raise ImportError(lib, name=lib)

Strv = ctypes.POINTER(ctypes.c_char_p)


class _Settings(ctypes.Structure):
    _fields_ = [('saver', ctypes.c_void_p), ('timeout', ctypes.c_int), ('secure', ctypes.c_bool)]


class _Power(ctypes.Structure):
    _fields_ = [('video', ctypes.c_int), ('sleep', ctypes.c_int), ('action', ctypes.c_char_p)]


class _Config(ctypes.Structure):
    _fields_ = [('prefix', ctypes.c_char_p), ('ipc', ctypes.c_char_p), ('logs', ctypes.c_char_p),
                ('env', Strv), ('saver_command', Strv), ('idle_command', Strv), ('lock_command', Strv),
                ('logind_command', Strv), ('agent_command', Strv), ('dpms', ctypes.c_int),
                ('standby', ctypes.c_bool), ('win7', ctypes.c_bool), ('batteries', ctypes.c_int),
                ('switch_sound_command', Strv), ('return_sound_command', Strv),
                ('logon_config', ctypes.c_char_p), ('lock_switches', ctypes.c_bool), ('no_switch', ctypes.c_bool),
                ('power_supply', ctypes.c_char_p)]


lib.screen_settings.restype = _Settings
lib.screen_settings.argtypes = [ctypes.c_char_p]
lib.screen_power.restype = ctypes.c_bool
lib.screen_power.argtypes = [ctypes.c_char_p, ctypes.c_int, ctypes.c_bool, ctypes.POINTER(_Power)]
lib.screen_program.restype = ctypes.c_void_p
lib.screen_program.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
lib.screen_new.restype = ctypes.c_void_p
lib.screen_new.argtypes = [ctypes.POINTER(_Config)]
for name in ('screen_start', 'screen_handle', 'screen_test_close', 'screen_free', 'screen_test_power_changed'):
    getattr(lib, name).argtypes = [ctypes.c_void_p]
lib.screen_logon_changed.argtypes = [ctypes.c_void_p]
lib.screen_logon_changed.restype = ctypes.c_bool
lib.screen_test_fds.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int), ctypes.c_int]
lib.screen_test_pid.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
lib.screen_agent_command.restype = ctypes.c_void_p
lib.screen_agent_command.argtypes = [ctypes.c_char_p] * 4 + [ctypes.c_int, ctypes.c_char_p]
lib.screen_shell_lock_command.restype = ctypes.c_void_p
lib.screen_shell_lock_command.argtypes = [ctypes.c_char_p] * 4 + [ctypes.c_int]
glib = ctypes.CDLL('libglib-2.0.so.0')
glib.g_free.argtypes = [ctypes.c_void_p]
glib.g_strfreev.argtypes = [ctypes.c_void_p]


def _bytes(value):
    return None if value is None else os.fsencode(str(value))


def _strv(items):
    if items is None:
        return None
    array = (ctypes.c_char_p * (len(items) + 1))(*[_bytes(i) for i in items], None)
    return ctypes.cast(array, Strv)


def _strv_list(pointer):
    """A char ** from the library as a list (freed), or None."""
    if not pointer:
        return None
    strings = ctypes.cast(pointer, Strv)
    items = []
    while strings[len(items)] is not None:
        items.append(os.fsdecode(strings[len(items)]))
    glib.g_strfreev(pointer)
    return items


def _batteries(batteries):
    return -1 if batteries is None else int(bool(batteries))


def on_batteries():
    return bool(lib.on_batteries())


def settings(prefix):
    s = lib.screen_settings(_bytes(prefix))
    result = Settings(os.fsdecode(ctypes.string_at(s.saver)), s.timeout, s.secure)
    glib.g_free(s.saver)
    return result


def power(prefix, batteries=None, win7=False):
    out = _Power()
    if not lib.screen_power(_bytes(prefix), _batteries(batteries), win7, ctypes.byref(out)):
        return None
    return Power(out.video, out.sleep, out.action.decode())


def program(prefix, path):
    pointer = lib.screen_program(_bytes(prefix), _bytes(path))
    result = os.fsdecode(ctypes.string_at(pointer))
    glib.g_free(pointer)
    return result


def agent_command(agent, helper, assets, shell, dpi, lock_request):
    return _strv_list(lib.screen_agent_command(_bytes(agent), _bytes(helper), _bytes(assets),
                                               _bytes(shell), dpi, _bytes(lock_request)))


def shell_lock_command(program, shell, assets, lang, dpi):
    return _strv_list(lib.screen_shell_lock_command(_bytes(program), _bytes(shell), _bytes(assets), _bytes(lang), dpi))


class Process:
    """What the tests do with one of the guard's processes; the guard reaps it."""

    def __init__(self, pid):
        self.pid = pid

    def kill(self):
        os.kill(self.pid, signal.SIGKILL)

    def poll(self):
        """None while it runs (a zombie has ended)."""
        try:
            with open(f'/proc/{self.pid}/stat') as f:
                state = f.read().rsplit(')', 1)[1].split()[0]
        except (FileNotFoundError, ProcessLookupError):
            return 0
        return None if state != 'Z' else 0

    def wait(self):
        while self.poll() is None:
            os.sched_yield()


class Helper:
    def __init__(self, pid):
        self.process = Process(pid)


class Screen:
    def __init__(self, prefix, ipc, logs, env, saver_command, idle_command, lock_command, logind_command, dpms,
                 standby, agent_command, win7=False, switch_sound=None, return_sound=None,
                 logon_config=None, lock_switches=False, no_switch=False, power_supply=None):
        # A test that replaces on_batteries decides the power source.
        batteries = -1 if on_batteries is _ORIGINAL else _batteries(on_batteries())
        self._keep = [_strv(c) for c in (env, saver_command, idle_command, lock_command, logind_command,
                                         agent_command)]
        sounds = [_strv(switch_sound), _strv(return_sound)]
        self._keep += sounds
        config = _Config(_bytes(prefix), _bytes(ipc), _bytes(logs), *self._keep[:6], dpms, standby, win7, batteries, *sounds,
                         _bytes(logon_config) if logon_config else None, lock_switches, no_switch, _bytes(power_supply))
        self._s = lib.screen_new(ctypes.byref(config))

    def start(self):
        lib.screen_start(self._s)

    def logon_changed(self):
        return lib.screen_logon_changed(self._s)

    def handle(self):
        lib.screen_handle(self._s)

    def power_changed(self):
        """What a uevent of a power supply does."""
        lib.screen_test_power_changed(self._s)

    def fds(self):
        fds = (ctypes.c_int * 16)()
        return list(fds[:lib.screen_test_fds(self._s, fds, 16)])

    def _helper(self, name):
        pid = lib.screen_test_pid(self._s, name.encode())
        return Helper(pid) if pid else None

    idle = property(lambda self: self._helper('idle'))
    lock = property(lambda self: self._helper('lock'))
    standby = property(lambda self: self._helper('standby'))
    agent = property(lambda self: self._helper('agent'))
    saver = property(lambda self: self._helper('saver'))

    def close(self):
        if self._s:
            lib.screen_test_close(self._s)
            lib.screen_free(self._s)
            self._s = None


_ORIGINAL = on_batteries
