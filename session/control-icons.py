"""Generate the Control Panel icon resources for the bridge build."""

from io import BytesIO
from pathlib import Path
import struct
import sys


COLOURS = {
    'k': (40, 45, 55), 'g': (139, 149, 159), 'w': (246, 248, 251),
    'b': (42, 103, 164), 'l': (125, 187, 228), 'r': (131, 26, 55),
    'p': (200, 62, 93),
}
ICONS = {
    'settings': (
        '................', '....kkkkkkkk....', '....kwwwwwwk....', '....kwwwwwwk....',
        '....kppppppk....', '....kprrrrpk....', '....krrrrrrk....', '.....krrrrk.....',
        '......kkkk......', '.......kk.......', '.......kk.......', '.......kk.......',
        '......kwgk......', '.....kwwggk.....', '.....kkkkkk.....', '................',
    ),
    'network': (
        '................', '.kkkkkk.........', '.kllllk.........', '.kbbbbk.........',
        '.kkkkkk.........', '...kk...........', '...kkkk.........', '......k.........',
        '......kkk.......', '........k.......', '........kkkkkkk.', '........klllllk.',
        '........kbbbbbk.', '........kkkkkkk.', '..........kkk...', '................',
    ),
}


def image(rows, size):
    pixels = []
    mask = []
    for y in reversed(range(size)):
        bits = 0
        for x in range(size):
            colour = COLOURS.get(rows[y * 16 // size][x * 16 // size])
            r, g, b = colour or (0, 0, 0)
            pixels.extend((b, g, r, 255 if colour else 0))
            bits = (bits << 1) | (not colour)
        # Each AND-mask scanline is aligned to a DWORD.
        stride = ((size + 31) // 32) * 4
        mask.append((bits << (stride * 8 - size)).to_bytes(stride, 'big'))
    header = struct.pack('<IiiHHIIiiII', 40, size, size * 2, 1, 32, 0, 0, 0, 0, 0, 0)
    return header + bytes(pixels) + b''.join(mask)


def icon(rows):
    sizes = (16, 32, 48)
    images = [image(rows, size) for size in sizes]
    offset = 6 + 16 * len(images)
    entries = []
    for size, data in zip(sizes, images):
        entries.append(struct.pack('<BBBBHHII', size, size, 0, 0, 1, 32, len(data), offset))
        offset += len(data)
    return struct.pack('<HHH', 0, 1, len(images)) + b''.join(entries + images)


def wine_logo(winecfg, destination):
    from PIL import BmpImagePlugin, Image

    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'greeter'))
    from xpres import Resources

    # Wine's programs/winecfg/winecfg.rc assigns IDI_LOGO (102) to logo.ico.
    # The 16-colour frame is the artwork used by the completed Win2k applet.
    resources = Resources(winecfg)
    group = resources.find(14, 102)
    if not group:
        raise ValueError(f'Wine logo resource is missing in {winecfg}')
    frame_id = next((entry[-1] for entry in struct.iter_unpack('<BBBBHHIH', group[6:]) if entry[5] == 4), None)
    dib = resources.find(3, frame_id) if frame_id is not None else None
    if not dib:
        raise ValueError(f'Wine logo has no 16-colour frame in {winecfg}')

    # The DIB header counts both the image and its mask in its height.
    height = struct.unpack_from('<i', dib, 8)[0] // 2
    bitmap = dib[:8] + struct.pack('<i', height) + dib[12:]
    artwork = BmpImagePlugin.DibImageFile(BytesIO(bitmap)).convert('RGBA')
    frames = []
    for size in (16, 20, 24, 32, 48, 64, 128, 256):
        width = round(artwork.width * size / artwork.height)
        frame = Image.new('RGBA', (size, size))
        frame.paste(artwork.resize((width, size), Image.Resampling.LANCZOS), ((size - width) // 2, 0))
        frames.append(frame)
    frames[-1].save(destination, format='ICO', bitmap_format='bmp',
                    sizes=[frame.size for frame in frames], append_images=frames[:-1])


if __name__ == '__main__':
    destination = Path(sys.argv[1])
    (destination / 'win4wine-network.ico').write_bytes(icon(ICONS['network']))
    settings = destination / 'win4wine-settings.ico'
    if len(sys.argv) > 2:
        wine_logo(Path(sys.argv[2]), settings)
    elif not settings.exists():
        settings.write_bytes(icon(ICONS['settings']))
