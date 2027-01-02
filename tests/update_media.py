#!/usr/bin/env python3
"""scripts/setup.sh stops before it changes anything when a version wants more
files from an ISO that is not there any more, and an update by the settings tool
takes the checkout back. On a made-up checkout; sudo always fails.

    tests/update_media.py"""
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


class UpdateMedia(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.top = Path(temporary.name)
        self.checkout, self.home = self.top / 'checkout', self.top / 'home'
        for name in ('win7', 'win2k'):
            self.put(self.home / f'.config/win4wine/{name}-session.json', '{}')
            path = f'w4w/internal/extract{name}/extract{name}.go'
            self.put(self.checkout / path, (ROOT / path).read_text())
        self.version = int(re.search(r'^const ExtractVersion = (\d+)$',
                                     (ROOT / 'w4w/internal/extractwin7/extractwin7.go').read_text(), re.M)[1])
        self.put(self.top / 'bin/sudo', '#!/bin/sh\necho "sudo $*"\nexit 1\n').chmod(0o755)
        self.env = {'HOME': str(self.home), 'PATH': f"{self.top}/bin:{os.environ['PATH']}", 'LANG': 'C.UTF-8',
                    'GIT_CONFIG_GLOBAL': '/dev/null', 'GIT_AUTHOR_NAME': 'a', 'GIT_AUTHOR_EMAIL': 'a@b',
                    'GIT_COMMITTER_NAME': 'a', 'GIT_COMMITTER_EMAIL': 'a@b'}
        self.put(self.checkout / '.gitignore', '.local/\n')
        self.put(self.checkout / 'scripts/setup.sh', '#!/bin/sh\necho old\n')
        self.git('init', '-q', '-b', 'master')
        self.old = self.commit('old')
        shutil.copy2(ROOT / 'scripts/setup.sh', self.checkout / 'scripts/setup.sh')
        self.new = self.commit('new')
        self.put(self.checkout / '.local/setup-tool/installed', self.old + '\n')

    def put(self, path, text):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)
        return path

    def git(self, *args):
        return subprocess.run(['git', *args], cwd=self.checkout, env=self.env, check=True, capture_output=True,
                              text=True).stdout.strip()

    def commit(self, message):
        self.git('add', '-A')
        self.git('commit', '-q', '-m', message)
        return self.git('rev-parse', 'HEAD')

    def extracted(self, shell, version, iso=None):
        self.put(self.checkout / f'.local/assets-{shell}/manifest.json', '{}')
        self.put(self.checkout / f'.local/assets-{shell}/media.json', json.dumps({'extract_version': version}))
        if iso:
            self.put(self.checkout / f'.local/media/{shell}', f'{iso}\n')

    def run_setup(self, shell, tool=False, args=(), **env):
        if tool:
            env['WIN4WINE_ROOT_FD'] = '9'
        done = subprocess.run(['bash', str(self.checkout / 'scripts/setup.sh'), '--shell', shell, *args], timeout=60,
                              env={**self.env, **env}, stdin=subprocess.DEVNULL, capture_output=True, text=True)
        return done.returncode, (done.stdout + done.stderr).strip()

    def test_tool_goes_back(self):
        self.extracted('win7', self.version - 1, self.top / 'gone.iso')
        for detached in (False, True):
            with self.subTest(detached=detached):
                self.git('checkout', '-q', *(['--detach'] if detached else []), 'master')
                self.git('reset', '-q', '--hard', self.new)
                code, said = self.run_setup('xp', tool=True, LANG='ja_JP.UTF-8')  # the first shell's run
                self.assertEqual((code, said), (2, '更新には Windows 7 の ISO が必要です。次の場所に置いて、'
                                                f'もう一度更新してください: {self.top}/gone.iso'))
                self.assertEqual(self.git('rev-parse', 'HEAD'), self.old)
                self.assertEqual(self.git('status', '--porcelain'), '')
        self.git('checkout', '-q', 'master')
        self.git('reset', '-q', '--hard', self.new)
        self.assertEqual(self.run_setup('xp', tool=True)[1].splitlines()[-1],
                         f'The update needs the Windows 7 ISO. Put it here and update again: {self.top}/gone.iso')

    def test_terminal(self):
        self.extracted('win7', self.version - 1, self.top / 'gone.iso')
        code, said = self.run_setup('win7')
        self.assertEqual((code, said), (2, f'This version needs more files from the ISO (it was {self.top}/gone.iso): '
                                        'give it with --media. Nothing was changed.'))
        self.assertEqual(self.git('rev-parse', 'HEAD'), self.new)

    def test_goes_on(self):
        iso = self.put(self.top / 'here.iso', '')
        for shell, version, path in (('win7', self.version, None), ('win7', self.version - 1, iso), ('win2k', 49, None),
                                     ('win2k', 50, None)):
            with self.subTest(shell=shell, version=version):
                shutil.rmtree(self.checkout / '.local/assets-win7', ignore_errors=True)
                self.extracted(shell, version, path)
                for tool in (True, False):
                    said = self.run_setup(shell, tool)[1]
                    self.assertNotIn('ISO', said)
                    self.assertIn('=== Packages', said)
                self.assertEqual(self.git('rev-parse', 'HEAD'), self.new)

    def test_boot_screen_needs_the_kernel(self):
        """Windows 2000's boot screen is drawn from a file that 51 added."""
        for version in (49, 50):
            self.extracted('win2k', version, self.top / 'gone.iso')
            code, said = self.run_setup('win2k', args=['--boot-screen'])
            self.assertEqual((code, said), (2, f'This version needs more files from the ISO (it was {self.top}/gone.iso): '
                                            'give it with --media. Nothing was changed.'), version)

    def test_win7_boot_screen(self):
        """52 only added the files of Windows 7's boot screen."""
        self.extracted('win7', 50, self.top / 'gone.iso')
        for tool in (True, False):
            said = self.run_setup('win7', tool)[1]
            self.assertNotIn('ISO', said)
            self.assertIn('=== Packages', said)
        code, said = self.run_setup('win7', args=['--boot-screen'])
        self.assertEqual((code, said), (2, f'This version needs more files from the ISO (it was {self.top}/gone.iso): '
                                        'give it with --media. Nothing was changed.'))

    def test_boot_screen_shells(self):
        code, said = self.run_setup('reactos', args=['--boot-screen'])
        self.assertEqual((code, said), (2, '--boot-screen is for the XP, Windows 7 and Windows 2000 shells'))
        # Removing them is for any shell.
        self.assertIn('=== Packages', self.run_setup('reactos', args=['--no-boot-screen'])[1])


if __name__ == '__main__':
    unittest.main()
