#!/usr/bin/env python3
"""A LightDM greeter that looks like Windows 2000's logon screen.

LightDM and PAM log the user in; this program only draws Windows 2000's
msgina dialogs (greeter/w2kdialog.py) from Windows 2000's files that
greeter/install.sh copies: the Logon dialog (folded, as msgina shows it;
its Options button grows it by the dial-up row and the Shut Down button),
with the user name filled in and the password field holding the focus, so
logging on is typing the password and pressing Enter. The "Press
Ctrl-Alt-Delete to begin" page is not shown unless the configuration asks
for it ("ctrl_alt_del": true in win2k-greeter.json; off by default, as on
a Windows 2000 machine with DisableCAD set). When those files, GTK or
LightDM's GObject bindings are missing, it starts the usual greeter instead
(/etc/win4wine/win2k-greeter.json "fallback", lightdm-gtk-greeter by default).

Like every greeter of this project, it draws the dialogs from msgina's
resources; it does not run msgina. What differs between the shells' greeters
is only whose files are read.
"""
import json
import os
from pathlib import Path
import shutil
import sys
import traceback

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
CARET_BLINK = 530      # ms, the default caret blink time


def log(message):
    print(f'win2k-greeter: {message}', file=sys.stderr, flush=True)


def fallback(reason):
    """Hand the greeter's place to the usual greeter (before talking to LightDM)."""
    try:
        name = json.loads(Path('/etc/win4wine/win2k-greeter.json').read_text()).get('fallback')
    except (OSError, ValueError):
        name = None
    name = name or 'lightdm-gtk-greeter'
    command = [name]
    try:
        for line in (Path('/usr/share/xgreeters') / f'{name}.desktop').read_text().splitlines():
            if line.startswith('Exec='):
                command = line[5:].split()
                break
    except OSError:
        pass
    search = os.pathsep.join((os.environ.get('PATH', ''), '/usr/local/sbin', '/usr/sbin', '/sbin'))
    program = shutil.which(command[0], path=search) or command[0]
    log(f'{reason}; starting {" ".join(command)}')
    os.execv(program, command)


class Greeter:
    def __init__(self, config, assets):
        import w2kdialog
        self.d = w2kdialog
        self.config = config
        self.lightdm = LightDM.Greeter()
        self.lightdm.connect('show-prompt', self.on_prompt)
        self.lightdm.connect('show-message', self.on_message)
        self.lightdm.connect('authentication-complete', self.on_complete)
        self.screen = w2kdialog.Screen(assets)
        self.sessions = {}
        self.selected_session = None
        self.status = None
        self.status_timer = None
        self.logon_visible = False
        self.waiting = False        # a password was given and LightDM checks it
        self.flow = w2kdialog.PromptFlow()   # the conversation's prompts (H56)
        self.auth_cancelled = False          # the user cancelled a prompt
        self.layout_uid = None
        self.layout_outputs = None
        self.width, self.height, self.rectangles = self.output_geometry()
        self.input_rectangle = self.rectangles[0]
        self.pressed_rectangle = None
        self.window = Gtk.Window(type=Gtk.WindowType.TOPLEVEL)
        self.window.set_decorated(False)
        self.window.set_app_paintable(True)
        self.window.move(0, 0)
        self.window.set_default_size(self.width, self.height)
        self.area = Gtk.DrawingArea()
        self.area.set_can_focus(True)
        self.area.add_events(Gdk.EventMask.BUTTON_PRESS_MASK | Gdk.EventMask.BUTTON_RELEASE_MASK |
                             Gdk.EventMask.POINTER_MOTION_MASK | Gdk.EventMask.KEY_PRESS_MASK)
        self.area.connect('draw', self.on_draw)
        self.area.connect('button-press-event', self.on_press)
        self.area.connect('button-release-event', self.on_release)
        self.area.connect('motion-notify-event', self.on_motion)
        self.edit_drag = None       # the edit field a drag selection started in (H54)
        self.area.connect('key-press-event', self.on_key)
        self.window.add(self.area)
        self.frame = None
        self.show_status(1690)  # Starting Windows...
        self.window.show_all()
        self.watch_outputs()
        gdk_window = self.window.get_window()
        gdk_window.set_cursor(Gdk.Cursor.new_from_name(Gdk.Display.get_default(), 'default'))
        self.lightdm.connect_to_daemon(None, self.connected, None)
        if self.status is not None:
            # Submit the initial status before an immediate daemon response
            # can coalesce GTK's queued startup and logon redraws.
            cairo = self.d.cairo
            region = cairo.Region(cairo.RectangleInt(0, 0, self.width, self.height))
            drawing = gdk_window.begin_draw_frame(region)
            self.on_draw(self.area, drawing.get_cairo_context())
            gdk_window.end_draw_frame(drawing)
            Gdk.flush()
        GLib.timeout_add(CARET_BLINK, self.blink)

    @staticmethod
    def output_geometry():
        from Xlib import display
        import xdraw
        connection = display.Display()
        try:
            geometry = connection.screen().root.get_geometry()
            return (geometry.width, geometry.height,
                    xdraw.monitor_rectangles(connection, geometry.width, geometry.height))
        finally:
            connection.close()

    def outputs_changed(self, _screen, *, fresh=False):
        self.apply_monitor_layout(fresh=fresh)
        self.width, self.height, self.rectangles = self.output_geometry()
        self.input_rectangle = self.rectangles[0]
        self.pressed_rectangle = None
        self.window.resize(self.width, self.height)
        if self.status is not None:
            self.show_status(self.status_number)
        self.refresh()

    def watch_outputs(self):
        from Xlib import display, error
        from Xlib.ext import randr
        self.randr = display.Display()
        try:
            if self.randr.has_extension('RANDR'):
                events = (randr.RRScreenChangeNotifyMask | randr.RROutputChangeNotifyMask |
                          randr.RRCrtcChangeNotifyMask)
                self.randr.screen().root.xrandr_select_input(events)
                self.randr.sync()
                GLib.io_add_watch(self.randr.fileno(), GLib.PRIORITY_DEFAULT,
                                  GLib.IO_IN, self.randr_changed)
                return
        except error.XError:
            pass
        self.randr.close()
        self.window.get_screen().connect('size-changed', self.outputs_changed)
        self.window.get_screen().connect('monitors-changed', self.outputs_changed)

    def randr_changed(self, *_):
        while self.randr.pending_events():
            self.randr.next_event()
        self.outputs_changed(self.window.get_screen())
        return True

    def apply_monitor_layout(self, *, fresh=False):
        import display_layout
        outputs = set(display_layout.read(os.environ, fresh=fresh))
        if outputs == self.layout_outputs:
            return
        self.layout_outputs = outputs
        if self.layout_uid is not None:
            saved = display_layout.load(display_layout.login_layout(self.layout_uid), 'layouts', list)
            if any(isinstance(layout, dict) and layout.keys() == outputs for layout in saved):
                display_layout.apply(os.environ, legacy=False, login_uid=self.layout_uid)
                return
        display_layout.separate_default_clone(os.environ)

    def pointer_rectangle(self, event):
        return next((rect for rect in self.rectangles
                     if rect[0] <= event.x < rect[0] + rect[2]
                     and rect[1] <= event.y < rect[1] + rect[3]), self.rectangles[0])

    def pointer_geometry(self, event):
        left, top, width, height = self.pressed_rectangle or self.pointer_rectangle(event)
        return width, height, event.x - left, event.y - top

    def connected(self, greeter, result, _):
        try:
            if not greeter.connect_to_daemon_finish(result):
                raise RuntimeError('LightDM connection failed')
            users = LightDM.UserList.get_instance().get_users()
            hint = greeter.get_select_user_hint() or (users[0].get_name() if users else '')
            if hint:
                import pwd
                try:
                    self.layout_uid = pwd.getpwnam(hint).pw_uid
                except KeyError:
                    pass
                self.layout_outputs = None
            self.outputs_changed(self.window.get_screen(), fresh=True)
            d = self.d
            self.screen = d.Screen(self.screen.assets, hint, LightDM.get_hostname() or '')
            self.sessions = {item.get_key(): item.get_name() for item in LightDM.get_sessions()}
            if len(self.sessions) > 1:
                self.update_session_choice()
            if not self.config.get('ctrl_alt_del', False):
                self.screen.page = 'logon'
            if LightDM.get_can_suspend():
                self.screen.actions.append((d.IDS_SLEEP, d.IDS_SLEEP_DESC))
            if LightDM.get_can_hibernate():
                self.screen.actions.append((d.IDS_HIBERNATE, d.IDS_HIBERNATE_DESC))
        except Exception as e:
            fallback(f'cannot start ({e})')
        self.show_logon()

    def show_logon(self):
        if self.status_timer is not None:
            GLib.source_remove(self.status_timer)
            self.status_timer = None
        self.status = None
        self.logon_visible = True
        self.window.show_all()
        self.window.get_window().focus(Gdk.CURRENT_TIME)
        self.area.grab_focus()
        self.refresh()

    def show_status(self, number=None):
        assets = self.screen.assets
        if assets.winlogon is None:
            return
        text = assets.winlogon_string(number) if number is not None else ''
        self.status_number = number
        self.status = self.d.StatusScreen(self.screen, text, self.width, self.height, self.rectangles)
        if self.status_timer is None:
            self.status_timer = GLib.timeout_add(self.d.STATUS_FRAME_MS, self.animate_status)
        self.area.queue_draw()

    def animate_status(self):
        for rect in self.status.rects:
            self.area.queue_draw_area(*rect)
        return True

    def refresh(self):
        self.frame = None
        self.area.queue_draw()

    def on_draw(self, area, cr):
        if self.status is not None:
            cr.set_source_surface(self.status.base, 0, 0)
            cr.paint()
            phase = self.status.phase()
            for x, y, _, _ in reversed(self.status.rects):
                self.status.draw_wave(cr, x, y, phase)
            return True
        if self.frame is None:
            self.frame = self.screen.background(self.width, self.height)
            painting = self.d.cairo.Context(self.frame)
            for x, y, width, height in reversed(self.rectangles):
                painting.set_source_surface(self.screen.render(width, height), x, y)
                painting.paint()
            self.frame.flush()
        cr.set_source_surface(self.frame, 0, 0)
        cr.paint()
        return True

    def blink(self):
        s = self.screen
        if s.prompt:
            s.caret_visible = not s.caret_visible
            self.refresh()
        elif s.page == 'logon' and s.focus in (self.d.IDC_USERNAME, self.d.IDC_PASSWORD) and not s.message:
            s.caret_visible = not s.caret_visible
            self.refresh()
        return True

    # Authentication -------------------------------------------------

    def log_on(self):
        s = self.screen
        if not s.user or self.waiting:
            return
        self.waiting = True
        s.authenticating = True
        self.flow.reset()
        self.auth_cancelled = False
        s.notices = []
        self.refresh()
        if self.lightdm.get_in_authentication():
            self.lightdm.cancel_authentication()
        self.lightdm.authenticate(s.user)

    def on_prompt(self, greeter, text, kind):
        # H56: a conversation, not a single password shot. The first
        # SECRET is answered with the logon password; anything else is
        # presented to the user (queued in arrival order) and answered
        # exactly once, by them. Nothing is auto-answered twice and
        # nothing cancels the authentication just for existing.
        if not self.waiting:
            log(f'prompt outside authentication: {text!r}')
            return
        if self.auth_cancelled:
            # A cancellation is already on its way to the daemon:
            # nothing new is presented and nothing is answered
            # until the completion arrives (Astra's fourth review).
            log(f'prompt after cancellation ignored: {text!r}')
            return
        if self.flow.offer(text, kind == LightDM.PromptType.SECRET) == 'present':
            self.advance_prompt()

    def advance_prompt(self):
        """Move the conversation's head forward: the first secret is
        answered with the logon password, anything else is presented.
        Loops, because answering one prompt can put the next in line
        for the same treatment."""
        while True:
            step = self.flow.advance()
            if step[0] == 'password':
                self.lightdm.respond(self.screen.password)
                continue
            if step[0] == 'present':
                self.present_prompt()
            return

    def present_prompt(self):
        s = self.screen
        text, secret = self.flow.current
        s.prompt = {'text': text, 'secret': secret}
        s.prompt_pressed = None
        s.set_edit_value(self.d.IDC_PROMPT, '')
        s.edit_pos[self.d.IDC_PROMPT] = s.edit_anchor[self.d.IDC_PROMPT] = 0
        s.caret_visible = True
        self.refresh()

    def respond_prompt(self):
        s = self.screen
        if not s.prompt or not self.waiting or self.auth_cancelled:
            return
        answer = s.prompt_value
        s.prompt = None
        s.set_edit_value(self.d.IDC_PROMPT, '')
        self.flow.answered()
        self.lightdm.respond(answer)
        self.advance_prompt()
        self.refresh()

    def cancel_prompt(self):
        s = self.screen
        s.prompt = None
        s.prompt_pressed = None
        s.set_edit_value(self.d.IDC_PROMPT, '')
        # The logon password goes too: the conversation is over, and
        # the dialog returns empty-handed (Astra's fourth review).
        s.set_edit_value(self.d.IDC_PASSWORD, '')
        s.edit_pos[self.d.IDC_PASSWORD] = s.edit_anchor[self.d.IDC_PASSWORD] = 0
        self.flow.reset()
        self.auth_cancelled = True
        self.lightdm.cancel_authentication()
        self.refresh()

    def on_message(self, greeter, text, kind):
        # INFO/ERROR messages are part of the conversation: they are
        # kept in order and stay readable on the screen (Screen draws
        # the latest at the foot, counting the rest); they neither
        # answer a prompt nor end the authentication.
        log(f'message: {text}')
        self.screen.notices.append(text)
        self.refresh()

    def on_complete(self, greeter):
        if not self.waiting:
            return
        self.waiting = False
        self.flow.reset()
        s = self.screen
        s.authenticating = False
        # One teardown for every exit -- success, failure, cancel:
        # no press, drag, drop-down or prompt state survives it.
        s.prompt = None
        s.prompt_pressed = None
        s.set_edit_value(self.d.IDC_PROMPT, '')
        s.pressed = None
        s.close_combo()
        s.message_pressed = s.message_hover = False
        self.edit_drag = None
        if self.auth_cancelled:
            # The user cancelled an additional prompt: back to the
            # logon dialog quietly, no failure box.
            self.auth_cancelled = False
            s.focus = self.d.IDC_PASSWORD
            self.refresh()
            return
        if self.lightdm.get_is_authenticated():
            self.start_session()
            return
        # msgina: "The system could not log you on..." in a message box; the password is cleared.
        s.message = (self.screen.assets.string(self.d.IDS_LOGONTITLE),
                     self.screen.assets.string(self.d.IDS_WRONG))
        s.pressed = None          # no page button stays held under the modal box
        s.message_pressed = s.message_hover = False
        s.set_edit_value(self.d.IDC_PASSWORD, '')
        s.edit_pos[self.d.IDC_PASSWORD] = s.edit_anchor[self.d.IDC_PASSWORD] = 0
        s.focus = self.d.IDC_PASSWORD
        self.refresh()

    def start_session(self):
        self.logon_visible = False
        session = self.selected_session or self.default_session()
        try:
            from Xlib import display
            import xdraw
            d = display.Display()
            try:
                if session == 'win2k-shell':
                    # The shared X server keeps the banner visible between
                    # the greeter and the session's status window.
                    self.show_status()  # The session adds the line when it starts applying settings.
                    surface = self.status.base if self.status else self.screen.background(self.width, self.height)
                else:
                    surface = self.screen.background(self.width, self.height)
                xdraw.set_root_background(d, surface)
            finally:
                d.close()
            if session == 'win2k-shell':
                root = Gdk.get_default_root_window()
                root.set_cursor(self.window.get_window().get_cursor())
        except Exception:
            traceback.print_exc()
        self.lightdm.start_session(session, None, self.session_started, session)

    def default_session(self):
        user = LightDM.UserList.get_instance().get_user_by_name(self.screen.user)
        session = (user.get_session() if user else None) or self.lightdm.get_default_session_hint()
        return session if not self.sessions or session in self.sessions else next(iter(self.sessions))

    def update_session_choice(self):
        self.screen.session_choice = self.sessions.get(self.selected_session or self.default_session())

    def choose_session(self):
        screen = self.screen
        menu = Gtk.Menu()
        selected = self.selected_session or self.default_session()

        def choose(_, key):
            self.selected_session = key
            self.update_session_choice()
            self.refresh()

        for key, name in self.sessions.items():
            item = Gtk.CheckMenuItem.new_with_label(name)
            item.set_draw_as_radio(True)
            item.set_active(key == selected)
            item.connect('activate', choose, key)
            menu.append(item)
        menu.show_all()
        output_x, output_y, width, height = self.input_rectangle
        _, (left, top), _ = screen.geometry(width, height)
        control = next(c for c in screen.page_layout()[3] if c.ident == self.d.IDC_SESSION)
        rectangle = Gdk.Rectangle()
        x, y, rectangle.width, rectangle.height = control.rect
        rectangle.x, rectangle.y = output_x + left + x, output_y + top + y
        menu.connect('selection-done', lambda widget: widget.destroy())
        menu.popup_at_rect(self.window.get_window(), rectangle, Gdk.Gravity.SOUTH_WEST,
                           Gdk.Gravity.NORTH_WEST, Gtk.get_current_event())

    def session_started(self, greeter, result, session):
        try:
            if greeter.start_session_finish(result):
                self.window.hide()
                return
        except GLib.Error as e:
            log(f'cannot start session {session}: {e.message}')
        self.show_logon()

    # Input ----------------------------------------------------------

    def power_off(self, command):
        self.logon_visible = False
        self.show_status(1684)  # Windows is shutting down.
        window = self.area.get_window()
        window.process_updates(True)
        window.get_display().flush()
        try:
            if command():
                return
        except GLib.Error as error:
            log(f'cannot power off: {error.message}')
        self.show_logon()

    def activate(self, ident):
        s, d = self.screen, self.d
        if s.page == 'shutdown':
            s.close_combo()      # leaving or acting closes the drop-down (H55)
        if s.page == 'logon':
            if ident == 1:
                self.log_on()
            elif ident == 2:
                pass  # Cancel is disabled in msgina's logon dialog; Escape is inert too.
            elif ident == d.IDC_OPTIONS:
                s.expanded = not s.expanded
                s.focus = d.IDC_OPTIONS
                if len(self.sessions) > 1:
                    self.update_session_choice()
            elif ident == d.IDC_SESSION:
                self.choose_session()
            elif ident == d.IDC_DIALUP:
                s.dialup = not s.dialup
                s.focus = d.IDC_DIALUP
            elif ident == d.IDC_SHUTDOWN:
                s.page, s.focus, s.action = 'shutdown', d.IDC_ACTION, 0
        elif s.page == 'shutdown':
            if ident == 1:
                action = s.actions[s.action][0]
                if action == d.IDS_SHUTDOWN:
                    self.power_off(LightDM.shutdown)
                elif action == d.IDS_RESTART:
                    self.power_off(LightDM.restart)
                elif action == d.IDS_HIBERNATE:
                    LightDM.hibernate()
                else:
                    LightDM.suspend()
                    s.page, s.focus = 'logon', d.IDC_PASSWORD
            elif ident == 2:
                s.page = 'logon'
                s.focus = d.IDC_SHUTDOWN if s.expanded else (d.IDC_PASSWORD if s.user else d.IDC_USERNAME)
        self.refresh()

    def on_press(self, area, event):
        if not self.logon_visible:
            return True
        s = self.screen
        if event.button != 1:
            return True
        self.input_rectangle = self.pressed_rectangle = self.pointer_rectangle(event)
        width, height, x, y = self.pointer_geometry(event)
        if s.prompt:
            # The prompt dialog is modal (H56): its buttons arm on the
            # press and fire on the release; a click in its field
            # places the caret; anything else is consumed.
            target = s.prompt_target(width, height, x, y)
            if target in ('ok', 'cancel'):
                s.prompt_pressed = target
            elif target == 'edit':
                pos = s.prompt_caret_at(width, height, x)
                s.move_caret(self.d.IDC_PROMPT, pos,
                             extend=bool(event.state & Gdk.ModifierType.SHIFT_MASK))
                self.edit_drag = self.d.IDC_PROMPT
            self.refresh()
            return True
        if s.message:
            # The message box is modal: only its OK button answers
            # the pointer (H53).
            s.message_pressed = s.message_hover = s.message_ok_hit(
                width, height, x, y)
            self.refresh()
            return True
        if self.waiting or s.page == 'welcome':
            return True
        if s.page == 'shutdown':
            # The combo's drop-down takes the press first (H55): a
            # press on the field toggles it, a press on an item arms
            # its selection (the release commits), any other press
            # closes the list and is consumed.
            hit = s.combo_target(width, height, x, y)
            if s.combo_open:
                if hit and hit[0] == 'item':
                    s.combo_press = s.combo_highlight = hit[1]
                else:
                    s.close_combo()
                self.refresh()
                return True
            if hit and hit[0] == 'field':
                s.focus = self.d.IDC_ACTION
                s.open_combo()
                self.refresh()
                return True
        target = s.hit(width, height, x, y)
        if target is not None:
            s.focus = target
            if target in (self.d.IDC_USERNAME, self.d.IDC_PASSWORD):
                # H54: a click places the caret at the click's character
                # and starts a possible drag selection.
                extend = bool(event.state & Gdk.ModifierType.SHIFT_MASK)
                if s.place_caret(width, height, target, x, y, extend=extend):
                    self.edit_drag = None if extend else target
            elif target not in (self.d.IDC_DOMAIN, self.d.IDC_ACTION):
                s.pressed = target
        self.refresh()
        return True

    def on_motion(self, area, event):
        if not self.logon_visible:
            return True
        s = self.screen
        width, height, x, y = self.pointer_geometry(event)
        if self.edit_drag == self.d.IDC_PROMPT and event.state & Gdk.ModifierType.BUTTON1_MASK:
            pos = s.prompt_caret_at(width, height, x)
            s.move_caret(self.d.IDC_PROMPT, pos, extend=True)
            self.refresh()
            return True
        if s.page == 'shutdown' and s.combo_open:
            hit = s.combo_target(width, height, x, y)
            if hit and hit[0] == 'item' and hit[1] != s.combo_highlight:
                s.combo_highlight = hit[1]
                self.refresh()
            return True
        if s.message and s.message_pressed:
            # The OK button's sunken look follows the pointer (H53).
            s.message_hover = s.message_ok_hit(width, height, x, y)
            self.refresh()
            return True
        if self.edit_drag is not None and event.state & Gdk.ModifierType.BUTTON1_MASK:
            s.place_caret(width, height, self.edit_drag, x, y, extend=True)
            self.refresh()
        return True

    def on_release(self, area, event):
        if not self.logon_visible:
            return True
        s = self.screen
        if event.button != 1:
            return True
        self.edit_drag = None
        width, height, x, y = self.pointer_geometry(event)
        self.pressed_rectangle = None
        if s.prompt_pressed is not None:
            # The prompt is the frontmost modal: its release is
            # handled before the message box's (Astra's fourth
            # review -- drawing and input must agree on the order).
            armed, s.prompt_pressed = s.prompt_pressed, None
            if s.prompt_target(width, height, x, y) == armed:
                if armed == 'ok':
                    self.respond_prompt()
                else:
                    self.cancel_prompt()
                return True
            self.refresh()
            return True
        if s.prompt:
            # A release the prompt did not arm is still consumed by
            # it; nothing behind the modal fires.
            self.refresh()
            return True
        if s.message:
            held, s.message_pressed = s.message_pressed, False
            s.message_hover = False
            if held and s.message_ok_hit(width, height, x, y):
                s.message = None
            self.refresh()
            return True
        if s.combo_press is not None:
            # A press that began on a drop-down item commits only when
            # released on the same item (H55).
            hit = s.combo_target(width, height, x, y)
            armed, s.combo_press = s.combo_press, None
            if hit == ('item', armed):
                s.close_combo(commit=armed)
            self.refresh()
            return True
        if s.pressed is None:
            return True
        pressed, s.pressed = s.pressed, None
        if s.hit(width, height, x, y) == pressed:
            self.activate(pressed)
        self.refresh()
        return True

    def on_key(self, area, event):
        if not self.logon_visible:
            return True
        s, d = self.screen, self.d
        key = Gdk.keyval_name(event.keyval) or ''
        state = event.state
        ctrl, alt = state & Gdk.ModifierType.CONTROL_MASK, state & Gdk.ModifierType.MOD1_MASK
        if s.prompt:
            # The prompt is answered while authentication is in
            # progress, so it is handled before the waiting guard
            # below (H56). Enter answers, Escape cancels the whole
            # authentication, the rest edits the answer (H54 rules).
            if key in ('Return', 'KP_Enter'):
                self.respond_prompt()
            elif key == 'Escape':
                self.cancel_prompt()
            else:
                shift = bool(state & Gdk.ModifierType.SHIFT_MASK)
                if not s.edit_key(d.IDC_PROMPT, key, shift=shift, ctrl=bool(ctrl)):
                    code = Gdk.keyval_to_unicode(event.keyval)
                    character = chr(code) if code else ''
                    if character and character.isprintable() and not ctrl:
                        s.insert_edit(d.IDC_PROMPT, character)
                self.refresh()
            return True
        if self.waiting:
            return True
        if s.message:
            if key in ('Return', 'KP_Enter', 'space', 'Escape'):
                s.message = None
                s.message_pressed = s.message_hover = False
                self.refresh()
            return True
        if s.page == 'welcome':
            if ctrl and alt and key in ('Delete', 'KP_Delete'):
                s.page = 'logon'
                s.focus = d.IDC_PASSWORD if s.user else d.IDC_USERNAME
                self.refresh()
            return True
        if s.page == 'shutdown' and s.combo_open:
            # While the drop-down is open the keys work on the
            # highlight, not on the committed value (H55).
            if key in ('Up', 'Down'):
                s.combo_highlight = max(0, min(len(s.actions) - 1,
                                               s.combo_highlight + (1 if key == 'Down' else -1)))
            elif key in ('Return', 'KP_Enter'):
                s.close_combo(commit=s.combo_highlight)
            elif key in ('Escape', 'Tab', 'ISO_Left_Tab'):
                s.close_combo()
            self.refresh()
            return True
        order = s.tab_order()
        if key in ('Tab', 'ISO_Left_Tab'):
            step = -1 if key == 'ISO_Left_Tab' or state & Gdk.ModifierType.SHIFT_MASK else 1
            current = order.index(s.focus) if s.focus in order else 0
            s.focus = order[(current + step) % len(order)]
        elif key in ('Return', 'KP_Enter'):
            # The focused button, or the default button (OK) when the focus
            # is on a field or the check box.
            buttons = (1, 2, d.IDC_SHUTDOWN, d.IDC_OPTIONS) if s.page == 'logon' else (1, 2)
            self.activate(s.focus if s.focus in buttons else 1)
            return True
        elif key == 'Escape':
            self.activate(2)
            return True
        elif key == 'space' and s.focus in (1, 2, d.IDC_SHUTDOWN, d.IDC_OPTIONS, d.IDC_DIALUP):
            self.activate(s.focus)
            return True
        elif s.page == 'shutdown' and s.focus == d.IDC_ACTION and (key == 'F4' or (alt and key == 'Down')):
            s.open_combo()
        elif s.page == 'shutdown' and key in ('Up', 'Down') and s.focus == d.IDC_ACTION:
            s.action = max(0, min(len(s.actions) - 1, s.action + (1 if key == 'Down' else -1)))
        elif s.page == 'logon' and alt and key.lower() == 'o':
            self.activate(d.IDC_OPTIONS)
            return True
        elif s.page == 'logon' and s.expanded and alt and key.lower() == 's':
            self.activate(d.IDC_SHUTDOWN)
            return True
        elif s.page == 'logon' and s.focus in (d.IDC_USERNAME, d.IDC_PASSWORD):
            # H54: caret movement, selection and Delete live in
            # Screen.edit_key; printable input inserts at the caret
            # (replacing any selection), capped at 127 characters.
            shift = bool(state & Gdk.ModifierType.SHIFT_MASK)
            if not s.edit_key(s.focus, key, shift=shift, ctrl=bool(ctrl)):
                code = Gdk.keyval_to_unicode(event.keyval)
                character = chr(code) if code else ''
                if character and character.isprintable() and not ctrl:
                    s.insert_edit(s.focus, character)
        self.refresh()
        return True


def main():
    try:
        import w2kdialog
        cache = Path(os.environ.get('HOME') or '/var/lib/lightdm') / '.local/win4wine/win2k-greeter'
        config, assets = w2kdialog.setup(cache)
        theme = config.get('cursor_theme', 'win4wine-win2k')
        if theme and (Path('/usr/share/icons') / theme / 'cursors/left_ptr').is_file():
            os.environ.update(XCURSOR_THEME=theme, XCURSOR_SIZE='32')
        import gi
        gi.require_version('Gtk', '3.0')
        gi.require_version('Gdk', '3.0')
        gi.require_version('LightDM', '1')
        from gi.repository import Gdk as gdk, GLib as glib, Gtk as gtk, LightDM as lightdm
        globals().update(Gdk=gdk, GLib=glib, Gtk=gtk, LightDM=lightdm)
    except Exception as e:
        traceback.print_exc()
        fallback(f'the logon screen is not available ({e})')
    try:
        Greeter(config, assets)
    except Exception as e:
        traceback.print_exc()
        fallback(f'cannot start ({e})')
    Gtk.main()


if __name__ == '__main__':
    main()
