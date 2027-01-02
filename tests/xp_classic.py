#!/usr/bin/python3
"""XP's boot screens, from synthetic resource files
(tests/lib/fake_xp.py): no Windows files are needed.

  tests/xp_classic.py      after bridge-wm/build.sh
"""
import os
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(root / 'tests/lib'))
import fake_xp  # noqa: E402

programs = Path(os.environ.get('WIN4WINE_TEST_BRIDGE', root / '.local/bridge'))


def run(*command, **options):
    return subprocess.run([str(c) for c in command], capture_output=True, text=True, timeout=60, **options)


def png_size(path):
    header = path.read_bytes()[:24]
    assert header[:8] == b'\x89PNG\r\n\x1a\n', path
    return struct.unpack('>II', header[16:24])


with tempfile.TemporaryDirectory() as temporary:
    work = Path(temporary)
    for black in (False, True):
        kernel, out = work / f'ntoskrnl-{black}.exe', work / f'boot-{black}'
        fake_xp.ntoskrnl(kernel, black)
        done = run(programs / 'boot-art', kernel, out)
        assert done.returncode == 0, done.stderr
        assert png_size(out / 'background.png') == (640, 480)
        assert sorted(p.name for p in out.glob('bar-*.png')) == [f'bar-{i:02d}.png' for i in range(18)]
        assert png_size(out / 'bar-00.png') == (118, 9)
    # The borrowed colors give the same picture as the bitmap's own.
    for name in ('background.png', 'bar-05.png'):
        assert (work / 'boot-False' / name).read_bytes() == (work / 'boot-True' / name).read_bytes(), name

    # No bitmap has colors: a single table in the data is used, of many the first that suits
    # the logo; when none does, the user picks one.
    kernel = work / 'one.exe'
    fake_xp.ntoskrnl(kernel, data_tables=1)
    done = run(programs / 'boot-art', kernel, work / 'one')
    assert done.returncode == 0, done.stderr
    kernel = work / 'many.exe'
    fake_xp.ntoskrnl(kernel, data_tables=100, screen_at=80)
    done = run(programs / 'boot-art', kernel, work / 'many')
    assert done.returncode == 0 and 'of 100 possible' in done.stdout, done
    assert (work / 'many/background.png').read_bytes() == (work / 'one/background.png').read_bytes()
    kernel = work / 'unsuitable.exe'
    fake_xp.ntoskrnl(kernel, data_tables=3, screen_at=None)
    done = run(programs / 'boot-art', kernel, work / 'unsuitable')
    assert done.returncode == 1 and '3 possible' in done.stderr and '--boot-palettes' in done.stderr, done.stderr
    kernel = work / 'three.exe'
    fake_xp.ntoskrnl(kernel, data_tables=3)
    done = run(programs / 'boot-art', '--palettes', kernel, work / 'previews')
    assert done.returncode == 0 and len(done.stdout.split()) == 3, done
    offset = done.stdout.split()[0].removeprefix('palette-').removesuffix('.png')
    done = run(programs / 'boot-art', '--palette', offset, kernel, work / 'picked')
    assert done.returncode == 0, done.stderr
    assert (work / 'picked/background.png').read_bytes() == (work / 'one/background.png').read_bytes()

    other = work / 'other.dll'
    fake_xp.pe(other, {(6, 1): bytes(32)})
    done = run(programs / 'boot-art', other, work / 'none')
    assert done.returncode == 1 and 'no bitmap' in done.stderr, done.stderr

print('ok')
