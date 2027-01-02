#!/usr/bin/env python3
"""The logon screens of the other shells (greeter/install.sh --renew), on a
made-up checkout. install.sh runs in its own user and mount namespace, with
temporary folders over /etc, /usr/local, /usr/share and /var: without root, and
nothing on the system changes.

    tests/logon_screens.py

$WIN4WINE_W4W is the w4w program, .local/bin/w4w by default."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
W4W = os.environ.get('WIN4WINE_W4W', str(ROOT / '.local/bin/w4w'))
SHELLS = ('xp', 'win7', 'win2k', 'reactos')
BOUND = ('/etc', '/usr/local', '/usr/share', '/var')
# Binds the folders, and runs nothing if one of them is still the system's.
SANDBOX = ''.join(f'mount --bind "$1" {path} || exit 99; shift\n' for path in BOUND) + \
    ''.join(f'[ -e {path}/.sandbox ] || exit 99\n' for path in BOUND) + '[ "$(id -u)" = 0 ] || exit 99\nexec "$@"'
ASSETS = {
    'xp': ('assets', ['system32/logonui.exe', 'system32/msgina.dll', 'system32/winlogon.exe', 'fonts/msgothic.ttc',
                      'fonts/arial.ttf', 'pictures/user.bmp', 'themes/Luna/luna.msstyles', 'resources/user32.dll']),
    'win7': ('assets-win7', ['system32/authui.dll', 'system32/en-US/authui.dll.mui', 'system32/imageres.dll',
                             'branding/basebrd.dll', 'pictures/user.bmp', 'fonts/segoeui.ttf', 'cursors/user32.dll']),
    'win2k': ('assets-win2k', ['system32/msgina.dll', 'system32/winlogon.exe', 'fonts/tahoma.ttf',
                               'fonts/tahomabd.ttf', 'resources/user32.dll']),
    'reactos': ('assets-reactos', ['system32/msgina.dll', 'wallpaper/Nebula.bmp', 'fonts/tahoma.ttf',
                                   'fonts/tahomabd.ttf', 'fonts/DroidSansFallback.ttf', 'resources/user32.dll']),
}
# One copied file of each screen, and its cursors' source.
COPIED = {'xp': ('assets/system32/msgina.dll', 'system32/msgina.dll'),
          'win7': ('win7/authui.dll', 'system32/authui.dll'),
          'win2k': ('win2k/system32/msgina.dll', 'system32/msgina.dll'),
          'reactos': ('reactos/system32/msgina.dll', 'system32/msgina.dll')}


def usable():
    return os.access(W4W, os.X_OK) and subprocess.run(['unshare', '-rm', 'true'], capture_output=True).returncode == 0


@unittest.skipUnless(usable(), 'needs w4w (w4w/build.sh) and unprivileged user namespaces')
class LogonScreens(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.top = Path(temporary.name).resolve()
        self.checkout = self.top / 'checkout'
        self.folders = [self.top / f'system{path}' for path in BOUND]
        self.etc, self.local, self.usr_share, _ = self.folders
        for folder in self.folders:
            self.put(folder / '.sandbox', '')
        self.put(self.etc / 'passwd', 'root:x:0:0::/root:/bin/sh\n')
        self.put(self.etc / 'group', 'root:x:0:\n')
        self.put(self.etc / 'pam.d/common-auth', '')
        (self.usr_share / 'icons').mkdir()
        shutil.copytree(ROOT / 'greeter', self.checkout / 'greeter')
        self.put(self.checkout / 'w4w/build.sh', '#!/bin/sh\necho "$WIN4WINE_W4W"\n', 0o755)
        self.put(self.checkout / '.local/bridge/cursor-theme', '''#!/bin/sh
if [ "$1" = --win7 ]; then from=$2; for to; do :; done; else from=$1 to=$2; fi
mkdir -p "$to" && cp "$from" "$to/theme"
''', 0o755)
        self.build('old')
        self.seat = self.etc / 'lightdm/lightdm.conf.d/95-xp-greeter.conf'
        self.shown = self.usr_share / 'xgreeters/win4wine-greeter.desktop'
        self.share = self.local / 'share/win4wine/greeter'

    def put(self, path, text, mode=0o644):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        path.chmod(mode)

    def build(self, version):
        """The programs and extracted files of the checkout, all saying VERSION."""
        for shell, (folder, files) in ASSETS.items():
            self.put(self.checkout / f'.local/bridge/{shell}-greeter', f'#!/bin/sh\n# {shell} {version}\n', 0o755)
            assets = self.checkout / '.local' / folder
            for name in files:
                self.put(assets / name, f'{shell} {name} {version}\n')
            self.put(assets / 'manifest.json', '{}')
            self.put(assets / 'media.json', '{"lang": "en", "ui_language": "en-US"}')

    def install_sh(self, *arguments):
        done = subprocess.run(
            ['unshare', '-rm', 'sh', '-c', SANDBOX, 'sh', *map(str, self.folders),
             str(self.checkout / 'greeter/install.sh'), *map(str, arguments)],
            env={'PATH': '/usr/bin:/bin', 'LANG': 'C.UTF-8', 'WIN4WINE_W4W': W4W},
            stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=60)
        said = done.stdout + done.stderr
        self.assertEqual(done.returncode, 0, said)
        return said

    def install(self, *shells):
        """Installed in this order: LightDM shows the last one's screen."""
        local = self.checkout / '.local'
        arguments = {'xp': [local / 'assets'], 'win7': ['--win7', local / 'assets-win7'],
                     'win2k': ['--win2k', local / 'assets-win2k'],
                     'reactos': ['--reactos', local / 'assets-reactos', 'ja']}
        for shell in shells:
            self.install_sh(*arguments[shell])

    def files(self, shell=None):
        """The installed files, all or SHELL's, by path."""
        found = {}
        for folder in (self.etc, self.local, self.usr_share):
            for path in folder.rglob('*'):
                name = str(path.relative_to(self.top / 'system'))
                if path.is_file():
                    found[name] = path.read_bytes()
        if shell is None:
            return found
        json_name = 'greeter.json' if shell == 'xp' else f'{shell}-greeter.json'
        folder = 'assets' if shell == 'xp' else shell
        exact = {f'usr/local/libexec/win4wine-{shell}-greeter', f'etc/win4wine/{json_name}',
                 f'usr/share/xgreeters/{shell}-greeter.desktop'}
        trees = (f'usr/local/share/win4wine/greeter/{folder}/', f'usr/share/icons/win4wine-{shell}/')
        return {name: data for name, data in found.items() if name in exact or name.startswith(trees)}

    def assert_version(self, shell, version):
        self.assertIn(f'{shell} {version}', (self.local / f'libexec/win4wine-{shell}-greeter').read_text())
        copied, source = COPIED[shell]
        self.assertEqual((self.share / copied).read_text(), f'{shell} {source} {version}\n')

    def assert_renewed(self, shell):
        self.assert_version(shell, 'new')
        cursors = self.usr_share / f'icons/win4wine-{shell}/theme'
        self.assertIn(f'{shell} ', cursors.read_text())
        self.assertIn(' new\n', cursors.read_text())
        self.assertEqual((self.usr_share / f'xgreeters/{shell}-greeter.desktop').read_bytes(), self.shown.read_bytes())

    def kept(self):
        """LightDM's configuration and the screen it shows."""
        return [path.read_bytes() if path.exists() else None
                for path in (self.seat, self.etc / 'win4wine/login-session', self.shown)]

    def test_others(self):
        self.install('win7', 'win2k', 'reactos', 'xp')
        for shell in SHELLS[1:]:
            self.put(self.usr_share / f'xgreeters/{shell}-greeter.desktop', 'stale\n')
        before, configuration = self.files('xp'), self.kept()
        self.build('new')
        self.install_sh('--renew', 'xp')
        for shell in SHELLS[1:]:
            with self.subTest(shell=shell):
                self.assert_renewed(shell)
        self.assertEqual(self.files('xp'), before)
        self.assertEqual(self.kept(), configuration)

    def test_all(self):
        self.install(*SHELLS)
        configuration = self.kept()
        for arguments, version in ((['--renew'], 'new'), (['--renew', ''], 'newer')):
            self.build(version)
            self.install_sh(*arguments)
            for shell in SHELLS:
                with self.subTest(arguments=arguments, shell=shell):
                    self.assert_version(shell, version)
        self.assertEqual(self.kept(), configuration)

    def test_none_added(self):
        self.install('win2k', 'xp')
        self.build('new')
        self.install_sh('--renew')
        self.assert_version('xp', 'new')
        self.assert_version('win2k', 'new')
        for shell in ('win7', 'reactos'):
            with self.subTest(shell=shell):
                self.assertEqual(self.files(shell), {})

    def test_settings(self):
        self.install('reactos', 'win2k', 'xp')
        xp, win2k, reactos = (self.etc / f'win4wine/{name}.json'
                              for name in ('greeter', 'win2k-greeter', 'reactos-greeter'))
        win2k.write_text(win2k.read_text().replace('"ctrl_alt_del": false', '"ctrl_alt_del": true'))
        xp.write_text(json.dumps(json.loads(xp.read_text()) | {'mine': 1}))
        self.build('new')
        self.install_sh('--renew')
        self.assertIs(json.loads(win2k.read_text())['ctrl_alt_del'], True)
        self.assertEqual(json.loads(xp.read_text())['mine'], 1)
        self.assertEqual(json.loads(reactos.read_text())['lang'], 'ja')

    def test_missing_files(self):
        self.install(*SHELLS)
        before = {shell: self.files(shell) for shell in ('win7', 'win2k')}
        self.build('new')
        shutil.rmtree(self.checkout / '.local/assets-win7')
        (self.checkout / '.local/assets-win2k/system32/msgina.dll').unlink()
        said = self.install_sh('--renew')
        for shell, title in (('win7', 'Windows 7'), ('win2k', 'Windows 2000')):
            with self.subTest(shell=shell):
                self.assertIn(f'The logon screen of {title} stays as it was', said)
                self.assertIn(f'scripts/setup.sh --shell {shell} --media PATH --greeter-keep', said)
                self.assertEqual(self.files(shell), before[shell])
        self.assert_version('xp', 'new')
        self.assert_version('reactos', 'new')

    def test_removed(self):
        self.install(*SHELLS)
        self.install_sh('--remove')
        before = self.files()
        self.build('new')
        self.install_sh('--renew')
        self.assertEqual(self.files(), before)
        self.assertFalse(self.seat.exists())
        self.assertFalse((self.etc / 'pam.d/win4wine-lock').exists())

    def test_other_configuration(self):
        self.install('xp', 'win2k')
        old = '[Seat:*]\ngreeter-session=win2k-greeter\nuser-session=win2k-shell\n'  # before v0.21
        others = '[Seat:*]\ngreeter-session=lightdm-gtk-greeter\n'  # the user's choice
        for version, text in (('new', others), ('newer', old)):
            with self.subTest(configuration=text):
                self.seat.write_text(text)
                if text == old:
                    self.shown.unlink()
                shown = self.kept()[2]
                self.build(version)
                self.install_sh('--renew')
                self.assertEqual(self.seat.read_text(), text)
                self.assertEqual(self.kept()[2], shown)
                self.assert_version('xp', version)
                self.assert_version('win2k', version)


if __name__ == '__main__':
    unittest.main()
