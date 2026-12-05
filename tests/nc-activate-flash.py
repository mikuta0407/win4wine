#!/usr/bin/env python3
"""Sample the left and bottom borders and the caption's top row of the window "Flash Test"
(tests/nc-activate-flash.c) and count the colours seen, on $DISPLAY (python3-xlib):

    tests/nc-activate-flash.py [SECONDS]

A themed (Luna) frame is blue at the borders. A classic one is grey or beige there, so
any such sample means it reached the window: FAIL."""
import collections
import sys
import time
from Xlib import X, display, error

d = display.Display()


def find(window):
    try:
        if window.get_wm_name() in ('Flash Test', 'Flash Test '):
            return window
        children = window.query_tree().children
    except (error.XError, UnicodeDecodeError):
        return None
    for child in children:
        found = find(child)
        if found:
            return found
    return None


deadline = time.time() + 30
window = None
while not window and time.time() < deadline:
    window = find(d.screen().root)
    time.sleep(0.2)
if not window:
    sys.exit('no window "Flash Test"')
time.sleep(0.3)
g = window.get_geometry()
points = {'left': (1, g.height // 2), 'bottom': (g.width // 2, g.height - 2), 'caption': (g.width // 2, 5)}
seen = {name: collections.Counter() for name in points}
end = time.time() + float(sys.argv[1] if len(sys.argv) > 1 else 8)
samples = 0
while time.time() < end:
    for name, (x, y) in points.items():
        try:
            data = window.get_image(x, y, 1, 1, X.ZPixmap, 0xffffffff).data
        except error.XError:
            continue
        seen[name][(data[2], data[1], data[0])] += 1
    samples += 1


def grey(rgb):
    return not rgb[2] > rgb[0] + 60


bad = sum(n for name in ('left', 'bottom') for rgb, n in seen[name].items() if grey(rgb) and rgb != (0, 0, 0))
for name, counter in seen.items():
    print(name, counter.most_common(6))
print('FAIL' if bad else 'PASS', f'{bad} classic border samples of {samples}')
