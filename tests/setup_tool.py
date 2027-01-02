#!/usr/bin/env python3
"""The settings tool's Linux side: w4w setup-tool (w4w/internal/setuptool) with
win4wine-setup-root (session/setup-root.c), on a made-up checkout with its own
remote and a made-up system ($WIN4WINE_TEST_ROOT): nothing runs as root.

    tests/setup_tool.py

$WIN4WINE_W4W and $WIN4WINE_SETUP_ROOT are the programs, .local/bin/w4w and
.local/bridge/win4wine-setup-root by default."""
import fcntl
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
W4W = os.environ.get('WIN4WINE_W4W', str(ROOT / '.local/bin/w4w'))
HELPER = os.environ.get('WIN4WINE_SETUP_ROOT', str(ROOT / '.local/bridge/win4wine-setup-root'))
# Stands for scripts/setup.sh: its headings, sudo with its status, output and folder, a download,
# and the sessions of a shell that it adds (.local/sessions: one that has no Wayland session).
SETUP = r'''#!/bin/bash
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
echo "$*" >> "$root/.local/runs"
env >> "$root/.local/environment"
echo; echo '=== Packages'
sudo env A=b sh -c 'echo "as root $A $(pwd) $0"; id -u; echo problem >&2; cat' "x y" < "$root/input" > "$root/.local/said" 2>&1
if sudo false; then echo wrong; exit 1; fi
status=0; sudo sh -c 'exit 7' || status=$?
[ "$status" = 7 ]
echo; echo '=== Wine'
printf '\r##   10.0%%\r#####   62.4%%\r' >&2
[ ! -f "$root/.local/slow" ] || sleep 2
[ ! -f "$root/.local/fail" ] || { echo 'It is broken' >&2; exit 3; }
echo; echo '=== XP prefix'
echo '=== Login screen and cursors'
if [ -f "$root/.local/sessions" ]; then
    mkdir -p "$WIN4WINE_TEST_ROOT/usr/share/xsessions" "$WIN4WINE_TEST_ROOT/usr/share/wayland-sessions"
    touch "$WIN4WINE_TEST_ROOT/usr/share/xsessions/$2-shell.desktop"
    case "$(cat "$root/.local/sessions") $*" in
    'wayland '*' --wayland') touch "$WIN4WINE_TEST_ROOT/usr/share/wayland-sessions/$2-shell-wayland.desktop" ;;
    esac
fi
sleep 100 & # what stays behind does not hold the job up
git -C "$root" rev-parse HEAD > "$root/.local/setup-tool/installed"
'''


class SetupTool(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.top = Path(temporary.name)
        self.addCleanup(lambda: subprocess.run(['pkill', '-f', '^sleep 100$'], check=False))
        self.home, self.system, self.origin = self.top / 'home', self.top / 'system', self.top / 'origin'
        self.home.mkdir()
        self.env = {'HOME': str(self.home), 'PATH': os.environ['PATH'], 'WIN4WINE_TEST_ROOT': str(self.system),
                    'GIT_CONFIG_GLOBAL': '/dev/null', 'GIT_AUTHOR_NAME': 'a', 'GIT_AUTHOR_EMAIL': 'a@b',
                    'GIT_COMMITTER_NAME': 'a', 'GIT_COMMITTER_EMAIL': 'a@b', 'WINEPREFIX': '/wrong',
                    'WIN4WINE_SHELL': 'xp', 'WIN4WINE_SETUP_WINDOW': str(self.top / 'window'),
                    'WIN4WINE_RELEASES': f'file://{self.top}/latest.json'}
        (self.top / 'window').write_text(f'#!/bin/sh\necho "$@" >> {self.top}/windows\n')
        (self.top / 'window').chmod(0o755)
        (self.origin / 'scripts').mkdir(parents=True)
        (self.origin / 'scripts/setup.sh').write_text(SETUP)
        (self.origin / 'scripts/setup.sh').chmod(0o755)
        (self.origin / 'input').write_text('the input\n')
        (self.origin / '.gitignore').write_text('.local/\n')
        self.git(self.origin, 'init', '-q', '-b', 'master')
        self.release('v1.0.0')
        self.checkout = self.top / 'checkout'
        self.git(self.top, 'clone', '-q', str(self.origin), str(self.checkout))
        (self.checkout / '.local/bin').mkdir(parents=True)
        shutil.copy2(W4W, self.checkout / '.local/bin/w4w')
        self.put(self.system / 'usr/local/libexec/win4wine-setup-root', Path(HELPER).read_bytes()).chmod(0o755)
        for shell in ('xp', 'win2k'):
            self.install(shell)

    def put(self, path, data):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data if isinstance(data, bytes) else data.encode())
        return path

    def git(self, where, *args):
        return subprocess.run(['git', *args], cwd=where, env=self.env, check=True, capture_output=True,
                              text=True).stdout.strip()

    def release(self, tag):
        (self.origin / 'version').write_text(tag)
        self.git(self.origin, 'add', '-A')
        self.git(self.origin, 'commit', '-q', '-m', tag)
        self.git(self.origin, 'tag', tag)
        (self.top / 'latest.json').write_text(json.dumps({'tag_name': tag}))

    def install(self, shell, locale='ja_JP.UTF-8', greeter=False):
        config = {'xp': 'session.json', 'win2k': 'win2k-session.json'}[shell]
        self.put(self.home / '.config/win4wine' / config, json.dumps({'locale': locale}))
        self.put(self.system / f'usr/share/xsessions/{shell}-shell.desktop', '')
        if greeter:
            self.put(self.system / f'usr/share/xgreeters/{shell}-greeter.desktop', f'Exec={shell}\n')

    def tool(self, *args, program=None, **env):
        done = subprocess.run([program or self.checkout / '.local/bin/w4w', 'setup-tool', *args], env={**self.env, **env},
                              capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, 0, done.stderr)
        answer = {}
        for line in done.stdout.splitlines():
            key, _, value = line.partition('=')
            answer.setdefault(key, []).append(value)
        return {key: value[0] if key not in ('shell', 'step') else value for key, value in answer.items()}

    def finish(self):
        for _ in range(200):
            now = self.tool('progress')
            if now['jobstatus'] != 'running':
                return now
            time.sleep(0.1)
        self.fail((self.checkout / '.local/setup-tool/job.log').read_text())

    def runs(self):
        path = self.checkout / '.local/runs'
        return path.read_text().splitlines() if path.exists() else []

    def test_status(self):
        answer = self.tool('status', 'lang=ja')
        self.assertEqual(answer['version'], 'v1.0.0')
        self.assertEqual((answer['daily'], answer['master'], answer['job']), ('1', '0', ''))
        self.assertEqual(answer['shell'], ['xp|Windows XP|日本語|使用中|', 'win7|Windows 7|||',
                                           'win2k|Windows 2000|日本語|導入済み|', 'reactos|ReactOS|||'])
        self.tool('settings', 'daily=0', 'master=1')
        answer = self.tool('status')
        self.assertEqual((answer['daily'], answer['master']), ('0', '1'))

    def test_request_file(self):
        self.put(self.top / 'request', f'op=status\nlang=en\nresult={self.top}/answer\n')
        self.tool(str(self.top / 'request'))
        self.assertFalse((self.top / 'request').exists())
        text = (self.top / 'answer').read_text()
        self.assertTrue(text.startswith('ok\nversion=v1.0.0\n'), text)
        self.assertIn('shell=xp|Windows XP|Japanese|In use|\n', text)

    def test_update(self):
        self.assertEqual(self.tool('check')['available'], '0')
        self.release('v1.1.0')
        answer = self.tool('check')
        self.assertEqual((answer['available'], answer['latest']), ('1', 'v1.1.0'))
        self.assertTrue(answer['url'].endswith('/releases/tag/v1.1.0'))
        self.assertNotIn('error', self.tool('update', 'lang=ja'))
        answer = self.finish()
        self.assertEqual((answer['jobstatus'], answer['percent'], answer['target']), ('done', '100', 'v1.1.0'),
                         (self.checkout / '.local/setup-tool/job.log').read_text())
        self.assertEqual([s.split('|')[0] for s in answer['step']], ['done'] * 5)
        self.assertEqual(self.runs(), ['--shell xp', '--shell win2k'])
        self.assertEqual((self.checkout / 'version').read_text(), 'v1.1.0')
        self.assertEqual(self.git(self.checkout, 'symbolic-ref', '--short', 'HEAD'), 'master')
        said = (self.checkout / '.local/said').read_text().splitlines()
        self.assertEqual(said, [f'as root b {self.checkout} x y', str(os.getuid()), 'problem', 'the input'])
        environment = (self.checkout / '.local/environment').read_text()
        self.assertNotIn('WINEPREFIX', environment)
        self.assertNotIn('WIN4WINE_SHELL', environment)
        self.assertEqual(self.tool('check')['available'], '0')
        self.assertEqual((self.top / 'windows').read_text(), 'C:\\xp\\linux-apps\\win4wine-settings.exe /finished\n')
        self.tool('seen')
        self.assertEqual(self.tool('progress')['job'], '')

    def test_progress_and_lock(self):
        (self.checkout / '.local/slow').touch()
        self.release('v1.1.0')
        self.tool('update')
        for _ in range(100):
            answer = self.tool('progress', 'lang=ja')
            if '62' in answer['step'][2]:
                break
            time.sleep(0.02)
        self.assertEqual(answer['step'], ['done|新しいバージョンを取得', 'done|必要なパッケージを確認',
                                          'running|Wine を取得（62%）', 'waiting|シェルのファイルを準備',
                                          'waiting|ログイン画面を更新'])
        self.assertEqual(answer['percent'], '42')
        self.assertIn('error', self.tool('update'))
        with open(self.checkout / '.local/setup-tool/job.lock') as lock:
            with self.assertRaises(BlockingIOError):
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            self.assertEqual(self.finish()['jobstatus'], 'done')

    def test_failure_and_again(self):
        self.release('v1.1.0')
        (self.checkout / '.local/fail').touch()
        self.put(self.checkout / '.local/setup-tool/installed', self.git(self.checkout, 'rev-parse', 'HEAD'))
        self.tool('update')
        answer = self.finish()
        self.assertEqual((answer['jobstatus'], answer['joberror']), ('failed', 'It is broken'))
        self.assertTrue(answer['step'][2].startswith('failed|'))
        # The checkout is new and its setup is not done: still something to update.
        answer = self.tool('check')
        self.assertEqual((answer['available'], answer['latest']), ('1', 'v1.1.0'))
        self.assertEqual(self.tool('status')['version'], 'v1.0.0')  # what is in use
        (self.checkout / '.local/fail').unlink()
        self.tool('update')
        self.assertEqual(self.finish()['jobstatus'], 'done')
        self.assertEqual(self.tool('check')['available'], '0')
        self.assertEqual(self.tool('status')['version'], 'v1.1.0')

    def test_broken_off(self):
        self.put(self.checkout / '.local/setup-tool/job.json', json.dumps({'kind': 'update', 'status': 'running'}))
        answer = self.tool('progress', 'lang=ja')
        self.assertEqual((answer['jobstatus'], answer['joberror']),
                         ('failed', '処理が途中で止まりました。もう一度実行してください。'))

    def test_refused(self):
        helper = self.system / 'usr/local/libexec/win4wine-setup-root'
        helper.write_text('#!/bin/sh\nexit 126\n')
        self.release('v1.1.0')
        self.tool('update')
        self.assertEqual(self.finish()['jobstatus'], 'cancelled')
        self.assertEqual((self.checkout / 'version').read_text(), 'v1.0.0')
        self.assertEqual(self.runs(), [])
        helper.unlink()
        self.assertIn('scripts/setup.sh', self.tool('update')['error'])

    def test_own_changes(self):
        self.release('v1.1.0')
        (self.checkout / 'version').write_text('mine')
        self.assertIn('error', self.tool('update'))
        self.git(self.checkout, 'commit', '-qam', 'mine')
        self.tool('update')
        answer = self.finish()
        self.assertEqual(answer['jobstatus'], 'failed')
        self.assertIn('master', answer['joberror'])
        self.assertEqual((self.checkout / 'version').read_text(), 'mine')
        self.assertEqual(self.runs(), [])

    def test_detached_and_master(self):
        self.git(self.checkout, 'checkout', '-q', '--detach', 'v1.0.0')
        self.release('v1.1.0')
        (self.origin / 'version').write_text('later')
        self.git(self.origin, 'commit', '-qam', 'later')
        self.tool('update')
        self.assertEqual(self.finish()['jobstatus'], 'done')
        self.assertEqual((self.checkout / 'version').read_text(), 'v1.1.0')
        self.assertEqual(self.tool('check')['available'], '0')
        self.tool('settings', 'daily=1', 'master=1')
        answer = self.tool('check')
        self.assertEqual(answer['available'], '1')
        self.assertTrue(answer['latest'].startswith('v1.1.0-1-g'))
        self.tool('update')
        self.assertEqual(self.finish()['jobstatus'], 'done')
        self.assertEqual((self.checkout / 'version').read_text(), 'later')

    def test_no_network(self):
        (self.top / 'latest.json').unlink()
        self.assertIn('error', self.tool('check'))

    def test_daily(self):
        self.tool('daily')
        self.assertFalse((self.top / 'windows').exists())
        self.release('v1.1.0')
        self.tool('daily')  # looked just now
        self.assertFalse((self.top / 'windows').exists())
        (self.checkout / '.local/setup-tool/daily.json').write_text('{"time": 1000}')
        self.tool('daily')
        time.sleep(0.3)
        self.assertEqual((self.top / 'windows').read_text(), 'C:\\xp\\linux-apps\\win4wine-settings.exe /new v1.1.0\n')
        (self.checkout / '.local/setup-tool/daily.json').write_text('{"time": 1000}')
        self.tool('settings', 'daily=0')
        self.tool('daily')
        time.sleep(0.3)
        self.assertEqual(len((self.top / 'windows').read_text().splitlines()), 1)

    def greeters(self):
        for shell in ('xp', 'win2k'):
            self.install(shell, greeter=True)
        self.put(self.system / 'etc/lightdm/lightdm.conf.d/95-xp-greeter.conf',
                 '[Seat:*]\ngreeter-session=xp-greeter\nuser-session=xp-shell\n')

    def test_switch(self):
        # Another login screen: only the user's last session.
        self.assertNotIn('error', self.tool('switch', 'shell=win2k'))
        self.assertIn('Session=win2k-shell', (self.home / '.dmrc').read_text().splitlines())
        self.assertFalse((self.system / 'etc').exists())
        self.assertIn('win2k|Windows 2000|Japanese|From the next login|', self.tool('status')['shell'])
        self.assertIn('error', self.tool('switch', 'shell=win7'))
        self.greeters()
        self.assertNotIn('error', self.tool('switch', 'shell=win2k'))
        self.assertEqual((self.system / 'etc/win4wine/login-session').read_text(), 'win2k-shell\n')
        # The fixed name, and the shells' own names for a LightDM started before the fixed name came.
        for name in ('win4wine', 'xp', 'win2k'):
            self.assertIn('\nExec=/usr/local/libexec/win4wine-win2k-greeter\n',
                          (self.system / f'usr/share/xgreeters/{name}-greeter.desktop').read_text(), name)
        self.assertFalse((self.system / 'usr/share/xgreeters/win7-greeter.desktop').exists())
        self.assertIn('user-session=win2k-shell',
                      (self.system / 'etc/lightdm/lightdm.conf.d/95-xp-greeter.conf').read_text())
        # A Wayland session goes to one, where there is one.
        self.put(self.system / 'usr/share/wayland-sessions/xp-shell-wayland.desktop', '')
        self.tool('switch', 'shell=xp', XDG_SESSION_TYPE='wayland')
        self.assertEqual((self.system / 'etc/win4wine/login-session').read_text(), 'xp-shell-wayland\n')
        self.tool('switch', 'shell=win2k', XDG_SESSION_TYPE='wayland')
        self.assertEqual((self.system / 'etc/win4wine/login-session').read_text(), 'win2k-shell\n')

    def test_switch_keeps_lightdm_settings(self):
        """What greeter/install.sh and the user have in LightDM's file beside the screen and the session stays."""
        self.greeters()
        rest = ('xserver-command=/usr/local/libexec/win4wine-last-picture --x-server -background none\n'
                'display-setup-script=/usr/local/libexec/win4wine-last-picture --display\n'
                'session-cleanup-script=/usr/local/libexec/win4wine-last-picture\n')
        other = '[LightDM]\nlog-directory=/var/log/lightdm\n'
        new = '[Seat:*]\ngreeter-session=win4wine-greeter\nuser-session=%s\n'
        seat = self.system / 'etc/lightdm/lightdm.conf.d/95-xp-greeter.conf'
        for before, after in (
                (new % 'xp-shell' + rest, new + rest),
                (new % 'xp-shell' + rest.rstrip('\n'), new + rest),
                (other + '[Seat:*]\n' + rest + 'greeter-session=xp-greeter\n', other + new + rest),
                (other, other + new),
                ('', new)):
            seat.write_text(before)
            for shell in ('win2k', 'xp', 'xp'):
                self.assertNotIn('error', self.tool('switch', f'shell={shell}'))
                self.assertEqual(seat.read_text(), after % f'{shell}-shell', before)
        # One that it cannot read whole stays as it is.
        seat.write_text(new % 'xp-shell' + '#' * 20000)
        self.assertIn('error', self.tool('switch', 'shell=win2k'))
        self.assertEqual(seat.read_text(), new % 'xp-shell' + '#' * 20000)

    def test_switch_display(self):
        """The same shell on X11 or Wayland, asked for by name."""
        self.greeters()
        session = self.system / 'etc/win4wine/login-session'
        # Without a Wayland session: the answer says how to get one, and nothing changes.
        self.assertIn('--shell xp --wayland', self.tool('switch', 'shell=xp', 'display=wayland')['error'])
        self.assertFalse(session.exists())
        self.assertIn('error', self.tool('switch', 'shell=xp', 'display=../x'))
        self.assertNotIn('wayland', self.tool('status'))
        self.put(self.system / 'usr/share/wayland-sessions/xp-shell-wayland.desktop', '')
        answer = self.tool('status', 'lang=ja')
        self.assertEqual((answer['current'], answer['display'], answer['wayland']), ('xp', 'x11', 'xp'))
        self.assertIn('xp|Windows XP|日本語|使用中（X11）|', answer['shell'])
        self.assertNotIn('error', self.tool('switch', 'shell=xp', 'display=wayland'))
        self.assertEqual(session.read_text(), 'xp-shell-wayland\n')
        self.assertIn('xp|Windows XP|日本語|使用中（次回は Wayland）|', self.tool('status', 'lang=ja')['shell'])
        # And back, from the Wayland session.
        answer = self.tool('status', 'lang=en', XDG_SESSION_TYPE='wayland')
        self.assertEqual(answer['display'], 'wayland')
        self.assertIn('xp|Windows XP|Japanese|In use (Wayland)|', answer['shell'])
        self.assertNotIn('error', self.tool('switch', 'shell=xp', 'display=x11', XDG_SESSION_TYPE='wayland'))
        self.assertEqual(session.read_text(), 'xp-shell\n')

    def test_switch_without_its_login_screen(self):
        """A shell set up without --greeter: the session changes, the screen stays, and the user is told."""
        self.install('xp', greeter=True)
        seat = self.put(self.system / 'etc/lightdm/lightdm.conf.d/95-xp-greeter.conf',
                        '[Seat:*]\ngreeter-session=win4wine-greeter\nuser-session=xp-shell\n')
        shown = self.put(self.system / 'usr/share/xgreeters/win4wine-greeter.desktop', 'Exec=xp\n')
        done = subprocess.run([HELPER, 'login-screen', 'win2k-shell'], env=self.env, capture_output=True, text=True)
        self.assertEqual(done.returncode, 3, done.stderr)
        for language, words in (('ja', 'Windows 2000 のログイン画面が入っていない'),
                                ('en', 'The login screen of Windows 2000 is not installed')):
            answer = self.tool('switch', 'shell=win2k', f'lang={language}')
            self.assertNotIn('error', answer)
            self.assertIn(words, answer['notice'])
            self.assertIn('scripts/setup.sh --shell win2k --greeter', answer['notice'])
        self.assertEqual((self.system / 'etc/win4wine/login-session').read_text(), 'win2k-shell\n')
        self.assertIn('win2k|Windows 2000|Japanese|From the next login|', self.tool('status')['shell'])
        self.assertEqual(shown.read_text(), 'Exec=xp\n')
        self.assertEqual((self.system / 'usr/share/xgreeters/xp-greeter.desktop').read_text(), 'Exec=xp\n')
        self.assertFalse((self.system / 'usr/share/xgreeters/win2k-greeter.desktop').exists())
        self.assertIn('user-session=xp-shell', seat.read_text())
        # With its screen there is nothing to tell.
        self.assertNotIn('notice', self.tool('switch', 'shell=xp'))

    def test_update_adds_login_screens(self):
        """Where win4wine's login screens are used, every shell's setup is asked for
        its files, the screen shown staying; a shell still without one ends the job well."""
        self.install('xp', greeter=True)
        self.put(self.system / 'etc/lightdm/lightdm.conf.d/95-xp-greeter.conf',
                 '[Seat:*]\ngreeter-session=win4wine-greeter\nuser-session=xp-shell\n')
        self.put(self.system / 'etc/win4wine/login-session', 'win2k-shell\n')
        self.release('v1.1.0')
        self.tool('update')
        self.assertEqual(self.finish()['jobstatus'], 'done', (self.checkout / '.local/setup-tool/job.log').read_text())
        self.assertEqual(self.runs(), ['--shell xp --greeter-keep', '--shell win2k --greeter-keep'])

    def test_login_screen_names(self):
        self.greeters()
        for name in ('win7-shell', '../../xp-shell', 'windows7-shell', '', 'xp-shell-wayland'):
            done = subprocess.run([HELPER, 'login-screen', name], env=self.env, capture_output=True, text=True)
            self.assertEqual(done.returncode, 2, name)
        self.assertFalse((self.system / 'etc/win4wine/login-session').exists())

    def helper(self, *args):
        done = subprocess.run([HELPER, *args], env=self.env, capture_output=True, text=True)
        return done.returncode, done.stdout

    def marks(self):
        return sorted(p.name for p in (self.system / 'etc/win4wine/boot-screen').iterdir())

    def test_boot_screen_not_installed(self):
        self.greeters()
        self.put(self.system / 'boot/win4wine-shell', 'xp\n')
        self.assertEqual(self.helper('login-screen', 'win2k-shell'), (0, ''))
        self.assertEqual(self.helper('boot-screen'), (0, 'win2k\n'))
        self.assertFalse((self.system / 'etc/win4wine/boot-screen').exists())
        self.assertEqual((self.system / 'boot/win4wine-shell').read_text(), 'xp\n')

    def test_boot_screen_follows_the_login_screen(self):
        self.greeters()
        self.put(self.system / 'usr/share/wayland-sessions/xp-shell-wayland.desktop', '')
        self.put(self.system / 'usr/share/xsessions/reactos-shell.desktop', '')
        (self.system / 'etc/win4wine/boot-screen').mkdir(parents=True)
        # Without /boot's file none is made.
        self.assertEqual(self.helper('login-screen', 'win2k-shell')[0], 0)
        self.assertEqual(self.marks(), ['win2k.png'])
        self.assertTrue((self.system / 'etc/win4wine/boot-screen/win2k.png').read_bytes().startswith(b'\x89PNG'))
        self.assertFalse((self.system / 'boot/win4wine-shell').exists())
        shell = self.put(self.system / 'boot/win4wine-shell', '')
        self.assertEqual(self.helper('login-screen', 'xp-shell-wayland')[0], 0)
        self.assertEqual((self.marks(), shell.read_text()), (['xp.png'], 'xp\n'))
        # Also for a shell without a login screen.
        self.assertEqual(self.helper('login-screen', 'reactos-shell')[0], 3)
        self.assertEqual((self.marks(), shell.read_text()), (['reactos.png'], 'reactos\n'))
        # A session that is not there changes nothing.
        self.assertEqual(self.helper('login-screen', 'windows7-shell')[0], 2)
        self.assertEqual((self.marks(), shell.read_text()), (['reactos.png'], 'reactos\n'))

    def test_shutdown_screen_of_the_running_session(self):
        def running():
            return sorted(p.name for p in self.system.glob('run/win4wine-shutdown-*'))

        # No boot screens of win4wine: nothing of them in /run either.
        self.assertEqual(self.helper('boot-screen', 'xp')[0], 0)
        self.assertEqual(self.helper('boot-screen', 'win2k')[0], 0)
        self.assertEqual(running(), [])
        (self.system / 'etc/win4wine/boot-screen').mkdir(parents=True)
        # The first mark, and the same shell again.
        for _ in range(2):
            self.assertEqual(self.helper('boot-screen', 'xp')[0], 0)
            self.assertEqual(running(), [])
        # At a switch the old shell's is left, and stays that at the next one.
        for shell in ('win2k', 'reactos'):
            self.assertEqual(self.helper('boot-screen', shell)[0], 0)
            self.assertEqual((self.marks(), running()), ([shell + '.png'], ['win4wine-shutdown-xp.png']))
        self.assertTrue((self.system / 'run/win4wine-shutdown-xp.png').read_bytes().startswith(b'\x89PNG'))

    def test_boot_screen_command(self):
        (self.system / 'etc/win4wine/boot-screen').mkdir(parents=True)
        shell = self.put(self.system / 'boot/win4wine-shell', '')
        # Without login-session: SHELL.
        for arguments in ((), ('nonsense',), ('win2k-shell',)):
            self.assertEqual(self.helper('boot-screen', *arguments), (2, ''), arguments)
        self.assertEqual((self.marks(), shell.read_text()), ([], ''))
        self.assertEqual(self.helper('boot-screen', 'win2k'), (0, 'win2k\n'))
        self.assertEqual((self.marks(), shell.read_text()), (['win2k.png'], 'win2k\n'))
        # With it: its shell, whatever SHELL says.
        session = self.system / 'etc/win4wine/login-session'
        for name, expected in (('xp-shell', 'xp'), ('xp-shell-wayland', 'xp'), ('windows7-shell-wayland', 'win7'),
                               ('win2k-shell', 'win2k'), ('reactos-shell-wayland', 'reactos')):
            session.write_text(name + '\n')
            for arguments in ((), ('win2k',)):
                self.assertEqual(self.helper('boot-screen', *arguments), (0, expected + '\n'), name)
            self.assertEqual((self.marks(), shell.read_text()), ([expected + '.png'], expected + '\n'), name)
        session.write_text('gnome\n')
        self.assertEqual(self.helper('boot-screen', 'xp'), (0, 'xp\n'))

    def test_add(self):
        self.greeters()
        self.put(self.checkout / '.local/shared/user.reg',
                 '[Other]\n"LogPixels"=dword:00000060\n\n[Control Panel\\\\Desktop] 1\n"LogPixels"=dword:00000078\n')
        self.assertIn('error', self.tool('add', 'shell=win7', f'media={self.top}/latest.json'))
        self.assertNotIn('error', self.tool('add', 'shell=reactos', 'lang=ja'))
        answer = self.finish()
        self.assertEqual((answer['job'], answer['jobstatus'], answer['target'], len(answer['step'])),
                         ('add', 'done', 'ReactOS', 4))
        self.assertEqual(self.runs(), ['--shell reactos --lang ja --dpi 120 --greeter-keep'])
        # The login screen stays the present shell's.
        self.assertEqual((self.system / 'etc/win4wine/login-session').read_text(), 'xp-shell\n')

    def test_add_and_switch(self):
        """The new shell starts like the running session, whose file comes with the shell."""
        self.greeters()
        self.put(self.system / 'usr/share/wayland-sessions/xp-shell-wayland.desktop', '')
        for sessions, expected in (('wayland', 'reactos-shell-wayland'), ('x11', 'reactos-shell')):
            self.put(self.checkout / '.local/sessions', sessions)
            self.assertNotIn('error', self.tool('add', 'shell=reactos', 'switch=1', XDG_SESSION_TYPE='wayland'))
            self.assertEqual(self.finish()['jobstatus'], 'done',
                             (self.checkout / '.local/setup-tool/job.log').read_text())
            self.assertEqual(self.runs()[-1], '--shell reactos --lang en --greeter-keep --wayland')
            self.assertEqual((self.system / 'etc/win4wine/login-session').read_text(), expected + '\n', sessions)
            self.assertEqual((self.checkout / '.local/setup-tool/next').read_text(), expected + '\n', sessions)
            self.tool('seen')
            (self.system / 'usr/share/wayland-sessions/reactos-shell-wayland.desktop').unlink(missing_ok=True)

    def for_all(self, checkout):
        """XP for all users, made from CHECKOUT: the tool of that installation."""
        base = self.system / 'opt/win4wine'
        self.put(base / '.local/session.json', json.dumps({
            'locale': 'en_US.UTF-8', 'checkout': str(checkout), 'user': 'maker', 'version': 'v0.9.0'}))
        (base / '.local/bin').mkdir()
        shutil.copy2(W4W, base / '.local/bin/w4w')
        return base / '.local/bin/w4w'

    def test_all_users_owner(self):
        program = self.for_all(self.checkout)
        (self.home / '.config/win4wine/session.json').unlink()  # never logged on to it
        self.release('v1.1.0')
        status = self.tool('status', program=program)
        self.assertEqual(status['version'], 'v1.0.0')
        self.assertNotIn('managed', status)
        self.assertIn('xp|Windows XP|English|In use|', status['shell'])
        self.assertEqual(self.tool('check', program=program)['latest'], 'v1.1.0')
        waits = self.put(self.checkout / '.local/setup-tool/all-users-waits', '')
        self.assertEqual(self.tool('update', program=program), {})
        done = self.finish()
        self.assertEqual(done['jobstatus'], 'done')
        self.assertIn('XP for all users is still the version from before', done['notice'])
        self.assertEqual([run.split()[1] for run in self.runs()], ['xp', 'win2k'])
        self.assertEqual(self.tool('check')['available'], '1')
        waits.unlink()
        self.assertEqual(self.tool('check')['available'], '0')
        self.assertNotIn('notice', self.tool('progress'))

    def test_all_users_others(self):
        program = self.for_all(self.top / 'closed')
        text = 'maker, who installed win4wine, updates it'
        self.put(self.system / 'usr/share/wayland-sessions/xp-shell-wayland.desktop', '')
        status = self.tool('status', program=program, WIN4WINE_SHELL='')
        self.assertEqual((status['managed'], status['version'], status['current']), (text, 'v0.9.0', 'xp'))
        self.assertNotIn('wayland', status)
        self.assertEqual(self.tool('check', program=program), {'managed': text})
        self.assertEqual(self.tool('update', program=program), {'error': text})
        self.assertEqual(self.tool('add', 'shell=reactos', program=program), {'error': text})
        self.tool('daily', program=program)
        self.assertEqual(self.tool('switch', 'shell=xp', program=program), {})
        self.assertFalse((self.top / 'windows').exists())
        self.assertFalse((self.system / 'opt/win4wine/.local/setup-tool').exists())

    def test_broker_ends_with_the_tool(self):
        """What setup.sh leaves behind holds the socket, not the broker."""
        self.release('v1.1.0')
        self.tool('update')
        self.finish()
        for _ in range(50):
            left = subprocess.run(['pgrep', '-f', f'^{self.system}/usr/local/libexec/win4wine-setup-root broker$'],
                                  capture_output=True, text=True).stdout.split()
            if not left:
                return
            time.sleep(0.1)
        self.fail(f'still there: {left}')


if __name__ == '__main__':
    for program in (W4W, HELPER):
        if not os.access(program, os.X_OK):
            sys.exit(f'{program} is not built')
    unittest.main()
