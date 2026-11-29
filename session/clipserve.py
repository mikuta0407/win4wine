#!/usr/bin/env python3
"""Offer X11 captures as PNG for Linux and BMP for Wine."""

import os
from pathlib import Path
import sys

import gi

gi.require_version('Gtk', '3.0')
gi.require_version('Gdk', '3.0')
gi.require_version('GdkPixbuf', '2.0')
from gi.repository import Gdk, GdkPixbuf, Gio, GLib, Gtk


def main():
    if not Gtk.init_check()[0]:
        return 1
    folder = Path(os.environ['WIN4WINE_SNIP_DIR'])
    image = folder / 'snip.png'
    clipboard = Gtk.Clipboard.get(Gdk.SELECTION_CLIPBOARD)
    last_capture = None

    def publish():
        nonlocal last_capture
        try:
            stamp = image.stat()
            capture = (stamp.st_ino, stamp.st_mtime_ns)
            if capture == last_capture:
                return
            pixbuf = GdkPixbuf.Pixbuf.new_from_file(str(image))
            clipboard.set_image(pixbuf)
            last_capture = capture
        except (GLib.Error, OSError) as error:
            if image.exists():
                print(error, file=sys.stderr)

    def changed(_monitor, file, other, event):
        if event in (Gio.FileMonitorEvent.RENAMED, Gio.FileMonitorEvent.MOVED_IN):
            if any(path and path.get_basename() == image.name for path in (file, other)):
                publish()

    monitor = Gio.File.new_for_path(str(folder)).monitor_directory(Gio.FileMonitorFlags.WATCH_MOVES, None)
    monitor.connect('changed', changed)
    if image.exists():
        publish()
    Gtk.main()
    return 0


if __name__ == '__main__':
    sys.exit(main())
