"""Validate and stage artwork prepared from local Windows 2000 media."""

import argparse
from pathlib import Path

ARTWORK = ('art-top.png', 'art-bot.png', 'band.png', 'block.png', 'mark.png', 'wave.png')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('artwork', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    source, output = args.artwork.resolve(), args.output.resolve()
    if not {'.local', 'localres'}.intersection(source.parts) or '.local' not in output.parts:
        parser.error('keep the artwork under localres/ or .local/')
    images = [(name, (source / name).read_bytes()) for name in ARTWORK]
    if any(not data.startswith(b'\x89PNG\r\n\x1a\n') for _, data in images):
        parser.error('the artwork must be PNG')
    output.mkdir(parents=True, exist_ok=True)
    for name, data in images:
        (output / name).write_bytes(data)


if __name__ == '__main__':
    main()
