#!/usr/bin/python3
"""XP's classic logon and the boot screens (also Windows 2000's and 7's), from synthetic resource files
(tests/lib/fake_xp.py): no Windows files are needed.

  tests/xp_classic.py      after bridge-wm/build.sh
"""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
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


def pixels(path):
    """The rows of an 8 bit RGB PNG file."""
    data, at, packed = path.read_bytes(), 8, b''
    width, height, depth, kind = struct.unpack('>IIBB', data[16:26])
    assert (depth, kind) == (8, 2), path
    while at < len(data):
        size = int.from_bytes(data[at:at + 4], 'big')
        if data[at + 4:at + 8] == b'IDAT':
            packed += data[at + 8:at + 8 + size]
        at += size + 12
    raw, rows, above = zlib.decompress(packed), [], bytes(width * 3)
    for y in range(height):
        method, *line = raw[y * (width * 3 + 1):(y + 1) * (width * 3 + 1)]
        for i in range(width * 3):
            left, up, corner = (line[i - 3], above[i], above[i - 3]) if i > 2 else (0, above[i], 0)
            guess = left + up - corner
            paeth = min((left, up, corner), key=lambda v: abs(guess - v))
            line[i] = (line[i] + (0, left, up, (left + up) // 2, paeth)[method]) & 255
        rows.append(bytes(line))
        above = rows[-1]
    return rows


with tempfile.TemporaryDirectory() as temporary:
    work = Path(temporary)
    assets = work / 'assets'
    fake_xp.classic_assets(assets)
    environment = dict(os.environ, XDG_CACHE_HOME=str(work / 'cache'))

    for page in ('logon', 'locked', 'unlock', 'shutdown', 'status'):
        out = work / f'{page}.png'
        state = '{"page":"%s","user":"alex","message":"Please wait"}' % page
        done = run(programs / 'w2k-render', assets, 'xp', out, '800x600', state, env=environment)
        assert done.returncode == 0, (page, done.stderr)
        assert png_size(out) == (800, 600), page

    # While the password is checked the fields are grey, not white (seen on XP SP3).
    white = []
    for checking in (False, True):
        out = work / 'checking.png'
        done = run(programs / 'w2k-render', assets, 'xp', out, '800x600',
                   json.dumps({'page': 'logon', 'user': 'alex', 'authenticating': checking}), env=environment)
        assert done.returncode == 0, done.stderr
        below = json.loads(done.stdout)['client'][1] + 93   # the banner's height
        white.append(sum(bytes([255] * 3 * 100) in row for row in pixels(out)[below:]))
    assert white[0] - white[1] > 10, white   # the frame has a white line of its own

    # "Press Ctrl-Alt-Delete": only the template's lower half, moved up to the banner, is shown.
    out = work / 'welcome.png'
    done = run(programs / 'w2k-render', assets, 'xp', out, '800x600', '{"page":"welcome"}', env=environment)
    assert done.returncode == 0, done.stderr
    shown = json.loads(done.stdout)
    # 274 x 126 units and the banner, less the locked half's 68, in the classic scheme's frame.
    assert shown['base'] == [6, 13] and shown['outer'][2:] == [417, 212], shown

    # The caption's close button: Shut Down and Log Off have it (not XP's Change Password: seen on SP3).
    for language, pages in (('xp', {'shutdown', 'logoff'}), ('en', {'shutdown', 'logoff'})):
        for page in ('shutdown', 'logoff', 'password'):
            state = {'page': page}
            done = run(programs / 'w2k-render', assets, language, work / 'close.png', '800x600', json.dumps(state),
                       env=environment)
            assert done.returncode == 0, (language, page, done.stderr)
            x, y, w, _ = json.loads(done.stdout)['outer']
            state['points'] = [[x + w - 12, y + 12]]
            done = run(programs / 'w2k-render', assets, language, work / 'close.png', '800x600', json.dumps(state),
                       env=environment)
            assert json.loads(done.stdout)['hits'] == [2 if page in pages else 0], (language, page, done.stdout)

    # A dialog wider than the banner (413 pixels), as in Japanese: the banner is in its middle, in its own color.
    wide = work / 'wide'
    fake_xp.classic_assets(wide)
    fake_xp.msgina(wide / 'system32/msgina.dll', 340, (98, 134, 225))
    out = work / 'wide.png'
    done = run(programs / 'w2k-render', wide, 'xp', out, '800x600', '{"page":"logon"}', env=environment)
    assert done.returncode == 0, done.stderr
    x, y = json.loads(done.stdout)['client']
    row = pixels(out)[y + 40]
    row = [tuple(row[(x + i) * 3:(x + i) * 3 + 3]) for i in range(510)]
    assert row == [(0, 51, 153) if 48 + 20 < i < 48 + 300 else (98, 134, 225) for i in range(510)], row

    for word in ('logoff', 'saving', 'shutdown'):
        out = work / f'splash-{word}.png'
        done = run(programs / 'w2k-splash', 'logoff', '--xp', '--assets', assets, '--render', out,
                   '--size', '800x600', '--word', word, env=environment)
        assert done.returncode == 0, (word, done.stderr)
        assert png_size(out) == (800, 600)

    # A dialog that is partly off the screen has the same moving strip: here both its ends are, as the
    # screen is narrower than the dialog, whose middle is at the same place in the wider one.
    for phase in (0, 120, 300):
        shown = []
        for width in (500, 300):
            out = work / f'strip-{width}.png'
            done = run(programs / 'w2k-splash', 'logoff', '--xp', '--assets', assets, '--render', out,
                       '--size', f'{width}x240', '--word', 'shutdown', '--phase', phase, env=environment)
            assert done.returncode == 0, (phase, width, done.stderr)
            shown.append(pixels(out))
        assert [row[100 * 3:400 * 3] for row in shown[0]] == shown[1], phase

    for state in ('locked', 'unlock', 'wrong'):
        out = work / f'lock-{state}.png'
        done = run(programs / 'shell-lock', '--shell', 'xp', '--assets', assets, '--render', out,
                   '--state', state, env=environment)
        assert done.returncode == 0, (state, done.stderr)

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

    done = run(programs / 'boot-art', assets / 'system32/msgina.dll', work / 'none')
    assert done.returncode == 1 and 'no bitmap' in done.stderr, done.stderr

    # Windows 2000's: the screen, its band (rows 416 to 425) and a cell of the bar, in the band's first color.
    kernel, out = work / 'win2k.exe', work / 'win2k'
    fake_xp.ntoskrnl_win2k(kernel)
    out.mkdir()
    done = run(programs / 'boot-art', '--win2k', '--prefix', 'win2k-', kernel, out)
    assert done.returncode == 0, done.stderr
    assert sorted(p.name for p in out.iterdir()) == ['win2k-background.png', 'win2k-band.png', 'win2k-cell.png']
    screen, band, cell = (pixels(out / f'win2k-{name}.png') for name in ('background', 'band', 'cell'))
    assert (len(screen), len(screen[0])) == (480, 640 * 3)
    assert band == screen[416:426]
    assert band[0][:3] != screen[415][:3] and band[0][:3] != band[0][200 * 3:201 * 3]
    assert cell == [band[0][:3] * 8] * 8
    fake_xp.ntoskrnl_win2k(kernel, 800)
    done = run(programs / 'boot-art', '--win2k', kernel, work / 'wide-screen')
    assert done.returncode == 1 and "not Windows 2000's boot screen" in done.stderr, done.stderr

    # Windows 7's: the 105 pictures cut apart, and the two lines of text on black.
    seven, out = work / 'assets-win7', work / 'win7'
    fake_xp.win7_boot(seven)
    done = run(programs / 'boot-art', '--win7', '--prefix', 'win7-', seven, out)
    assert done.returncode == 0, done.stderr
    frames = [f'win7-frame-{i:02d}.png' for i in range(105)]
    assert sorted(p.name for p in out.iterdir()) == sorted(frames + ['win7-background.png'])
    for i in (0, 1, 60, 104):
        frame = pixels(out / frames[i])
        assert (len(frame), len(frame[0])) == (200, 200 * 3), i
        assert frame[:10] == [b'\xff' * 600] * 10, i
        assert frame[10:] == [bytes((0, 0, 255)) * 10 + bytes((2 * i, 255 - i, 7)) * 190] * 190, i
    screen = pixels(out / 'win7-background.png')
    assert (len(screen), len(screen[0])) == (768, 1024 * 3)
    # "Starting Windows" in white at baseline 543, the copyright line in gray at 731, nothing else.
    lit = [y for y, row in enumerate(screen) if any(row)]
    assert lit and all(515 <= y < 552 or 715 <= y < 736 for y in lit), lit
    assert max(map(max, screen[515:552])) == 255 and max(map(max, screen[715:736])) == 127

    def win7(name):
        done = run(programs / 'boot-art', '--win7', seven, work / name)
        return done, work / name / 'background.png'

    # The text is message 9016: the same when it stands alone, another with another text.
    mui = seven / 'boot/winload.exe.mui'
    fake_xp.winload_mui(mui, (9016, ['Test system starting']))
    done, alone = win7('alone')
    assert done.returncode == 0 and alone.read_bytes() == (out / 'win7-background.png').read_bytes(), done.stderr
    # A character that Segoe UI lacks (here a font without Hebrew): all of that line in Meiryo.
    fake_xp.winload_mui(mui, (9016, ['Test \u05d0']))
    done, whole = win7('whole')
    assert done.returncode == 0, done.stderr
    shutil.copy(fake_xp.FONT, seven / 'fonts/meiryo.ttc')
    shutil.copy(Path(fake_xp.FONT).with_name('DejaVuSansMono.ttf'), seven / 'fonts/segoeui.ttf')
    done, fallback = win7('fallback')
    assert done.returncode == 0, done.stderr
    assert pixels(fallback)[515:552] == pixels(whole)[515:552]
    (seven / 'fonts/meiryo.ttc').unlink()
    done, _ = win7('no-font')
    assert done.returncode == 1 and 'no font' in done.stderr, done.stderr
    mui.unlink()
    done, _ = win7('no-text')
    assert done.returncode == 1 and 'no text for the boot screen' in done.stderr, done.stderr
    fake_xp.activity(seven / 'boot/activity.bmp', 104)
    done, _ = win7('short')
    assert done.returncode == 1 and "not the 105 pictures" in done.stderr, done.stderr

    # --prefix goes before XP's names too.
    done = run(programs / 'boot-art', '--prefix', 'xp-', work / 'ntoskrnl-False.exe', work / 'prefixed')
    assert done.returncode == 0, done.stderr
    assert (work / 'prefixed/xp-background.png').read_bytes() == (work / 'boot-False/background.png').read_bytes()
    assert len(list((work / 'prefixed').glob('xp-bar-*.png'))) == 18

print('ok')
