#!/usr/bin/python3
"""boot/install.sh, with stand-ins for sudo, Plymouth, the initramfs tools and
the programs that draw: what it leaves when a rebuild fails. It changes only a
temporary folder, and needs neither root nor Windows files.

  tests/boot_install.py
"""
import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

root = Path(__file__).resolve().parent.parent
TOOLS = ('bash', 'cat', 'cp', 'cut', 'dirname', 'grep', 'head', 'install', 'mkdir', 'mktemp', 'rm', 'sed', 'sha256sum')
# The initramfs holds the theme that was set when it was made, with its picture.
# RESULTS has a line for each rebuild to come: "fail", or nothing to succeed.
REBUILD = '''echo "$(basename "$0")" >>"$FAKE/rebuilt"
result=$(head -n1 "$FAKE/results"); sed -i 1d "$FAKE/results"
[[ $result != fail ]] || { echo "no space left" >&2; exit 1; }
theme=$(cat "$FAKE/theme")
echo "$theme $(cat "$WIN4WINE_BOOT_ROOT/usr/share/plymouth/themes/$theme/shutdown.png" 2>/dev/null)" >"$FAKE/initramfs"
'''
FAKES = {
    'sudo': 'exec "$@"\n',
    'plymouth': 'exit 1\n',
    'xrandr': 'exit 1\n',
    'plymouth-set-default-theme': '[[ $# -gt 0 ]] || exec cat "$FAKE/theme"\n[[ $1 != --reset ]] || set -- distribution\necho "$1" >"$FAKE/theme"\n',
}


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
        for tool in TOOLS + ('basename',):
            (self.bin / tool).symlink_to(shutil.which(tool))
        for name, text in FAKES.items():
            self.program(self.bin / name, text)
        self.program(self.checkout / '.local/bridge/boot-art', 'echo logo >"${@: -1}/background.png"\n')
        # xp-splash logoff --assets A --render FILE ...
        self.program(self.checkout / '.local/bridge/xp-splash', 'cat "$FAKE/drawing" >"$5"\n')
        self.write('theme', 'old\n')
        self.write('initramfs', 'old \n')
        self.write('drawing', 'first')
        self.write('rebuilt', '')
        self.themes = self.system / 'usr/share/plymouth/themes'
        self.theme = self.themes / 'win4wine-xp'
        self.state = self.system / 'etc/win4wine/plymouth-previous'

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
        self.assertEqual((self.theme / 'shutdown.png').read_text(), 'first')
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


if __name__ == '__main__':
    unittest.main()
