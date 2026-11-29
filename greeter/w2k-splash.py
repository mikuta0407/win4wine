#!/usr/bin/env python3
"""Show Windows 2000's "please wait" status dialog while the shell starts, or while the session ends.

The session supervisor runs this, as it runs greeter/xp-splash.py for XP.
msgina's status dialog (2450, "お待ちください...") sits on the
winlogon desktop's colour, its one line taken from winlogon.exe's own
status strings: 'logon' shows 個人設定を適用しています... while the shell
starts; 'logoff' changes its line for each word read from stdin ('logoff',
'saving', 'shutdown'). It exits with status 2 when Windows 2000's files
are not set up (greeter/install.sh), so the session goes on without it.
The window stays above the windows mapped after it.
"""
import argparse
import os
from pathlib import Path
import select
import signal
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))

# winlogon.exe's status strings (its table has no "logging off" line of
# XP's; the log-off word takes the first step of winlogon's own sequence).
STATUS = {'logon': 1679, 'logoff': 1680, 'saving': 1687}


def present(display, window, frame):
    """Queue a complete frame for the next display refresh with X Present."""
    from Xlib.protocol import rq

    class SelectInput(rq.Request):
        _request = rq.Struct(rq.Card8('opcode'), rq.Opcode(3), rq.RequestLength(),
                             rq.Card32('event_id'), rq.Window('window'), rq.Card32('mask'))

    class Pixmap(rq.Request):
        _request = rq.Struct(rq.Card8('opcode'), rq.Opcode(1), rq.RequestLength(),
                             rq.Window('window'), rq.Pixmap('frame'), rq.Card32('serial'), rq.Pad(56))

    extension = display.query_extension('Present')
    if not extension or not display.has_extension('Generic Event Extension'):
        return None
    event_id = display.display.allocate_resource_id()
    failed = []

    def on_error(error, request):
        failed.append(error)
        return True

    SelectInput(display=display.display, opcode=extension.major_opcode,
                event_id=event_id, window=window, mask=2, onerror=on_error)
    # A zero MSC with default (synchronous) options targets the next vblank.
    Pixmap(display=display.display, opcode=extension.major_opcode,
           window=window, frame=frame, serial=1, onerror=on_error)
    display.sync()
    if failed:
        print(f'w2k-splash: cannot present the desktop ({failed[0]})', file=sys.stderr)
        return None

    def completed(event):
        return (getattr(event, 'extension', None) == extension.major_opcode
                and event.evtype == 1 and struct.unpack_from('=I', event.data, 2)[0] == event_id)

    return completed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices=('logon', 'logoff'))
    parser.add_argument('--dpi', type=int, default=96, help="the shell's LogPixels (the dialogs are drawn at 96)")
    parser.add_argument('--power-dialog-fd', type=int)
    parser.add_argument('--config', type=Path, help='read the assets and language from the prefix')
    args = parser.parse_args()
    commands = sys.stdin.buffer
    if args.mode == 'logon' and select.select([commands], [], [], 0)[0]:
        # Explorer already finished while this process was being started.
        return 0
    try:
        import w2kdialog
        import xdraw
        from Xlib import X, display, error
        from Xlib.ext import composite
        cache = Path.home() / '.local/win4wine/win2k-greeter'
        _, assets = w2kdialog.setup(cache, args.config or w2kdialog.CONFIG)
        if assets.winlogon is None:
            raise FileNotFoundError('missing system32/winlogon.exe')
    except Exception as e:  # Not set up: the session runs without it.
        print(f'w2k-splash: {e}', file=sys.stderr)
        return 2
    screen = w2kdialog.Screen(assets)
    if args.power_dialog_fd is not None:
        try:
            with os.fdopen(args.power_dialog_fd, 'wb') as output:
                w2kdialog.status_surface(screen, w2kdialog.shutdown_text(assets)).write_to_png(output)
        except (OSError, w2kdialog.cairo.Error) as failure:
            print(f'w2k-splash: {failure}', file=sys.stderr)
    d = display.Display()
    root = d.screen().root
    width, height = root.get_geometry().width, root.get_geometry().height
    depth = d.screen().root_depth
    background = screen.background(1, 1)
    rectangles = xdraw.monitor_rectangles(d, width, height)
    surface = w2kdialog.StatusScreen(screen, assets.winlogon_string(STATUS[args.mode]),
                                     width, height, rectangles)
    image = xdraw.pixmap(d, surface.base)
    overlay = False
    power = args.power_dialog_fd is not None
    if (args.mode == 'logon' or power) and d.has_extension('Composite') and not os.environ.get('WAYLAND_DISPLAY'):
        version = d.composite_query_version()
        selection = d.intern_atom(f'_NET_WM_CM_S{d.get_default_screen()}')
        overlay = (version.major_version, version.minor_version) >= (0, 3) and not d.get_selection_owner(selection)
    if args.mode == 'logon' and select.select([commands], [], [], 0)[0]:
        return 0
    if overlay:
        # The overlay stays above normal X windows during either transition.
        if args.mode == 'logon':
            # Redirect the desktop and taskbar before Explorer paints them.
            root.composite_redirect_subwindows(composite.RedirectAutomatic)
        parent = root.composite_get_overlay_window().overlay_window
    else:
        parent = root
        root.change_attributes(event_mask=X.SubstructureNotifyMask)
    window = parent.create_window(0, 0, width, height, 0, depth, override_redirect=True,
                                  background_pixmap=image, event_mask=X.ExposureMask)
    gc = window.create_gc()
    window.set_wm_name('win4wine-splash')
    window.map()
    image.free()
    d.flush()

    def show(word, *, synchronized=False):
        nonlocal surface, phase, handoff_wave
        text = w2kdialog.shutdown_text(assets) if word == 'shutdown' else assets.winlogon_string(STATUS[word])
        surface = w2kdialog.StatusScreen(screen, text, width, height, rectangles)
        handoff_wave = word == 'shutdown' and power
        phase = surface.phase(handoff=handoff_wave)
        if phase:
            cr = w2kdialog.cairo.Context(surface.base)
            for x, y, _, _ in reversed(surface.rects):
                surface.draw_wave(cr, x, y, phase)
        image = xdraw.pixmap(d, surface.base)
        window.change_attributes(background_pixmap=image)
        window.clear_area()
        if word == 'shutdown' and power and d.has_extension('XFIXES'):
            version = d.xfixes_query_version()
            if version.major_version >= 4:
                window.xfixes_hide_cursor()
        try:
            return present(d, window, image) if synchronized else None
        finally:
            image.free()
            d.flush()

    def acknowledge(word):
        if args.mode == 'logoff':
            # The supervisor can proceed as soon as the X server draws the frame.
            d.sync()
            print(word, flush=True)

    def leave_background(image):
        connection = display.Display(d.get_display_name())
        try:
            xdraw.set_root_background(connection, image)
        finally:
            connection.close()

    if args.mode == 'logon':
        d.sync()
        leave_background(background)

    def finish(*_):
        if args.mode == 'logoff':
            # Keep the last line on the screen until the display manager ends the X server.
            cr = w2kdialog.cairo.Context(surface.base)
            for x, y, _, _ in reversed(surface.rects):
                surface.draw_wave(cr, x, y, phase)
            leave_background(surface.base)
        sys.exit(0)

    def present_desktop(ids):
        frame = root.create_pixmap(width, height, depth)
        pixel = d.screen().default_colormap.alloc_color(*(channel * 257 for channel in w2kdialog.DESKTOP)).pixel
        fill = frame.create_gc(foreground=pixel)
        frame.fill_rectangle(fill, 0, 0, width, height)
        fill.free()
        copy_error = error.CatchError()
        try:
            for xid in ids:
                shell_window = d.create_resource_object('window', int(xid, 16))
                geometry = shell_window.get_geometry()
                origin = root.translate_coords(shell_window, 0, 0)
                source = shell_window.composite_name_window_pixmap(onerror=copy_error)
                frame.copy_area(gc, source, 0, 0, geometry.width, geometry.height, origin.x, origin.y,
                                onerror=copy_error)
                source.free(onerror=copy_error)
            d.sync()
            if copy_error.get_error():
                return None
            return present(d, window, frame)
        finally:
            # Present holds its own reference while the frame is queued.
            frame.free()

    phase = 0
    handoff_wave = False
    signal.signal(signal.SIGTERM, finish)
    acknowledge(args.mode)
    presenting = None
    shutting_down = None
    while True:
        fds = [d.fileno()] + ([commands] if commands is not None else [])
        timeout = None if presenting or shutting_down else w2kdialog.STATUS_FRAME_MS / 1000
        ready, _, _ = select.select(fds, [], [], 0 if d.pending_events() else timeout)
        if commands in ready:
            data = os.read(commands.fileno(), 256)
            if not data:
                commands = None
                if args.mode == 'logon' and presenting is None:
                    return 0
            for line in data.decode(errors='replace').splitlines():
                if not line.strip():
                    continue
                word, *ids = line.split()
                if word == 'desktop':
                    try:
                        presenting = present_desktop(ids) if overlay and ids else None
                    except error.XError:
                        presenting = None
                    if presenting is None:
                        return 0
                elif word == 'shutdown' or word in STATUS:
                    wait_for_frame = (word == 'shutdown' and args.mode == 'logoff'
                                      and not os.environ.get('WAYLAND_DISPLAY'))
                    shutting_down = show(word, synchronized=wait_for_frame)
                    if word == 'shutdown' and shutting_down is None:
                        acknowledge(word)
        while d.pending_events():
            event = d.next_event()
            if presenting and presenting(event):
                print('w2k-splash: desktop presented', file=sys.stderr)
                return 0
            if shutting_down and shutting_down(event):
                shutting_down = None
                acknowledge('shutdown')
            # Stay above what the session maps or raises meanwhile.
            mapped = event.type == X.MapNotify and event.window.id != window.id
            raised = event.type == X.ConfigureNotify and event.window.id != window.id and \
                getattr(event.above_sibling, 'id', event.above_sibling) == window.id
            if not overlay and (mapped or raised):
                window.configure(stack_mode=X.Above)
                d.flush()
        if presenting is None and shutting_down is None:
            current_phase = surface.phase(handoff=handoff_wave)
            if current_phase == phase:
                continue
            phase = current_phase
            _, _, w, h = surface.rect
            patch = w2kdialog.cairo.ImageSurface(w2kdialog.cairo.FORMAT_RGB24, w, h)
            surface.draw_wave(w2kdialog.cairo.Context(patch), 0, 0, phase)
            image = xdraw.pixmap(d, patch)
            for x, y, w, h in reversed(surface.rects):
                window.copy_area(gc, image, 0, 0, w, h, x, y)
            image.free()
            d.flush()


if __name__ == '__main__':
    sys.exit(main())
