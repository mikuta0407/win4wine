#!/usr/bin/env python3
"""Lock the Windows 7 or the ReactOS session behind that shell's own locked screen.

  shell-lock.py --shell win7|reactos --assets DIR [--lang ja|en] [--grace SECONDS] [--behind]
  shell-lock.py --shell win7|reactos --assets DIR --render OUT.png [--size WxH] [--state STATE]

The session supervisor runs it (session/screen.py) as it runs XP's
greeter/xp-lock.c, with the same lines on stdin and stdout, when the screen is
to be locked; it is not kept waiting (no --standby), so nothing of it stays in
memory while the screen is unlocked. Its window covers the screen, the WM
keeps it on top (_WIN4WINE_LOCK), and it holds the keyboard and the pointer.

  Windows 7 (greeter/w7logon.py, from extract/win7.py's files): the user's
  tile with "Locked", the password field and Switch User, as Win+L shows them.
  Switch User shows the display manager's logon screen beside the session
  (dm-tool switch-to-greeter), and this one stays locked.
  ReactOS (greeter/rosdialog.py, from extract/reactos.py's files): msgina's
  "Computer Locked", then after Ctrl+Alt+Delete "Unlock Computer" with the
  user's name and the password.

PAM checks the password (/etc/pam.d/win4wine-lock, greeter/install.sh), for
the session's user only; no Microsoft and no ReactOS code sees it.

With --behind a screen saver is starting: the window waits unmapped until the
screen saver ends, which within --grace seconds of the start unlocks without
a password. Lines on stdin: yield (a screen saver starts over the locked
screen), saver-ended, lock (no grace period any more); on stdout: locked (it
holds the keyboard and the pointer), behind. Exit status: 0 unlocked, 2 it
cannot lock on this machine, any other: it failed.

--render draws one STATE (locked, unlock, wrong) into a PNG file, without X.
"""
import argparse
import ctypes
import ctypes.util
import os
from pathlib import Path
import pwd
import select
import shutil
import signal
import socket
import subprocess
import sys
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

SERVICE = 'win4wine-lock'
PAM_FILE = Path('/etc/pam.d') / SERVICE
NAME = 'win4wine-lock'
CARET_BLINK = 0.53      # s, Windows' default
GRAB_RETRY = 0.1        # s between tries to grab
LONGEST = 127           # characters of a password


def log(message):
    print(f'shell-lock: {message}', file=sys.stderr, flush=True)


def report(line):
    try:
        os.write(1, f'{line}\n'.encode())
    except OSError:
        pass  # The session is gone.


# PAM --------------------------------------------------------------------

class PamMessage(ctypes.Structure):
    _fields_ = [('msg_style', ctypes.c_int), ('msg', ctypes.c_char_p)]


class PamResponse(ctypes.Structure):
    _fields_ = [('resp', ctypes.c_void_p), ('resp_retcode', ctypes.c_int)]


CONVERSE = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.POINTER(ctypes.POINTER(PamMessage)),
                            ctypes.POINTER(ctypes.POINTER(PamResponse)), ctypes.c_void_p)


class PamConversation(ctypes.Structure):
    _fields_ = [('conv', CONVERSE), ('appdata_ptr', ctypes.c_void_p)]


PAM_PROMPT_ECHO_OFF, PAM_PROMPT_ECHO_ON = 1, 2


def pam_check(user, password):
    """Whether PASSWORD is USER's (pam_unix takes about two seconds to say no)."""
    pam = ctypes.CDLL(ctypes.util.find_library('pam') or 'libpam.so.0')
    libc = ctypes.CDLL(None)
    libc.calloc.restype, libc.calloc.argtypes = ctypes.c_void_p, [ctypes.c_size_t, ctypes.c_size_t]
    libc.strdup.restype, libc.strdup.argtypes = ctypes.c_void_p, [ctypes.c_char_p]
    secret = password.encode()

    def converse(count, messages, responses, _):
        # PAM frees the answers: they come from the C library's heap.
        answers = libc.calloc(count, ctypes.sizeof(PamResponse))
        if not answers:
            return 5  # PAM_BUF_ERR
        array = ctypes.cast(answers, ctypes.POINTER(PamResponse))
        for i in range(count):
            style = messages[i].contents.msg_style
            if style == PAM_PROMPT_ECHO_OFF:
                array[i].resp = libc.strdup(secret)
            elif style == PAM_PROMPT_ECHO_ON:
                array[i].resp = libc.strdup(user.encode())
        responses[0] = array
        return 0

    callback = CONVERSE(converse)
    conversation = PamConversation(callback, None)
    handle = ctypes.c_void_p()
    pam.pam_start.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.POINTER(PamConversation),
                              ctypes.POINTER(ctypes.c_void_p)]
    pam.pam_authenticate.argtypes = pam.pam_acct_mgmt.argtypes = [ctypes.c_void_p, ctypes.c_int]
    pam.pam_end.argtypes = [ctypes.c_void_p, ctypes.c_int]
    status = pam.pam_start(SERVICE.encode(), user.encode(), ctypes.byref(conversation), ctypes.byref(handle))
    if status:
        return False
    status = pam.pam_authenticate(handle, 0)
    if not status:
        status = pam.pam_acct_mgmt(handle, 0)
    pam.pam_end(handle, status)
    return status == 0


# The shells' screens ------------------------------------------------------

def user_picture(user):
    """The user's picture, as Linux keeps it (AccountsService, ~/.face), or None."""
    for path in (Path('/var/lib/AccountsService/icons') / user, Path.home() / '.face'):
        if path.is_file():
            return str(path)
    return None


class Windows7:
    """Windows 7's locked computer (greeter/w7logon.py)."""

    def __init__(self, assets, user, lang):
        import w7logon
        self.w = w7logon
        self.screen = w7logon.Screen(w7logon.Assets(assets), user, user_picture(user))
        self.screen.locked = True
        self.backgrounds = {}

    def password(self):
        return self.screen.password

    def caret_shown(self):
        s = self.screen
        return s.focus == 'password' and not s.message and not s.busy

    def render(self, width, height):
        # The background is scaled once.
        assets = self.screen.assets
        if (width, height) not in self.backgrounds:
            self.backgrounds[(width, height)] = assets.background(width, height)
        original, assets.background = assets.background, lambda w, h: self.backgrounds[(w, h)]
        try:
            return self.screen.render(width, height)
        finally:
            assets.background = original

    def checking(self, busy):
        self.screen.busy = busy

    def wrong(self):
        s = self.screen
        s.message = s.assets.string(self.w.IDS_WRONG)
        s.password, s.focus = '', 'ok'

    def reset(self):
        s = self.screen
        s.password, s.message, s.focus, s.busy, s.hover, s.pressed = '', None, 'password', False, None, None

    def press(self, width, height, x, y):
        s = self.screen
        target = s.hit(width, height, x, y)
        if target is not None:
            s.focus = target if target != 'tile' else 'password'
            if target != 'password':
                s.pressed = target

    def release(self, width, height, x, y):
        s = self.screen
        pressed, s.pressed = s.pressed, None
        if pressed is not None and s.hit(width, height, x, y) == pressed:
            return self.activate(pressed)
        return None

    def motion(self, width, height, x, y):
        s = self.screen
        hover = s.hit(width, height, x, y)
        changed = hover != s.hover
        s.hover = hover
        return changed

    def activate(self, target):
        s = self.screen
        if target == 'submit':
            return 'check'
        if target == 'ok':
            s.message, s.focus = None, 'password'
        elif target == 'switch':
            s.password = ''
            return 'switch'
        # accessibility: Windows 7 opens its Ease of Access options; there are none here
        return None

    def key(self, name, character, ctrl, alt, shift):
        s = self.screen
        if s.message:
            if name in ('Return', 'KP_Enter', 'space', 'Escape'):
                return self.activate('ok')
            return None
        order = ('password', 'submit', 'switch', 'accessibility')
        if name in ('Tab', 'ISO_Left_Tab'):
            step = -1 if name == 'ISO_Left_Tab' or shift else 1
            current = order.index(s.focus) if s.focus in order else 0
            s.focus = order[(current + step) % len(order)]
        elif alt and name.lower() == 'w':
            return self.activate('switch')
        elif name in ('Return', 'KP_Enter'):
            return self.activate('submit' if s.focus in ('password', 'submit') else s.focus)
        elif name == 'space' and s.focus != 'password':
            return self.activate(s.focus)
        elif name == 'Escape':
            s.password = ''
        elif s.focus == 'password':
            if name == 'BackSpace':
                s.password = s.password[:-1]
            elif character and character.isprintable() and not ctrl and not alt and len(s.password) < LONGEST:
                s.password += character
            s.caret = True
        return None


class ReactOS:
    """ReactOS's "Computer Locked" and "Unlock Computer" (greeter/rosdialog.py)."""

    def __init__(self, assets, user, lang):
        import rosdialog
        self.d = rosdialog
        domain = socket.gethostname().split('.')[0].upper()
        self.screen = rosdialog.Screen(rosdialog.Assets(assets, lang), user, domain)
        self.screen.page = 'locked'
        self.screen.lock_message = self.screen.assets.string(rosdialog.IDS_LOCKMSG).replace('%s', '{}', 2).format(
            domain, user)
        self.user = user

    def password(self):
        return self.screen.password

    def caret_shown(self):
        s = self.screen
        return s.page == 'unlock' and not s.message and s.focus in (self.d.IDC_UNLOCK_USERNAME,
                                                                     self.d.IDC_UNLOCK_PASSWORD)

    def render(self, width, height):
        return self.screen.render(width, height)

    def checking(self, busy):
        pass

    def wrong(self):
        s, d = self.screen, self.d
        s.message = (s.assets.string(d.IDS_COMPUTERLOCKED), s.assets.string(d.IDS_LOCKEDWRONGPASSWORD))
        s.password, s.focus = '', d.IDC_UNLOCK_PASSWORD

    def reset(self):
        s = self.screen
        s.page, s.password, s.message, s.pressed, s.user = 'locked', '', None, None, self.user

    def press(self, width, height, x, y):
        s, d = self.screen, self.d
        if s.page != 'unlock' or s.message:
            return
        target = s.hit(width, height, x, y)
        if target is not None:
            s.focus = target
            if target not in (d.IDC_UNLOCK_USERNAME, d.IDC_UNLOCK_PASSWORD):
                s.pressed = target

    def release(self, width, height, x, y):
        s = self.screen
        pressed, s.pressed = s.pressed, None
        if pressed is not None and s.hit(width, height, x, y) == pressed:
            return self.activate(pressed)
        return None

    def motion(self, width, height, x, y):
        return False

    def activate(self, ident):
        s, d = self.screen, self.d
        if ident == 1:
            # Only the session's user (Windows also lets an administrator log the user off).
            return 'check' if s.user == self.user else 'wrong'
        if ident == 2:
            self.reset()
        return None

    def key(self, name, character, ctrl, alt, shift):
        s, d = self.screen, self.d
        if s.message:
            if name in ('Return', 'KP_Enter', 'space', 'Escape'):
                s.message = None
            return None
        if s.page == 'locked':
            if ctrl and alt and name in ('Delete', 'KP_Delete'):
                s.page, s.user, s.password, s.focus = 'unlock', self.user, '', d.IDC_UNLOCK_PASSWORD
            return None
        order = s.tab_order()
        if name in ('Tab', 'ISO_Left_Tab'):
            step = -1 if name == 'ISO_Left_Tab' or shift else 1
            current = order.index(s.focus) if s.focus in order else 0
            s.focus = order[(current + step) % len(order)]
        elif name in ('Return', 'KP_Enter'):
            return self.activate(s.focus if s.focus == 2 else 1)
        elif name == 'Escape':
            return self.activate(2)
        elif name == 'space' and s.focus in (1, 2):
            return self.activate(s.focus)
        elif s.focus in (d.IDC_UNLOCK_USERNAME, d.IDC_UNLOCK_PASSWORD):
            field = 'user' if s.focus == d.IDC_UNLOCK_USERNAME else 'password'
            value = getattr(s, field)
            if name == 'BackSpace':
                value = value[:-1]
            elif character and character.isprintable() and not ctrl and not alt and len(value) < LONGEST:
                value += character
            setattr(s, field, value)
            s.caret = True
        return None


SHELLS = {'win7': Windows7, 'reactos': ReactOS}


def load(args, user):
    """The shell's screen, with fontconfig pointed at its fonts."""
    import welcome
    cache = Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache') / 'win4wine/lock'
    os.environ['FONTCONFIG_FILE'] = str(welcome.fontconfig(Path(args.assets) / 'fonts', cache))
    return SHELLS[args.shell](Path(args.assets), user, args.lang)


# The window -------------------------------------------------------------

class Lock:
    def __init__(self, args, shell, user):
        from Xlib import X, display
        self.X = X
        self.args, self.shell, self.user = args, shell, user
        self.d = display.Display()
        screen = self.d.screen()
        self.root, self.depth = screen.root, screen.root_depth
        geometry = self.root.get_geometry()
        self.width, self.height = geometry.width, geometry.height
        self.window = self.root.create_window(
            0, 0, self.width, self.height, 0, self.depth, override_redirect=True, background_pixel=0,
            event_mask=X.KeyPressMask | X.ButtonPressMask | X.ButtonReleaseMask | X.PointerMotionMask |
            X.VisibilityChangeMask)
        self.window.set_wm_name(NAME)
        self.window.set_wm_class(NAME, 'Win4wineLock')
        self.window.change_property(self.d.intern_atom('_WIN4WINE_LOCK'), self.d.intern_atom('CARDINAL'), 32, [1])
        self.pixmap = self.root.create_pixmap(self.width, self.height, self.depth)
        self.gc = self.pixmap.create_gc()
        self.shown = self.grabbed = self.reported = False
        self.keymap = self.Gdk = None
        self.started = time.monotonic()
        self.grace = args.grace
        self.caret_at = time.monotonic() + CARET_BLINK

    def draw(self):
        surface = self.shell.render(self.width, self.height)
        surface.flush()
        data, stride = bytes(surface.get_data()), surface.get_stride()
        rows = max(1, 200000 // stride)
        for top in range(0, self.height, rows):
            count = min(rows, self.height - top)
            self.pixmap.put_image(self.gc, 0, top, self.width, count, self.X.ZPixmap, self.depth, 0,
                                  data[top * stride:(top + count) * stride])
        self.window.change_attributes(background_pixmap=self.pixmap)
        self.window.clear_area(0, 0, self.width, self.height)
        self.d.flush()

    def front(self):
        self.shell.reset()
        self.draw()
        self.window.map()
        self.window.configure(stack_mode=self.X.Above)
        self.shown = True
        self.grab()

    def behind(self):
        self.ungrab()
        self.window.unmap()
        self.d.flush()
        self.shown = False
        report('behind')

    def grab(self):
        X = self.X
        keyboard = self.window.grab_keyboard(True, X.GrabModeAsync, X.GrabModeAsync, X.CurrentTime)
        pointer = self.window.grab_pointer(True, X.ButtonPressMask | X.ButtonReleaseMask | X.PointerMotionMask,
                                           X.GrabModeAsync, X.GrabModeAsync, X.NONE, X.NONE, X.CurrentTime)
        # Another program may hold one, such as an open menu: it lets go when it
        # notices that it lost the focus.
        self.window.set_input_focus(X.RevertToPointerRoot, X.CurrentTime)
        self.d.flush()
        self.grabbed = keyboard == X.GrabSuccess and pointer == X.GrabSuccess
        if self.grabbed and not self.reported:
            self.reported = True
            report('locked')

    def ungrab(self):
        self.d.ungrab_keyboard(self.X.CurrentTime)
        self.d.ungrab_pointer(self.X.CurrentTime)
        self.grabbed = False

    def load_keymap(self):
        """Gdk, for the keyboard's layout, after the screen is locked."""
        import gi
        gi.require_version('Gdk', '3.0')
        from gi.repository import Gdk
        Gdk.init([])
        display = Gdk.Display.get_default()
        if display is None:
            raise RuntimeError('cannot open the display')
        self.Gdk, self.keymap = Gdk, Gdk.Keymap.get_for_display(display)

    def key(self, event):
        X, Gdk = self.X, self.Gdk
        found, keyval, *_ = self.keymap.translate_keyboard_state(
            event.detail, Gdk.ModifierType(event.state & 0xff), event.state >> 13 & 3)
        if not found:
            return None
        name, code = Gdk.keyval_name(keyval) or '', Gdk.keyval_to_unicode(keyval)
        return self.shell.key(name, chr(code) if code else '', bool(event.state & X.ControlMask),
                              bool(event.state & X.Mod1Mask), bool(event.state & X.ShiftMask))

    def act(self, action):
        """What a key or a click asked for; True when the screen is unlocked."""
        if action == 'check':
            self.shell.checking(True)
            self.draw()
            if pam_check(self.user, self.shell.password()):
                return True
            self.shell.checking(False)
            self.shell.wrong()
        elif action == 'wrong':
            self.shell.wrong()
        elif action == 'switch':
            switch_user()
        self.draw()
        return False

    def run(self, stdin, signals):
        X = self.X
        if self.args.behind:
            report('behind')
        else:
            self.front()
        saver_ended = False
        buffered = b''
        while True:
            while self.d.pending_events():
                event = self.d.next_event()
                if not self.shown:
                    continue
                action = None
                if event.type == X.KeyPress and self.keymap:
                    action = self.key(event)
                    self.draw()
                elif event.type in (X.ButtonPress, X.ButtonRelease) and event.detail == 1:
                    if event.type == X.ButtonPress:
                        self.shell.press(self.width, self.height, event.root_x, event.root_y)
                    else:
                        action = self.shell.release(self.width, self.height, event.root_x, event.root_y)
                    self.draw()
                elif event.type == X.MotionNotify:
                    if self.shell.motion(self.width, self.height, event.root_x, event.root_y):
                        self.draw()
                elif event.type == X.VisibilityNotify and event.state != X.VisibilityUnobscured:
                    self.window.configure(stack_mode=X.Above)
                if action and self.act(action):
                    return 0
            if self.shown and self.grabbed and self.keymap is None:
                self.load_keymap()
            now = time.monotonic()
            if self.shown and now >= self.caret_at:
                self.caret_at = now + CARET_BLINK
                if self.shell.caret_shown():
                    self.shell.screen.caret = not self.shell.screen.caret
                    self.draw()
            wait = max(0.0, self.caret_at - now)
            if self.shown and not self.grabbed:
                wait = min(wait, GRAB_RETRY)
            ready = select.select([self.d.fileno(), signals] + ([stdin] if stdin is not None else []), [], [],
                                  wait)[0]
            if signals in ready and os.read(signals, 64):
                # The session ends (or the lock is to be started again: screen.py
                # starts another for a lock screen that ends while locked).
                return 1
            if self.shown and not self.grabbed:
                self.grab()
            if stdin is not None and stdin in ready:
                data = os.read(stdin, 4096)
                if not data:
                    # The supervisor is gone; the screen stays locked until it is unlocked.
                    stdin = None
                buffered += data
                while b'\n' in buffered:
                    line, buffered = buffered.split(b'\n', 1)
                    command = line.decode().strip()
                    if command == 'yield' and self.shown:
                        self.behind()
                    elif command == 'saver-ended' and not self.shown:
                        saver_ended = True
                    elif command == 'lock':
                        self.grace = 0
                        if not self.shown:
                            self.front()
                if saver_ended:
                    saver_ended = False
                    if time.monotonic() - self.started < self.grace:
                        return 0
                    self.front()

    def close(self):
        try:
            self.ungrab()
            self.window.destroy()
            self.d.sync()
        except Exception:
            pass


def switch_user():
    """The display manager's logon screen beside this session (LightDM)."""
    tool = shutil.which('dm-tool')
    if not tool:
        log('no dm-tool: Switch User does nothing')
        return
    subprocess.Popen([tool, 'switch-to-greeter'], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                     start_new_session=True)


def parse(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--shell', choices=sorted(SHELLS), required=True)
    parser.add_argument('--assets', required=True, help="the shell's extracted files")
    parser.add_argument('--lang', default='en', help="ReactOS's dialogs' language (ja or en)")
    parser.add_argument('--dpi', type=int, default=96, help='not used: the screens are drawn at 96 DPI')
    parser.add_argument('--grace', type=float, default=0)
    parser.add_argument('--behind', action='store_true')
    parser.add_argument('--render', metavar='OUT.png')
    parser.add_argument('--size', default='1024x768')
    parser.add_argument('--state', default='locked', choices=('locked', 'unlock', 'wrong'))
    parser.add_argument('--user')
    return parser.parse_args(arguments)


def render(args, shell):
    width, height = (int(n) for n in args.size.split('x'))
    if args.state in ('unlock', 'wrong'):
        shell.key('Delete', '', True, True, False)
    if args.state == 'wrong':
        shell.wrong()
    shell.render(width, height).write_to_png(args.render)


def main():
    args = parse()
    user = args.user or pwd.getpwuid(os.getuid()).pw_name
    try:
        shell = load(args, user)
    except Exception as e:
        log(f'cannot draw the lock screen: {type(e).__name__}: {e}')
        return 2
    if args.render:
        render(args, shell)
        return 0
    if not PAM_FILE.is_file():
        log(f'{PAM_FILE} is missing (greeter/install.sh): no lock screen')
        return 2
    # Signals end the loop through this pipe, so that the grabs are let go of.
    signals, wake = os.pipe()
    os.set_blocking(wake, False)
    signal.set_wakeup_fd(wake)
    for number in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
        signal.signal(number, lambda *_: None)
    try:
        lock = Lock(args, shell, user)
    except Exception as e:
        log(f'cannot open the display: {e}')
        return 1
    try:
        return lock.run(sys.stdin.fileno(), signals)
    except Exception as e:
        # Only where and what kind: the text of an error might quote what was typed.
        trace, where = e.__traceback__, ''
        while trace:
            where = f'{Path(trace.tb_frame.f_code.co_filename).name}:{trace.tb_lineno}'
            trace = trace.tb_next
        log(f'failed: {type(e).__name__} at {where}')
        return 1
    finally:
        lock.close()


if __name__ == '__main__':
    sys.exit(main())
