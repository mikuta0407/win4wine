"""Create Win4Wine's original progress artwork without external assets."""

import math
from pathlib import Path
import struct
import sys
import zlib


def png(path, width, height, pixels):
    def chunk(kind, data):
        return (struct.pack('>I', len(data)) + kind + data +
                struct.pack('>I', zlib.crc32(kind + data)))
    stride = 4 * width
    rows = b''.join(b'\0' + pixels[i:i + stride] for i in range(0, len(pixels), stride))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' +
                     chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 6, 0, 0, 0)) +
                     chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


if __name__ == '__main__':
    out = Path(sys.argv[1])
    for name, size, colour in (
        ('fallback-block', (10, 10), (45, 102, 161, 255)),
        ('track', (10, 10), (216, 225, 232, 255)),
        ('fallback-band', (1, 1), (35, 60, 86, 255)),
    ):
        png(out / f'{name}.png', *size, bytes(colour) * math.prod(size))
    wave = bytearray()
    for y in range(21):
        for x in range(640):
            crest = 9 + 7 * math.cos(2 * math.pi * x / 640)
            opacity = round(140 * max(0, min(1, y + 1 - crest)))
            wave.extend((95, 160, 208, opacity))
    png(out / 'fallback-wave.png', 640, 21, wave)
