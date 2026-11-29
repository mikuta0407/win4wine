"""Prepare local splash art from a Windows 2000 ISO or a supplied NT kernel."""

import argparse
import io
from pathlib import Path
import subprocess
import sys
import tempfile

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'greeter'))
from xpres import Resources


# UP, MP and PAE names used by NT 5.0 setup and updates.
KERNEL_NAMES = ('ntoskrnl', 'ntkrnlmp', 'ntkrnlpa', 'ntkrpamp')
KERNEL_FILES = tuple(f'{stem}.{suffix}' for stem in KERNEL_NAMES for suffix in ('exe', 'ex_'))


def archive_kernel(package, scratch):
    listing = subprocess.check_output(['7z', 'l', '-slt', '-ba', '--', str(package)],
                                      text=True, errors='replace')
    matches = {}
    for line in listing.splitlines():
        if line.startswith('Path = '):
            member = line[7:]
            name = member.replace('\\', '/').rsplit('/', 1)[-1].lower()
            if name in KERNEL_FILES:
                matches.setdefault(name, []).append(member)
    for name in KERNEL_FILES:
        members = matches.get(name, ())
        if not members:
            continue
        if len(members) != 1:
            raise ValueError(f'multiple {name} files found; supply the intended kernel file')
        target = scratch / name
        with target.open('wb') as stream:
            subprocess.run(['7z', 'x', '-so', '-spd', '--', str(package), members[0]],
                           stdout=stream, check=True)
        return target
    raise ValueError('no Windows 2000 kernel found in the package; supply an expanded ntoskrnl.exe')


def bitmap(source, scratch):
    if source.name.lower() not in KERNEL_FILES:
        source = archive_kernel(source, scratch)
    if source.suffix.lower() == '.ex_':
        subprocess.run(['cabextract', '-q', '-d', str(scratch), str(source)], check=True)
        expanded = [path for path in scratch.iterdir()
                    if path.name.lower() == source.stem.lower() + '.exe' and path.is_file()]
        if len(expanded) != 1:
            raise ValueError('the compressed file did not yield one kernel executable')
        source = expanded[0]
    return Image.open(io.BytesIO(Resources(source).bitmap(1))).convert('RGB')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path, help='local ISO, Extended Kernel installer/archive, or kernel file')
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    output = args.output.resolve()
    if '.local' not in output.parts and 'localres' not in output.parts:
        parser.error('choose an output directory beneath .local/ or localres/')
    output.mkdir(parents=True, exist_ok=True)
    try:
        with tempfile.TemporaryDirectory(dir=output) as stage:
            art = bitmap(args.source.resolve(strict=True), Path(stage))
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.error(str(error))
    if art.size != (640, 480):
        parser.error('expected the 640×480 Windows 2000 startup bitmap')
    top = art.crop((0, 0, 640, 416))
    mark = top.crop((510, 0, 640, 42))
    ImageDraw.Draw(top).rectangle((510, 0, 639, 41), fill=art.getpixel((0, 0)))
    top.save(output / 'art-top.png')
    mark.save(output / 'mark.png')
    art.crop((0, 416, 640, 480)).save(output / 'art-bot.png')
    art.crop((0, 416, 1, 480)).save(output / 'band.png')
    art.crop((0, 416, 640, 426)).save(output / 'wave.png')
    Image.new('RGB', (8, 8), (0, 40, 159)).save(output / 'block.png')


if __name__ == '__main__':
    main()
