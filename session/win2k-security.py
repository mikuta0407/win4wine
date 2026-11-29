#!/usr/bin/env python3
"""Open the Windows 2000 session's Ctrl+Alt+Del dialog on X11."""

from datetime import datetime
import getpass
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys

from Xlib import X, XK, Xatom, display

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'greeter'))
import w2kconfig
import w2kdialog
import xdraw
from welcome import fontconfig

SECURITY = 1800
LOGOFF = 2250
LOCK, OPEN_LOGOFF, OPEN_SHUTDOWN, PASSWORD, TASK_MANAGER = range(1800, 1805)
OK, CANCEL = 1, 2
KEYS = {XK.string_to_keysym(key): key for key in ('Return', 'Escape', 'space', 'Tab', 'Up', 'Down')}


class Screen(w2kdialog.Screen):
    def __init__(self, assets):
        super().__init__(assets)
        self.page = 'security'
        self.focus = LOCK
        self.account = f'{socket.gethostname().upper()}\\{getpass.getuser()}'
        stamp = datetime.fromtimestamp(float(os.environ.get('WIN4WINE_LOGON_TIME', '0')))
        self.logon_time = stamp.strftime('%Y/%m/%d %H:%M:%S' if assets.language == 0x411 else '%x %X')

    def dialog_number(self):
        if self.page == 'security':
            return SECURITY
        if self.page == 'logoff':
            return LOGOFF
        return super().dialog_number()

    def page_layout(self):
        if self.page == 'shutdown':
            return super().page_layout()
        template = self.assets.dialog(self.dialog_number())
        band = self.band()
        bx, by = self.base
        controls = []
        for kind, label, ident, x, y, width, height, style in template['controls']:
            kind = kind.lower()
            if kind == 'button' and style & 0xf == 7:  # BS_GROUPBOX
                kind = 'groupbox'
            if self.page == 'security' and ident == 1806:
                label = (f'{self.account} としてログオンしています。' if self.assets.language == 0x411
                         else f'You are logged on as {self.account}.')
            if self.page == 'security' and ident == 1807:
                label = self.logon_time
            control = w2kdialog.Control(kind, label, ident, self.du(x, y, width, height, band), style)
            controls.append(control)
        width, height = template['size']
        return w2kdialog.muldiv(width, bx, 4), band + w2kdialog.muldiv(height, by, 8), band, controls

    def change_page(self, page, focus):
        self.page, self.focus, self.pressed = page, focus, None
        self.close_combo()

    def activate(self, ident):
        if ident == CANCEL:
            if self.page == 'security':
                return []
            self.change_page('security', OPEN_LOGOFF if self.page == 'logoff' else OPEN_SHUTDOWN)
        elif self.page == 'logoff' and ident == OK:
            return end_command('logoff')
        elif self.page == 'shutdown' and ident == OK:
            return end_command(('shutdown', 'reboot')[self.action])
        elif ident == OPEN_LOGOFF:
            self.change_page('logoff', OK)
        elif ident == OPEN_SHUTDOWN:
            self.change_page('shutdown', OK)
        elif ident == LOCK:
            return ['dm-tool', 'lock']
        elif ident == PASSWORD:
            return ['xterm', '-e', 'passwd']
        elif ident == TASK_MANAGER:
            return ['wine', 'taskmgr.exe']
        return None

    def key(self, sym, shifted, alt):
        if self.message:
            if sym in ('Return', 'Escape', 'space'):
                self.message = None
            return None
        if self.combo_open:
            if sym in ('Up', 'Down'):
                self.combo_highlight = (self.combo_highlight + (-1 if sym == 'Up' else 1)) % len(self.actions)
            elif sym == 'Return':
                self.close_combo(self.combo_highlight)
            elif sym == 'Escape':
                self.close_combo()
            return None
        if sym in ('Return', 'space'):
            if self.focus == w2kdialog.IDC_ACTION:
                self.open_combo()
                return None
            return self.activate(self.focus)
        if sym == 'Escape':
            return self.activate(CANCEL)
        if sym == 'Tab':
            order = self.tab_order()
            self.focus = order[(order.index(self.focus) + (-1 if shifted else 1)) % len(order)]
        elif alt and len(sym) == 1:
            for control in self.page_layout()[3]:
                if control.kind == 'button' and '&' in control.text:
                    if control.text.split('&', 1)[1][:1].casefold() == sym.casefold():
                        return self.activate(control.ident)
        return None


def end_command(action):
    return ['wine', str(ROOT / '.local/bridge/session-end.exe'), action]


def load_screen():
    prefix = Path(os.environ['WINEPREFIX'])
    setup = w2kconfig.load(prefix / 'win2k-shell.json')
    root = Path(setup['assets'])
    cache = Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache') / 'win2k-greeter'
    os.environ['FONTCONFIG_FILE'] = str(fontconfig(root / 'fonts', cache))
    return Screen(w2kdialog.Assets(root, setup['lang']))


def show(screen, connection):
    root = connection.screen().root
    geometry = root.get_geometry()
    width, height = geometry.width, geometry.height
    root.change_attributes(event_mask=X.SubstructureNotifyMask)
    buttons = X.ButtonPressMask | X.ButtonReleaseMask
    win = root.create_window(0, 0, width, height, 0, connection.screen().root_depth,
                             override_redirect=True, event_mask=buttons | X.KeyPressMask)
    win.set_wm_name('win4wine-security')
    win.change_property(connection.intern_atom('_WIN4WINE_CLASS'), Xatom.STRING, 8, b'win4wine-security')

    def draw():
        pixmap = xdraw.pixmap(connection, screen.render(width, height))
        win.change_attributes(background_pixmap=pixmap)
        win.clear_area()
        pixmap.free()
        connection.flush()

    draw()
    win.map()
    connection.sync()
    if win.grab_keyboard(False, X.GrabModeAsync, X.GrabModeAsync, X.CurrentTime) != X.GrabSuccess:
        return None
    win.set_input_focus(X.RevertToPointerRoot, X.CurrentTime)
    win.grab_pointer(False, buttons, X.GrabModeAsync, X.GrabModeAsync, win, X.NONE, X.CurrentTime)
    connection.flush()
    while True:
        event = connection.next_event()
        action = None
        if event.type == X.KeyPress:
            keysym = connection.keycode_to_keysym(event.detail, 0)
            sym = KEYS.get(keysym) or XK.keysym_to_string(keysym) or ''
            action = screen.key(sym, event.state & X.ShiftMask, event.state & X.Mod1Mask)
        elif event.type in (X.ButtonPress, X.ButtonRelease) and event.detail == 1:
            x, y = event.event_x, event.event_y
            if screen.message:
                if event.type == X.ButtonRelease and screen.message_ok_hit(width, height, x, y):
                    screen.message = None
            else:
                target = screen.hit(width, height, x, y)
                combo = screen.combo_target(width, height, x, y) if screen.page == 'shutdown' else None
                if event.type == X.ButtonPress:
                    screen.pressed = target
                    if target is not None and not screen.combo_open:
                        screen.focus = target
                elif combo and combo[0] == 'field':
                    screen.close_combo() if screen.combo_open else screen.open_combo()
                elif screen.combo_open:
                    screen.close_combo(combo[1] if combo and combo[0] == 'item' else None)
                elif target is not None and target == screen.pressed:
                    action = screen.activate(target)
                if event.type == X.ButtonRelease:
                    screen.pressed = None
        else:
            if event.type == X.MapNotify and event.window.id != win.id:
                win.configure(stack_mode=X.Above)
                connection.flush()
            continue
        if action == []:
            return None
        if action and action[0] == 'dm-tool':
            try:
                subprocess.run(action, check=True, capture_output=True, text=True, timeout=10)
                return None
            except (OSError, subprocess.SubprocessError) as error:
                print(error, file=sys.stderr)
                message = ('LightDM でセッションをロックできませんでした。' if screen.assets.language == 0x411
                           else 'LightDM could not lock this session.')
                screen.message = (screen.assets.dialog(SECURITY)['caption'], message)
        elif action:
            if shutil.which(action[0]):
                return action
            screen.message = (screen.assets.dialog(SECURITY)['caption'], f'{action[0]}: command unavailable')
        draw()


def main():
    screen = load_screen()
    connection = display.Display()
    original_focus = connection.get_input_focus()
    try:
        action = show(screen, connection)
    finally:
        if hasattr(original_focus.focus, 'set_input_focus'):
            original_focus.focus.set_input_focus(original_focus.revert_to, X.CurrentTime)
        connection.close()
    if action:
        subprocess.Popen(action, stdin=subprocess.DEVNULL, start_new_session=True)


if __name__ == '__main__':
    main()
