#!/usr/bin/env python3
"""Exercise EWMH fullscreen on a single output and on adjacent outputs.

No Microsoft files are needed. The test starts bridge-wm on a private display
and fakes the proxy frame/taskbar with plain X windows. The two-output case
supplies the rectangles in place of RandR while leaving X11 events intact.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from Xlib import X, Xatom, XK, display, protocol
from Xlib.ext import composite, shape, xtest


ROOT = Path(__file__).resolve().parents[1]


def wait(predicate, label, timeout=10):
    until = time.monotonic() + timeout
    while time.monotonic() < until:
        if predicate():
            return
        time.sleep(0.05)
    raise AssertionError(label)


def prop(w, name):
    p = w.get_full_property(atom(name), X.AnyPropertyType)
    return list(p.value) if p else []


def make(root, x, y, width, height, cls=None, hwnd=None, border=0):
    w = root.create_window(x, y, width, height, border, X.CopyFromParent, X.InputOutput, X.CopyFromParent,
                           background_pixel=0x204060, event_mask=X.StructureNotifyMask)
    if cls:
        w.change_property(atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, cls.encode())
    if hwnd:
        w.change_property(atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [hwnd])
    w.map()
    return w


def stack_index(root, w):
    return [child.id for child in root.query_tree().children].index(w.id)


def main(monitors=None):
    global d, atom
    with tempfile.TemporaryDirectory(prefix='fullscreen-') as directory:
        base = Path(directory)
        ipc = base / 'ipc'
        ipc.mkdir(mode=0o700)
        log = (base / 'wm.log').open('w')
        read_fd, write_fd = os.pipe()
        with (base / 'xvfb.log').open('w') as xlog:
            xvfb = subprocess.Popen(['Xvfb', '-displayfd', str(write_fd), '-screen', '0',
                                     '1280x800x24', '-nolisten', 'tcp'],
                                    pass_fds=(write_fd,), stdout=xlog, stderr=xlog)
        os.close(write_fd)
        wm = None
        try:
            with os.fdopen(read_fd) as number:
                chosen = number.readline().strip()
            if not chosen or xvfb.poll() is not None:
                raise AssertionError((base / 'xvfb.log').read_text())
            env = dict(os.environ, DISPLAY=':' + chosen, WIN4WINE_SHELL='win2k', WIN4WINE_WINDOW_SNAP='1')
            d = display.Display(env['DISPLAY'])
            atom = d.intern_atom
            root = d.screen().root
            if monitors:
                layout = base / 'outputs'
                layout.write_text(repr(list(enumerate(monitors, 1))))
                code = (
                    'import ast, sys; from pathlib import Path; '
                    'sys.path.insert(0, sys.argv[1]); import wm; '
                    'wm.monitor_outputs = lambda *_: ast.literal_eval(Path(sys.argv[3]).read_text()); '
                    'wm.Manager(Path(sys.argv[2]), redirect=False).run()'
                )
                command = ['-c', code, str(ROOT / 'bridge-wm'), str(ipc), str(layout)]
            else:
                command = [str(ROOT / 'bridge-wm/wm.py'), '--ipc', str(ipc), '--no-composite']
            wm = subprocess.Popen([sys.executable, *command], env=env, stdout=log, stderr=log)
            wait(lambda: prop(root, '_NET_SUPPORTED'), 'window manager started')
            assert atom('_NET_WM_STATE_FULLSCREEN') in prop(root, '_NET_SUPPORTED'), 'fullscreen advertised'

            g = root.get_geometry()
            primary, secondary = monitors or ((0, 0, g.width, g.height),) * 2
            # The real Win2k taskbar's resize border crosses the seam.
            dock = make(root, primary[0] - 2, primary[1] + primary[3] - 32,
                        primary[2] + 4, 34, 'Shell_TrayWnd', 0x1233)
            proxy = make(root, 40, 40, 300, 200, 'Win4WineProxy', 0x1234)
            native = make(root, 50, 50, 300, 200)
            (ipc / 'frames.tmp').write_text(f'1234 {native.id:x} 4 4 4 4 0 0 0 0\n')
            (ipc / 'frames.tmp').replace(ipc / 'frames.tsv')
            wait(lambda: proxy.get_attributes().map_state == X.IsViewable, 'proxy frame mapped')
            wait(lambda: dock.get_attributes().map_state == X.IsViewable, 'taskbar mapped')
            workareas = [primary[0], primary[1], primary[2], primary[3] - 32]
            if monitors:
                workareas.extend(secondary)
            wait(lambda: prop(root, '_GTK_WORKAREAS_D0') == workareas, 'each output publishes its work area')
            time.sleep(0.2)  # let the first placement settle
            before = native.get_geometry()

            def net_state(window, action, first='_NET_WM_STATE_FULLSCREEN', second=None):
                values = [action, atom(first), atom(second) if second else 0, 1, 0]
                ev = protocol.event.ClientMessage(window=window, client_type=atom('_NET_WM_STATE'),
                                                  data=(32, values))
                root.send_event(ev, event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask)
                d.flush()

            def rect(window):
                r = window.get_geometry()
                return r.x, r.y, r.width, r.height

            def alt_drag(x, y, dest_x, dest_y):
                alt = d.keysym_to_keycode(XK.XK_Alt_L)
                xtest.fake_input(d, X.MotionNotify, x=x, y=y)
                xtest.fake_input(d, X.KeyPress, detail=alt)
                xtest.fake_input(d, X.ButtonPress, detail=1)
                xtest.fake_input(d, X.MotionNotify, x=dest_x, y=dest_y)
                xtest.fake_input(d, X.ButtonRelease, detail=1)
                xtest.fake_input(d, X.KeyRelease, detail=alt)
                d.sync()

            # A toolkit requests fullscreen before it resizes itself (Chrome,
            # GTK); the WM must keep the framed rectangle from before the
            # request, not the screen rectangle the client sets afterwards.
            net_state(native, 1)
            wait(lambda: proxy.get_attributes().map_state != X.IsViewable, 'frame hidden in fullscreen')
            def screen_size():
                r = native.get_geometry()
                return (r.x, r.y, r.width, r.height) == primary
            wait(screen_size, 'framed Linux client fills the primary output only')
            native.configure(x=0, y=0, width=g.width, height=g.height - 16)
            d.flush()
            time.sleep(0.2)
            wait(screen_size, 'fullscreen keeps the manager rectangle')
            move = ipc / '51-1.cmd'
            (ipc / '51-1.tmp').write_text(f'geometry {native.id:x} 12 34 100 150\n')
            (ipc / '51-1.tmp').replace(move)
            wait(lambda: not move.exists(), 'late proxy command consumed')
            assert screen_size(), 'late frame geometry cannot move a fullscreen client'
            alt_drag(primary[0] + 85, primary[1] + 75, primary[0] + 185, primary[1] + 125)
            time.sleep(0.1)
            assert screen_size(), 'Alt+drag leaves fullscreen in place'
            wait(lambda: prop(native, '_NET_FRAME_EXTENTS') == [0, 0, 0, 0], 'no frame extents')
            wait(lambda: stack_index(root, native) > stack_index(root, dock), 'fullscreen above taskbar')

            net_state(native, 0)
            wait(lambda: proxy.get_attributes().map_state == X.IsViewable, 'frame returns')
            def framed():
                r = native.get_geometry()
                return (r.x, r.y, r.width, r.height) == (before.x, before.y, before.width, before.height)
            wait(framed, 'client returns to its framed rectangle')
            wait(lambda: prop(native, '_NET_FRAME_EXTENTS') == [4, 4, 4, 4], 'frame extents return')
            wait(lambda: stack_index(root, native) < stack_index(root, dock), 'taskbar above the restored window')

            # Wine sets the property directly; the same restoration applies.
            native.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32, [atom('_NET_WM_STATE_FULLSCREEN')])
            d.flush()
            wait(lambda: proxy.get_attributes().map_state != X.IsViewable, 'frame hidden again')
            wait(screen_size, 'client covers the screen again')
            net_state(native, 0)
            wait(lambda: proxy.get_attributes().map_state == X.IsViewable, 'frame returns again')
            wait(framed, 'client returns again')

            # Wine windows have no proxy frame. Both the property and the
            # client message must resize the actual window and preserve its size.
            wine_x, wine_y = 130, 105
            if monitors:
                sx, sy, _, _ = secondary
                wine_x, wine_y = (sx + 30, sy - 40) if sy >= primary[3] else (sx - 40, sy + 25)
            wine = make(root, wine_x, wine_y, 260, 220, 'WineTest', 0x1235)
            wait(lambda: wine.get_attributes().map_state == X.IsViewable, 'Wine window mapped')

            before_wine = rect(wine)
            net_state(wine, 1)
            wait(lambda: rect(wine) == secondary, 'Wine fills the output with the most overlap')
            if monitors:
                wait(lambda: stack_index(root, dock) > stack_index(root, wine),
                     'fullscreen on the secondary output leaves the primary taskbar on top')
            menu = root.create_window(secondary[0] + 90, secondary[1] + 90,
                                      100, 140, 0, X.CopyFromParent, X.InputOutput,
                                      X.CopyFromParent, override_redirect=True)
            menu.map()
            d.sync()
            wine.configure(stack_mode=X.Above)
            d.flush()
            wait(lambda: stack_index(root, menu) > stack_index(root, wine), 'Wine popup stays above its fullscreen owner')
            other = make(root, 180, 180, 320, 240)
            wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [other.id], 'other application activated')
            wait(lambda: stack_index(root, other) > stack_index(root, wine), 'inactive fullscreen yields to foreground')
            wait(lambda: stack_index(root, dock) > stack_index(root, wine), 'inactive fullscreen yields to taskbar')
            menu.destroy()
            net_state(wine, 0)
            wait(lambda: rect(wine) == before_wine, 'Wine client restores after message')
            wine.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32, [atom('_NET_WM_STATE_FULLSCREEN')])
            d.flush()
            wait(lambda: rect(wine) == secondary, 'Wine property fills the same output')
            net_state(wine, 0)
            wait(lambda: rect(wine) == before_wine, 'Wine client restores after property change')
            bare = make(root, secondary[0] + 30, secondary[1] + 40, 250, 150, border=4)
            wait(lambda: bare.get_attributes().map_state == X.IsViewable, 'unframed Linux client mapped')
            before_bare = rect(bare)
            net_state(bare, 1)
            wait(lambda: rect(bare) == secondary, 'unframed Linux client fills one output')
            assert bare.get_geometry().border_width == 0, 'fullscreen has no border on the adjoining output'
            bare.configure(border_width=6)
            d.flush()
            time.sleep(0.1)
            assert bare.get_geometry().border_width == 0, 'fullscreen rejects client border changes'
            net_state(bare, 0)
            wait(lambda: rect(bare) == before_bare, 'unframed Linux client restores')
            assert bare.get_geometry().border_width == 4, 'normal border restored'
            if monitors:
                px, py, pw, ph = primary
                inflated = (px - 4, py - 4, pw + 8, ph - 32 + 8)
                bare.configure(x=inflated[0], y=inflated[1], width=inflated[2], height=inflated[3])
                d.flush()
                wait(lambda: rect(bare) == inflated, 'client sends inflated screen geometry first')
                net_state(bare, 1, '_NET_WM_STATE_MAXIMIZED_VERT', '_NET_WM_STATE_MAXIMIZED_HORZ')
                wait(lambda: rect(bare) == (*secondary[:2], secondary[2] - 8, secondary[3] - 8),
                     'an early primary rectangle does not move a maximization off the secondary')
                net_state(bare, 0, '_NET_WM_STATE_MAXIMIZED_VERT', '_NET_WM_STATE_MAXIMIZED_HORZ')
                wait(lambda: rect(bare) == before_bare, 'maximize restores the pre-resize rectangle')
                bare.configure(x=inflated[0], y=inflated[1], width=inflated[2], height=inflated[3])
                d.flush()
                wait(lambda: rect(bare) == inflated, 'client sends its fullscreen geometry first')
                net_state(bare, 1)
                wait(lambda: rect(bare) == secondary, 'early client resize does not switch fullscreen outputs')
                net_state(bare, 0)
                wait(lambda: rect(bare) == before_bare, 'early client resize preserves the restore rectangle')
                sx, sy, sw, sh = secondary
                backdrop = root.create_window(sx - 8, sy + 50, 14, 12, 0, X.CopyFromParent,
                                              background_pixel=0xc03562, override_redirect=True)
                backdrop.map()
                wine.composite_redirect_window(composite.RedirectAutomatic)
                wine.configure(x=inflated[0], y=inflated[1], width=inflated[2], height=inflated[3])
                wine.change_property(atom('_NET_WM_STATE'), Xatom.ATOM, 32,
                                     [atom('_NET_WM_STATE_MAXIMIZED_VERT'), atom('_NET_WM_STATE_MAXIMIZED_HORZ')])
                d.flush()

                def shaped(window, kind):
                    return [(r.x, r.y, r.width, r.height) for r in window.shape_get_rectangles(kind).rectangles]

                wait(lambda: rect(wine) == (sx - 4, sy - 4, sw + 8, sh + 8),
                     'Wine maximization also stays on its original output')
                wait(lambda: shaped(wine, shape.SK.Bounding) == [(4, 4, sw, sh)],
                     'redirected Wine window ends at the work area')
                backdrop.configure(sibling=wine, stack_mode=X.Below)
                wine.clear_area()
                d.sync()

                def pixel(x):
                    return root.get_image(x, sy + 55, 1, 1, X.ZPixmap, 0xffffffff).data

                # Composite redirects the Win32 surface. A Clip-only shape
                # leaves a black strip here, even though drawing is clipped.
                wait(lambda: pixel(sx - 2) == pixel(sx - 6) and pixel(sx + 2) != pixel(sx - 6),
                     'outside the frame the colored window behind it is visible')
                root.warp_pointer(sx - 2, sy + 55)
                d.sync()
                assert root.query_pointer().child.id == backdrop.id, 'outside the frame input passes through'

                custom = [(0, 0, 12, 12), (20, 0, 12, 12)]
                wine.shape_rectangles(shape.SO.Set, shape.SK.Bounding, X.Unsorted, 0, 0, custom)
                d.flush()
                wait(lambda: shaped(wine, shape.SK.Bounding) == [(4, 4, 8, 8), (20, 4, 12, 8)],
                     'the new client shape is intersected with the work area')
                net_state(wine, 0, '_NET_WM_STATE_MAXIMIZED_VERT', '_NET_WM_STATE_MAXIMIZED_HORZ')
                wait(lambda: shaped(wine, shape.SK.Bounding) == custom, 'restore preserves the client shape')
                wine.shape_mask(shape.SO.Set, shape.SK.Bounding, 0, 0, X.NONE)
                backdrop.destroy()
                d.sync()

                native.configure(x=sx + 45, y=sy + 45, width=300, height=200)
                d.flush()
                wait(lambda: rect(native) == (sx + 45, sy + 45, 300, 200), 'framed window on secondary')
                net_state(native, 1, '_NET_WM_STATE_MAXIMIZED_VERT', '_NET_WM_STATE_MAXIMIZED_HORZ')
                (ipc / 'frames.tmp').write_text(f'1234 {native.id:x} 4 4 4 4 1 0 4 4\n')
                (ipc / 'frames.tmp').replace(ipc / 'frames.tsv')
                proxy.configure(x=sx - 4, y=sy - 4, width=sw + 8, height=sh + 8)
                d.flush()
                wait(lambda: shaped(proxy, shape.SK.Bounding) == [(4, 4, sw, sh)],
                     'native proxy frame is clipped to the same output')
                proxy.shape_mask(shape.SO.Set, shape.SK.Bounding, 0, 0, X.NONE)
                d.flush()
                wait(lambda: shaped(proxy, shape.SK.Bounding) == [(4, 4, sw, sh)],
                     'the reset Win32 bounding shape is clipped again')
                native.configure(x=inflated[0], y=inflated[1], width=inflated[2], height=inflated[3])
                d.flush()
                time.sleep(0.1)
                assert rect(native) == secondary, 'a late configure does not move an active maximization'
                net_state(native, 0, '_NET_WM_STATE_MAXIMIZED_VERT', '_NET_WM_STATE_MAXIMIZED_HORZ')
                (ipc / 'frames.tmp').write_text(f'1234 {native.id:x} 4 4 4 4 0 0 4 4\n')
                (ipc / 'frames.tmp').replace(ipc / 'frames.tsv')
                wait(lambda: not proxy.shape_query_extents().bounding_shaped, 'native proxy releases the maximize clip')
                assert not native.shape_query_extents().bounding_shaped

                dragged = make(root, primary[0] + 30, primary[1] + 40, 180, 120)
                wait(lambda: prop(root, '_NET_ACTIVE_WINDOW') == [dragged.id], 'drag client active')
                alt_drag(primary[0] + 60, primary[1] + 60, sx + sw - 1, sy + sh // 2)
                half = sw // 2
                wait(lambda: rect(dragged) == (sx + half, sy, sw - half, sh),
                     'drag snaps to the side of the destination output')
                alt_drag(sx + half + 45, sy + 25, sx + sw // 3, sy + sh // 3)
                wait(lambda: rect(dragged)[2:] == (180, 120), 'drag out restores floating size')
                assert sx <= rect(dragged)[0] < sx + sw and sy <= rect(dragged)[1] < sy + sh
                dragged.destroy()
                d.sync()
                for area in ((primary[0], primary[1], primary[2], primary[3] - 32), secondary):
                    window = make(root, area[0] + 70, area[1] + 80, 260, 180)
                    wait(lambda: window.get_attributes().map_state == X.IsViewable, 'test window mapped')
                    before_maximize = rect(window)
                    net_state(window, 1, '_NET_WM_STATE_MAXIMIZED_VERT', '_NET_WM_STATE_MAXIMIZED_HORZ')
                    wait(lambda: rect(window) == area, 'maximized client fits its monitor and respects its taskbar')
                    net_state(window, 0, '_NET_WM_STATE_MAXIMIZED_VERT', '_NET_WM_STATE_MAXIMIZED_HORZ')
                    wait(lambda: rect(window) == before_maximize, 'maximized client restores')
                if secondary[1] == primary[3]:
                    attached = make(root, secondary[0] + 250, secondary[1] + 100, 160, 120)
                    wait(lambda: attached.get_attributes().map_state == X.IsViewable, 'window on lower output')
                    attached_before = rect(attached)
                    net_state(bare, 1)
                    wait(lambda: rect(bare) == secondary, 'fullscreen before moving the outputs')
                    moved_primary = (0, secondary[3], *primary[2:])
                    moved_secondary = (secondary[0], 0, *secondary[2:])
                    layout.write_text(repr([(1, moved_primary), (2, moved_secondary)]))
                    root.send_event(protocol.event.ConfigureNotify(
                        event=root, window=root, above_sibling=X.NONE, x=0, y=0,
                        width=g.width, height=g.height, border_width=0, override=False),
                        event_mask=X.StructureNotifyMask)
                    d.flush()
                    wait(lambda: rect(bare) == moved_secondary, 'fullscreen follows its output after the swap')
                    wait(lambda: rect(attached) == (attached_before[0], attached_before[1] - secondary[1],
                                                   *attached_before[2:]),
                         'windowed client follows its output rather than remaining on the old coordinates')
                    net_state(bare, 0)
                    moved_bare = (before_bare[0], before_bare[1] - secondary[1], *before_bare[2:])
                    wait(lambda: rect(bare) == moved_bare, 'windowed position follows the same output')
            print('PASS: fullscreen geometry, frame restore and stacking on',
                  'two outputs' if monitors else 'one output')
        finally:
            if wm:
                wm.terminate()
                try:
                    wm.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    wm.kill()
            xvfb.terminate()
            try:
                xvfb.wait(timeout=5)
            except subprocess.TimeoutExpired:
                xvfb.kill()
            log.close()


if __name__ == '__main__':
    main()
    main(((0, 0, 800, 800), (800, 160, 480, 640)))
    main(((0, 0, 1280, 425), (80, 425, 1000, 375)))
