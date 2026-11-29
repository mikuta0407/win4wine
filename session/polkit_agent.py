"""The dialog half of the win4wine polkit agent (H68).

The supervisor or the settings applet starts pkttyagent for its
own pkexec calls and hands this process the master side of
the pty. This process watches the pty for the password
prompt, shows a GTK password dialog, and feeds the answer back.
The password is never logged and never leaves the pty.

Usage: polkit_agent.py <master-fd>
"""

import os
import re
import sys

import gi

gi.require_version('Gtk', '3.0')
from gi.repository import GLib, Gtk  # noqa: E402

PROMPT = re.compile(r'Password: ?$')
BANNER = re.compile(
    r'==== AUTHENTICATING FOR (\S+) ====\s*\n(.*?)\n?Password: ?$',
    re.S)
ANSI = re.compile(r'\x1b\[[0-9;]*[A-Za-z]')


def log(*args):
    print('polkit-bridge:', *args, file=sys.stderr, flush=True)


class Bridge:
    def __init__(self, master):
        self.master = master
        self.buffer = ''
        self.dialog = None
        os.set_blocking(master, False)
        GLib.io_add_watch(master, GLib.IO_IN | GLib.IO_HUP,
                          self.on_tty)

    def on_tty(self, fd, cond):
        try:
            data = os.read(fd, 4096)
        except OSError:
            data = b''
        if not data:
            if cond & GLib.IO_HUP:
                log('pty closed; pkttyagent is gone')
                Gtk.main_quit()
                return False
            return True
        self.buffer += ANSI.sub(
            '', data.decode('utf-8', 'replace'))
        log('tty chunk', len(data), 'bytes')
        if self.dialog is None:
            match = BANNER.search(self.buffer) or \
                PROMPT.search(self.buffer)
            if match:
                message = match.group(2).strip() \
                    if match.re is BANNER else ''
                self.buffer = ''
                self.ask(message)
        else:
            # While a dialog is open the only expected output is
            # an error line for a failed attempt; the re-prompt
            # after it is handled once the dialog closes.
            self.buffer = self.buffer[-4096:]
        return True

    def ask(self, message):
        dialog = Gtk.Dialog(title='認証が必要です')
        dialog.set_default_size(420, -1)
        dialog.set_position(Gtk.WindowPosition.CENTER)
        dialog.add_button('キャンセル', Gtk.ResponseType.CANCEL)
        dialog.add_button('OK', Gtk.ResponseType.OK)
        dialog.set_default_response(Gtk.ResponseType.OK)
        box = dialog.get_content_area()
        box.set_spacing(12)
        box.set_margin_top(12)
        box.set_margin_bottom(12)
        box.set_margin_start(12)
        box.set_margin_end(12)
        if message:
            label = Gtk.Label(label=message)
            label.set_line_wrap(True)
            label.set_xalign(0)
            box.add(label)
        entry = Gtk.Entry()
        entry.set_visibility(False)
        entry.set_activates_default(True)
        box.add(entry)
        dialog.set_keep_above(True)
        dialog.show_all()
        dialog.present()
        entry.grab_focus()
        self.dialog = dialog
        response = dialog.run()
        text = entry.get_text() if response == Gtk.ResponseType.OK \
            else None
        dialog.destroy()
        self.dialog = None
        if text is None:
            os.write(self.master, b'\x03')
            log('prompt cancelled')
        else:
            os.write(self.master, text.encode() + b'\n')
            log('prompt answered')
        # A failed attempt re-prompts; the tail may already hold it.
        GLib.idle_add(self.recheck)

    def recheck(self):
        if self.dialog is None and PROMPT.search(self.buffer):
            self.buffer = ''
            self.ask('')
        return False


def main():
    log('bridge up, watching fd', sys.argv[1])
    Bridge(int(sys.argv[1]))
    Gtk.main()


if __name__ == '__main__':
    main()
