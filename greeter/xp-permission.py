#!/usr/bin/env python3
"""Ask for an administrator's password, over the screen faded to XP's grey
(dimmed as Windows 7's secure desktop in the Windows 7 shell).

  xp-permission.py --assets DIR [--dpi N] [--lock-request PATH]
  xp-permission.py --assets DIR --preview OUT.png    draws it, without X

The session's polkit agent (session/polkit-agent.c) runs it for one request,
a line of JSON on stdin: "cookie", "message", "action", "program" and "users"
({"uid", "name", "fullname"}). It takes a picture of the screen, fades it,
draws the dialog (greeter/permission.py) on a window of its own, which the WM
keeps on top (_WIN4WINE_LOCK), and holds the keyboard and the pointer. The
password box takes input only while it has both. The password goes to
polkit-agent-helper-1, which asks PAM and tells polkit itself; no Wine and no
Microsoft code sees it.

It answers with one line on stdout: "ok" (the helper said SUCCESS), "cancel"
(Escape, Cancel, SIGTERM, the end of stdin, 120 s without a key or a click,
another size of the screen, or a lock screen that shows) or "failed" (three
wrong passwords, no keyboard and pointer after 5 s, a helper that cannot be
asked, or an error). Each way out first lets go of the keyboard and the
pointer, then removes the window, then answers; the X server does the first
two for a prompt that is killed.

Win+L: the prompt holds the keyboard, so the WM does not see it. With
--lock-request it cancels and asks the session to lock (session/screen.py).

--helper COMMAND asks another program than polkit's helper, only for tests.
"""
import argparse
import os
from pathlib import Path
import select
import shlex
import signal
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

NAME = 'xp-permission'
GRAB_RETRY = 0.1  # s between tries to grab


def log(message):
    print(f'xp-permission: {message}', file=sys.stderr, flush=True)


def say(answer):
    try:
        os.write(1, f'{answer}\n'.encode())
    except OSError:
        pass  # The agent is gone.


def parse(arguments=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--dpi', type=int, default=96, help="the XP shell's LogPixels")
    parser.add_argument('--assets', help="extract/extract.py's output; without it, the greeter's")
    parser.add_argument('--preview', metavar='OUT.png', help='draw the dialog over a blue screen, without X')
    parser.add_argument('--lock-request', type=Path, help="the file that asks the session to lock, for Win+L")
    parser.add_argument('--helper', help="instead of polkit's helper (tests)")
    return parser.parse_args(arguments)


def read_line():
    """The request: one line on stdin. None when stdin ends before it."""
    line = b''
    while not line.endswith(b'\n'):
        data = os.read(sys.stdin.fileno(), 65536)
        if not data:
            return None
        line += data
    return line


def load(args, line):
    """(the Dialog, the Prompt) for the request."""
    import json
    import welcome
    assets = Path(args.assets or json.loads(welcome.CONFIG.read_text())['assets'])
    cache = Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache') / 'win4wine/welcome'
    import permission
    if permission.shell_of(assets) in ('reactos', 'win7'):
        # ReactOS's shell: its Tahoma and the LiveCD's CJK fallback (greeter/rosdialog.py);
        # Windows 7's: Segoe UI and Meiryo.
        os.environ['FONTCONFIG_FILE'] = str(welcome.fontconfig(assets / 'fonts', cache))
    else:
        welcome.use_fonts(assets, cache)  # before any text is drawn
    request = permission.Request(line)
    dialog = permission.dialog(assets, args.dpi)
    helper = shlex.split(args.helper) if args.helper else [permission.HELPER]
    return dialog, permission.Prompt(request, dialog.layout, helper)


def show(args, dialog, prompt, signals):
    """The window, until the prompt has its answer."""
    from Xlib import X, XK, display, error
    import permission
    d = display.Display()  # before Gdk: this raises, where Gdk.init ends the process
    keymap = Gdk = None     # loaded once the dialog shows (load_keymap)
    screen = d.screen()
    root, depth = screen.root, screen.root_depth
    lock_atom = d.intern_atom('_WIN4WINE_LOCK')
    lock_key = d.keysym_to_keycode(XK.XK_l)

    def locks(window):
        """Whether WINDOW is a lock screen that shows."""
        try:
            return window.get_full_property(lock_atom, X.AnyPropertyType) is not None \
                and window.get_attributes().map_state == X.IsViewable
        except error.XError:
            return False  # It is gone.

    # First hear of new windows, then look for those that are there.
    root.change_attributes(event_mask=X.SubstructureNotifyMask | X.StructureNotifyMask)
    geometry = root.get_geometry()
    width, height = geometry.width, geometry.height
    # Never two windows that read a password; and the WM keeps the last one on
    # top that showed, so ours must not come at all.
    if any(locks(window) for window in root.query_tree().children):
        log('the screen is locked')
        prompt.stop()
        return

    # A window without a background leaves what is below it where it is.
    window = root.create_window(0, 0, width, height, 0, depth, override_redirect=True, background_pixmap=X.NONE,
                                event_mask=X.KeyPressMask | X.ButtonPressMask | X.ButtonReleaseMask |
                                X.PointerMotionMask | X.VisibilityChangeMask)
    lock = False  # Win+L
    try:
        window.set_wm_name(NAME)
        window.set_wm_class(NAME, 'Win4winePermission')
        window.change_property(lock_atom, d.intern_atom('CARDINAL'), 32, [1])
        window.map()
        window.configure(stack_mode=X.Above)
        d.sync()

        def picture():
            """What the screen shows."""
            data = window.get_image(0, 0, width, height, X.ZPixmap, 0xffffffff).data
            if data != data[:4] * (width * height):
                return data
            # All one color: the driver did not keep the pixels. Stack each window's
            # own image.
            log("the screen below was not kept: taking each window's image")
            canvas = bytearray(root.get_image(0, 0, width, height, X.ZPixmap, 0xffffffff).data)
            for other in root.query_tree().children:
                try:
                    if other.id == window.id or other.get_attributes().map_state != X.IsViewable:
                        continue
                    g = other.get_geometry()
                    left, top = max(g.x, 0), max(g.y, 0)
                    right, bottom = min(g.x + g.width, width), min(g.y + g.height, height)
                    if right <= left or bottom <= top or g.depth not in (24, 32):
                        continue
                    image = other.get_image(left - g.x, top - g.y, right - left, bottom - top, X.ZPixmap, 0xffffffff).data
                except error.XError:
                    continue
                row = (right - left) * 4
                for y in range(bottom - top):
                    start = ((top + y) * width + left) * 4
                    canvas[start:start + row] = image[y * row:(y + 1) * row]
            return bytes(canvas)

        faded = dialog.fade(picture(), width, height)
        background = permission.surface_of(faded, width, height)
        x, y = dialog.current(prompt).origin(width, height)
        pixmap = root.create_pixmap(width, height, depth)
        gc = pixmap.create_gc()

        def put(data, left, top, w, h):
            """Rows of 32 bits per pixel into the pixmap, and onto the screen."""
            rows = max(1, 200000 // (4 * w))  # well under the server's request size
            for start in range(0, h, rows):
                count = min(rows, h - start)
                pixmap.put_image(gc, left, top + start, w, count, X.ZPixmap, depth, 0,
                                 data[4 * w * start:4 * w * (start + count)])
            # Set again: the server may have copied the pixmap.
            window.change_attributes(background_pixmap=pixmap)
            window.clear_area(left, top, w, h)

        frames, drawn, placed = {}, None, None

        def draw(whole=False):
            nonlocal drawn, placed, x, y
            wanted = prompt.version, prompt.caret
            if wanted == drawn and not whole:
                return
            # Windows 7's grows for an error, and stays in the middle.
            layout = dialog.current(prompt)
            x, y = layout.origin(width, height)
            if placed not in (None, (x, y, layout.width, layout.height)):
                whole = True
            placed = x, y, layout.width, layout.height
            # A blinking caret goes between two images.
            if drawn is None or drawn[0] != prompt.version:
                frames.clear()
            if prompt.caret not in frames:
                frames[prompt.caret] = bytes(dialog.render(prompt, background, x, y).get_data())
            data = frames[prompt.caret]
            w, h = layout.width, layout.height
            if whole:
                # At once, so that the screen goes from itself to the finished picture.
                picture = bytearray(faded)
                for line in range(h):
                    start = 4 * ((y + line) * width + x)
                    picture[start:start + 4 * w] = data[4 * w * line:4 * w * (line + 1)]
                put(bytes(picture), 0, 0, width, height)
            else:
                put(data, x, y, w, h)
            drawn = wanted

        def grab():
            keyboard = window.grab_keyboard(True, X.GrabModeAsync, X.GrabModeAsync, X.CurrentTime)
            pointer = window.grab_pointer(
                True, X.ButtonPressMask | X.ButtonReleaseMask | X.PointerMotionMask, X.GrabModeAsync,
                X.GrabModeAsync, X.NONE, X.NONE, X.CurrentTime)
            window.set_input_focus(X.RevertToPointerRoot, X.CurrentTime)
            # Another program may hold one, such as an open menu: it lets go when it
            # notices that it lost the focus.
            if keyboard == X.GrabSuccess and pointer == X.GrabSuccess:
                prompt.grabbed()

        def load_keymap():
            """Gdk, for the keyboard's layout. It takes 0.4 s on an Atom, so it
            comes after the dialog is on the screen and the keyboard grabbed:
            what is typed meanwhile waits in the X connection."""
            nonlocal Gdk, keymap
            import gi
            gi.require_version('Gdk', '3.0')
            from gi.repository import Gdk
            Gdk.init([])
            gdk = Gdk.Display.get_default()
            if gdk is None:
                raise RuntimeError('cannot open the display')
            keymap = Gdk.Keymap.get_for_display(gdk)

        def key(event):
            if event.detail == lock_key and event.state & X.Mod4Mask \
                    and not event.state & (X.ShiftMask | X.ControlMask | X.Mod1Mask):
                if args.lock_request:
                    prompt.stop()
                    return True
                return False
            found, keyval, *_ = keymap.translate_keyboard_state(
                event.detail, Gdk.ModifierType(event.state & 0xff), event.state >> 13 & 3)
            if not found:
                return False
            name, code = Gdk.keyval_name(keyval) or '', Gdk.keyval_to_unicode(keyval)
            if event.state & (X.ControlMask | X.Mod1Mask | X.Mod4Mask):
                name, code = '', 0  # Alt, Ctrl and Windows key combinations do nothing (AltGr is Mod5)
            prompt.key(name, chr(code) if code else '')
            return False

        draw(whole=True)
        prompt.shown()
        grab()  # at once: nothing typed at the dialog may reach another window
        draw()
        d.flush()
        load_keymap()
        stdin = sys.stdin.fileno()
        while prompt.answer is None:
            if not prompt.ready:
                grab()
            while d.pending_events() and prompt.answer is None:
                event = d.next_event()
                if event.type == X.KeyPress and event.window.id == window.id:
                    lock = key(event) or lock
                elif event.type in (X.ButtonPress, X.ButtonRelease) and event.detail == 1:
                    (prompt.press if event.type == X.ButtonPress else prompt.release)(event.root_x - x,
                                                                                      event.root_y - y)
                elif event.type == X.MotionNotify:
                    prompt.motion(event.root_x - x, event.root_y - y)
                elif event.type == X.VisibilityNotify and event.state != X.VisibilityUnobscured:
                    window.configure(stack_mode=X.Above)
                elif event.type == X.ConfigureNotify and event.window.id == root.id:
                    if (event.width, event.height) != (width, height):
                        log('the screen has another size')
                        prompt.stop()
                elif event.type == X.MapNotify and event.window.id != window.id and locks(event.window):
                    log('a lock screen shows')
                    prompt.stop()
            prompt.tick()
            if prompt.answer is not None:
                break
            draw()
            d.flush()
            if d.pending_events():
                continue
            wait = prompt.timeout()
            if not prompt.ready:
                wait = min(wait, GRAB_RETRY)
            ready = select.select([d.fileno(), prompt.fd, stdin, signals], [], [], wait)[0]
            if signals in ready:
                prompt.stop()
            if stdin in ready and not os.read(stdin, 4096):
                prompt.stop()
            if prompt.fd in ready:
                prompt.read()
    finally:
        d.ungrab_keyboard(X.CurrentTime)
        d.ungrab_pointer(X.CurrentTime)
        window.destroy()
        d.sync()
        if lock:
            temporary = args.lock_request.with_name(args.lock_request.name + '.tmp')
            temporary.write_text('lock\n')
            temporary.replace(args.lock_request)


def main():
    args = parse()

    def too_early(*_):  # nothing to let go of yet
        say('cancel')
        os._exit(0)
    signal.signal(signal.SIGTERM, too_early)
    prompt = None
    try:
        line = read_line()
        if line is None:
            say('cancel')
            return 0
        dialog, prompt = load(args, line)
        if args.preview:
            prompt.ready = True
            dialog.preview(prompt, args.preview)
            return 0
        # Signals wake the loop through this pipe.
        signals, wake = os.pipe()
        os.set_blocking(wake, False)
        signal.set_wakeup_fd(wake)
        signal.signal(signal.SIGTERM, lambda *_: None)
        show(args, dialog, prompt, signals)
        answer = prompt.answer or 'failed'
    except Exception as e:
        # Only where and what kind: the text of an error might quote what was typed.
        trace, where = e.__traceback__, ''
        while trace:
            where = f'{Path(trace.tb_frame.f_code.co_filename).name}:{trace.tb_lineno}'
            trace = trace.tb_next
        log(f'failed: {type(e).__name__} at {where}' + (f': {e}' if prompt is None else ''))
        answer = 'failed'
    say(answer)
    return 0


if __name__ == '__main__':
    sys.exit(main())
