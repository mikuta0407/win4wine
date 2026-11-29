#!/usr/bin/env python3
"""Small single-screen X11 WM and file IPC endpoint for the Win32 shell bridge."""
import argparse
import ctypes
import fcntl
import os
from pathlib import Path
import select
import signal
import struct
import subprocess
import time
from Xlib import X, XK, Xatom, Xutil, display, error, protocol
from Xlib.ext import composite
from icons import payload as icon_payload

IN_CLOSE_WRITE, IN_MOVED_TO = 0x8, 0x80
# Keys besides letters, digits and F1-F24 that XP's hotkeys use with the Windows key.
VIRTUAL_KEYS = {XK.XK_Tab: 0x09, XK.XK_Pause: 0x13, XK.XK_Break: 0x13, XK.XK_space: 0x20,
                XK.XK_Escape: 0x1b, XK.XK_Return: 0x0d,
                XK.XK_Left: 0x25, XK.XK_Up: 0x26, XK.XK_Right: 0x27, XK.XK_Down: 0x28}


class Inotify:
    """Wake for the proxy's command and frame files in the IPC directory."""

    def __init__(self, directory):
        libc = ctypes.CDLL(None, use_errno=True)
        self.fd = libc.inotify_init1(os.O_NONBLOCK | os.O_CLOEXEC)
        if self.fd < 0 or libc.inotify_add_watch(self.fd, os.fsencode(directory),
                                                 IN_CLOSE_WRITE | IN_MOVED_TO) < 0:
            raise OSError(ctypes.get_errno(), 'inotify')

    def names(self):
        names = []
        while True:
            try:
                data = os.read(self.fd, 65536)
            except BlockingIOError:
                return names
            offset = 0
            while offset + 16 <= len(data):
                length = struct.unpack_from('iIII', data, offset)[3]
                names.append(data[offset+16:offset+16+length].rstrip(b'\0').decode('utf-8', 'replace'))
                offset += 16 + length


class Manager:
    def __init__(self, ipc, redirect=True):
        self.ipc = ipc.resolve()
        self.ipc.mkdir(mode=0o700, parents=True, exist_ok=True)
        stat = self.ipc.stat()
        if stat.st_uid != os.getuid() or stat.st_mode & 0o077:
            raise SystemExit('IPC directory must be owned by this user, mode 0700')
        self.d = display.Display()
        self.root = self.d.screen().root
        self.atoms = {}
        self.clients = {}
        self.active = 0
        self.recent = {}
        self.switch_order = ()
        self.drag = None
        # Window snapping (opt-in like the proxy's: WIN4WINE_WINDOW_SNAP=1 in
        # the session environment). The proxy snaps Wine windows and the
        # frames of native clients (its move loop reports those drags); a
        # native client that drags ITSELF (a Chrome tab strip, a GTK header
        # bar) and this WM's own Alt+drag are visible only here, so the WM
        # snaps those, with the same zones and the same restore semantics.
        # All snap code is defensive: the first failure latches it off for
        # the session (snap_broken) and the WM behaves as before.
        self.snap_on = os.environ.get('WIN4WINE_WINDOW_SNAP') == '1'
        self.snap_broken = False
        self.snap_drags = {}      # client id -> record of a self-drag in progress
        self.snap_preview = None  # the outline's four override-redirect bars
        self.snap_shown = None    # frame box the outline currently shows
        self.snap_key = None      # arrow key Win+arrows consumed for a native window
        self.running = True
        self.previous_snapshot = None
        self.previous_geometry = None
        self.previous_icons = {}
        self.frames = {}
        self.cascade_slot = 0
        self.bad_access = False
        def onerror(err, request):
            if isinstance(err, error.BadAccess):
                self.bad_access = True
        self.d.set_error_handler(onerror)
        self.root.change_attributes(event_mask=X.SubstructureRedirectMask | X.SubstructureNotifyMask |
                                    X.PropertyChangeMask | X.StructureNotifyMask)
        self.d.sync()
        if self.bad_access:
            raise SystemExit('Another WM already owns this X display')
        # Wine's windows keep their contents off screen (Composite), and the
        # X server puts them on screen itself: a window moved or closed then
        # uncovers them without asking their programs to paint again. Wine
        # fills an exposed area black until its process gets to it, which
        # showed while windows were dragged. Native clients paint their own
        # exposures, and they and their frames change size often; a
        # redirected window's every resize costs a new off-screen image,
        # which made resizing a native client several times slower in a VM.
        # Their frames are redirected only while they move (frame_moves).
        self.redirect = redirect and self.d.has_extension('Composite')
        self.previous_classes = None
        self.overlays = {}  # override-redirect Windows 7 shell windows kept above the taskbar and Start menu
        # Windows without a cursor of their own, such as the menus of Linux
        # applications while they hold the pointer, show the root's: an
        # arrow, as window managers set, instead of the X server's cross.
        font = self.d.open_font('cursor')
        self.root.change_attributes(cursor=font.create_glyph_cursor(font, 68, 69, (0, 0, 0),
                                                                    (0xffff, 0xffff, 0xffff)))
        font.close()
        self.support = self.root.create_window(-1, -1, 1, 1, 0, X.CopyFromParent)
        self.setprop(self.root, '_NET_SUPPORTING_WM_CHECK', Xatom.WINDOW, [self.support.id])
        self.setprop(self.support, '_NET_SUPPORTING_WM_CHECK', Xatom.WINDOW, [self.support.id])
        self.support.change_property(self.atom('_NET_WM_NAME'), self.atom('UTF8_STRING'), 8, b'win4wine')
        supported = ['_NET_SUPPORTED', '_NET_SUPPORTING_WM_CHECK', '_NET_CLIENT_LIST',
                     '_NET_CLIENT_LIST_STACKING', '_NET_ACTIVE_WINDOW', '_NET_WORKAREA',
                     '_NET_NUMBER_OF_DESKTOPS', '_NET_CURRENT_DESKTOP', '_NET_WM_STATE',
                     '_NET_WM_STATE_HIDDEN', '_NET_WM_STATE_MAXIMIZED_VERT', '_NET_WM_STATE_MAXIMIZED_HORZ',
                     '_NET_WM_STATE_ABOVE', '_NET_WM_STATE_FULLSCREEN', '_NET_WM_STATE_SKIP_TASKBAR',
                     '_NET_WM_WINDOW_TYPE', '_NET_WM_WINDOW_TYPE_DESKTOP', '_NET_WM_WINDOW_TYPE_DOCK',
                     '_NET_WM_ICON', '_NET_FRAME_EXTENTS', '_NET_CLOSE_WINDOW', '_NET_WM_STRUT', '_NET_WM_STRUT_PARTIAL']
        self.setprop(self.root, '_NET_SUPPORTED', Xatom.ATOM, [self.atom(a) for a in supported])
        self.setprop(self.root, '_NET_NUMBER_OF_DESKTOPS', Xatom.CARDINAL, [1])
        self.setprop(self.root, '_NET_CURRENT_DESKTOP', Xatom.CARDINAL, [0])
        self.own_xsettings()
        self.tab = self.d.keysym_to_keycode(XK.string_to_keysym('Tab'))
        self.escape = self.d.keysym_to_keycode(XK.string_to_keysym('Escape'))
        self.alt_codes = {code for code in self.d.get_modifier_mapping()[X.Mod1MapIndex] if code}
        self.switch = None
        self.switch_session = 0
        for modifiers in (0, X.LockMask, X.Mod2Mask, X.LockMask | X.Mod2Mask):
            self.root.grab_key(self.tab, X.Mod1Mask | modifiers, True, X.GrabModeAsync, X.GrabModeAsync)
            self.root.grab_key(self.tab, X.Mod1Mask | X.ShiftMask | modifiers, True, X.GrabModeAsync, X.GrabModeAsync)
            for button in (1, 3):
                self.root.grab_button(button, X.Mod1Mask | modifiers, False,
                                      X.ButtonPressMask | X.ButtonReleaseMask | X.PointerMotionMask,
                                      X.GrabModeAsync, X.GrabModeAsync, X.NONE, X.NONE)
            self.root.grab_key(self.d.keysym_to_keycode(XK.string_to_keysym('F4')), X.Mod1Mask | modifiers,
                               True, X.GrabModeAsync, X.GrabModeAsync)
        # The Windows key with XP's hotkeys (Win+R, Win+E, ...) and Ctrl+Esc
        # belong to the shell even while a native client has the keyboard; see shell_key.
        self.super_codes = {self.d.keysym_to_keycode(XK.string_to_keysym(name)) for name in ('Super_L', 'Super_R')}
        self.super_codes.discard(0)
        self.shell_keys = 0
        self.shell_combo = None  # keys pressed with the Windows key under a native client
        self.clipboard_command = None
        self.snip_script = os.environ.get('WIN4WINE_SNIP_SCRIPT')
        self.security_script = os.environ.get('WIN4WINE_SECURITY_SCRIPT')
        self.security = None
        self.delete = self.d.keysym_to_keycode(XK.string_to_keysym('Delete'))
        for code in self.super_codes:
            self.root.grab_key(code, X.AnyModifier, True, X.GrabModeAsync, X.GrabModeSync)
        for modifiers in (0, X.LockMask, X.Mod2Mask, X.LockMask | X.Mod2Mask):
            self.root.grab_key(self.escape, X.ControlMask | modifiers, True, X.GrabModeAsync, X.GrabModeSync)
            if self.security_script and self.delete:
                self.root.grab_key(self.delete, X.ControlMask | X.Mod1Mask | modifiers, True,
                                   X.GrabModeAsync, X.GrabModeAsync)
        for w in self.root.query_tree().children:
            if w.get_attributes().map_state == X.IsViewable:
                self.manage(w)
        self.workarea()

    def own_xsettings(self):
        """Hide GTK header-bar window buttons; the Win32 frame already has them.

        Only claims an unowned XSETTINGS selection, so an existing settings
        daemon keeps control. GTK falls back to its defaults for other keys.
        """
        selection = self.atom('_XSETTINGS_S%d' % self.d.get_default_screen())
        if self.d.get_selection_owner(selection) != X.NONE:
            return
        def pad(data):
            return data + b'\0' * (-len(data) % 4)
        def string(name, value):
            return struct.pack('<BBH', 1, 0, len(name)) + pad(name) + struct.pack('<II', 0, len(value)) + pad(value)
        entries = []
        theme = os.environ.get('XCURSOR_THEME')
        if theme:
            entries.append(string(b'Gtk/CursorThemeName', theme.encode()))
            name = b'Gtk/CursorThemeSize'
            size = os.environ.get('XCURSOR_SIZE', '32')
            size = int(size) if size.isascii() and size.isdecimal() and len(size) < 4 else 32
            entries.append(struct.pack('<BBH', 0, 0, len(name)) + pad(name) + struct.pack('<Ii', 0, size))
        entries.append(string(b'Gtk/DecorationLayout', b':'))
        settings = struct.pack('<B3xII', 0, 0, len(entries)) + b''.join(entries)
        kind = self.atom('_XSETTINGS_SETTINGS')
        self.support.change_property(kind, kind, 8, settings)
        self.support.set_selection_owner(selection, X.CurrentTime)
        if self.d.get_selection_owner(selection) != self.support:
            return
        self.root.send_event(protocol.event.ClientMessage(
            window=self.root, client_type=self.atom('MANAGER'),
            data=(32, [X.CurrentTime, selection, self.support.id, 0, 0])), event_mask=X.StructureNotifyMask)
        self.d.flush()

    def atom(self, name):
        if name not in self.atoms:
            self.atoms[name] = self.d.intern_atom(name)
        return self.atoms[name]

    def prop(self, w, name):
        p = w.get_full_property(self.atom(name), X.AnyPropertyType)
        return p.value if p else []

    def setprop(self, w, name, kind, data):
        w.change_property(self.atom(name), kind, 32, data)

    def kind(self, w):
        cls = bytes(self.prop(w, '_WIN4WINE_CLASS')).decode('ascii', 'replace').strip('\0').lower()
        types = self.prop(w, '_NET_WM_WINDOW_TYPE')
        if cls == 'dv2controlhost':
            return 'popup'
        if cls.split('-', 1)[0] == 'win4wineproxy':
            return 'proxy'
        # A top-level WorkerW is not the desktop: XP's Show Desktop moves the
        # desktop's icons into one and raises it over the minimized windows,
        # just below the taskbar (measured on the reference XP machine).
        if cls == 'progman' or self.atom('_NET_WM_WINDOW_TYPE_DESKTOP') in types:
            return 'desktop'
        if cls == 'shell_traywnd' or self.atom('_NET_WM_WINDOW_TYPE_DOCK') in types:
            return 'dock'
        return 'normal'

    def fullscreen_client(self, c):
        """Whether C, or the native client paired with its proxy frame, is fullscreen."""
        if c.get('fullscreen'):
            return True
        if c['kind'] == 'proxy':
            native = self.clients.get(self.frames.get(c['w'].id))
            return bool(native and native.get('fullscreen'))
        return False

    def manage(self, w):
        attrs = w.get_attributes()
        if attrs.override_redirect or w.id == self.support.id:
            w.map()
            return
        if w.id not in self.clients:
            r = w.get_geometry()
            self.clients[w.id] = {'w': w, 'hidden': False, 'kind': self.kind(w), 'restore': None, 'size': None,
                                  'geometry': (r.x, r.y, r.width, r.height, r.border_width),
                                  'framed': False, 'icon_dirty': True, 'extents': None, 'fullscreen': False,
                                  'fullscreen_restore': None}
            w.change_attributes(event_mask=X.PropertyChangeMask | X.FocusChangeMask)
            # Left and right clicks activate a window, as on XP (a right click
            # on the desktop opens its menu, which then needs the keyboard).
            for button in (1, 3):
                w.grab_button(button, 0, True, X.ButtonPressMask, X.GrabModeSync, X.GrabModeAsync, X.NONE, X.NONE)
            self.refresh(self.clients[w.id])
        client = self.clients[w.id]
        client['kind'] = self.kind(w)
        self.update_redirect(client)
        if client['kind'] == 'proxy':
            if w.id not in self.frames:
                w.unmap()
            return
        client['hidden'] = False
        if client['kind'] == 'normal' and client['owner'] and not client['hwnd'] and not client.get('placed'):
            # An owned Linux window has no frame; keep it inside the work area
            # (GTK's file chooser asks for a fixed size, larger than small screens),
            # centred on its owner unless it placed itself (GTK 4 does not).
            client['placed'] = True
            x, y, width, height = client['geometry'][:4]
            width, height = self.fit(client, 0, 0)
            owner = self.clients.get(client['owner'])
            if owner and not self.positioned(client):
                ox, oy, owidth, oheight = owner['geometry'][:4]
                x, y = ox + (owidth-width) // 2, oy + (oheight-height) // 2
            ax, ay, awidth, aheight = self.area
            x, y = max(ax, min(x, ax+awidth-width)), max(ay, min(y, ay+aheight-height))
            if (x, y, width, height) != client['geometry'][:4]:
                self.configure(client, x=x, y=y, width=width, height=height)
        self.setprop(w, 'WM_STATE', self.atom('WM_STATE'), [1, 0])
        w.map()
        if client['kind'] in ('normal', 'popup'):
            self.focus(w)
        self.restack()
        self.workarea()

    def update_redirect(self, c):
        # Frames only while they move (frame_moves)
        wanted = self.redirect and (c['kind'] == 'proxy' and c.get('moving', False) or
                                    bool(c['hwnd']) and c['kind'] != 'proxy')
        if wanted != c.get('redirected', False):
            c['redirected'] = wanted
            (composite.redirect_window if wanted else composite.unredirect_window)(c['w'], composite.RedirectAutomatic)

    def refresh(self, c, atom=None):
        """Cache the client properties that every bridge pass reads.

        Right after a native window moves, the X server is busy repainting
        what it uncovered, and each round trip waits behind that work. The
        caches follow PropertyNotify; geometry follows ConfigureNotify.
        """
        w = c['w']
        if atom in (None, self.atom('_WIN4WINE_HWND')):
            hwnd = self.prop(w, '_WIN4WINE_HWND')
            c['hwnd'] = int(hwnd[0]) if len(hwnd) else 0
        if atom in (None, self.atom('_NET_WM_STATE')):
            fullscreen = self.atom('_NET_WM_STATE_FULLSCREEN') in self.prop(w, '_NET_WM_STATE')
            if fullscreen and not c.get('fullscreen') and not c.get('fullscreen_restore'):
                # Keep the framed rectangle to return to when fullscreen ends;
                # sync_frames restores the client from it, not from the screen.
                c['fullscreen_restore'] = c['geometry'][:4]
            c['fullscreen'] = fullscreen
            if c['hwnd'] and c['kind'] == 'normal':
                # A Wine client only publishes the state: its driver waits for
                # the manager to apply the fullscreen rectangle, and the
                # frame-pair path in sync_frames covers Linux clients only.
                # Act on the state, not the transition: the client-message
                # handler may already have updated c['fullscreen'].
                if fullscreen:
                    g = self.root.get_geometry()
                    if c['geometry'][:4] != (0, 0, g.width, g.height):
                        self.configure(c, x=0, y=0, width=g.width, height=g.height)
                elif c.get('fullscreen_restore'):
                    x, y, width, height = c['fullscreen_restore']
                    if c['geometry'][:4] != (x, y, width, height):
                        self.configure(c, x=x, y=y, width=width, height=height)
                    c['fullscreen_restore'] = None
        if atom in (None, self.atom('_NET_WM_NAME'), self.atom('WM_NAME')):
            title = self.prop(w, '_NET_WM_NAME')
            name = bytes(title).decode('utf-8', 'replace') if len(title) else (w.get_wm_name() or '')
            c['title'] = name.replace('\t', ' ').replace('\n', ' ').replace('\r', ' ')[:500]
        if atom in (None, Xatom.WM_CLASS):
            # The application's class: Windows 7's taskbar groups a Linux
            # application's windows by it (classes.tsv, proxy).
            try:
                names = w.get_wm_class()
            except error.XError:
                names = None
            c['class'] = (names[1] if names and len(names) > 1 else '').replace('\t', ' ').replace('\n', ' ')[:100]
        if atom in (None, self.atom('WM_TRANSIENT_FOR')):
            try:
                owner = w.get_wm_transient_for()
            except error.XError:
                owner = None
            c['owner'] = owner.id if owner else 0
        if atom in (None, self.atom('_NET_WM_WINDOW_TYPE'), self.atom('_NET_WM_STATE')):
            c['skip_taskbar'] = self.atom('_NET_WM_STATE_SKIP_TASKBAR') in self.prop(w, '_NET_WM_STATE')
            types = self.prop(w, '_NET_WM_WINDOW_TYPE')
            c['normal_type'] = len(types) > 0 and types[0] == self.atom('_NET_WM_WINDOW_TYPE_NORMAL')

    def configure(self, c, **values):
        """Configure a client and tell it its new root geometry (ICCCM)."""
        c['w'].configure(**values)
        x, y, width, height, border = c['geometry']
        c['geometry'] = (values.get('x', x), values.get('y', y), values.get('width', width),
                         values.get('height', height), values.get('border_width', border))
        self.configure_notify(c['w'])

    def redraw_native(self, w):
        # Wine keeps its own window surfaces. Native clients (notably xterm on
        # the VM's VGA path) can retain stale pixels after resize/activation.
        # Ask exposed descendants to repaint without clearing their contents or
        # injecting input. A terminal's drawing window is a child of its client.
        c = self.clients.get(w.id)
        if not c or c['hwnd']:
            return
        pending = [w]
        for _ in range(2048):
            if not pending:
                break
            child = pending.pop()
            if child.get_attributes().map_state != X.IsViewable:
                continue
            r = child.get_geometry()
            child.send_event(protocol.event.Expose(window=child, x=0, y=0,
                             width=r.width, height=r.height, count=0), event_mask=X.ExposureMask)
            pending.extend(child.query_tree().children)

    def configure_notify(self, w):
        # ICCCM: report root coordinates even when a move/stack request did not
        # generate a size change for the client. Native clients stay root children.
        x, y, width, height, border = self.clients[w.id]['geometry']
        w.send_event(protocol.event.ConfigureNotify(event=w, window=w,
                     above_sibling=X.NONE, x=x, y=y, width=width,
                     height=height, border_width=border,
                     override=False), event_mask=X.StructureNotifyMask)

    def focus_shell(self, w, time=X.CurrentTime):
        """Give the XP desktop or taskbar the keyboard, as a click does on XP.

        It is no application task, so no client stays active. TIME is that of
        the user's event: Wine ignores WM_TAKE_FOCUS older than the foreground
        window's own focus, and the keyboard only reaches a window that Wine
        made active."""
        if self.atom('WM_TAKE_FOCUS') in self.prop(w, 'WM_PROTOCOLS'):
            self.message(w, 'WM_PROTOCOLS', [self.atom('WM_TAKE_FOCUS'), time, 0, 0, 0])
        w.set_input_focus(X.RevertToPointerRoot, time)
        if self.active:
            self.active = 0
            self.setprop(self.root, '_NET_ACTIVE_WINDOW', Xatom.WINDOW, [0])
            self.restack()

    def focused_client(self):
        """The client that holds the X keyboard focus, or one of its windows does."""
        focused = self.d.get_input_focus().focus
        while hasattr(focused, 'id') and focused.id not in (X.NONE, X.PointerRoot, self.root.id):
            if focused.id in self.clients:
                return focused.id
            focused = focused.query_tree().parent
        return None

    def native_focus(self):
        """The native client that has the keyboard rather than Wine, if any."""
        focused = self.d.get_input_focus().focus
        while hasattr(focused, 'id') and focused.id not in (X.NONE, X.PointerRoot, self.root.id):
            c = self.clients.get(focused.id)
            if c:
                return focused.id if c['kind'] == 'normal' and not c['hwnd'] else None
            focused = focused.query_tree().parent
        return None

    def shell_key(self, e):
        """A Windows key or Ctrl+Esc press, frozen by the WM's synchronous grab.

        Under a native client, Wine has none of these keys, and a window that
        Wine has yet to activate would lose them. The WM keeps the keyboard
        until the Windows key is up (the grab of a key lasts until its release),
        then the proxy enters the same keys into Wine with SendInput: XP's
        hotkeys (Win+R, Win+E, ...) and Wine's Start menu keys work as for a
        Win32 window, with the foreground's right to open the Start menu.
        Otherwise the key goes on as is."""
        if self.switch is not None:
            # The switcher's own grab delivers it; Esc there closes the switcher.
            self.d.allow_events(X.AsyncKeyboard, e.time)
            self.switch_event(e)
            return
        mode = X.ReplayKeyboard
        try:
            if self.native_focus():
                mode = X.AsyncKeyboard
                if e.detail == self.escape:
                    self.write_shell_keys('ctrl-escape', [])
                else:
                    self.shell_combo = []
                    self.clipboard_command = None
        finally:
            self.d.allow_events(mode, e.time)

    def shell_combo_event(self, e):
        """A key while the WM holds the keyboard for the Windows key."""
        if e.type == X.KeyPress and e.detail not in self.super_codes:
            keysym = self.d.keycode_to_keysym(e.detail, 0)
            vk = VIRTUAL_KEYS.get(keysym)
            if vk is None and (XK.XK_a <= keysym <= XK.XK_z or XK.XK_0 <= keysym <= XK.XK_9):
                vk = ord(chr(keysym).upper())
            if vk is None and XK.XK_F1 <= keysym <= XK.XK_F24:
                vk = 0x70 + keysym - XK.XK_F1
            if vk in (0x25, 0x26, 0x27, 0x28) and self.snap_on and not self.snap_broken:
                self.snap_key = vk
                self.snap_safe(self.snap_key_arrow, vk)
                return
            if self.snip_script and vk == 0x53 and e.state & X.ShiftMask:
                self.clipboard_command = self.snip_script
            elif self.snip_script and vk == 0x56 and not e.state & X.ShiftMask:
                self.clipboard_command = 'xfce4-popup-clipman'
            if vk is not None:
                self.shell_combo.append(vk)
        elif e.type == X.KeyRelease and e.detail in self.super_codes:
            combo, self.shell_combo = self.shell_combo, None
            command, self.clipboard_command = self.clipboard_command, None
            snap_key, self.snap_key = self.snap_key, None
            if command:
                try:
                    subprocess.Popen([command], stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                     stderr=subprocess.DEVNULL, start_new_session=True)
                except OSError as err:
                    print(err, file=sys.stderr)
            elif snap_key is None:
                self.write_shell_keys('windows', combo)

    def write_shell_keys(self, kind, keys):
        self.shell_keys += 1
        temporary = self.ipc / 'shellkeys.tmp'
        temporary.write_text(f'{self.shell_keys} {kind}' + ''.join(f' {k:x}' for k in keys) + '\n')
        temporary.replace(self.ipc / 'shellkeys.tsv')

    def raise_overlays(self):
        # Shell overlays are separate override-redirect windows. Keep them
        # above the taskbar, Start menu and application windows.
        for w in list(self.overlays.values()):
            try:
                w.configure(stack_mode=X.Above)
            except error.XError:
                self.overlays.pop(w.id, None)

    def focus(self, w):
        # Wine activation targets the proxy's XID; the native client owns X
        # keyboard focus and the single EWMH task identity.
        if w.id in self.frames:
            native = self.clients.get(self.frames[w.id])
            if not native:
                return
            w = native['w']
        c = self.clients.get(w.id)
        if c and c['kind'] == 'popup':
            # An XP Start popup needs real X keyboard focus for Wine activation,
            # without becoming the active application task or an Alt+Tab entry.
            w.map()
            w.configure(stack_mode=X.Above)
            self.raise_overlays()
            if self.atom('WM_TAKE_FOCUS') in self.prop(w, 'WM_PROTOCOLS'):
                self.message(w, 'WM_PROTOCOLS', [self.atom('WM_TAKE_FOCUS'), X.CurrentTime, 0, 0, 0])
            w.set_input_focus(X.RevertToPointerRoot, X.CurrentTime)
            return
        if c and c['kind'] in ('desktop', 'dock'):
            self.focus_shell(w)
            return
        if not c or c['kind'] != 'normal':
            return
        c['hidden'] = False
        w.map()
        self.setprop(w, 'WM_STATE', self.atom('WM_STATE'), [1, 0])
        states = list(self.prop(w, '_NET_WM_STATE'))
        self.setprop(w, '_NET_WM_STATE', Xatom.ATOM, [s for s in states if s != self.atom('_NET_WM_STATE_HIDDEN')])
        w.configure(stack_mode=X.Above)
        self.raise_owned(w.id)
        protocols = self.prop(w, 'WM_PROTOCOLS')
        if self.atom('WM_TAKE_FOCUS') in protocols:
            self.message(w, 'WM_PROTOCOLS', [self.atom('WM_TAKE_FOCUS'), X.CurrentTime, 0, 0, 0])
        w.set_input_focus(X.RevertToPointerRoot, X.CurrentTime)
        self.set_active(w.id)
        self.restack()
        self.redraw_native(w)

    def set_active(self, window_id):
        self.recent.pop(window_id, None)
        self.recent[window_id] = None
        self.active = window_id
        self.setprop(self.root, '_NET_ACTIVE_WINDOW', Xatom.WINDOW, [window_id])

    def raise_owned(self, owner, seen=()):
        """Keep the windows that OWNER owns (WM_TRANSIENT_FOR) above it, as Windows
        keeps owned windows above their owner: a click on the caption of a window
        with a modal dialog raised the window over its dialog."""
        seen = (*seen, owner)
        owned = [c for c in self.clients.values()
                 if c['kind'] == 'normal' and not c['hidden'] and c['owner'] == owner and c['w'].id not in seen]
        if not owned:
            return
        try:
            order = [w.id for w in self.root.query_tree().children]
        except error.XError:
            return
        for c in sorted(owned, key=lambda c: order.index(c['w'].id) if c['w'].id in order else len(order)):
            try:
                c['w'].configure(stack_mode=X.Above)
            except error.XError:
                continue
            self.raise_owned(c['w'].id, seen)

    def message(self, w, name, values):
        w.send_event(protocol.event.ClientMessage(window=w, client_type=self.atom(name), data=(32, values)))

    def minimize(self, w):
        c = self.clients[w.id]
        c['hidden'] = True
        w.unmap()
        for frame_id, native_id in self.frames.items():
            if native_id == w.id:
                self.clients[frame_id]['w'].unmap()
        self.setprop(w, 'WM_STATE', self.atom('WM_STATE'), [3, 0])
        states = list(self.prop(w, '_NET_WM_STATE'))
        hidden = self.atom('_NET_WM_STATE_HIDDEN')
        self.setprop(w, '_NET_WM_STATE', Xatom.ATOM, list(set(states + [hidden])))
        if self.active == w.id:
            self.active = 0
            self.focus_visible()

    def focus_visible(self):
        """Focus the most recently managed client that is shown, or nothing."""
        order = dict.fromkeys((*reversed(self.recent), *reversed(self.clients)))
        visible = [self.clients[i] for i in order
                   if self.clients[i]['kind'] == 'normal' and not self.clients[i]['hidden']]
        if visible:
            self.focus(visible[0]['w'])
        else:
            self.root.set_input_focus(X.RevertToPointerRoot, X.CurrentTime)
            self.setprop(self.root, '_NET_ACTIVE_WINDOW', Xatom.WINDOW, [0])
            self.restack()

    def close(self, w):
        if self.atom('WM_DELETE_WINDOW') in self.prop(w, 'WM_PROTOCOLS'):
            self.message(w, 'WM_PROTOCOLS', [self.atom('WM_DELETE_WINDOW'), X.CurrentTime, 0, 0, 0])
        else:
            w.kill_client()

    def unmanage(self, window_id):
        self.snap_drags.pop(window_id, None)
        self.recent.pop(window_id, None)
        self.clients.pop(window_id, None)
        self.previous_icons.pop(window_id, None)
        (self.ipc / f'icon-{window_id:x}.argb').unlink(missing_ok=True)
        (self.ipc / f'icon-{window_id:x}-small.argb').unlink(missing_ok=True)
        # Hide the orphan frame before the proxy destroys its HWND, and reject
        # any activation the proxy has already queued for it.
        for frame_id, native_id in list(self.frames.items()):
            if frame_id == window_id or native_id == window_id:
                frame = self.clients.get(frame_id)
                if frame:
                    frame['w'].unmap()
                del self.frames[frame_id]
        if self.active == window_id:
            # Focus the next window still shown, not a minimized one (Wine
            # withdraws a minimized window that it restores, and maps it again).
            self.active = 0
            self.focus_visible()
        self.restack()
        self.workarea()

    def restack(self):
        # Native clients remain root children. The genuine Wine nonclient frame
        # sits immediately below its native client, so Wine draws the XP caption
        # and resize borders while the native pixels cover its unused client area.
        for frame_id, native_id in self.frames.items():
            if frame_id in self.clients and native_id in self.clients:
                self.clients[frame_id]['w'].configure(sibling=self.clients[native_id]['w'], stack_mode=X.Below)
        for c in self.clients.values():
            if c['kind'] == 'desktop':
                c['w'].configure(stack_mode=X.Below)
        # Move the dock instead of raising a fullscreen window over its menus.
        # The fullscreen layer applies only to the active application.
        active = self.clients.get(self.active)
        fullscreen = active
        seen = set()
        while fullscreen and not fullscreen['fullscreen'] and fullscreen['w'].id not in seen:
            seen.add(fullscreen['w'].id)
            fullscreen = self.clients.get(fullscreen['owner'])
        for c in self.clients.values():
            if c['kind'] == 'dock' and not c['hidden']:
                if fullscreen and fullscreen['fullscreen'] and not fullscreen['hidden']:
                    c['w'].configure(sibling=fullscreen['w'], stack_mode=X.Below)
                else:
                    c['w'].configure(stack_mode=X.Above)
        # Win32 topmost windows (EWMH above), such as XP's dimmed shut down
        # screen, cover the topmost taskbar; keep their transients above them.
        above = self.atom('_NET_WM_STATE_ABOVE')
        raised = set()
        for c in list(self.clients.values()):
            if c['kind'] == 'normal' and not c['hidden'] and above in self.prop(c['w'], '_NET_WM_STATE'):
                c['w'].configure(stack_mode=X.Above)
                raised.add(c['w'].id)
        for i, c in list(self.clients.items()):
            if c['kind'] == 'normal' and not c['hidden'] and i not in raised:
                if c['owner'] in raised:
                    c['w'].configure(stack_mode=X.Above)
        for c in self.clients.values():
            if c['kind'] == 'popup' and not c['hidden']:
                c['w'].configure(stack_mode=X.Above)
        if active and active['hwnd'] and not active['hidden']:
            self.keep_wine_popups_above(active['w'])
        self.raise_overlays()
        ids = [i for i, c in self.clients.items() if c['kind'] != 'proxy']
        self.setprop(self.root, '_NET_CLIENT_LIST', Xatom.WINDOW, ids)
        stack = [self.frames.get(w.id, w.id) for w in self.root.query_tree().children if w.id in ids or w.id in self.frames]
        stack = list(dict.fromkeys(stack))
        self.setprop(self.root, '_NET_CLIENT_LIST_STACKING', Xatom.WINDOW, stack)

    def keep_wine_popups_above(self, owner):
        # Win32 menus bypass the WM. If the owner was raised during a menu
        # interaction, keep its own X client's popups above it in their order.
        mask = self.d.display.info.resource_id_mask
        sibling = owner
        for window in self.root.query_tree().children:
            if window == owner:
                break
            if window.id in self.clients or window.id & ~mask != owner.id & ~mask:
                continue
            attrs = window.get_attributes()
            if attrs.override_redirect and attrs.map_state == X.IsViewable:
                window.configure(sibling=sibling, stack_mode=X.Above)
                sibling = window

    def workarea(self):
        g = self.root.get_geometry()
        left = top = right = bottom = 0
        for c in self.clients.values():
            if c['kind'] != 'dock' or c['hidden']:
                continue
            w = c['w']
            strut = list(self.prop(w, '_NET_WM_STRUT_PARTIAL')) or list(self.prop(w, '_NET_WM_STRUT'))
            if len(strut) >= 4:
                left, right, top, bottom = [max(a, b) for a, b in zip((left, right, top, bottom), strut[:4])]
            else:
                x, y, width, height, _ = c['geometry']
                if width >= g.width // 2:
                    if y >= g.height // 2:
                        bottom = max(bottom, g.height - y)
                    else:
                        top = max(top, y + height)
                elif x >= g.width // 2:
                    right = max(right, g.width - x)
                else:
                    left = max(left, x + width)
        self.area = (left, top, max(1, g.width-left-right), max(1, g.height-top-bottom))
        if list(self.prop(self.root, '_NET_WORKAREA')) != list(self.area):
            self.setprop(self.root, '_NET_WORKAREA', Xatom.CARDINAL, list(self.area))

    def bridge_alive(self):
        # The proxy holds a byte-range lock on proxy.lock while it runs;
        # wineserver backs it with a POSIX lock and drops it at process exit.
        try:
            fd = os.open(self.ipc / 'proxy.lock', os.O_RDONLY | os.O_CLOEXEC)
        except OSError:
            return False
        try:
            query = struct.pack('hhqqi4x', fcntl.F_WRLCK, os.SEEK_SET, 0, 1, 0)
            return struct.unpack('hhqqi4x', fcntl.fcntl(fd, fcntl.F_GETLK, query))[0] != fcntl.F_UNLCK
        except OSError:
            return False
        finally:
            os.close(fd)

    def write_switch(self, state):
        temporary = self.ipc / 'switch.tmp'
        order = ''.join(f' {window_id:x}' for window_id in self.switch_order)
        temporary.write_text(f'{self.switch_session} {self.switch} {state}{order}\n')
        temporary.replace(self.ipc / 'switch.tsv')

    def switch_key(self, reverse):
        """Alt+Tab: XP's switch window, drawn by the Win32 bridge.

        The keyboard stays grabbed while Alt is held; Tab and Shift+Tab move
        the selection, Escape cancels and releasing Alt switches. Without the
        bridge, cycle through the clients directly.
        """
        if not self.bridge_alive():
            self.cycle(reverse)
            return
        if self.root.grab_keyboard(True, X.GrabModeAsync, X.GrabModeAsync, X.CurrentTime) != X.GrabSuccess:
            self.cycle(reverse)
            return
        self.switch_session += 1
        self.switch_order = self.task_order()
        self.switch = -1 if reverse else int(bool(self.switch_order and self.active == self.switch_order[0]))
        self.write_switch('o')
        # Alt may already be up when the grab starts; its release is then lost.
        keys = self.d.query_keymap()
        if not any(keys[code // 8] & (1 << (code % 8)) for code in self.alt_codes):
            self.end_switch('c')

    def switch_event(self, e):
        if e.type == X.KeyPress and e.detail == self.tab:
            self.switch += -1 if e.state & X.ShiftMask else 1
            self.write_switch('o')
        elif e.type == X.KeyPress and e.detail == self.escape:
            self.end_switch('x')
        elif e.type == X.KeyRelease and e.detail in self.alt_codes:
            self.end_switch('c')

    def end_switch(self, state):
        self.write_switch(state)
        self.d.ungrab_keyboard(X.CurrentTime)
        self.switch = None

    def cycle(self, reverse=False):
        ids = self.task_order()
        if not ids:
            self.active = 0
            self.setprop(self.root, '_NET_ACTIVE_WINDOW', Xatom.WINDOW, [0])
            return
        index = -1 if reverse else int(self.active == ids[0])
        self.focus(self.clients[ids[index % len(ids)]]['w'])

    def task_order(self):
        ids = dict.fromkeys((*reversed(self.recent), *reversed(self.clients)))
        return tuple(i for i in ids if self.clients[i]['kind'] == 'normal'
                     and not self.clients[i]['skip_taskbar']
                     and self.clients[i]['owner'] in (None, 0, self.root.id))

    def maximize(self, w, restore=False):
        c = self.clients[w.id]
        if c.get('fullscreen'):
            return
        if c['hwnd']:
            # Wine's owner thread supplies its computed outer rectangle. Only
            # acknowledge EWMH state here; resizing it races restore placement.
            atoms = {self.atom('_NET_WM_STATE_MAXIMIZED_VERT'), self.atom('_NET_WM_STATE_MAXIMIZED_HORZ')}
            states = set(self.prop(w, '_NET_WM_STATE')) - atoms
            if not restore:
                states.update(atoms)
            self.setprop(w, '_NET_WM_STATE', Xatom.ATOM, list(states))
            self.focus(w)
            return
        if restore and c['restore']:
            x, y, width, height = c['restore']
            c['restore'] = None
        elif not restore:
            if c['restore'] is None:
                c['restore'] = c['geometry'][:4]
            x, y, width, height = self.area
            # Fit the complete Wine border inside the work area, using its
            # measured extents rather than assuming classic or Luna metrics.
            frame = next((self.clients[f]['w'] for f, n in self.frames.items() if n == w.id), None)
            if frame:
                (nx, ny, nwidth, nheight, _), outer = c['geometry'], frame.get_geometry()
                left, top = nx-outer.x, ny-outer.y
                width -= outer.width-nwidth
                height -= outer.height-nheight
                x += left; y += top
        else:
            self.focus(w)
            return
        self.configure(c, x=x, y=y, width=max(1, width), height=max(1, height))
        atoms = [self.atom('_NET_WM_STATE_MAXIMIZED_VERT'), self.atom('_NET_WM_STATE_MAXIMIZED_HORZ')]
        states = set(self.prop(w, '_NET_WM_STATE')) - set(atoms)
        if not restore:
            states.update(atoms)
        self.setprop(w, '_NET_WM_STATE', Xatom.ATOM, list(states))
        self.focus(w)

    # --- Window snapping for native clients' own drags (see __init__). ---
    # Zones and boxes match the proxy's (bridge-wm/proxy.c): the pointer is
    # tested against the screen's outer edges, the boxes are halves, corner
    # quarters and the whole of the work area. SNAP_REACH is the corner
    # square at each corner of the screen.
    SNAP_REACH = 48

    def snap_zone(self, x, y):
        g = self.root.get_geometry()
        w, h = g.width, g.height
        if w > 2 * self.SNAP_REACH and h > 2 * self.SNAP_REACH:
            if x < self.SNAP_REACH or x >= w - self.SNAP_REACH:
                if y < self.SNAP_REACH:
                    return 'tl' if x < w // 2 else 'tr'
                if y >= h - self.SNAP_REACH:
                    return 'bl' if x < w // 2 else 'br'
        if x <= 0:
            return 'left'
        if x >= w - 1:
            return 'right'
        if y <= 0:
            return 'max'
        return None

    def snap_box(self, zone):
        """The frame rectangle ZONE covers in the work area."""
        ax, ay, aw, ah = self.area
        hw, hh = aw // 2, ah // 2
        return {'left': (ax, ay, hw, ah), 'right': (ax + hw, ay, aw - hw, ah),
                'max': (ax, ay, aw, ah),
                'tl': (ax, ay, hw, hh), 'tr': (ax + hw, ay, aw - hw, hh),
                'bl': (ax, ay + hh, hw, ah - hh), 'br': (ax + hw, ay + hh, aw - hw, ah - hh)}[zone]

    def snap_client_rect(self, c, box):
        """The client rectangle whose frame covers BOX, by C's extents."""
        left = right = top = bottom = 0
        if c.get('extents'):
            left, right, top, bottom = c['extents']
        x, y, w, h = box
        return (x + left, y + top, max(1, w - left - right), max(1, h - top - bottom))

    def snap_frame_rect(self, c, geometry=None):
        """The frame (outer) rectangle of client geometry GEOMETRY (C's own by default)."""
        x, y, w, h = (geometry or c['geometry'])[:4]
        if c.get('extents'):
            left, right, top, bottom = c['extents']
            return (x - left, y - top, w + left + right, h + top + bottom)
        return (x, y, w, h)

    def snap_eligible(self, c):
        """A normal, resizable, unowned native client that is not fullscreen.

        Fixed-size windows (minimum size == maximum size) are skipped, as
        Windows skips windows without a sizing frame; owned dialogs belong
        to their owner's drags, not to the screen's edges."""
        if not c or c['kind'] != 'normal' or c['hwnd'] or c['hidden'] or c['owner']:
            return False
        if self.fullscreen_client(c):
            return False
        try:
            hints = c['w'].get_wm_normal_hints()
        except Exception:
            hints = None
        if hints and hints.flags & Xutil.PMinSize and hints.flags & Xutil.PMaxSize \
                and hints.min_width == hints.max_width and hints.min_height == hints.max_height:
            return False
        return True

    def snap_apply(self, c, rect):
        """Configure C to RECT (client coordinates), remembering that the
        frame traffic this causes is the WM's own doing, not a resize."""
        c['snap_expect'] = (rect, time.monotonic())
        self.configure(c, x=rect[0], y=rect[1], width=rect[2], height=rect[3])

    def snap_disable(self):
        """Latch snapping off after a failure; the WM behaves as before."""
        if self.snap_broken:
            return
        self.snap_broken = True
        self.snap_drags.clear()
        self.snap_shown = None
        if self.snap_preview:
            for w in self.snap_preview:
                try:
                    w.unmap()
                except Exception:
                    pass

    def snap_safe(self, fn, *args):
        if not self.snap_on or self.snap_broken:
            return
        try:
            fn(*args)
        except Exception:
            self.snap_disable()

    def snap_preview_windows(self):
        if self.snap_preview is None:
            self.snap_preview = [
                self.root.create_window(-100, -100, 1, 1, 0, X.CopyFromParent, X.InputOutput,
                                        X.CopyFromParent, background_pixel=0x5b7fa6,
                                        override_redirect=1)
                for _ in range(4)]
        return self.snap_preview

    def snap_preview_update(self, box):
        """Show the snap outline over frame box BOX, or hide it (None)."""
        if box == self.snap_shown:
            return
        self.snap_shown = box
        bars = self.snap_preview_windows()
        if box is None:
            for w in bars:
                w.unmap()
            self.d.flush()
            return
        thickness, inset = 4, 8
        x, y, w, h = box
        x, y, w, h = x + inset, y + inset, max(1, w - 2 * inset), max(1, h - 2 * inset)
        sides = [(x, y, w, thickness), (x, y + h - thickness, w, thickness),
                 (x, y + thickness, thickness, h - 2 * thickness),
                 (x + w - thickness, y + thickness, thickness, h - 2 * thickness)]
        for bar, (bx, by, bw, bh) in zip(bars, sides):
            bar.configure(x=bx, y=by, width=bw, height=max(1, bh), stack_mode=X.Above)
            bar.map()
        self.d.flush()

    def snap_resolve(self, window_id):
        """(client, origin) for a configure request: the native client it
        concerns, and whether the request came from the client itself or
        from its frame (a Wine move loop, which the proxy snaps, not us)."""
        c = self.clients.get(window_id)
        if c is not None and c['kind'] == 'normal' and not c['hwnd']:
            return c, 'client'
        native = self.clients.get(self.frames.get(window_id, 0))
        if native is not None and native['kind'] == 'normal' and not native['hwnd']:
            return native, 'frame'
        return None, None

    def snap_watch(self, window_id):
        """(client, origin, geometry) to compare after a configure request."""
        if not self.snap_on or self.snap_broken:
            return None, None, None
        try:
            c, origin = self.snap_resolve(window_id)
            return c, origin, c['geometry'][:4] if c else None
        except Exception:
            self.snap_disable()
            return None, None, None

    def snap_track(self, window_id, origin, c, before):
        """Follow a native client's geometry change: record self-drags,
        keep the outline current, and maintain snap state across resizes."""
        after = c['geometry'][:4]
        if after == before:
            return
        wid = c['w'].id
        expect = c.get('snap_expect')
        if expect and after == expect[0] and time.monotonic() - expect[1] < 1.0:
            c['snap_expect'] = None
            return
        if after[2:] != before[2:]:
            self.snap_drags.pop(wid, None)
            self.snap_preview_update(None)
            self.snap_resized(c, before, after)
            return
        if origin != 'client' or after[:2] == before[:2]:
            return
        pointer = self.root.query_pointer()
        if not pointer.mask & X.Button1Mask:
            return
        now = time.monotonic()
        rec = self.snap_drags.get(wid)
        if rec is None:
            if not self.snap_eligible(c):
                return
            state = c.get('snap')
            frame = self.snap_frame_rect(c, before)
            rec = {'start': before, 'start_frame': frame,
                   'grab': (pointer.root_x - frame[0], pointer.root_y - frame[1]),
                   'pointer': (pointer.root_x, pointer.root_y), 'last': now,
                   'restore': state['restore'] if state else
                              c['restore'] if c['restore'] is not None else before,
                   'maximized': c['restore'] is not None}
            self.snap_drags[wid] = rec
        else:
            rec['pointer'] = (pointer.root_x, pointer.root_y)
            rec['last'] = now
        zone = self.snap_zone(pointer.root_x, pointer.root_y)
        self.snap_preview_update(self.snap_box(zone) if zone else None)

    def snap_resized(self, c, before, after):
        """A snapped window changed size: the shared edge of a snapped pair
        moves both (Windows 10); any other resize unsnaps, as on Windows 7."""
        state = c.get('snap')
        if not state:
            return
        partner = self.snap_partner(c, state, before)
        if partner is not None and self.snap_shared_edge(c, before, after, state):
            mine = self.snap_frame_rect(c, after)
            other = self.snap_frame_rect(partner)
            if state['zone'] == 'left':
                frame = (mine[0] + mine[2], other[1], self.area[0] + self.area[2] - (mine[0] + mine[2]), other[3])
            else:
                frame = (other[0], other[1], mine[0] - other[0], other[3])
            if frame[2] >= 64:
                rect = self.snap_client_rect(partner, frame)
                self.snap_apply(partner, rect)
                partner['snap']['rect'] = rect
                state['rect'] = after
            return
        c.pop('snap', None)

    def snap_partner(self, c, state, before):
        """The client snapped to the opposite half, sharing the middle edge
        C's frame had at BEFORE (a shared-edge resize has just moved it)."""
        if state['zone'] not in ('left', 'right'):
            return None
        mine = self.snap_frame_rect(c, before)
        for other in self.clients.values():
            if other is c or not other.get('snap'):
                continue
            if other['snap']['zone'] != ('right' if state['zone'] == 'left' else 'left'):
                continue
            theirs = self.snap_frame_rect(other)
            if state['zone'] == 'left':
                shared = abs(mine[0] + mine[2] - theirs[0]) <= 1
            else:
                shared = abs(theirs[0] + theirs[2] - mine[0]) <= 1
            if shared and abs(mine[1] - theirs[1]) <= 1 and abs(mine[3] - theirs[3]) <= 1:
                return other
        return None

    def snap_shared_edge(self, c, before, after, state):
        """Whether a resize moved only the edge the window shares with its pair."""
        if state['zone'] == 'left':
            return before[0] == after[0]
        before_right = before[0] + before[2]
        return before_right == after[0] + after[2]

    def snap_finish(self, c, rec):
        """The drag of C ended at REC's pointer: snap, restore, or leave it."""
        self.snap_preview_update(None)
        zone = self.snap_zone(*rec['pointer'])
        cur = c['geometry'][:4]
        displaced = abs(cur[0] - rec['start'][0]) + abs(cur[1] - rec['start'][1]) >= 8
        if zone is None and not displaced:
            return
        state = c.get('snap')
        restore = rec['restore']
        if zone == 'max':
            if c['restore'] is None:
                c.pop('snap', None)
                if cur != restore:
                    self.snap_apply(c, restore)
                self.maximize(c['w'])
            return
        if zone:
            if c['restore'] is not None:
                self.maximize(c['w'], restore=True)
            rect = self.snap_client_rect(c, self.snap_box(zone))
            if c['geometry'][:4] != rect:
                self.snap_apply(c, rect)
            c['snap'] = {'zone': zone, 'restore': restore, 'rect': rect}
            return
        if state or rec['maximized']:
            c.pop('snap', None)
            if c['restore'] is not None:
                self.maximize(c['w'], restore=True)
            frame = self.snap_frame_rect(c, restore)
            frac = rec['grab'][0] / rec['start_frame'][2] if rec['start_frame'][2] else 0.5
            px, py = rec['pointer']
            fx = px - round(frac * frame[2])
            fy = py - rec['grab'][1]
            ax, ay, aw, ah = self.area
            fx = max(ax - frame[2] + 64, min(fx, ax + aw - 64))
            fy = max(ay, min(fy, ay + ah - 32))
            left = restore[0] - frame[0]
            top = restore[1] - frame[1]
            self.snap_apply(c, (fx + left, fy + top, restore[2], restore[3]))

    def snap_poll(self):
        """Finish self-drags whose button is up (checked from run's loop)."""
        if not self.snap_drags:
            return
        pointer = self.root.query_pointer()
        now = time.monotonic()
        for wid, rec in list(self.snap_drags.items()):
            if not pointer.mask & X.Button1Mask and now - rec['last'] > 0.06:
                self.snap_drags.pop(wid, None)
                c = self.clients.get(wid)
                if c:
                    self.snap_finish(c, rec)
        if not self.snap_drags:
            self.snap_preview_update(None)

    def snap_alt_finish(self, e):
        """The WM's own Alt+drag ended on button release: snap as a self-drag."""
        w, button, px, py, x, y, width, height = self.drag
        if button != 1:
            return
        c = self.clients.get(w.id)
        if not c or not self.snap_eligible(c):
            return
        state = c.get('snap')
        frame = self.snap_frame_rect(c, (x, y, width, height))
        rec = {'start': (x, y, width, height), 'start_frame': frame,
               'grab': (px - frame[0], py - frame[1]),
               'pointer': (e.root_x, e.root_y), 'last': time.monotonic(),
               'restore': state['restore'] if state else
                          c['restore'] if c['restore'] is not None else (x, y, width, height),
               'maximized': c['restore'] is not None}
        self.snap_finish(c, rec)

    def snap_key_arrow(self, vk):
        """Win+arrow on the native client that has the keyboard: snap it
        like a drag to the matching edge, as Windows does. Up maximizes
        (from a snap, via its floating size, as a top-edge drag does);
        Down restores a maximized or snapped window, and otherwise
        minimizes it. A drag in progress owns the outcome, so this
        leaves a window being dragged alone."""
        wid = self.native_focus()
        c = self.clients.get(wid) if wid else None
        if not c or not self.snap_eligible(c) or wid in self.snap_drags:
            return
        if vk == 0x26:  # Up
            if c['restore'] is not None:
                return
            state = c.get('snap')
            if state:
                c.pop('snap', None)
                if c['geometry'][:4] != state['restore']:
                    self.snap_apply(c, state['restore'])
            self.maximize(c['w'])
            return
        if vk == 0x28:  # Down
            if c['restore'] is not None:
                self.maximize(c['w'], restore=True)
                return
            state = c.get('snap')
            if state:
                c.pop('snap', None)
                if c['geometry'][:4] != state['restore']:
                    self.snap_apply(c, state['restore'])
                return
            self.minimize(c['w'])
            return
        zone = 'left' if vk == 0x25 else 'right'
        state = c.get('snap')
        if state and state['zone'] == zone:
            return
        restore = state['restore'] if state else \
            c['restore'] if c['restore'] is not None else c['geometry'][:4]
        if c['restore'] is not None:
            self.maximize(c['w'], restore=True)
        rect = self.snap_client_rect(c, self.snap_box(zone))
        if c['geometry'][:4] != rect:
            self.snap_apply(c, rect)
        c['snap'] = {'zone': zone, 'restore': restore, 'rect': rect}

    def positioned(self, c):
        try:
            hints = c['w'].get_wm_normal_hints()
        except error.XError:
            return False
        if not hints or not hints.flags & (Xutil.USPosition | Xutil.PPosition):
            return False
        return bool(hints.flags & Xutil.USPosition) or c['geometry'][:2] != (0, 0)

    def fit(self, c, frame_width, frame_height):
        """The client's size, shrunk to fit the work area with its frame (not below its minimum size)."""
        width, height = c['geometry'][2:4]
        try:
            hints = c['w'].get_wm_normal_hints()
        except error.XError:
            hints = None
        min_width, min_height = (hints.min_width, hints.min_height) if hints and hints.flags & Xutil.PMinSize else (1, 1)
        return (min(width, max(self.area[2]-frame_width, min_width, 1)),
                min(height, max(self.area[3]-frame_height, min_height, 1)))

    def cascade(self, left, top):
        """Next XP default-window slot, as native client coordinates.

        XP steps 22px right (96 DPI, scaled here by the frame width) and
        SM_CYSIZE + SM_CYFRAME down, which is the caption extent minus one,
        and restarts after a quarter of the work area.
        """
        x, y, width, height = self.area
        step_x, step_y = max(1, round(22 * max(left, 1) / 4)), max(1, top - 1)
        slot = self.cascade_slot + 1
        if slot * step_x > width // 4 or slot * step_y > height // 4:
            slot = 1
        self.cascade_slot = slot
        return x + slot * step_x + left, y + slot * step_y + top

    def sync_frames(self):
        try:
            pairs = [line.split() for line in (self.ipc / 'frames.tsv').read_text().splitlines()]
            handles = {int(fields[0], 16): int(fields[1], 16) for fields in pairs}
            extents = {int(fields[1], 16): tuple(map(int, fields[2:7])) for fields in pairs if len(fields) >= 7}
            ready = {int(fields[1], 16): not int(fields[7]) for fields in pairs if len(fields) >= 8}
            clips = {int(fields[1], 16): tuple(map(int, fields[8:10])) for fields in pairs if len(fields) == 10}
        except (OSError, ValueError, IndexError):
            handles = {}
            extents = {}
            ready = {}
            clips = {}
        frames = {}
        for i, c in self.clients.items():
            if c['kind'] != 'proxy':
                continue
            native_id = handles.get(c['hwnd']) if c['hwnd'] else None
            native = self.clients.get(native_id)
            if native and native['kind'] == 'normal' and not native['hwnd']:
                frames[i] = native_id
                if native.get('fullscreen') or c.get('fullscreen'):
                    # A fullscreen client has no XP frame: keep the proxy frame
                    # hidden and let the client cover the whole screen. restack()
                    # puts it above the taskbar, as Windows does.
                    c['w'].unmap()
                    if not native['hidden']:
                        g = self.root.get_geometry()
                        wanted = (0, 0, g.width, g.height)
                        if native['geometry'][:4] != wanted:
                            self.configure(native, x=0, y=0, width=g.width, height=g.height)
                        if native['geometry'][4]:
                            self.configure(native, border_width=0)
                        if native['extents'] != [0, 0, 0, 0]:
                            native['extents'] = [0, 0, 0, 0]
                            self.setprop(native['w'], '_NET_FRAME_EXTENTS', Xatom.CARDINAL, native['extents'])
                    continue
                metrics = extents.get(native_id)
                restored = False
                if native.get('fullscreen_restore'):
                    # Fullscreen ended: the client still covers the screen.
                    # Return it to the framed rectangle recorded when it began,
                    # as the work area is no longer the screen's.
                    x, y, width, height = native['fullscreen_restore']
                    if native['geometry'][:4] != (x, y, width, height):
                        self.configure(native, x=x, y=y, width=width, height=height)
                    restored = True
                if metrics:
                    left, right, top, bottom, maximized = metrics
                    if not native['framed']:
                        nx, ny, nwidth, nheight = native['geometry'][:4]
                        width, height = self.fit(native, left+right, top+bottom)
                        if (width, height) != (nwidth, nheight):
                            # Too large for the work area with its frame:
                            # shrink it, centred, as other window managers do.
                            ax, ay, awidth, aheight = self.area
                            x = ax + left + max(0, (awidth-left-right-width) // 2)
                            y = ay + top + max(0, (aheight-top-bottom-height) // 2)
                        elif self.positioned(native):
                            # Keep an explicit position, but keep the first
                            # caption visible above content placed at 0,0.
                            x = max(nx, self.area[0]+left)
                            y = max(ny, self.area[1]+top)
                        else:
                            x, y = self.cascade(left, top)
                        if (x, y, width, height) != (nx, ny, nwidth, nheight):
                            self.configure(native, x=x, y=y, width=width, height=height)
                        native['framed'] = True
                    if native['extents'] != [left, right, top, bottom]:
                        native['extents'] = [left, right, top, bottom]
                        self.setprop(native['w'], '_NET_FRAME_EXTENTS', Xatom.CARDINAL, native['extents'])
                    if maximized and native['restore'] is not None:
                        x, y, width, height = self.area
                        bx, by = clips.get(native_id, (0, 0))
                        wanted = (x+left-bx, y+top-by, max(1, width-left-right+2*bx), max(1, height-top-bottom+2*by))
                        if native['geometry'][:4] != wanted:
                            self.configure(native, x=wanted[0], y=wanted[1], width=wanted[2], height=wanted[3])
                if native['geometry'][4]:
                    self.configure(native, border_width=0)
                if metrics and restored:
                    native['fullscreen_restore'] = None
                if native['hidden'] or not ready.get(native_id, True):
                    c['w'].unmap()
                else:
                    c['w'].map()
            else:
                c['w'].unmap()
        if frames != self.frames:
            self.frames = frames
            self.restack()
        self.write_geometry()

    def frame_moves(self, frame, values):
        """Keep a frame's pixels off screen while it moves, not while it changes size.

        Its client moves first (follow_frame) and covers the frame's leading
        edge for a moment; the frame's move then cannot copy that edge, and
        it stayed black until Wine painted it again, about 5 ms in each step
        of a drag (wide frames such as Windows 7's showed it). A redirected
        frame moves from its off-screen image. Redirected, each size change
        would cost a new image, so a size change ends it; the switch costs
        one repaint, without black."""
        x, y, width, height, _ = frame['geometry']
        resized = values.get('width', width) != width or values.get('height', height) != height
        if resized or values.get('x', x) != x or values.get('y', y) != y:
            frame['moving'] = not resized
            self.update_redirect(frame)

    def follow_frame(self, frame_id, values):
        """Move a native client with its frame, in the same pass.

        Dragging or sizing a frame moves the Wine window; the proxy then asks
        for the client's new geometry, one round trip through Wine and the
        IPC directory later. Meanwhile the frame's empty client area showed
        beside the client. The client's rectangle follows from the frame's by
        the measured border extents, so both move in the same flush; the
        proxy's later commands for these rectangles are then stale. The
        client moves first: where it already covers the frame's client
        area, the frame's move exposes nothing that Wine must paint."""
        native = self.clients.get(self.frames[frame_id])
        if not native or native['hidden'] or native['restore'] is not None or not native['extents'] or \
                native.get('fullscreen') or self.clients[frame_id].get('fullscreen'):
            return
        left, right, top, bottom = native['extents']
        x, y, width, height, _ = self.clients[frame_id]['geometry']
        x, y = values.get('x', x), values.get('y', y)
        width, height = values.get('width', width), values.get('height', height)
        if width <= left + right or height <= top + bottom:
            return
        wanted = (x + left, y + top, width - left - right, height - top - bottom)
        if native['geometry'][:4] != wanted:
            self.configure(native, x=wanted[0], y=wanted[1], width=wanted[2], height=wanted[3])
            native['followed'] = (native.get('followed') or [])[-31:] + [wanted]

    def follow_native(self, native_id):
        """Move a frame with its native client, the other way round.

        A client that moves itself (GTK drags its header bar so without
        _NET_WM_MOVERESIZE) waited for the proxy to move the frame. Wine
        takes the frame's new position from the X server as from any WM."""
        native = self.clients[native_id]
        frame = next((self.clients.get(f) for f, n in self.frames.items() if n == native_id), None)
        if not frame or native['hidden'] or native['restore'] is not None or not native['extents'] or \
                native.get('fullscreen') or frame.get('fullscreen'):
            return
        left, right, top, bottom = native['extents']
        x, y, width, height, _ = native['geometry']
        wanted = (x - left, y - top, width + left + right, height + top + bottom)
        if frame['geometry'][:4] != wanted:
            self.configure(frame, x=wanted[0], y=wanted[1], width=wanted[2], height=wanted[3])
            native['followed'] = (native.get('followed') or [])[-31:] + [native['geometry'][:4]]

    def write_geometry(self):
        """Publish native geometry from the cache, without X round trips."""
        geometries = []
        for i, c in self.clients.items():
            if c['kind'] == 'normal' and not c['hwnd']:
                if c.get('fullscreen'):
                    continue
                if c.get('fullscreen_restore'):
                    # The first pass after fullscreen: publish the framed
                    # rectangle, not the screen rectangle the client still has.
                    x, y, width, height = c['fullscreen_restore']
                else:
                    x, y, width, height, _ = c['geometry']
                geometries.append(f'{i:x} {x} {y} {width} {height} {int(c["restore"] is not None)} {self.area[0]} {self.area[1]} {self.area[2]} {self.area[3]}\n')
        text = ''.join(geometries)
        if text != self.previous_geometry:
            temporary = self.ipc / 'geometry.tmp'
            temporary.write_text(text)
            temporary.replace(self.ipc / 'geometry.tsv')
            self.previous_geometry = text

    def snapshot(self):
        lines = []
        classes = []
        focused = self.d.get_input_focus().focus
        # An XP menu can take focus without changing the EWMH active client.
        # Do not keep stealing Win32 foreground from that menu back to a proxy.
        try:
            while (hasattr(focused, 'id') and focused.id not in (X.NONE, X.PointerRoot, self.root.id)
                   and focused.id not in self.clients):
                focused = focused.query_tree().parent
            focused_id = focused.id if hasattr(focused, 'id') else 0
        except error.XError:
            focused_id = 0
        for i, c in self.clients.items():
            w = c['w']
            if c['kind'] != 'normal' or c['hwnd'] or c['skip_taskbar']:
                continue
            # An explicitly normal group-transient can be a main window.
            # The root denotes a window group rather than a visible owner.
            if c['owner'] and (c['owner'] != self.root.id or not c['normal_type']):
                continue
            if c['icon_dirty']:
                # The caption's 16x16 icon beside the big one; the proxy
                # reads both when the big file changes, so it goes last.
                data = (icon_payload(self.d, w, self.atom('_NET_WM_ICON'), 16),
                        icon_payload(self.d, w, self.atom('_NET_WM_ICON')))
                if i not in self.previous_icons or data != self.previous_icons[i]:
                    for name, payload in zip((f'icon-{i:x}-small.argb', f'icon-{i:x}.argb'), data):
                        target = self.ipc / name
                        if payload and data[1]:
                            temporary = target.with_suffix('.tmp')
                            temporary.write_bytes(payload)
                            temporary.replace(target)
                        else:
                            target.unlink(missing_ok=True)
                    self.previous_icons[i] = data
                c['icon_dirty'] = False
            lines.append(f'{i:x}\t{int(c["hidden"])}\t{int(i == self.active and i == focused_id)}\t{c["title"]}\n')
            classes.append(f'{i:x}\t{c.get("class", "")}\n')
        text = ''.join(classes)
        if text != self.previous_classes:
            temp = self.ipc / 'classes.tmp'
            temp.write_text(text, encoding='utf-8')
            temp.replace(self.ipc / 'classes.tsv')
            self.previous_classes = text
        text = ''.join(lines)
        if text != self.previous_snapshot:
            temp = self.ipc / 'windows.tmp'
            temp.write_text(text, encoding='utf-8')
            temp.replace(self.ipc / 'windows.tsv')
            self.previous_snapshot = text

    def commands(self):
        def order(path):
            # PID-SEQUENCE.cmd: in the order each proxy wrote them (9 before 10).
            pid, _, sequence = path.stem.partition('-')
            return (int(pid), int(sequence)) if pid.isdigit() and sequence.isdigit() else (0, 0)
        for command in sorted(self.ipc.glob('*.cmd'), key=order):
            try:
                op, value, *args = command.read_text().split()
                i = int(value, 16)
                c = self.clients.get(i)
                if op == 'desktop-painted' and len(args) == 1:
                    self.setprop(self.root, '_WIN4WINE_DESKTOP_PAINTED', Xatom.WINDOW, [i, int(args[0], 16)])
                elif op == 'switch' and c and c['kind'] == 'normal':
                    # Alt+Tab chose this window, which may also be a Wine one.
                    self.focus(c['w'])
                elif c and c['kind'] == 'normal' and not c['hwnd']:
                    if op == 'geometry' and len(args) == 4:
                        x, y, width, height = map(int, args)
                        wanted = (x, y, width, height)
                        # Rectangles that follow_frame has already applied
                        # arrive late; a newer one may be in place by then.
                        if width > 0 and height > 0 and c['geometry'][:4] != wanted and \
                                wanted not in (c.get('followed') or ()):
                            self.configure(c, x=x, y=y, width=width, height=height)
                            c['followed'] = None
                    elif op == 'restore':
                        self.maximize(c['w'], restore=True)
                    else:
                        {'activate': self.focus, 'minimize': self.minimize, 'close': self.close, 'maximize': self.maximize}[op](c['w'])
            except (ValueError, KeyError, OSError):
                pass
            finally:
                command.unlink(missing_ok=True)

    def changes_bridge(self, e):
        """What the proxy's files may need after event E: 0 nothing, 1 the
        native geometry only, 2 a whole pass.

        Each step of a window drag brings a ConfigureRequest and a
        ConfigureNotify. Only those of native clients, the taskbar and the
        root change what the proxy reads, and mostly just geometry.tsv; a
        whole pass for each of them made the WM a large part of a drag."""
        if e.type in (X.MotionNotify, X.ButtonRelease):
            return 0
        # A native client's request is published at once, from the cache,
        # without waiting for its notify.
        if e.type in (X.ConfigureRequest, X.ConfigureNotify) and e.window.id != self.root.id:
            c = self.clients.get(e.window.id)
            if not c or c['kind'] == 'proxy' or c['hwnd'] and c['kind'] != 'dock':
                return 0
            # A maximized client is kept fitted to the work area by sync_frames;
            # a fullscreen one to the whole screen.
            return 1 if c['kind'] == 'normal' and c['restore'] is None and not c.get('fullscreen') else 2
        return 2

    def event(self, e):
        if e.type == X.MapRequest:
            self.manage(e.window)
        elif e.type == X.MapNotify:
            if e.override and e.window.id not in self.overlays:
                try:
                    cls = bytes(self.prop(e.window, '_WIN4WINE_CLASS')).strip(b'\0').lower()
                except error.XError:
                    cls = b''
                if cls in (b'win4winestartbutton', b'desktop user picture', b'win4wine-security'):
                    self.overlays[e.window.id] = e.window
                    self.restack()
            c = self.clients.get(e.window.id)
            if c and (c['kind'] == 'popup' or c['kind'] == 'normal' and self.active == e.window.id):
                # Wine defers WM_TAKE_FOCUS while waiting for the initial map acknowledgement.
                if self.atom('WM_TAKE_FOCUS') in self.prop(e.window, 'WM_PROTOCOLS'):
                    self.message(e.window, 'WM_PROTOCOLS', [self.atom('WM_TAKE_FOCUS'), X.CurrentTime, 0, 0, 0])
        elif e.type == X.ConfigureRequest:
            values = {name: getattr(e, name) for bit, name in
                      ((X.CWX, 'x'), (X.CWY, 'y'), (X.CWWidth, 'width'), (X.CWHeight, 'height'),
                       (X.CWBorderWidth, 'border_width'), (X.CWSibling, 'sibling'), (X.CWStackMode, 'stack_mode'))
                      if e.value_mask & bit}
            c = self.clients.get(e.window.id)
            snap_c, snap_origin, snap_before = self.snap_watch(e.window.id)
            if c:
                moves = e.value_mask & (X.CWX | X.CWY | X.CWWidth | X.CWHeight)
                if moves and self.fullscreen_client(c):
                    # The manager owns a fullscreen window's rectangle; an
                    # application asking to resize or move it keeps fullscreen.
                    values = {name: value for name, value in values.items()
                              if name not in ('x', 'y', 'width', 'height')}
                    moves = 0
                if moves and e.window.id in self.frames:
                    self.frame_moves(c, values)
                    self.follow_frame(e.window.id, values)
                self.configure(c, **values)
                if moves and c['kind'] == 'normal' and not c['hwnd']:
                    self.follow_native(e.window.id)
            else:
                e.window.configure(**values)
            if e.value_mask & (X.CWSibling | X.CWStackMode):
                self.restack()
            if c and c['kind'] == 'dock':
                self.workarea()
            if snap_c is not None:
                self.snap_safe(self.snap_track, e.window.id, snap_origin, snap_c, snap_before)
        elif e.type == X.DestroyNotify:
            self.overlays.pop(e.window.id, None)
            self.unmanage(e.window.id)
        elif e.type == X.UnmapNotify:
            c = self.clients.get(e.window.id)
            # A minimized client that withdraws itself sends only the synthetic
            # UnmapNotify (XWithdrawWindow); Wine 11 restores a minimized window
            # this way and maps it again once WM_STATE is gone.
            withdrawn = c and c['hidden'] and e.send_event and c['kind'] == 'normal'
            if c and (not c['hidden'] or withdrawn) and c['kind'] != 'proxy':
                # ICCCM withdrawal acknowledgement. Wine waits for PropertyDelete
                # (WithdrawnState) before issuing a subsequent XMapWindow. Keep
                # iconic clients and deliberately hidden proxy frames registered.
                e.window.delete_property(self.atom('WM_STATE'))
                self.unmanage(e.window.id)
        elif e.type == X.PropertyNotify:
            c = self.clients.get(e.window.id)
            if c:
                was_fullscreen = self.fullscreen_client(c)
                if e.atom in (self.atom('_NET_WM_ICON'), self.atom('WM_HINTS')):
                    c['icon_dirty'] = True
                self.refresh(c, e.atom)
                if e.atom in (self.atom('_WIN4WINE_CLASS'), self.atom('_NET_WM_WINDOW_TYPE')):
                    c['kind'] = self.kind(e.window)
                if e.atom in (self.atom('_WIN4WINE_CLASS'), self.atom('_WIN4WINE_HWND')):
                    self.update_redirect(c)
                if self.fullscreen_client(c) != was_fullscreen:
                    self.restack()
                if c['kind'] == 'proxy' and e.window.id not in self.frames:
                    e.window.unmap()
                if c['kind'] == 'dock' or e.atom in (self.atom('_WIN4WINE_CLASS'), self.atom('_NET_WM_WINDOW_TYPE')):
                    self.workarea()
        elif e.type == X.ButtonPress:
            if e.state & X.Mod1Mask and e.window.id == self.root.id and e.child:
                child = self.clients.get(e.child.id)
                if child and child['kind'] == 'normal':
                    self.focus(e.child)
                    r = e.child.get_geometry()
                    self.drag = (e.child, e.detail, e.root_x, e.root_y, r.x, r.y, r.width, r.height)
            else:
                c = self.clients.get(e.window.id)
                if c and c['kind'] in ('desktop', 'dock'):
                    self.focus_shell(e.window, e.time)
                else:
                    self.focus(e.window)
                self.d.allow_events(X.ReplayPointer, X.CurrentTime)
        elif e.type == X.MotionNotify and self.drag:
            w, button, px, py, x, y, width, height = self.drag
            dx, dy = e.root_x-px, e.root_y-py
            if button == 1:
                w.configure(x=x+dx, y=y+dy)
            else:
                w.configure(width=max(64, width+dx), height=max(32, height+dy))
        elif e.type == X.ButtonRelease:
            if self.drag:
                self.snap_safe(self.snap_alt_finish, e)
            self.drag = None
        elif self.shell_combo is not None and e.type in (X.KeyPress, X.KeyRelease):
            # The WM holds the keyboard until the Windows key is released;
            # repeated presses of that key are ignored there.
            self.shell_combo_event(e)
        elif e.type == X.KeyPress and (e.detail in self.super_codes or
                                       e.detail == self.escape and e.state & X.ControlMask):
            self.shell_key(e)
        elif self.switch is not None and e.type in (X.KeyPress, X.KeyRelease):
            self.switch_event(e)
        elif (e.type == X.KeyPress and self.security_script and e.detail == self.delete
              and e.state & (X.ControlMask | X.Mod1Mask) == (X.ControlMask | X.Mod1Mask)):
            if self.security is None or self.security.poll() is not None:
                self.d.ungrab_keyboard(e.time)
                self.d.flush()
                self.security = subprocess.Popen(['python3', self.security_script], stdin=subprocess.DEVNULL)
        elif e.type == X.KeyPress and e.detail == self.d.keysym_to_keycode(XK.string_to_keysym('F4')):
            if self.active in self.clients:
                self.close(self.clients[self.active]['w'])
        elif e.type == X.KeyPress and e.detail == self.tab:
            self.switch_key(bool(e.state & X.ShiftMask))
        elif e.type == X.FocusIn and e.mode == X.NotifyNormal and e.detail not in (X.NotifyPointer, X.NotifyPointerRoot, X.NotifyDetailNone) and e.window.id in self.clients:
            # A FocusIn can arrive after the focus has moved on (an Alt+Tab
            # right after a window was focused); it must not take back the
            # active window.
            if self.clients[e.window.id]['kind'] == 'normal' and self.active != e.window.id and \
                    self.focused_client() == e.window.id:
                self.set_active(e.window.id)
                self.restack()
        elif e.type == X.ConfigureNotify:
            if e.window.id == self.root.id:
                self.workarea()
            elif not e.send_event and e.window.id in self.clients:
                c = self.clients[e.window.id]
                c['geometry'] = (e.x, e.y, e.width, e.height, e.border_width)
                size = (e.width, e.height)
                if c['size'] != size:
                    c['size'] = size
                    if c['kind'] == 'normal' and not c['hidden']:
                        self.redraw_native(e.window)
        elif e.type == X.ClientMessage:
            values = e.data[1]
            if e.client_type == self.atom('_NET_ACTIVE_WINDOW'):
                self.focus(e.window)
            elif e.client_type == self.atom('_NET_CLOSE_WINDOW'):
                self.close(e.window)
            elif e.client_type == self.atom('WM_CHANGE_STATE') and values[0] == 3:
                if e.window.id in self.clients:
                    self.minimize(e.window)
            elif e.client_type == self.atom('_NET_WM_STATE') and e.window.id in self.clients:
                states = set(self.prop(e.window, '_NET_WM_STATE'))
                for atom in values[1:3]:
                    if not atom:
                        continue
                    if values[0] == 1 or values[0] == 2 and atom not in states:
                        states.add(atom)
                    else:
                        states.discard(atom)
                self.setprop(e.window, '_NET_WM_STATE', Xatom.ATOM, list(states))
                if self.atom('_NET_WM_STATE_ABOVE') in values[1:3]:
                    self.restack()
                fullscreen_atom = self.atom('_NET_WM_STATE_FULLSCREEN')
                if fullscreen_atom in values[1:3]:
                    c = self.clients[e.window.id]
                    was_fullscreen = c.get('fullscreen')
                    c['fullscreen'] = fullscreen_atom in states
                    if c['fullscreen'] and not was_fullscreen and not c.get('fullscreen_restore'):
                        # A toolkit asks for fullscreen before it resizes itself;
                        # keep the framed rectangle it has now. Capturing it later
                        # (when _NET_WM_STATE changes) would save the screen rect.
                        c['fullscreen_restore'] = c['geometry'][:4]
                    self.restack()
                maximize_atoms = {self.atom('_NET_WM_STATE_MAXIMIZED_VERT'), self.atom('_NET_WM_STATE_MAXIMIZED_HORZ')}
                if maximize_atoms & set(values[1:3]):
                    maximized = self.atom('_NET_WM_STATE_MAXIMIZED_VERT') in states or self.atom('_NET_WM_STATE_MAXIMIZED_HORZ') in states
                    if self.clients[e.window.id]['kind'] == 'proxy':
                        native = self.clients.get(self.frames.get(e.window.id))
                        if native and (native['restore'] is not None) != maximized:
                            self.maximize(native['w'], restore=not maximized)
                    else:
                        self.maximize(e.window, restore=not maximized)

    def run(self):
        """Sleep until an X event, a proxy file or a signal arrives.

        Every change the proxy must see comes from an X event (map, configure,
        property, focus) or from the proxy's own files, so the bridge state is
        recomputed only then. Writes happen only when their content changes;
        the events they cause settle after one more pass.
        """
        changes = Inotify(self.ipc)
        wake_read, wake_write = os.pipe2(os.O_NONBLOCK | os.O_CLOEXEC)
        signal.set_wakeup_fd(wake_write)
        dirty = 2
        while self.running:
            while self.d.pending_events():
                e = self.d.next_event()
                try:
                    self.event(e)
                    dirty = max(dirty, self.changes_bridge(e))
                except error.XError:
                    dirty = 2  # A client may disappear between any two requests.
            if self.snap_drags:
                self.snap_safe(self.snap_poll)
            if any(name.endswith('.cmd') or name == 'frames.tsv' for name in changes.names()):
                dirty = 2
            if dirty:
                try:
                    self.write_geometry()  # First: frames follow their clients.
                    if dirty == 2:
                        self.commands()
                        self.snapshot()
                        self.sync_frames()
                except error.XError:
                    pass
                dirty = 0
            self.d.flush()
            if self.d.pending_events():
                continue  # Replies to this pass queued more events.
            ready = select.select([self.d.fileno(), changes.fd, wake_read], [], [],
                                  0.05 if self.snap_drags else None)[0]
            if wake_read in ready:
                while True:
                    try:
                        os.read(wake_read, 64)
                    except BlockingIOError:
                        break
        self.d.close()


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--ipc', required=True, type=Path)
    parser.add_argument('--no-composite', action='store_true', help="leave Wine's windows unredirected")
    args = parser.parse_args()
    wm = Manager(args.ipc, redirect=not args.no_composite)
    for sig in (signal.SIGTERM, signal.SIGINT):
        signal.signal(sig, lambda *_: setattr(wm, 'running', False))
    wm.run()
