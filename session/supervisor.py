#!/usr/bin/env python3
"""Session supervisor with shell readiness checks and bounded recovery.

In the X11 session it starts bridge-wm; in the Wayland session
(xp-shell-wayland-session) win4wine's labwc is the window manager, runs
this as its session command and gives the IPC directory in WIN4WINE_IPC."""
import argparse
from collections import deque
import ctypes
import glob
import json
import os
from pathlib import Path
import select
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from xml.sax.saxutils import escape
from Xlib import X, display, error

import dpi
import logoff
import xsettings
from screen import Screen
from wineenv import SHELLS, environment

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_CONFIG = Path.home() / '.config/win4wine/session.json'
# Seconds the shut-down screen waits for the system to end the session (compositor)
POWER_OFF_WAIT = 60
# How long the started shell's taskbar may be away before the shell counts as
# failed. A program that changes the display mode (a full-screen game going
# to 640x480) leaves the taskbar outside the new screen for a moment, and
# Wine unmaps a window that is wholly outside it until Explorer moves it in.
TASKBAR_GRACE = 10
# An X11 WM that ends is started again this many times within this many seconds
WM_RESTARTS = 3
WM_RESTART_WINDOW = 60
# The lock screen checks the password with this PAM service (greeter/install.sh)
LOCK_PAM = Path('/etc/pam.d/win4wine-lock')
# polkit's setuid helper checks the password for the permission prompt (package polkitd)
POLKIT_HELPER = Path('/usr/lib/polkit-1/polkit-agent-helper-1')
POLKIT_AGENT = ROOT / '.local/bridge/polkit-agent'  # session/polkit-agent.c
IM_VARIABLES = ('XMODIFIERS', 'GTK_IM_MODULE', 'QT_IM_MODULE', 'SDL_IM_MODULE', 'CLUTTER_IM_MODULE')
PR_SET_THP_DISABLE = 41


class Session:
    def __init__(self, config):
        self.wine = str(Path(config['wine']).resolve(strict=True))
        self.prefix = Path(config['prefix']).resolve(strict=True)
        # The shell: XP's explorer from the user's media, or (opt-in, experimental)
        # ReactOS's explorer in a prefix made for it.
        self.shell = SHELLS.get(config.get('shell', 'xp'))
        if not self.shell:
            raise SystemExit('Unsupported shell')
        if not (self.prefix / self.shell['marker']).is_file():
            raise SystemExit(f'Expected a dedicated prefix with {self.shell["marker"]}')
        self.proxy = ROOT / '.local/bridge/proxy.exe'
        if not self.proxy.is_file():
            raise SystemExit('Build bridge-wm first')
        self.state = Path(config.get('state', str(Path.home() / '.local/state/win4wine')))
        self.state.mkdir(mode=0o700, parents=True, exist_ok=True)
        # The logs only grow while a session runs (Wine's debug channels and
        # restarts append). Each session starts them anew and keeps the
        # previous session's as NAME.log.1.
        for log in self.state.glob('*.log'):
            log.replace(log.with_name(log.name + '.1'))
        runtime = Path(os.environ.get('XDG_RUNTIME_DIR', '/tmp'))
        # Under win4wine's labwc the compositor is the window manager and owns the IPC directory.
        self.compositor = bool(os.environ.get('WIN4WINE_IPC') and os.environ.get('WAYLAND_DISPLAY'))
        if self.compositor:
            self.ipc = Path(os.environ['WIN4WINE_IPC']).resolve(strict=True)
        else:
            self.ipc = Path(tempfile.mkdtemp(prefix=f'win4wine-{os.getuid()}-', dir=runtime))
        # Wine's errors, with the time, but not its fixmes: every program of the
        # session inherits this and writes to the shell's or the proxy's log.
        # (+seh logged each window message call of a 32-bit process, several
        # MB within minutes.) session.json's "debug" sets other channels.
        self.env = environment(dict(os.environ, WINEDEBUG=config.get('debug', '+timestamp,fixme-all')),
                               config, self.shell)
        # Under the compositor, layered windows' translucent pixels are blended
        # by it; Wine leaves them as they are (Windows 7's Start button, patch 0123).
        if self.compositor:
            self.env['WIN4WINE_COMPOSITED'] = '1'
        # Opt-in: the proxy snaps windows to half of the screen (Win+arrows, dragging to an edge).
        if config.get('window_snap'):
            self.env['WIN4WINE_WINDOW_SNAP'] = '1'
        self.input_method = config.get('input_method')
        if self.input_method not in (None, 'fcitx5'):
            raise SystemExit('Unsupported input_method')
        if self.input_method:
            # An input method framework already chosen for this login (for
            # example by im-config from Xsession) keeps its variables.
            if not any(os.environ.get(name) for name in IM_VARIABLES):
                self.env.update(XMODIFIERS='@im=fcitx', QT_IM_MODULE='fcitx', SDL_IM_MODULE='fcitx')
                # On Wayland GTK talks to fcitx5 through the compositor (text-input-v3).
                if not self.compositor:
                    self.env.update(GTK_IM_MODULE='fcitx')
        # Linux applications take the XP shell's DPI (LogPixels) and ClearType too.
        self.dpi = dpi.prefix_dpi(self.prefix)
        self.cleartype = dpi.prefix_cleartype(self.prefix)
        self.env.update(dpi.environment(self.dpi, wayland=self.compositor))
        # Wayland: each output's scale, and the one Win32 takes as its primary monitor.
        self.outputs = config.get('outputs', {})
        self.primary = config.get('primary')
        # XP's cursors (greeter/install.sh installs them as an X cursor theme): winex11
        # shows Windows' standard cursors through the theme, Linux applications use it too.
        self.cursor_theme = config.get('cursor_theme', 'win4wine-xp')
        if self.cursor_theme and self.find_cursor_theme(self.cursor_theme):
            self.env.update(XCURSOR_THEME=self.cursor_theme)
        else:
            self.cursor_theme = None
        # Linux applications take the XP shell's UI font: MS UI Gothic on
        # Japanese XP, Tahoma on Western XP (the prefix's "language").
        self.linux_font = config.get('linux_font', 'MS UI Gothic' if self.language() == 'ja' else 'Tahoma')
        self.linux_menu = config.get('linux_menu', True)
        # Devices on the local network in My Network Places (session/network-places.c):
        # true, false, or its options ("show", "limit", "grace").
        self.network_places = config.get('network_places', True)
        if not isinstance(self.network_places, (bool, dict)):
            raise SystemExit('Invalid network_places')
        self.network = None
        self.menu = self.pinned = None
        self.due = []  # (when, function), see later()
        # USB sticks and memory cards mounted as they come (session/removable.c):
        # true, false, or {"forget_autoplay": true} to drop at each logon what
        # AutoPlay's "Always do the selected action" kept (for a demonstration).
        self.removable = config.get('removable', True)
        if not isinstance(self.removable, (bool, dict)):
            raise SystemExit('Invalid removable')
        if isinstance(self.removable, dict) and self.removable.get('forget_autoplay'):
            self.env['WIN4WINE_AUTOPLAY_FORGET'] = '1'
        self.mounter = None
        self.drive_watch = None
        self.shares = None
        self.composite = config.get('composite', True)
        # The WM: bridge-wm/wm.c as bridge-wm/build.sh built it. One that ends
        # is started again (it manages the windows that are shown, as at the
        # start of a session), WM_RESTARTS times within WM_RESTART_WINDOW.
        self.wm_command = [str(ROOT / '.local/bridge/wm')]
        self.wm_starts = deque()
        self.wm = None
        # Wine's ExitWindowsEx records log off / shut down / restart here,
        # so that the shell's exit ends the session instead of restarting it.
        self.request = self.state / 'session-request'
        self.env['WIN4WINE_SESSION_REQUEST'] = 'Z:' + str(self.request.resolve()).replace('/', '\\')
        # Without questions: nobody is left to answer one while the session ends.
        self.power_commands = {
            'shutdown': config.get('shutdown_command', ['systemctl', '--no-ask-password', 'poweroff']),
            'reboot': config.get('reboot_command', ['systemctl', '--no-ask-password', 'reboot'])}
        # Screen savers, Power Options' monitor and standby timers, the lock
        # screen and the permission prompt (session/screen.py), in the XP and
        # ReactOS sessions on X; in the Windows 7 session on X the power
        # plan's timers, the lock screen and the permission prompt. Wine's
        # LockWorkStation asks for the lock in a file. Each shell has its own
        # lock screen: XP's greeter/xp-lock.c, Windows 7's and ReactOS's
        # greeter/shell-lock.py.
        self.guard = None
        xp = self.shell['marker'] == 'xp-shell.json'
        self.win7 = self.shell['name'] == 'win7'
        self.guarded = (xp or self.shell['name'] == 'reactos' or self.win7) and not self.compositor
        self.screen_saver = config.get('screen_saver', True)
        self.lock_screen = self.guarded and config.get('lock_screen', True) and LOCK_PAM.is_file()
        self.lock_on_suspend = config.get('lock_on_suspend', True)
        # A password prompt when Linux wants an administrator's (session/polkit-agent.c).
        self.permission_prompt = config.get('permission_prompt', True)
        self.dpms = config.get('dpms', 0)
        if not isinstance(self.dpms, int) or self.dpms < 0:
            raise SystemExit('Invalid dpms: the seconds until the monitor goes off, 0 for never')
        if self.lock_screen:
            request = self.ipc / 'lock-request'
            self.env['WIN4WINE_LOCK_REQUEST'] = 'Z:' + str(request).replace('/', '\\')
        self.processes = []
        # XP's Welcome screen covers the shell's start and the session's end (greeter/xp-splash.py).
        self.welcome_screen = config.get('welcome_screen', True) and self.shell['welcome']
        self.welcome = None
        self.powering_off = False
        self.wine_envs = [self.env]
        self.logs = []
        self.stopping = False
        self.readiness_timeout = float(config.get('readiness_timeout', 30))
        self.failures = int(config.get('failures', 3))
        if self.failures < 1 or self.readiness_timeout <= 0:
            raise SystemExit('Invalid recovery limits')
        self.d = display.Display()
        dpi.set_xft(self.d, self.dpi, self.cleartype)
        # GTK would take a cursor theme of the user's settings.ini over XCURSOR_THEME.
        self.xsettings = None
        if self.cursor_theme:
            settings = {'Gtk/CursorThemeName': self.cursor_theme}
            if self.env.get('XCURSOR_SIZE', '').isdigit():
                settings['Gtk/CursorThemeSize'] = int(self.env['XCURSOR_SIZE'])
            self.xsettings = xsettings.serve(self.d, settings)
        self.class_atom = self.d.intern_atom('_WIN4WINE_CLASS')
        # The supervisor sleeps until a top-level window changes, a child
        # exits or a signal comes; signal handlers write to this pipe.
        self.d.screen().root.change_attributes(event_mask=X.SubstructureNotifyMask)
        self.wakeup = os.pipe2(os.O_NONBLOCK | os.O_CLOEXEC)
        self.pidfds = {}
        self.tray_window = None
        if self.linux_font:
            self.env['FONTCONFIG_FILE'] = str(self.font_config())
        self.status('starting')

    def language(self):
        """The language of the prefix's media: "language" in the XP prefix's marker
        (prefix/create.py; Japanese before English was supported), "lang" in the
        ReactOS and Windows 7 prefixes' (prefix/reactos.py, prefix/win7.py)."""
        try:
            marker = json.loads((self.prefix / self.shell['marker']).read_text())
        except (OSError, ValueError):
            return 'ja'
        return marker.get('language') or marker.get('lang') or 'ja'

    @staticmethod
    def find_cursor_theme(name):
        directories = [Path(os.environ.get('XDG_DATA_HOME') or Path.home() / '.local/share') / 'icons',
                       Path.home() / '.icons', Path('/usr/share/icons')]
        return any((d / name / 'cursors/left_ptr').is_file() for d in directories)

    def font_config(self):
        """Prefer one family for Linux applications' sans-serif text.

        The prefix's Fonts directory is added so that the XP shell's own
        fonts, such as MS UI Gothic, serve Linux applications too. The
        system configuration, and through it the user's, still applies.
        With XP's ClearType, fonts are drawn in its RGB subpixel order."""
        directory = self.state / 'fontconfig'
        directory.mkdir(mode=0o700, exist_ok=True)
        family = escape(self.linux_font)
        aliases = ''.join(f'  <alias binding="strong"><family>{generic}</family>'
                          f'<prefer><family>{family}</family></prefer></alias>\n'
                          for generic in ('sans-serif', 'Sans', 'system-ui'))
        text = ('<?xml version="1.0"?>\n<!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">\n<fontconfig>\n'
                '  <include ignore_missing="yes">/etc/fonts/fonts.conf</include>\n'
                f'  <dir>{escape(str(self.prefix / "drive_c/windows/Fonts"))}</dir>\n'
                f'{aliases}'
                + ('' if self.compositor else
                   '  <match target="pattern"><edit name="dpi" mode="assign">'
                   f'<double>{self.dpi}</double></edit></match>\n')
                + ('  <match target="font"><edit name="rgba" mode="assign"><const>rgb</const></edit>'
                   '<edit name="lcdfilter" mode="assign"><const>lcddefault</const></edit></match>\n'
                   if self.cleartype else '')
                + '</fontconfig>\n')
        target = directory / 'fonts.conf'
        tmp = directory / 'fonts.tmp'
        tmp.write_text(text)
        tmp.replace(target)
        return target

    def xim_server(self, name):
        """Whether an XIM server of this name is registered on the display and
        running: its name stays in XIM_SERVERS when the server ends (a crash),
        but the selection of that name has no owner then."""
        servers = self.d.screen().root.get_full_property(self.d.intern_atom('XIM_SERVERS'), X.AnyPropertyType)
        wanted = '@server=' + name
        return bool(servers) and any(self.d.get_atom_name(atom) == wanted and
                                     self.d.get_selection_owner(atom) != X.NONE for atom in servers.value)

    def fcitx_defaults(self):
        """XP's IME shows its mode in the taskbar, not beside the caret.

        fcitx5 shows the input method's name at the caret when it changes or
        a window gets the focus; for XIM clients (Wine) it then leaves that
        window black until it hides it. The tray icon already shows the mode.
        Options that the user set in fcitx5's configuration are kept."""
        base = Path(os.environ.get('XDG_CONFIG_HOME') or Path.home() / '.config') / 'fcitx5'
        self.fcitx_option(base / 'config', '[Behavior]',
                          {'ShowInputMethodInformation': 'False', 'showInputMethodInformationWhenFocusIn': 'False'})
        # Japanese input shows the text being converted in the text box itself
        # (on-the-spot); fcitx5 offers XIM clients only over-the-spot otherwise,
        # which shows it in the candidate window. Wine gives the caret's place.
        self.fcitx_option(base / 'conf/xim.conf', None, {'UseOnTheSpot': 'True'})

    @staticmethod
    def fcitx_option(config, section, wanted):
        """Add the options of WANTED that CONFIG does not set, under SECTION."""
        try:
            lines = config.read_text().splitlines()
        except FileNotFoundError:
            lines = []
        keys = {line.split('=', 1)[0].strip() for line in lines if '=' in line}
        missing = [f'{key}={value}' for key, value in wanted.items() if key not in keys]
        if not missing:
            return
        if section is None:
            lines = missing + lines
        elif section in lines:
            index = lines.index(section) + 1
            lines[index:index] = missing
        else:
            lines += [section, *missing]
        config.parent.mkdir(parents=True, exist_ok=True)
        temporary = config.with_name(config.name + '.win4wine')
        temporary.write_text('\n'.join(lines) + '\n')
        temporary.replace(config)

    @staticmethod
    def missing_frontends():
        """Installed Qt versions without fcitx5's input context plugin.

        Without it, Qt applications ignore QT_IM_MODULE=fcitx silently and
        take only the keyboard's own characters."""
        missing = []
        libraries = [Path(d) for d in glob.glob('/usr/lib/*-linux-gnu') + ['/usr/lib']]
        for version, core in (('qt5', 'libQt5Core.so.5'), ('qt6', 'libQt6Core.so.6')):
            if not any((d / core).exists() for d in libraries):
                continue
            plugins = [d / version / 'plugins/platforminputcontexts' for d in libraries]
            if not any(any(p.glob('libfcitx5platforminputcontextplugin*')) for p in plugins):
                missing.append(f'fcitx5-frontend-{version}')
        return missing

    def start_input_method(self):
        if not self.input_method or self.xim_server('fcitx'):
            return None  # Not configured, or started by the login already.
        missing = self.missing_frontends()
        if missing:
            with (self.state / 'fcitx5.log').open('a') as log:
                for package in missing:
                    print(f'{package} is not installed: Qt applications get no input method', file=log)
        self.fcitx_defaults()
        return self.spawn(['fcitx5'], 'fcitx5')

    def start_linux_menu(self):
        """Once the shell is up: put the Linux applications into the Start menu
        and follow changes. The menu keeps them between sessions, so it has
        them from the beginning; what changed since comes in now."""
        if self.linux_menu and not self.menu:
            watch = ROOT / '.local/bridge/linux-apps-watch'
            if not os.access(watch, os.X_OK):
                print('linux-apps-watch is not built (bridge-wm/build.sh): no Linux applications', file=sys.stderr)
                return
            self.menu = self.spawn([str(watch), '--', sys.executable, str(ROOT / 'session/linux_apps.py'),
                                    str(self.prefix), '--wine', self.wine], 'linux-apps')

    def start_network_places(self):
        """Once the shell is up: it starts Wine, whose desktop process the shell
        must be the first to start. Switched off, it removes its shortcuts."""
        if self.network or self.shell['marker'] != 'xp-shell.json':
            return
        if not (ROOT / '.local/bridge/linux-links.exe').is_file():
            return
        watch = ROOT / '.local/bridge/network-places'
        if self.network_places is False:
            command = [sys.executable, str(ROOT / 'session/network_places.py'), str(self.prefix), '--wine', self.wine,
                       '--remove']
        elif not os.access(watch, os.X_OK):
            print('network-places is not built (bridge-wm/build.sh): no My Network Places', file=sys.stderr)
            return
        else:
            command = [str(watch), str(self.prefix), '--wine', self.wine]
            if isinstance(self.network_places, dict):
                command += ['--options', json.dumps(self.network_places)]
        self.network = self.spawn(command, 'network-places')

    def start_removable(self):
        """Once the shell is up, so that it sees the drives arrive. Any shell:
        Wine's mountmgr.sys makes the drives. In the XP shell xptray.exe and
        autoplay.exe do the rest of XP's hotplug UI; the other shells have no
        password dialog for an encrypted stick, which stays locked there."""
        if self.mounter or self.removable is False:
            return
        if not shutil.which('udisksctl'):
            return  # no UDisks2 (the Debian package udisks2)
        mounter = ROOT / '.local/bridge/removable'
        if not os.access(mounter, os.X_OK):
            print('removable is not built (bridge-wm/build.sh): no USB sticks', file=sys.stderr)
            return
        self.mounter = self.spawn([str(mounter), str(self.prefix), '--wine', self.wine], 'removable')

    def start_shell_verbs(self):
        """Once the shell is up: "Open in Linux Terminal" and "Mount" on .iso
        files for the ReactOS and Windows 7 shells (session/shell_verbs.py; the
        XP shell has them from prefix/extras.py). Nothing is done while they
        are registered already."""
        if self.shell['marker'] == 'xp-shell.json' or not (ROOT / '.local/bridge/linux-launch.exe').is_file():
            return
        self.spawn([sys.executable, str(ROOT / 'session/shell_verbs.py'), str(self.prefix), '--wine', self.wine],
                   'shell-verbs')

    def start_drive_watch(self):
        """Once the shell is up: network drives (linuxnp.dll) whose computer
        does not answer are disconnected until it does. The XP shell only."""
        if self.drive_watch or self.shell['marker'] != 'xp-shell.json':
            return
        watch = ROOT / '.local/bridge/netdrive-watch'
        if not os.access(watch, os.X_OK):
            print('netdrive-watch is not built (bridge-wm/build.sh)', file=sys.stderr)
            return
        self.drive_watch = self.spawn([str(watch), str(self.prefix)], 'netdrives')

    def start_shares(self):
        """Once the shell is up: Samba, if folders are shared (linuxshare.dll,
        session/smb_share.py). It runs on after the session, as XP's shares do."""
        if self.shares or self.shell['marker'] != 'xp-shell.json':
            return
        self.shares = self.spawn([sys.executable, str(ROOT / 'session/smb_share.py'), '--start'], 'shares')

    def play_sound(self, event):
        """An event of XP's sound scheme (the XP shell only), as XP plays it."""
        player = ROOT / '.local/bridge/playsound.exe'
        if self.shell['marker'] != 'xp-shell.json' or not player.is_file():
            return None
        return self.spawn([self.wine, str(player), event], 'sounds')

    def keyboard(self):
        """The session's keyboard layout from XP's input languages (Wine patch
        0043), or the Linux system's while the prefix has none."""
        if self.shell['marker'] != 'xp-shell.json':
            return None
        return self.spawn([sys.executable, str(ROOT / 'session/keyboard.py'), 'apply', str(self.prefix)],
                          'keyboard')

    def pin_recent(self):
        """Pin the most used programs in the Start menu's left column.

        XP's own list of them stays empty under Wine; XP Explorer's
        startmenu.exe (prefix/extras.py) counts them from XP's usage data.
        It runs in the shell's Wine, a while after the shell is up: before
        the shell it had to start Wine and stop it again, which took 10 s
        of each login on an Atom N550."""
        helper = self.prefix / 'drive_c/xp/bin/startmenu.exe'
        if not self.pinned and self.shell['marker'] == 'xp-shell.json' and helper.is_file():
            self.pinned = self.spawn([self.wine, r'C:\xp\bin\startmenu.exe', 'recent'], 'startmenu')

    def status(self, state, **extra):
        record = dict(state=state, time=time.time(), **extra)
        target = self.state / 'status.json'
        tmp = self.state / 'status.tmp'
        tmp.write_text(json.dumps(record, indent=2) + '\n')
        tmp.replace(target)

    def later(self, *tasks):
        """Call each FUNCTION of the (SECONDS, FUNCTION) pairs that many seconds from now.

        What the desktop does not need at once waits until it is up: each
        Python helper costs 1 to 2 s of an Atom's CPU to start."""
        now = time.monotonic()
        self.due = [(now + seconds, function) for seconds, function in tasks]

    def run_due(self):
        """Call what is due; the seconds until the next, or None."""
        now = time.monotonic()
        ready, self.due = ([t for t in self.due if t[0] <= now], [t for t in self.due if t[0] > now])
        for _, function in ready:
            function()
        return max(0, min(when for when, _ in self.due) - time.monotonic()) if self.due else None

    def spawn(self, args, name, env=None):
        log = (self.state / f'{name}.log').open('ab', buffering=0)
        log.write(f'\n--- start {time.time()} ---\n'.encode())
        process = subprocess.Popen(args, env=env or self.env, stdout=log, stderr=subprocess.STDOUT,
                                   start_new_session=True)
        self.logs.append(log)
        self.processes.append(process)
        return process

    def shell_assets(self):
        """The shell's files the prefix was made from: XP's (xp_assets) or, for
        ReactOS's and Windows 7's shells, their marker's "assets"
        (prefix/reactos.py, prefix/win7.py)."""
        if self.shell['name'] in ('reactos', 'win7'):
            try:
                return Path(json.loads((self.prefix / self.shell['marker']).read_text())['assets'])
            except (OSError, ValueError, KeyError):
                return ROOT / f'.local/assets-{self.shell["name"]}'
        return self.xp_assets()

    def xp_assets(self):
        """The XP files the prefix was made from (xp-shell.json), or this checkout's."""
        try:
            return Path(json.loads((self.prefix / 'xp-shell.json').read_text())['assets'])
        except (OSError, ValueError, KeyError):
            return ROOT / '.local/assets'

    def show_welcome(self, mode):
        if not self.welcome_screen:
            return
        self.hide_welcome()
        log = (self.state / 'welcome.log').open('ab', buffering=0)
        self.logs.append(log)
        extra = ['--assets', str(self.xp_assets())] if self.welcome_screen == 'greeter/xp-splash.py' else []
        self.welcome = subprocess.Popen([sys.executable, str(ROOT / self.welcome_screen), mode,
                                         '--dpi', str(self.dpi), *extra],
                                        stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT,
                                        start_new_session=True)

    def wait_welcome(self, timeout=5):
        """Wait until the screen is up (it names its window), so that the session's
        end, shut down at once by a fast machine, does not take it away unseen."""
        end = time.monotonic() + timeout
        while self.welcome and self.welcome.poll() is None and time.monotonic() < end:
            try:
                for w in self.d.screen().root.query_tree().children:
                    if w.get_wm_name() == 'win4wine-splash' and w.get_attributes().map_state == X.IsViewable:
                        return
            except error.XError:
                pass
            time.sleep(0.05)

    def tell_welcome(self, word):
        """Change the line of the log-off screen ('saving', 'shutdown')."""
        if self.welcome and self.welcome.poll() is None:
            try:
                self.welcome.stdin.write(word.encode() + b'\n')
                self.welcome.stdin.flush()
            except OSError:
                pass

    def wait_wm(self, timeout=3):
        """Wait until the WM manages the screen (_NET_SUPPORTING_WM_CHECK),
        or has ended (check_wm then decides)."""
        check = self.d.intern_atom('_NET_SUPPORTING_WM_CHECK')
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            if self.wm.poll() is not None:
                return
            if self.d.screen().root.get_full_property(check, X.AnyPropertyType):
                return
            time.sleep(0.02)

    def hide_welcome(self):
        if self.welcome:
            self.halt(self.welcome)
            self.welcome.stdin.close()
            self.welcome = None

    def agent_command(self):
        """The polkit agent with its permission prompt, or None."""
        if not self.permission_prompt:
            return None
        assets = self.shell_assets()
        if (assets / 'manifest.json').is_file() and self.shell['name'] == 'reactos':
            # ReactOS's classic look (greeter/permission.py ClassicDialog).
            needed = (POLKIT_AGENT, POLKIT_HELPER, assets / 'resources/credui.dll', assets / 'fonts/tahoma.ttf')
        elif self.win7:
            # Windows 7's User Account Control look (greeter/w7permission.py).
            needed = (POLKIT_AGENT, POLKIT_HELPER, assets / 'themes/Aero/aero.msstyles',
                      assets / 'system32/imageres.dll', assets / 'system32/authui.dll')
        else:
            needed = (POLKIT_AGENT, POLKIT_HELPER, assets / 'credui/credui.dll', assets / 'themes/Luna/luna.msstyles')
        missing = [str(path) for path in needed if not path.is_file()]
        if missing:
            print(f'no permission prompt: missing {", ".join(missing)}', file=sys.stderr, flush=True)
            return None
        command = [str(POLKIT_AGENT), '--dpi', str(self.dpi), '--assets', str(assets)]
        if self.lock_screen:
            command += ['--lock-request', str(self.ipc / 'lock-request')]
        return command

    def start_guard(self):
        """Screen savers, the lock screen and the permission prompt, once the shell is up."""
        if not self.guarded or self.guard:
            return
        idle = ROOT / '.local/bridge/idle-watch'
        # In the Windows 7 session idle-watch serves the power plan only: its
        # screen savers are not there yet.
        saver = self.screen_saver
        if saver and not os.access(idle, os.X_OK):
            print('idle-watch is not built (bridge-wm/build.sh): no screen saver', file=sys.stderr)
        lock = self.lock_command()
        logind = None
        if lock:
            watch = ROOT / '.local/bridge/logind-watch'
            if self.lock_on_suspend and os.access(watch, os.X_OK):
                logind = [str(watch)]
            elif self.lock_on_suspend:
                print('logind-watch is not built (bridge-wm/build.sh): no lock on suspend', file=sys.stderr)
        self.guard = Screen(prefix=self.prefix, ipc=self.ipc, logs=self.state, env=self.env,
                            saver_command=[self.wine],
                            idle_command=[str(idle)] if saver and os.access(idle, os.X_OK) else None,
                            lock_command=lock, logind_command=logind, dpms=self.dpms,
                            standby=self.shell['marker'] == 'xp-shell.json',
                            agent_command=self.agent_command(), win7=self.win7)
        self.guard.start()

    def lock_command(self):
        """The shell's lock screen, or None. XP's (greeter/xp-lock.c) is kept
        ready (session/screen.py's standby); Windows 7's and ReactOS's
        (greeter/shell-lock.py, in Python) start when the screen locks, so
        that they take no memory while it is unlocked."""
        if not self.lock_screen:
            return None
        if self.shell['name'] in ('win7', 'reactos'):
            assets = self.shell_assets()
            needed = assets / ('system32/authui.dll' if self.win7 else 'system32/msgina.dll')
            if not needed.is_file():
                print(f'no lock screen: missing {needed}', file=sys.stderr, flush=True)
                return None
            return [sys.executable, str(ROOT / 'greeter/shell-lock.py'), '--shell', self.shell['name'],
                    '--assets', str(assets), '--lang', self.language(), '--dpi', str(self.dpi)]
        locker = ROOT / '.local/bridge/xp-lock'
        if not os.access(locker, os.X_OK):
            print('xp-lock is not built (bridge-wm/build.sh): no lock screen', file=sys.stderr)
            return None
        return [str(locker), '--dpi', str(self.dpi), '--assets', str(self.xp_assets())]

    def close_guard(self):
        if self.guard:
            self.guard.close(self.halt)
            self.guard = None
        self.guarded = False

    def tray(self):
        # The taskbar found last time is checked first; a full search asks
        # the X server about every top-level window.
        windows = self.d.screen().root.query_tree().children if self.tray_window is None else [self.tray_window]
        for w in windows:
            try:
                p = w.get_full_property(self.class_atom, X.AnyPropertyType)
                if p and bytes(p.value).rstrip(b'\0').lower() == b'shell_traywnd' and w.get_attributes().map_state == X.IsViewable:
                    if self.tray_window is None or self.tray_window.id != w.id:
                        self.watch(w)
                    self.tray_window = w
                    geometry = w.get_geometry()
                    # Along the screen's edge it is docked to: Windows 7's taskbar
                    # properties (and dragging an unlocked taskbar) dock it left or
                    # right too, where it is narrow and tall.
                    return (max(geometry.width, geometry.height) >= 200 and
                            min(geometry.width, geometry.height) >= 20)
            except error.XError:
                pass
        if self.tray_window is not None:
            self.tray_window = None
            self.watch(None)
            return self.tray()
        return False

    def watch(self, taskbar):
        """Wake for the changes of TASKBAR only, or of every top-level window
        while there is none. Each step of a window drag changes top-level
        windows, and waking for them cost a tenth of a core on an Atom."""
        root = self.d.screen().root
        try:
            if taskbar:
                taskbar.change_attributes(event_mask=X.StructureNotifyMask)
                root.change_attributes(event_mask=X.NoEventMask)
            else:
                root.change_attributes(event_mask=X.SubstructureNotifyMask)
        except error.XError:
            root.change_attributes(event_mask=X.SubstructureNotifyMask)

    def wait(self, processes, timeout=None):
        """Sleep until a window changes, one of the processes exits, a signal comes or the timeout passes.

        It also wakes for the screen savers and the lock screen, and handles them."""
        fds = [self.d.fileno(), self.wakeup[0]]
        if self.guard:
            fds += self.guard.fds()
            guarded = self.guard.processes()
            if any(p.poll() is not None for p in guarded):
                timeout = 0  # exited since it was handled
            processes = (*processes, *guarded)
        for process in [p for p in self.pidfds if p.poll() is not None]:
            os.close(self.pidfds.pop(process))
        for process in processes:
            if process and process.poll() is None:
                if process not in self.pidfds:
                    self.pidfds[process] = os.pidfd_open(process.pid)
                fds.append(self.pidfds[process])
        while True:
            ready = []
            if not self.d.pending_events() and not self.stopping:
                ready = select.select(fds, [], [], timeout)[0]
            try:
                os.read(self.wakeup[0], 512)
            except BlockingIOError:
                pass
            moves = True
            while self.d.pending_events():
                moves = self.d.next_event().type == X.ConfigureNotify and moves
            # Without a timeout the taskbar is up: windows that only move
            # or change size (each step of a drag) need no check.
            if timeout is not None or not moves or self.stopping or set(ready) - {self.d.fileno()}:
                if self.guard and not self.stopping:
                    self.guard.handle()
                return

    def halt(self, *processes):
        """End the processes' groups: SIGTERM together, then SIGKILL after three seconds.

        At the end of a login the display manager kills what is left soon;
        waiting for each group in turn could leave the later ones running."""
        running = []
        for process in processes:
            if process.poll() is None:
                try:
                    os.killpg(process.pid, signal.SIGTERM)
                    running.append(process)
                except ProcessLookupError:
                    pass
        deadline = time.monotonic() + 3
        for process in running:
            try:
                process.wait(timeout=max(0, deadline - time.monotonic()))
            except subprocess.TimeoutExpired:
                pass
            try:
                # Children that ignore SIGTERM, such as Wine's start.exe
                # waiting for its program, go with the group.
                os.killpg(process.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass

    def stop_wine(self):
        server = Path(self.wine).with_name('wineserver')
        for env in self.wine_envs:
            subprocess.run([str(server), '-k'], env=env, timeout=10, check=False)
            subprocess.run([str(server), '-w'], env=env, timeout=10, check=False)

    def configure_outputs(self):
        """Wayland: the outputs' scale and place (wlr-randr), and Win32's primary monitor.

        The compositor puts the primary output first for Xwayland and
        makes it RandR's primary; Wine puts Win32's 0,0 at its top-left.
        Without "primary" in the configuration it is the leftmost output."""
        if self.primary:
            temporary = self.ipc / 'primary.tmp'
            temporary.write_text(str(self.primary) + '\n')
            temporary.replace(self.ipc / 'primary')
        names = []
        try:
            listing = subprocess.run(['wlr-randr', '--json'], env=self.env, capture_output=True,
                                     text=True, timeout=10, check=True).stdout
            names = [o['name'] for o in json.loads(listing) if o.get('enabled', True)]
        except (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError):
            print('wlr-randr is not available: outputs keep their settings', file=sys.stderr)
        command = ['wlr-randr']
        for name, settings in self.outputs.items():
            if name not in names:
                continue
            # One call for all outputs: one at a time, the compositor would
            # move the others out of the way in between.
            command += ['--output', name]
            if 'mode' in settings:
                command += ['--mode', str(settings['mode'])]
            if 'custom_mode' in settings:
                command += ['--custom-mode', str(settings['custom_mode'])]
            if 'position' in settings:
                command += ['--pos', str(settings['position'])]
            if 'scale' in settings:
                command += ['--scale', str(settings['scale'])]
        if len(command) > 1:
            subprocess.run(command, env=self.env, timeout=10, check=False)

    def start_wm(self):
        if not os.access(self.wm_command[0], os.X_OK):
            raise RuntimeError(f'No WM at {self.wm_command[0]}: run bridge-wm/build.sh (scripts/setup.sh does)')
        self.wm = self.spawn(self.wm_command + ['--ipc', str(self.ipc)] +
                             ([] if self.composite else ['--no-composite']), 'wm')

    def check_wm(self, when):
        """Start the WM again when it has ended; raise when it ends too often."""
        if not self.wm or self.wm.poll() is None or self.stopping:
            return
        now = time.monotonic()
        while self.wm_starts and now - self.wm_starts[0] > WM_RESTART_WINDOW:
            self.wm_starts.popleft()
        if len(self.wm_starts) >= WM_RESTARTS:
            raise RuntimeError(f'WM exited {when} again; see wm.log')
        self.wm_starts.append(now)
        message = f'wm exited {when} ({self.wm.returncode}); starting it again'
        print(f'{message}, see wm.log', file=sys.stderr)
        # wm.log, where the message points: after the ended WM's output.
        try:
            with (self.state / 'wm.log').open('a') as log:
                log.write(message + '\n')
        except OSError:
            pass
        self.start_wm()
        self.wait_wm()
        if self.wm.poll() is not None:
            raise RuntimeError(f'WM exited {when}; see wm.log')

    def run(self):
        if self.compositor:
            # win4wine's labwc manages the windows; it ends the session when this exits.
            self.configure_outputs()
        if not self.compositor:
            # The screen resolution that Display Properties kept (session/settings.py).
            try:
                subprocess.run([sys.executable, str(ROOT / 'session/settings.py'), 'display-restore'],
                               env=self.env, timeout=30, check=False)
            except subprocess.TimeoutExpired:
                print('display-restore did not finish', file=sys.stderr)
        self.show_welcome('logon')
        if not self.compositor:
            self.start_wm()
            self.wait_wm()
            self.check_wm('at its start')
        if self.cursor_theme and shutil.which('xsetroot') and not self.compositor:
            # The WM's root cursor comes from the core cursor font; xsetroot takes the theme's.
            subprocess.run(['xsetroot', '-cursor_name', 'left_ptr'], env=self.env, check=False)
        # Linux tray icons (StatusNotifierItem) reach the XP notification
        # area through the proxy; the input method shows its mode there.
        tray = ROOT / '.local/bridge/tray'
        if os.access(tray, os.X_OK):
            self.spawn([str(tray), '--ipc', str(self.ipc)], 'tray')
        else:
            print(f'No tray bridge at {tray}: run bridge-wm/build.sh (scripts/setup.sh does)', file=sys.stderr)
        im = self.start_input_method()
        im_restarts = deque()
        # Install only the shell family in this dedicated prefix. Runtime overrides select them.
        # The keyboard layout is set meanwhile; Wine reads it when it starts.
        keyboard = self.keyboard()
        # The mouse and keyboard settings of Mouse and Keyboard Properties, which
        # Wine passes on as they change (session/settings.py).
        self.spawn([sys.executable, str(ROOT / 'session/settings.py'), 'input-prefix', str(self.prefix)], 'input')
        script, *command = self.shell['stage']
        subprocess.run(['python3', str(ROOT / script), *command, str(self.prefix), '--wine', self.wine], check=True)
        if keyboard:
            try:
                keyboard.wait(timeout=30)
            except subprocess.TimeoutExpired:
                self.halt(keyboard)
        # Wine's desktop process keeps the environment of the program that
        # started it. stage.py stops any Wine it started; this is for one left
        # from an earlier session, so that the shell starts the desktop.
        self.stop_wine()
        crashes = deque()
        attempt = 0
        while not self.stopping:
            self.check_wm('during the session')
            attempt += 1
            self.request.unlink(missing_ok=True)
            ipc_win = 'Z:' + str(self.ipc).replace('/', '\\')
            # The XP session's proxy also follows XP's input languages (session/keyboard.py).
            follow = [str(ROOT / 'session/keyboard.py')] if self.shell['marker'] == 'xp-shell.json' else []
            proxy = self.spawn([self.wine, str(self.proxy), ipc_win, *follow], 'proxy')
            shell = self.spawn([self.wine, self.shell['command']], 'xp-shell')
            started = time.monotonic()
            ready = False
            missing = None  # since when the started shell's taskbar is away
            while not self.stopping:
                self.check_wm('during the session')
                if im and im.poll() is not None:
                    im = self.restart_input_method(im_restarts)
                has_tray = self.tray()
                if has_tray and not ready:
                    ready = True
                    self.status('xp-shell', attempt=attempt)
                    self.hide_welcome()
                    if attempt == 1:
                        self.play_sound('SystemStart')
                    self.start_guard()
                    self.start_removable()
                    # One at a time, while the desktop is already usable
                    self.later((5, self.start_linux_menu), (8, self.start_shell_verbs), (10, self.start_drive_watch),
                               (12, self.start_shares),
                               (15, self.start_network_places), (30, self.pin_recent))
                if ready and has_tray:
                    missing = None
                elif ready and (shell.poll() is not None or self.request.exists()):
                    # The shell exited, or logs off: no waiting for the taskbar.
                    break
                elif ready and missing is None:
                    missing = time.monotonic()
                elif ready and time.monotonic()-missing > TASKBAR_GRACE:
                    break
                if not ready and (time.monotonic()-started > self.readiness_timeout or shell.poll() is not None):
                    break
                if proxy.poll() is not None:
                    break
                # While the shell starts, its taskbar may get its class or
                # size without an event this client sees; check every second.
                next_due = self.run_due()
                self.wait((self.wm, im, proxy, shell), next_due if ready and missing is None else 1)
            if self.stopping:
                break
            self.due = []  # the next shell's start plans them again
            if self.end_requested(shell):
                return
            self.halt(shell)
            self.halt(proxy)
            # Release the prior desktop manager too; environment is inherited at its creation.
            self.stop_wine()
            now = time.monotonic()
            crashes.append(now)
            while crashes and now-crashes[0] > 120:
                crashes.popleft()
            self.status('retry', attempt=attempt, failures=len(crashes))
            if len(crashes) >= self.failures:
                self.fallback()
                return
            time.sleep(1)

    def restart_input_method(self, restarts):
        """Restart an input method that exited, at most three times in two minutes."""
        now = time.monotonic()
        restarts.append(now)
        while restarts and now-restarts[0] > 120:
            restarts.popleft()
        if len(restarts) > 3:
            print('input method keeps exiting; see fcitx5.log', file=sys.stderr)
            return None
        return self.start_input_method()

    def end_requested(self, shell):
        """Finish the session after an XP log off, shut down or restart."""
        try:
            request = self.request.read_text().strip()
        except OSError:
            return False
        if request not in ('logoff', 'shutdown', 'reboot'):
            return False
        self.close_guard()
        self.show_welcome('logoff')
        self.wait_welcome()
        sound = self.play_sound('WindowsLogoff')
        try:
            shell.wait(timeout=30)  # let wineboot end the applications first
        except subprocess.TimeoutExpired:
            pass
        if sound:
            try:
                sound.wait(timeout=10)  # XP's log off sound ends before the session
            except subprocess.TimeoutExpired:
                pass
        self.status('ending', request=request)
        self.tell_welcome('saving')
        self.stopping = True
        command = self.power_commands.get(request)
        if command:
            self.tell_welcome('shutdown')
            time.sleep(0.5)  # for the screen to show the line
            self.powering_off = True
            subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
        return True

    def fallback(self):
        self.hide_welcome()
        if self.guard:
            self.guard.stop_saving()
        env = dict(self.env)
        env.pop('WIN4WINE_EXTERNAL_SHELL', None)
        env.pop('WIN4WINE_SHELL', None)
        # Native shell COM registrations can also affect builtin explorer. Keep
        # recovery independent of both the XP files and their registry entries.
        env['WINEPREFIX'] = str(self.prefix / 'recovery')
        env['WINEDLLOVERRIDES'] = 'explorer,shell32,shdocvw,browseui,shlwapi,comctl32,uxtheme=b;mscoree,mshtml='
        self.wine_envs.append(env)
        self.status('fallback')
        # A Wine desktop plus file browser and a native terminal gives an escape route.
        home = 'Z:' + str(Path.home()).replace('/', '\\')
        fallback = self.spawn([self.wine, 'explorer', home], 'fallback', env)
        terminal = self.spawn(['xterm', '-title', 'XP shell recovery'], 'recovery-terminal', env)
        while not self.stopping:
            self.check_wm('during the fallback')
            if fallback.poll() is not None and terminal.poll() is not None:
                break
            self.wait((self.wm, fallback, terminal))

    def end_programs(self):
        """At a log off, end what else runs in the login session (logoff.py), while the X server is still there."""
        try:
            scope = logoff.login_scope(os.environ.get('DISPLAY'))
            if scope is None:
                return  # not the session's own supervisor
            welcome = [self.welcome.pid] if self.welcome else []
            ended, left = logoff.end(logoff.members(scope), keep=welcome)
        except (OSError, ValueError, subprocess.SubprocessError) as problem:
            print(f'Could not end the login session\'s other programs: {problem}', flush=True)
            return
        for what, names in (('Ended at log off', ended), ('Still running after SIGTERM', left)):
            if names:
                print(f'{what}: {", ".join(names)}', flush=True)

    def close(self):
        self.stopping = True
        self.close_guard()
        self.halt(*(p for p in reversed(self.processes) if p is not self.mounter))
        try:
            self.stop_wine()
            if self.mounter:
                # After Wine, which may hold files open: it locks the encrypted
                # drives it unlocked.
                self.halt(self.mounter)
            if not self.powering_off and not self.compositor:
                # Linux programs that left their process groups. The system ends them
                # itself when it shuts down; a Wayland session is the compositor's.
                self.end_programs()
            if self.powering_off and self.compositor and self.welcome and self.welcome.poll() is None:
                # The compositor ends with this process, and the shut-down screen with it
                # (on X11 it stays as the root window's background): keep it until the
                # system ends the session, as Windows shows it until the power goes off.
                select.select([self.wakeup[0]], [], [], POWER_OFF_WAIT)
        finally:
            # The log-off screen leaves its last image as the root window's background.
            self.hide_welcome()
            for f in self.logs:
                f.close()
            try:
                self.d.close()
            except (error.ConnectionClosedError, OSError):
                pass  # The X server ended first, as when the display manager restarts.
            shutil.rmtree(self.ipc, ignore_errors=True)
            self.status('stopped')


def huge_pages(config):
    """With "huge_pages": false, no transparent huge pages for this process and what it starts, which all inherit it.

    They cost memory: khugepaged turns areas with one used page into whole 2 MB pages."""
    if config.get('huge_pages', True) is not False:
        return
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.prctl(PR_SET_THP_DISABLE, *(ctypes.c_ulong(value) for value in (1, 0, 0, 0))):
        print(f'Could not switch huge pages off: {os.strerror(ctypes.get_errno())}', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--config', type=Path, default=DEFAULT_CONFIG)
    args = parser.parse_args()
    config = json.loads(args.config.read_text())
    huge_pages(config)
    session = Session(config)
    signal.set_wakeup_fd(session.wakeup[1])
    for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
        signal.signal(sig, lambda *_: setattr(session, 'stopping', True))
    try:
        session.run()
    finally:
        session.close()
