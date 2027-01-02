#!/usr/bin/python3
"""boot/install.sh, with stand-ins for sudo, Plymouth, the initramfs tools and
the programs that draw: the screens of each shell that it installs, and what it
leaves when a drawing or a rebuild fails. Also that the two initramfs scripts
(boot/initramfs) do nothing without their files. It changes only a temporary
folder, and needs neither root nor Windows files.

  tests/boot_install.py
"""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

root = Path(__file__).resolve().parent.parent
TOOLS = ('basename', 'bash', 'cat', 'cp', 'cut', 'dirname', 'env', 'grep', 'head', 'install', 'mkdir', 'mktemp', 'rm', 'sed',
         'sha256sum', 'wc')
# The initramfs holds the theme that was set when it was made, with its picture.
# RESULTS has a line for each rebuild to come: "fail", or nothing to succeed.
REBUILD = '''echo "$(basename "$0")" >>"$FAKE/rebuilt"
result=$(head -n1 "$FAKE/results"); sed -i 1d "$FAKE/results"
[[ $result != fail ]] || { echo "no space left" >&2; exit 1; }
theme=$(cat "$FAKE/theme")
dir=$WIN4WINE_BOOT_ROOT/usr/share/plymouth/themes/$theme
echo "$theme $(cat "$dir/shutdown.png" "$dir/xp-shutdown.png" 2>/dev/null)" >"$FAKE/initramfs"
'''
FAKES = {
    'sudo': 'exec "$@"\n',
    'plymouth': 'exit 1\n',
    'xrandr': 'exit 1\n',
    'plymouth-set-default-theme': '[[ $# -gt 0 ]] || exec cat "$FAKE/theme"\n[[ $1 != --reset ]] || set -- distribution\necho "$1" >"$FAKE/theme"\n',
}
# boot-art [--win2k | --reactos | --home] --prefix SHELL- KERNEL OUTDIR. With $FAKE/fail-SHELL it fails, after a picture.
BOOT_ART = '''for ((i = 1; i < $#; i++)); do [[ ${!i} != --prefix ]] || { j=$((i + 1)); prefix=${!j}; }; done
cat "$FAKE/drawing" >"${@: -1}/${prefix}background.png"
[[ ! -e $FAKE/fail-${prefix%-} ]]
'''
# w2k-splash or ros-splash logoff [--xp] --assets A [--lang L] --render FILE --size S --word shutdown --render-moving PREFIX
SPLASH = '''echo "$*" >>"$FAKE/$(basename "$0")"
while (($#)); do
    case $1 in --render) out=$2 ;; --render-moving) moving=$2 ;; esac
    shift
done
cat "$FAKE/drawing" >"$out"
echo a >"$moving-00.png"
echo b >"$moving-01.png"
echo "10 20"
'''
# win4wine-setup-root boot-screen [SHELL], as session/setup-root.c does it (tests/setup_tool.py has the real one).
SETUP_ROOT = '''[[ $1 == boot-screen ]] || exit 2
root=${WIN4WINE_TEST_ROOT:?}
session= shell=
[[ ! -f $root/etc/win4wine/login-session ]] || read -r session <"$root/etc/win4wine/login-session"
case $session in
    xp-shell*) shell=xp ;;
    windows7-shell*) shell=win7 ;;
    win2k-shell*) shell=win2k ;;
    reactos-shell*) shell=reactos ;;
esac
shell=${shell:-${2:-}}
[[ -n $shell ]] || exit 2
echo "$shell"
[[ -d $root/etc/win4wine/boot-screen ]] || exit 0
echo mark >"$root/etc/win4wine/boot-screen/$shell.png"
for other in xp win7 win2k reactos; do
    [[ $other == "$shell" ]] || rm -f "${root:?}/etc/win4wine/boot-screen/${other:?}.png"
done
[[ ! -f $root/boot/win4wine-shell ]] || echo "$shell" >"$root/boot/win4wine-shell"
'''


class BootInstall(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.work = Path(temporary.name)
        self.bin, self.system, self.checkout = self.work / 'bin', self.work / 'system', self.work / 'checkout'
        for folder in (self.bin, self.system / 'etc', self.checkout / '.local/bridge', self.checkout / '.local/assets/boot'):
            folder.mkdir(parents=True)
        shutil.copytree(root / 'boot', self.checkout / 'boot')
        (self.checkout / '.local/assets/boot/ntoskrnl.exe').write_text('kernel')
        for tool in TOOLS:
            (self.bin / tool).symlink_to(shutil.which(tool))
        for name, text in FAKES.items():
            self.program(self.bin / name, text)
        self.program(self.checkout / '.local/bridge/boot-art', BOOT_ART)
        for name in ('w2k-splash', 'ros-splash'):
            self.program(self.checkout / '.local/bridge' / name, SPLASH)
        self.program(self.checkout / '.local/bridge/win4wine-setup-root', SETUP_ROOT)
        # xp-splash logoff --assets A --render FILE ...
        self.program(self.checkout / '.local/bridge/xp-splash', 'cat "$FAKE/drawing" >"$5"\n')
        self.write('theme', 'old\n')
        self.write('initramfs', 'old \n')
        self.write('drawing', 'first')
        self.write('rebuilt', '')
        self.themes = self.system / 'usr/share/plymouth/themes'
        self.theme = self.themes / 'win4wine-xp'
        self.state = self.system / 'etc/win4wine/plymouth-previous'
        self.marks = self.system / 'etc/win4wine/boot-screen'
        self.boot_shell = self.system / 'boot/win4wine-shell'
        self.early = [self.system / 'etc/initramfs-tools' / name / 'win4wine-boot-screen'
                      for name in ('hooks', 'scripts/init-top')]
        self.win2k = self.checkout / '.local/assets-win2k'
        self.reactos = self.checkout / '.local/assets-reactos'

    @staticmethod
    def program(path, text):
        path.write_text('#!/bin/bash\n' + text)
        path.chmod(0o755)

    def write(self, name, text):
        (self.work / name).write_text(text)

    def read(self, name):
        return (self.work / name).read_text()

    def run_install(self, *arguments, results=(), tools=('update-initramfs',)):
        for tool in ('update-initramfs', 'dracut', 'mkinitcpio'):
            (self.bin / tool).unlink(missing_ok=True)
        for tool in tools:
            self.program(self.bin / tool, REBUILD)
        self.write('results', ''.join(r + '\n' for r in results))
        environment = {'PATH': str(self.bin), 'HOME': str(self.work), 'FAKE': str(self.work),
                       'WIN4WINE_BOOT_ROOT': str(self.system)}
        return subprocess.run([self.checkout / 'boot/install.sh', *arguments], env=environment,
                              capture_output=True, text=True, timeout=30)

    def assert_old(self):
        self.assertEqual(self.read('theme'), 'old\n')
        self.assertEqual(self.read('initramfs'), 'old \n')
        self.assertFalse(self.theme.exists())
        self.assertFalse(self.state.exists())
        self.assert_nothing_beside()

    def assert_nothing_beside(self):
        for path in (self.marks, self.boot_shell, *self.early):
            self.assertFalse(path.exists(), path)

    def add_win2k(self):
        (self.win2k / 'boot').mkdir(parents=True)
        (self.win2k / 'boot/ntoskrnl.exe').write_text('kernel')
        (self.win2k / 'media.json').write_text('{"extract_version": 51, "lang": "ja"}')

    def add_reactos(self):
        (self.reactos / 'boot').mkdir(parents=True)
        (self.reactos / 'boot/ntoskrnl.exe').write_text('kernel')

    def installed(self, *arguments, **options):
        done = self.run_install(*arguments, **options)
        self.assertEqual(done.returncode, 0, done.stderr)
        return done

    def names(self, pattern):
        return sorted(p.name for p in self.theme.glob(pattern))

    def picture(self, name):
        return (self.theme / name).read_text()

    def marked(self):
        return [p.name for p in self.marks.iterdir()]

    def old_theme(self):
        """As installed before the shells' names: only XP's, and no marks."""
        self.theme.mkdir(parents=True)
        for name in ('background.png', 'shutdown.png', 'win4wine-xp.script', 'win4wine-xp.plymouth'):
            (self.theme / name).write_text('flat ' + name)
        self.state.parent.mkdir(parents=True)
        self.state.write_text('old\n')
        self.write('theme', 'win4wine-xp\n')
        self.write('initramfs', 'win4wine-xp flat shutdown.png\n')
        return {p.name: p.read_text() for p in self.theme.iterdir()}

    def test_all_shells(self):
        self.add_win2k()
        self.add_reactos()
        (self.system / 'etc/win4wine').mkdir()
        (self.system / 'etc/win4wine/reactos-greeter.json').write_text('{"assets": "/a", "lang": "ja"}')
        self.installed('--size', '800x600')
        self.assertEqual(self.names('drawn-*'), ['drawn-reactos.png', 'drawn-win2k.png', 'drawn-xp.png'])
        self.assertEqual(self.names('*shutdown*'), ['reactos-shutdown.png', 'win2k-shutdown.png', 'xp-shutdown-classic.png',
                                                    'xp-shutdown.png'])
        self.assertEqual(self.names('*background.png'),
                         ['reactos-background.png', 'win2k-background.png', 'xp-background.png'])
        self.assertEqual(self.names('*strip-*'), [f'{shell}-strip-{i:02d}.png' for shell in ('reactos', 'win2k', 'xp')
                                                  for i in (0, 1)])
        self.assertTrue((self.theme / 'mark.png').read_bytes().startswith(b'\x89PNG\r\n\x1a\n'))
        self.assertEqual(self.names('default-*'), ['default-xp.png'])
        script = self.picture('win4wine-xp.script')
        # ReactOS's bar goes round in 1.2 seconds.
        for shell, ms in (('xp', 40), ('win2k', 40), ('reactos', 29)):
            for line in ('frames = 2', f'ms = {ms}', 'x = 10', 'y = 20', 'width = 800', 'height = 600'):
                self.assertIn(f'\n{shell}_strip.{line};\n', script)
        # The installer's values are after the script's own.
        self.assertLess(script.index('\nxp_strip.frames = 0;'), script.index('\nxp_strip.frames = 2;'))
        self.assertIn(f'--assets {self.win2k} --lang ja ', self.read('w2k-splash'))
        self.assertIn(f'--assets {self.reactos} --lang ja ', self.read('ros-splash'))
        self.assertEqual(self.boot_shell.read_text(), 'xp\n')
        self.assertEqual(self.marked(), ['xp.png'])

    def test_win2k_with_only_its_kernel(self):
        self.add_win2k()
        (self.checkout / '.local/assets/boot/ntoskrnl.exe').unlink()
        self.installed('--shell', 'win2k')
        self.assertEqual(self.names('drawn-*'), ['drawn-win2k.png'])
        self.assertEqual(self.names('xp-*'), [])
        self.assertEqual(self.names('default-*'), ['default-win2k.png'])
        self.assertNotIn('\nxp_strip.x =', self.picture('win4wine-xp.script'))
        self.assertEqual(self.boot_shell.read_text(), 'win2k\n')
        # XP's is the default, and its kernel is not there.
        done = self.run_install()
        self.assertNotEqual(done.returncode, 0)
        self.assertIn('run scripts/setup.sh --shell xp with your Windows media (--media) again', done.stderr)
        self.assertEqual(self.names('default-*'), ['default-win2k.png'])

    def test_reactos(self):
        # --shell reactos needs its kernel, whatever else is there; no Windows media for it.
        done = self.run_install('--shell', 'reactos')
        self.assertNotEqual(done.returncode, 0)
        self.assertIn(f'Missing {self.reactos}/boot/ntoskrnl.exe: run scripts/setup.sh --shell reactos again', done.stderr)
        self.assertNotIn('Windows media', done.stderr)
        self.assert_old()
        self.add_reactos()
        self.write('fail-reactos', '')
        done = self.run_install('--shell', 'reactos')
        self.assertIn('The screens of reactos could not be drawn', done.stderr)
        self.assert_old()
        (self.work / 'fail-reactos').unlink()
        (self.checkout / '.local/assets/boot/ntoskrnl.exe').unlink()
        self.installed('--shell', 'reactos')
        self.assertEqual(self.names('drawn-*'), ['drawn-reactos.png'])
        self.assertEqual(self.names('default-*'), ['default-reactos.png'])
        self.assertEqual(self.boot_shell.read_text(), 'reactos\n')
        # Without ReactOS's logon screen, English.
        self.assertIn(f'--assets {self.reactos} --lang en ', self.read('ros-splash'))

    def test_kernel_gone(self):
        self.add_win2k()
        self.installed()
        (self.win2k / 'boot/ntoskrnl.exe').unlink()
        self.write('drawing', 'second')
        done = self.installed()
        self.assertIn('of win2k stay as they were', done.stdout)
        self.assertEqual(self.picture('win2k-shutdown.png'), 'first')
        self.assertEqual(self.picture('win2k-background.png'), 'first')
        self.assertEqual(self.picture('xp-shutdown.png'), 'second')
        self.assertEqual(self.names('drawn-*'), ['drawn-win2k.png', 'drawn-xp.png'])
        self.assertIn('\nwin2k_strip.frames = 2;', self.picture('win4wine-xp.script'))

    def test_other_shell_fails(self):
        self.add_win2k()
        self.write('fail-win2k', '')
        self.installed()   # with no pictures of before: none of the half made ones
        self.assertEqual(self.names('win2k-*'), [])
        self.assertEqual(self.names('drawn-*'), ['drawn-xp.png'])
        (self.work / 'fail-win2k').unlink()
        self.installed()
        self.write('fail-win2k', '')
        self.write('drawing', 'second')
        self.installed()
        self.assertEqual(self.picture('win2k-background.png'), 'first')
        self.assertEqual(self.picture('xp-background.png'), 'second')

    def test_chosen_shell_fails(self):
        self.add_win2k()
        self.installed()
        before = {p.name: p.read_bytes() for p in self.theme.iterdir()}
        self.write('drawing', 'second')
        self.write('rebuilt', '')
        self.write('fail-win2k', '')
        done = self.run_install('--shell', 'win2k')
        self.assertNotEqual(done.returncode, 0)
        self.assertIn('nothing was changed', done.stderr)
        self.assertEqual({p.name: p.read_bytes() for p in self.theme.iterdir()}, before)
        self.assertEqual(self.read('rebuilt'), '')
        self.assertEqual(self.boot_shell.read_text(), 'xp\n')

    def test_one_default(self):
        self.add_win2k()
        self.installed()
        self.installed('--shell', 'win2k')
        self.assertEqual(self.names('default-*'), ['default-win2k.png'])
        self.assertEqual(self.marked(), ['win2k.png'])
        self.assertEqual(self.boot_shell.read_text(), 'win2k\n')
        # The session chosen for the next login is before --shell.
        (self.system / 'etc/win4wine/login-session').write_text('xp-shell-wayland\n')
        self.installed('--shell', 'win2k')
        self.assertEqual(self.names('default-*'), ['default-xp.png'])

    def test_upgrade_from_the_flat_theme(self):
        self.old_theme()
        self.installed()
        self.assertFalse((self.theme / 'background.png').exists())
        self.assertFalse((self.theme / 'shutdown.png').exists())
        self.assertEqual(self.names('drawn-*'), ['drawn-xp.png'])
        self.assertEqual(self.state.read_text(), 'old\n')
        self.assertTrue(all(p.is_file() for p in self.early))
        self.installed('--remove')
        self.assert_old()

    def test_failed_upgrade_goes_back(self):
        before = self.old_theme()
        done = self.run_install(results=['fail'])
        self.assertNotEqual(done.returncode, 0)
        self.assertIn('is the one from before', done.stderr)
        self.assertEqual({p.name: p.read_text() for p in self.theme.iterdir()}, before)
        self.assertEqual(self.read('theme'), 'win4wine-xp\n')
        self.assertEqual(self.read('initramfs'), 'win4wine-xp flat shutdown.png\n')
        self.assertEqual(self.state.read_text(), 'old\n')
        self.assert_nothing_beside()

    def test_early_scripts_only_with_update_initramfs(self):
        self.installed(tools=('dracut',))
        self.assertFalse(any(p.exists() for p in (*self.early, self.boot_shell)))
        self.assertEqual(self.marked(), ['xp.png'])
        self.installed('--remove', tools=('dracut',))
        self.assert_old()
        self.installed()
        for path, name in zip(self.early, ('hook', 'init-top')):
            self.assertEqual(path.read_bytes(), (root / 'boot/initramfs' / name).read_bytes())
            self.assertTrue(os.access(path, os.X_OK))
        self.assertTrue(self.boot_shell.is_file())
        self.installed('--remove')
        self.assert_old()

    def test_install_and_remove(self):
        done = self.run_install()
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.read('initramfs'), 'win4wine-xp first\n')
        self.assertEqual(self.state.read_text(), 'old\n')
        done = self.run_install('--remove')
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assert_old()

    def test_failed_install_goes_back(self):
        done = self.run_install(results=['fail'])
        self.assertNotEqual(done.returncode, 0)
        self.assertIn('is the one from before', done.stderr)
        self.assert_old()

    def test_failed_install_and_going_back(self):
        done = self.run_install(results=['fail', 'fail'])
        self.assertNotEqual(done.returncode, 0)
        self.assertIn('Going back failed too', done.stderr)
        self.assertEqual(self.read('theme'), 'old\n')
        self.assertEqual(self.run_install('--remove').returncode, 0)
        self.assert_old()

    def test_failed_redraw_keeps_the_first_drawing(self):
        self.assertEqual(self.run_install().returncode, 0)
        self.write('drawing', 'second')
        self.assertNotEqual(self.run_install(results=['fail']).returncode, 0)
        self.assertEqual(self.read('theme'), 'win4wine-xp\n')
        self.assertEqual(self.read('initramfs'), 'win4wine-xp first\n')
        self.assertEqual(self.picture('xp-shutdown.png'), 'first')
        self.assertFalse((self.theme / 'before').exists())
        self.assertEqual(self.state.read_text(), 'old\n')

    def test_failed_remove_can_be_done_again(self):
        self.assertEqual(self.run_install().returncode, 0)
        done = self.run_install('--remove', results=['fail'])
        self.assertNotEqual(done.returncode, 0)
        self.assertIn('--remove again', done.stderr)
        self.assertEqual(self.run_install('--remove').returncode, 0)
        self.assert_old()

    def test_no_theme_before(self):
        self.write('theme', '')
        self.assertNotEqual(self.run_install(results=['fail']).returncode, 0)
        self.assertEqual(self.read('theme'), 'distribution\n')
        self.assertEqual(self.read('initramfs'), 'distribution \n')
        self.assertFalse(self.theme.exists())

    def test_no_initramfs_tool_changes_nothing(self):
        self.assertNotEqual(self.run_install(tools=()).returncode, 0)
        self.assert_old()

    def test_arch_with_both(self):
        both = ('dracut', 'mkinitcpio')
        self.assertEqual(self.run_install(tools=both).returncode, 0)
        presets = self.system / 'etc/mkinitcpio.d'
        presets.mkdir()
        (presets / 'linux.preset').touch()
        self.assertEqual(self.run_install(tools=both).returncode, 0)
        self.assertEqual(self.read('rebuilt').split(), ['dracut', 'mkinitcpio'])


class Initramfs(unittest.TestCase):
    """What can be run of boot/initramfs without root: they end well and leave everything alone."""

    def run_script(self, name, *arguments):
        done = subprocess.run(['/bin/sh', root / 'boot/initramfs' / name, *arguments], env={'PATH': os.environ['PATH']},
                              capture_output=True, text=True, timeout=10)
        self.assertEqual((done.returncode, done.stderr), (0, ''), name)
        return done.stdout

    def test_prereqs(self):
        self.assertEqual(self.run_script('hook', 'prereqs'), '\n')
        self.assertEqual(self.run_script('init-top', 'prereqs'), 'udev\n')

    def test_hook_outside_mkinitramfs(self):
        self.assertEqual(self.run_script('hook'), '')

    @unittest.skipIf(Path('/etc/win4wine-boot-screen').exists(), 'this computer has the file of a boot image')
    def test_init_top_without_its_file(self):
        self.assertEqual(self.run_script('init-top'), '')


if __name__ == '__main__':
    unittest.main()
