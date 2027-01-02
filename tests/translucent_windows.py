#!/usr/bin/env python3
"""Translucent windows in the X11 sessions: bridge-wm/blend.c, and bridge-wm/frames.c, which does the
same while it shows whole pictures. On an X server of its own (Xvfb), with windows as Wine makes them
(an alpha channel, _WIN4WINE_HWND) and without Wine: the colors, moving, what is under and over them, two
of them, their shape, the constant opacity, clicks, and a Linux program's window, which stays opaque.

    tests/translucent_windows.py

It runs .local/bridge/blend and .local/bridge/frames (bridge-wm/build.sh) and needs Xvfb, ImageMagick's
import, xdotool and python3-xlib.
"""
from pathlib import Path
import subprocess
import sys
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
import screens  # noqa: E402
from Xlib import X, Xatom, display  # noqa: E402
from Xlib.ext import shape  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
BLUE, GREEN, WHITE = (0, 0, 255), (0, 255, 0), (255, 255, 255)
RED_HALF = 0x80800000     # premultiplied


def over(color, alpha, under):
    """COLOR (premultiplied) over UNDER."""
    return tuple(round(c + u * (255 - alpha) / 255) for c, u in zip(color, under))


class Translucent:
    SIZE = (400, 300)
    PROGRAM = None

    def setUp(self):
        super().setUp()
        self.d = display.Display(self.display)
        self.addCleanup(self.d.close)
        self.screen = self.d.screen()
        self.root = self.screen.root
        self.visual = next(v.visual_id for depth in self.screen.allowed_depths if depth.depth == 32
                           for v in depth.visuals if v.visual_class == X.TrueColor)
        self.colormap = self.root.create_colormap(self.visual, X.AllocNone)
        self.desktop = self.window(0, 0, *self.SIZE, 0x0000ff)
        self.process = subprocess.Popen([str(ROOT / '.local/bridge' / self.PROGRAM)], env=self.env)
        self.addCleanup(self.stop, self.process)
        time.sleep(0.5)

    def window(self, x, y, width, height, color, mapped=True):
        w = self.root.create_window(x, y, width, height, 0, self.screen.root_depth, override_redirect=True,
                                    background_pixel=color)
        if mapped:
            w.map()
        self.d.sync()
        return w

    def translucent(self, x, y, width, height, color=RED_HALF, wine=True):
        w = self.root.create_window(x, y, width, height, 0, 32, X.InputOutput, self.visual, override_redirect=True,
                                    background_pixel=color, border_pixel=0, colormap=self.colormap)
        if wine:
            w.change_property(self.d.intern_atom('_WIN4WINE_HWND'), Xatom.CARDINAL, 32, [1])
        w.map()
        self.d.sync()
        return w

    def look(self):
        """The screen, once it has settled."""
        self.d.sync()
        time.sleep(0.3)
        self.assertIsNone(self.process.poll())
        return screens.pixels(self.shown('screen'))

    def check(self, rows, x, y, color):
        seen = tuple(rows[y][3 * x:3 * x + 3])
        self.assertTrue(all(abs(a - b) <= 2 for a, b in zip(seen, color)), f'{x},{y}: {seen}, not {color}')

    def test_color(self):
        self.translucent(50, 50, 100, 100)
        rows = self.look()
        self.check(rows, 60, 60, over((128, 0, 0), 128, BLUE))
        self.check(rows, 149, 149, over((128, 0, 0), 128, BLUE))
        self.check(rows, 49, 60, BLUE)
        self.check(rows, 150, 60, BLUE)

    def test_gone(self):
        w = self.translucent(50, 50, 100, 100)
        self.look()
        w.unmap()
        self.check(self.look(), 60, 60, BLUE)
        w.map()
        self.check(self.look(), 60, 60, over((128, 0, 0), 128, BLUE))
        w.destroy()
        self.check(self.look(), 60, 60, BLUE)

    def test_moves_and_sizes(self):
        w = self.translucent(50, 50, 100, 100)
        self.look()
        for step in range(10):
            w.configure(x=60 + 10 * step, y=60 + 5 * step)
        rows = self.look()
        self.check(rows, 60, 60, BLUE)
        self.check(rows, 200, 150, over((128, 0, 0), 128, BLUE))
        w.configure(width=40, height=40)
        rows = self.look()
        self.check(rows, 200, 150, BLUE)
        self.check(rows, 160, 115, over((128, 0, 0), 128, BLUE))

    def test_what_is_under_it_changes(self):
        under = self.window(100, 100, 100, 100, 0x00ff00, mapped=False)
        self.translucent(50, 50, 100, 100)
        self.check(self.look(), 120, 120, over((128, 0, 0), 128, BLUE))
        under.map()
        rows = self.look()
        self.check(rows, 120, 120, over((128, 0, 0), 128, GREEN))
        self.check(rows, 170, 170, GREEN)
        under.fill_rectangle(under.create_gc(foreground=0xffffff), 0, 0, 30, 30)
        self.check(self.look(), 120, 120, over((128, 0, 0), 128, WHITE))
        under.configure(x=250)
        self.check(self.look(), 120, 120, over((128, 0, 0), 128, BLUE))

    def test_what_is_over_it(self):
        w = self.translucent(50, 50, 100, 100)
        self.look()
        other = self.window(100, 100, 100, 100, 0x00ff00)
        self.check(self.look(), 120, 120, GREEN)
        # Just above it, where blend has a window of its own
        other.configure(sibling=w, stack_mode=X.Above)
        self.check(self.look(), 120, 120, GREEN)
        w.configure(stack_mode=X.Above)
        self.check(self.look(), 120, 120, over((128, 0, 0), 128, GREEN))
        other.configure(sibling=w, stack_mode=X.Above)
        rows = self.look()
        self.check(rows, 120, 120, GREEN)
        self.check(rows, 60, 60, over((128, 0, 0), 128, BLUE))

    def test_two(self):
        self.translucent(50, 50, 100, 100)
        upper = self.translucent(100, 100, 100, 100, 0x80008000)
        one, two = over((128, 0, 0), 128, BLUE), over((0, 128, 0), 128, BLUE)
        rows = self.look()
        self.check(rows, 60, 60, one)
        self.check(rows, 180, 180, two)
        self.check(rows, 120, 120, over((0, 128, 0), 128, one))
        upper.configure(stack_mode=X.Below)
        self.desktop.configure(stack_mode=X.Below)
        self.check(self.look(), 120, 120, over((128, 0, 0), 128, two))

    def test_shape(self):
        w = self.translucent(50, 50, 100, 100)
        self.look()
        w.shape_rectangles(shape.SO.Set, shape.SK.Bounding, X.Unsorted, 0, 0, [(0, 0, 50, 50)])
        rows = self.look()
        self.check(rows, 60, 60, over((128, 0, 0), 128, BLUE))
        self.check(rows, 120, 120, BLUE)

    def test_opacity(self):
        w = self.translucent(50, 50, 100, 100, 0xffff0000)
        atom = self.d.intern_atom('_NET_WM_WINDOW_OPACITY')
        self.check(self.look(), 60, 60, (255, 0, 0))
        w.change_property(atom, Xatom.CARDINAL, 32, [0x40404040])
        self.check(self.look(), 60, 60, over((64, 0, 0), 64, BLUE))
        w.delete_property(atom)
        self.check(self.look(), 60, 60, (255, 0, 0))

    def test_clicks_reach_it(self):
        w = self.translucent(50, 50, 100, 100)
        w.change_attributes(event_mask=X.ButtonPressMask)
        self.look()
        self.xdo('mousemove', 70, 80, 'click', 1)
        self.d.sync()
        presses = [e for e in (self.d.next_event() for _ in range(self.d.pending_events())) if e.type == X.ButtonPress]
        self.assertEqual([(e.window.id, e.event_x, e.event_y) for e in presses], [(w.id, 20, 30)])

    def test_focus_stays(self):
        """The window with the keyboard, when a translucent one comes over it."""
        self.desktop.set_input_focus(X.RevertToParent, X.CurrentTime)
        w = self.translucent(50, 50, 100, 100)
        self.look()
        w.destroy()
        self.look()
        self.assertEqual(self.d.get_input_focus().focus.id, self.desktop.id)

    def test_linux_window_stays_opaque(self):
        self.translucent(50, 50, 100, 100, 0x00ff0000, wine=False)
        self.check(self.look(), 60, 60, (255, 0, 0))

    def test_windows_that_come_and_go(self):
        """Nothing is lost track of, nor does the program end."""
        for step in range(150):
            w = self.translucent(step, 20, 60, 60)
            w.configure(x=step + 5, stack_mode=X.Above)
            w.destroy()
        keeps = self.translucent(200, 200, 50, 50)
        rows = self.look()
        self.check(rows, 210, 210, over((128, 0, 0), 128, BLUE))
        self.check(rows, 100, 40, BLUE)
        keeps.destroy()
        self.check(self.look(), 210, 210, BLUE)
        self.d.sync()
        self.assertLessEqual(len(self.root.query_tree().children), 3)  # no panes left: the desktop, and frames's


class Blend(Translucent, screens.Display):
    PROGRAM = 'blend'

    def test_second_one_says_that_it_cannot(self):
        frames = subprocess.Popen([str(ROOT / '.local/bridge/frames')], env=self.env, stderr=subprocess.DEVNULL)
        self.addCleanup(self.stop, frames)
        time.sleep(1)
        # blend keeps no window now: frames can. Then blend cannot start.
        self.assertIsNone(frames.poll())
        done = subprocess.run([str(ROOT / '.local/bridge/blend')], env=self.env, stderr=subprocess.DEVNULL, timeout=10)
        self.assertEqual(done.returncode, 3)


class Frames(Translucent, screens.Display):
    PROGRAM = 'frames'


if __name__ == '__main__':
    unittest.main()
