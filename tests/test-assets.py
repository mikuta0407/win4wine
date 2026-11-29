#!/usr/bin/env python3
"""H59 checks for win2k.py's required-assets discipline: check_assets
passes on a complete set and refuses -- naming the file -- when any
named asset is absent, for each category the product names, at the
source and at the installed destinations. Run: python3 -B
tests/test-assets.py (fixtures are temporary directories).

The media membership comes from the extract's manifest.json (the
extractor's {"name", "source", "sha256"} list); media.json itself
contains the extract's settings and localized metadata. The inventory
tests below verify that file membership comes from manifest.json.
"""
import json
import shutil
import unittest
from unittest.mock import patch
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'prefix'))
import win2k

checks = []

def check(name, cond):
    print(('PASS' if cond else 'FAIL'), name)
    checks.append(cond)

def manifest_entry(name):
    return {'name': name, 'source': 'I386/' + name.rsplit('/', 1)[-1].upper(),
            'sha256': '0' * 64}

def build_assets(root):
    assets = root / 'assets'
    assets.mkdir(parents=True)
    (assets / 'media.json').write_text(
        json.dumps({'lang': 'ja', 'extract_version': 31}), encoding='utf-8')
    names = ['windows/explorer.exe', 'media/tada.wav',
             'media/ユートピア - Windows の起動.wav']
    (assets / 'manifest.json').write_text(
        json.dumps([manifest_entry(name) for name in names]), encoding='utf-8')
    for path in win2k.required_asset_paths(assets):
        if path == assets / 'media.json':
            continue
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'x ' + path.name.encode())
    (assets / 'media').mkdir(parents=True, exist_ok=True)
    (assets / 'media' / 'tada.wav').write_bytes(b'wav')
    return assets

def run(assets):
    try:
        win2k.check_assets(assets)
        return None
    except SystemExit as e:
        return str(e)

with tempfile.TemporaryDirectory() as td:
    root = Path(td)
    assets = build_assets(root)
    check('complete set passes', run(assets) is None)

    victims = [
        ('font', assets / 'fonts' / win2k.FONT_FILES[0]),
        ('cpl', assets / 'cpl' / (win2k.CPLS[0] + '.cpl')),
        ('shell dll', assets / 'system32/shell32.dll'),
        ('SetupAPI resources', assets / 'resources/setupapi.dll'),
        ('app file', assets / 'system32' / win2k.APP_FILES[0]),
        ('pf file', assets / 'program-files' /
         Path(next(iter(win2k.PF_FILES))) / win2k.PF_FILES[next(iter(win2k.PF_FILES))][0]),
    ]
    for label, victim in victims:
        saved = victim.read_bytes()
        victim.unlink()
        err = run(assets)
        check(f'missing {label} refused and named',
              err is not None and victim.name in err)
        victim.write_bytes(saved)

    shutil.rmtree(assets / 'media')
    err = run(assets)
    check('missing media set refused', err is not None and 'media' in err)



class LocalPrefix(win2k.Prefix):
    """Real file placement; Wine/registry/runtime integration is out of scope."""
    stopped = False

    def __init__(self, path, wine, lang):
        self.path, self.wine, self.lang = path, Path(wine), lang
        self.env = {}

    def run(self, *args, **kwargs):
        if args[:1] == ('wineboot',):
            self.system.mkdir(parents=True, exist_ok=True)
            (self.path / 'drive_c/windows/Fonts').mkdir(exist_ok=True)
            (self.path / 'dosdevices').mkdir(exist_ok=True)
            inf = self.wine.parent.parent / 'share/wine/wine.inf'
            (self.path / '.update-timestamp').write_text(str(int(inf.stat().st_mtime)))

    def reg(self, *args, **kwargs):
        pass

    def wait(self, *args, **kwargs):
        pass

    def stop(self):
        type(self).stopped = True

    def registrations(self, assets):
        pass

    def shortcuts(self, assets):
        pass

    def deactivate_theme(self, **kwargs):
        pass

    def appearance(self):
        pass

    def seed_quick_launch(self):
        pass


class PlacementTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.assets = build_assets(self.root)
        self.dest = self.root / 'prefix'
        self.wine = self.root / 'wine/bin/wine'
        inf = self.root / 'wine/share/wine/wine.inf'
        inf.parent.mkdir(parents=True)
        inf.write_text('test wine timestamp')
        for target, replacement in (('Prefix', LocalPrefix),
                                    ('quick_launch', lambda dest: None),
                                    ('locale_current', lambda dest, lang: True)):
            mocker = patch.object(win2k, target, replacement)
            mocker.start()
            self.addCleanup(mocker.stop)
        LocalPrefix.stopped = False

    def create(self):
        win2k.create(self.assets, self.dest, self.root, self.wine, 'en')

    def stage(self, light):
        version = self.dest / '.w2k-registry-version'
        if not light:
            version.write_text('58 stale\n')
        before = version.read_bytes()
        try:
            win2k.stage(self.dest)
        except SystemExit:
            self.assertEqual(before, version.read_bytes())
            self.assertFalse(version.with_suffix('.tmp').exists())
            raise

    def test_create_places_all_required_categories(self):
        self.create()
        win2k.check_assets(self.assets, self.dest)
        # These expected destinations are independent of the validator's map.
        for relative in (
                'win2k/w2k-explorer.exe', 'win2k/res/user32-win2k.dll',
                'win2k/res/setupapi-win2k.dll',
                'windows/syswow64/shell32.dll', 'windows/syswow64/access.cpl',
                'windows/syswow64/printui.dll', 'windows/syswow64/mmdriver.inf',
                'windows/syswow64/sp3res.dll', 'windows/syswow64/calc.exe',
                'windows/inf/intl.inf', 'windows/syswow64/Com/comexp.msc',
                'windows/welcome.exe', 'windows/Fonts/tahoma.ttf',
                'windows/Media/tada.wav'):
            self.assertTrue((self.dest / 'drive_c' / relative).is_file(), relative)
        self.assertTrue((self.dest / win2k.MARKER).is_file())
        self.assertTrue((self.dest / '.w2k-registry-version').is_file())

    def test_both_stage_success_paths(self):
        self.create()
        with patch.object(LocalPrefix, 'seed_quick_launch') as seed:
            self.stage(light=False)
            self.stage(light=True)
            seed.assert_not_called()
        self.assertTrue((self.dest / '.w2k-registry-version').read_text()
                        .startswith(str(win2k.VERSION) + ' '))

    def test_english_media_does_not_need_japanese_fonts(self):
        media = self.assets / 'media.json'
        data = json.loads(media.read_text())
        data['lang'] = 'en'
        media.write_text(json.dumps(data))
        for name in win2k.JAPANESE_FONTS:
            (self.assets / 'fonts' / name).unlink()
        self.create()
        self.stage(light=True)
        self.assertTrue((self.dest / 'drive_c/windows/Fonts/tahoma.ttf').is_file())

    def test_shell_folder_default_preserves_existing_desktop_ini(self):
        self.create()
        ini = self.dest / 'drive_c/windows/Downloaded Program Files/desktop.ini'
        self.assertIn('CLSID=' + win2k.ACTIVEX_CACHE_FOLDER, ini.read_text())
        body = b'[.ShellClassInfo]\r\nInfoTip=User text\r\n'
        ini.write_bytes(body)
        self.stage(light=True)
        self.assertEqual(ini.read_bytes(), body)

    def test_create_silent_copy_failure_blocks_both_records(self):
        copy = shutil.copyfile
        victim = self.dest / 'drive_c/windows/syswow64/calc.exe'

        def drop(source, target, **kwargs):
            if Path(target) != victim:
                return copy(source, target, **kwargs)

        with patch.object(win2k.shutil, 'copyfile', drop):
            with self.assertRaises(SystemExit) as caught:
                self.create()
        self.assertIn(str(victim), str(caught.exception))
        self.assertFalse((self.dest / win2k.MARKER).exists())
        self.assertFalse((self.dest / '.w2k-registry-version').exists())
        self.assertTrue(LocalPrefix.stopped)

    def test_both_stage_paths_refuse_silent_failure_and_wrong_directory(self):
        self.create()
        copy = shutil.copyfile
        victim = self.dest / 'drive_c/windows/syswow64/calc.exe'
        wrong = self.dest / 'drive_c/windows/system32/calc.exe'
        for light in (True, False):
            for misdirect in (False, True):
                with self.subTest(light=light, misdirect=misdirect):
                    # Restore the current record before exercising the light path.
                    timestamp = (self.dest / '.update-timestamp').read_text().strip()
                    (self.dest / '.w2k-registry-version').write_text(
                        f'{win2k.VERSION} {timestamp}\n')
                    victim.unlink(missing_ok=True)
                    wrong.unlink(missing_ok=True)

                    def drop(source, target, **kwargs):
                        if Path(target) == victim:
                            if misdirect:
                                wrong.parent.mkdir(parents=True, exist_ok=True)
                                return copy(source, wrong, **kwargs)
                            return
                        return copy(source, target, **kwargs)

                    with patch.object(win2k.shutil, 'copyfile', drop):
                        with self.assertRaises(SystemExit) as caught:
                            self.stage(light)
                    self.assertIn(str(victim), str(caught.exception))
                    if misdirect:
                        self.assertTrue(wrong.is_file())

    def test_late_loss_after_placement_refused_before_version(self):
        self.create()
        victim = self.dest / 'drive_c/windows/syswow64/shell32.dll'
        with patch.object(LocalPrefix, 'shortcuts', lambda prefix, assets: victim.unlink()):
            with self.assertRaises(SystemExit) as caught:
                self.stage(light=False)
        self.assertIn(str(victim), str(caught.exception))
        self.assertTrue(LocalPrefix.stopped)

    def test_missing_font_is_refused_without_undoing_user_deletion(self):
        self.create()
        victim = self.dest / 'drive_c/windows/Fonts/arial.ttf'
        victim.unlink()
        with self.assertRaises(SystemExit) as caught:
            self.stage(light=True)
        self.assertIn(str(victim), str(caught.exception))
        self.assertFalse(victim.exists())

    def test_source_preflight_still_precedes_changes(self):
        self.create()
        (self.assets / 'system32/calc.exe').unlink()
        with patch.object(win2k, 'quick_launch') as quick:
            with self.assertRaises(SystemExit) as caught:
                self.stage(light=True)
        self.assertIn('calc.exe', str(caught.exception))
        quick.assert_not_called()

    def test_media_copy_failure_on_both_stage_paths(self):
        self.create()
        copy = shutil.copyfile
        victim = self.dest / 'drive_c/windows/Media/tada.wav'
        other = self.dest / 'drive_c/windows/Media/ユートピア - Windows の起動.wav'

        def drop(source, target, **kwargs):
            if Path(target) != victim:
                return copy(source, target, **kwargs)

        for light in (True, False):
            with self.subTest(light=light):
                victim.unlink(missing_ok=True)
                with patch.object(win2k.shutil, 'copyfile', drop):
                    with self.assertRaises(SystemExit) as caught:
                        self.stage(light)
                self.assertIn(str(victim), str(caught.exception))
                self.assertTrue(other.is_file())

    def test_partial_source_media_blocks_create_and_both_stage_paths(self):
        victim = self.assets / 'media/tada.wav'
        saved = victim.read_bytes()
        victim.unlink()
        with patch.object(LocalPrefix, 'run') as wine_run:
            with self.assertRaises(SystemExit) as caught:
                self.create()
        self.assertIn(str(victim), str(caught.exception))
        wine_run.assert_not_called()
        self.assertFalse(self.dest.exists())
        victim.write_bytes(saved)
        self.create()
        victim.unlink()
        for light in (True, False):
            with self.subTest(light=light), patch.object(win2k, 'quick_launch') as quick:
                with self.assertRaises(SystemExit) as caught:
                    self.stage(light)
                self.assertIn(str(victim), str(caught.exception))
                quick.assert_not_called()

    def test_unreadable_inventory_blocks_create_and_both_stage_paths(self):
        inventory = self.assets / 'manifest.json'
        read_text = Path.read_text

        def unreadable(path, *args, **kwargs):
            if path == inventory:
                raise PermissionError('simulated inventory read denial')
            return read_text(path, *args, **kwargs)

        with patch.object(Path, 'read_text', unreadable):
            with patch.object(LocalPrefix, 'run') as wine_run:
                with self.assertRaises(SystemExit) as caught:
                    self.create()
            self.assertIn(str(inventory), str(caught.exception))
            wine_run.assert_not_called()
            self.assertFalse(self.dest.exists())
        self.create()
        for light in (True, False):
            with self.subTest(light=light), patch.object(Path, 'read_text', unreadable):
                with patch.object(win2k, 'quick_launch') as quick:
                    with self.assertRaises(SystemExit) as caught:
                        self.stage(light)
                    self.assertIn(str(inventory), str(caught.exception))
                    quick.assert_not_called()

    def test_final_source_checks_still_run(self):
        self.create()
        victim = self.assets / 'media/tada.wav'
        saved = victim.read_bytes()
        stage_components = win2k.stage_components

        def lose_source(dest, assets):
            stage_components(dest, assets)
            victim.unlink()

        for light in (True, False):
            with self.subTest(light=light):
                with patch.object(win2k, 'stage_components', lose_source):
                    with self.assertRaises(SystemExit) as caught:
                        self.stage(light)
                self.assertIn(str(victim), str(caught.exception))
                victim.write_bytes(saved)

    def test_final_inventory_check_blocks_create_records(self):
        inventory = self.assets / 'manifest.json'
        with patch.object(LocalPrefix, 'appearance', lambda prefix: inventory.unlink()):
            with self.assertRaises(SystemExit) as caught:
                self.create()
        self.assertIn(str(inventory), str(caught.exception))
        self.assertFalse((self.dest / win2k.MARKER).exists())
        self.assertFalse((self.dest / '.w2k-registry-version').exists())

    def test_missing_and_wrong_locations_for_each_category(self):
        self.create()
        for relative in (
                'win2k/w2k-explorer.exe', 'win2k/res/user32-win2k.dll',
                'windows/syswow64/access.cpl', 'windows/syswow64/shell32.dll',
                'windows/inf/intl.inf', 'windows/syswow64/Com/comexp.msc',
                'windows/welcome.exe', 'windows/Fonts/tahoma.ttf',
                'Program Files/Windows Media Player/mplayer2.exe',
                'windows/Media/tada.wav'):
            with self.subTest(relative=relative):
                victim = self.dest / 'drive_c' / relative
                wrong = self.dest / 'wrong' / victim.name
                wrong.parent.mkdir(exist_ok=True)
                victim.rename(wrong)
                with self.assertRaises(SystemExit) as caught:
                    win2k.check_assets(self.assets, self.dest)
                self.assertIn(str(victim), str(caught.exception))
                wrong.rename(victim)

    def test_directory_and_dangling_or_external_link_are_not_installed_files(self):
        self.create()
        victim = self.dest / 'drive_c/windows/syswow64/calc.exe'
        victim.unlink()
        for kind in ('directory', 'dangling', 'outside'):
            with self.subTest(kind=kind):
                if kind == 'directory':
                    victim.mkdir()
                else:
                    victim.symlink_to(self.assets / 'system32' /
                                      ('absent.exe' if kind == 'dangling' else 'calc.exe'))
                with self.assertRaises(SystemExit) as caught:
                    win2k.check_assets(self.assets, self.dest)
                self.assertIn(str(victim), str(caught.exception))
                victim.rmdir() if kind == 'directory' else victim.unlink()


class InventoryTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.assets = build_assets(self.root)
        self.inventory = self.assets / 'manifest.json'

    def test_partial_set_names_every_missing_member(self):
        names = ('tada.wav', 'ユートピア - Windows の起動.wav')
        (self.assets / 'media/unlisted.wav').write_bytes(b'optional')
        for name in names:
            (self.assets / 'media' / name).unlink()
        error = run(self.assets)
        self.assertIsNotNone(error)
        for name in names:
            self.assertIn(str(self.assets / 'media' / name), error)

    def test_inventory_membership_is_not_inferred_from_files_or_extension(self):
        document = json.loads(self.inventory.read_text())
        document += [manifest_entry('media/extra.mid'),
                     manifest_entry('optional/not-required.dll')]
        self.inventory.write_text(json.dumps(document))
        self.assertIn('media/extra.mid', run(self.assets))
        (self.assets / 'media/extra.mid').write_bytes(b'midi')
        self.assertIsNone(run(self.assets))

    def test_unusable_inventory_fails_closed_for_source_and_destination(self):
        bodies = [b'\xff', b'{', b'{}', b'null', b'"media/tada.wav"',
                  b'[]', b'[{}]', b'[1]', b'[null]',
                  b'[{"name": 1}]', b'[{"name": null}]',
                  b'[{"name": "fonts/tahoma.ttf"}]',
                  b'[{"name": "media/tada.wav"}, "x"]',
                  b'[{"name": "media/tada.wav"}, {}]']
        for entry in ('', '/media/tada.wav', '../media/tada.wav',
                      'media/../tada.wav', 'media//tada.wav', 'media/./tada.wav',
                      'media/sub/tada.wav', 'media\\tada.wav', 'Media/tada.wav',
                      'media', 'media/', 'media/evil\x00.wav', 'C:/media/tada.wav'):
            bodies.append(json.dumps(
                [manifest_entry('media/tada.wav'),
                 {'name': entry, 'source': 'x', 'sha256': '0' * 64}]).encode())
        for body in bodies:
            self.inventory.write_bytes(body)
            for dest in (None, self.root / 'prefix'):
                with self.subTest(body=body, dest=dest):
                    with self.assertRaises(SystemExit) as caught:
                        win2k.check_assets(self.assets, dest)
                    self.assertIn('Required media inventory', str(caught.exception))
                    self.assertIn(str(self.inventory), str(caught.exception))

    def test_missing_inventory_and_directory_instead_of_inventory(self):
        self.inventory.unlink()
        self.assertIn(str(self.inventory), run(self.assets))
        self.inventory.mkdir()
        self.assertIn(str(self.inventory), run(self.assets))

    def test_directory_or_broken_link_does_not_satisfy_media_member(self):
        victim = self.assets / 'media/tada.wav'
        victim.unlink()
        victim.mkdir()
        self.assertIn(str(victim), run(self.assets))
        victim.rmdir()
        victim.symlink_to(self.assets / 'absent.wav')
        self.assertIn(str(victim), run(self.assets))


if __name__ == '__main__':
    result = unittest.TextTestRunner(verbosity=2).run(
        unittest.defaultTestLoader.loadTestsFromModule(sys.modules[__name__]))
    sys.exit(0 if all(checks) and result.wasSuccessful() else 1)
