"""An XSETTINGS manager for the session's cursor theme.

GTK takes its cursor theme from XSETTINGS, then from the user's settings.ini
(gtk-cursor-theme-name, which desktops such as KDE Plasma write there), and
only then from XCURSOR_THEME. The session owns the XSETTINGS selection with
the shell's cursor theme, so that GTK applications show the shell's cursors
as the other Linux applications do. Settings it does not name, such as
Xft/DPI, fall back to the X resources (session/dpi.py), as without a manager.
See https://specifications.freedesktop.org/xsettings-spec/ for the format.
"""
import struct
import sys


def encode(settings, serial=0):
    """The _XSETTINGS_SETTINGS value for SETTINGS (name: str or int), in
    this machine's byte order, which the value's first byte names."""
    def padded(data):
        return data + b'\0' * (-len(data) % 4)

    body = b''
    for name, value in settings.items():
        kind = 0 if isinstance(value, int) else 1
        body += struct.pack('=BxH', kind, len(name.encode())) + padded(name.encode()) + struct.pack('=I', serial)
        if kind == 0:
            body += struct.pack('=i', value)
        else:
            body += struct.pack('=I', len(value.encode())) + padded(value.encode())
    return struct.pack('=B3xII', 0 if sys.byteorder == 'little' else 1, serial, len(settings)) + body


def serve(d, settings):
    """Own the XSETTINGS selection of display D's default screen with
    SETTINGS, unless another manager has it. The window it returns holds
    them; it lasts as long as D's connection."""
    from Xlib import X
    from Xlib.protocol import event
    screen = d.screen()
    selection = d.intern_atom(f'_XSETTINGS_S{d.get_default_screen()}')
    if d.get_selection_owner(selection) != X.NONE:
        return None
    window = screen.root.create_window(-1, -1, 1, 1, 0, X.CopyFromParent, override_redirect=True,
                                       event_mask=X.PropertyChangeMask)
    atom = d.intern_atom('_XSETTINGS_SETTINGS')
    window.change_property(atom, atom, 8, encode(settings))
    window.set_selection_owner(selection, X.CurrentTime)
    if d.get_selection_owner(selection) != window:
        window.destroy()
        return None
    # The specification's MANAGER message tells running clients.
    message = event.ClientMessage(window=screen.root, client_type=d.intern_atom('MANAGER'),
                                  data=(32, [X.CurrentTime, selection, window.id, 0, 0]))
    screen.root.send_event(message, event_mask=X.StructureNotifyMask)
    d.flush()
    return window
