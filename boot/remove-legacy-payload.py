"""Remove the old separate Win4Wine archive from a Fedora GRUB/BLS entry."""

import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


ARTWORK = '/.local/win4wine/artwork.img'


def main():
    kernel_path, backup = sys.argv[1:]
    info = subprocess.check_output(['grubby', '--info=DEFAULT'], text=True)
    ident = re.search(r'^id="([a-zA-Z0-9._+-]+)"$', info, re.MULTILINE)
    kernel = re.search(r'^kernel="/boot/(?:boot/)?(vmlinuz-[a-zA-Z0-9._+-]+)"$', info, re.MULTILINE)
    if not ident or not kernel or kernel[1] != Path(kernel_path).name or 'rescue' in kernel[1]:
        raise SystemExit('Could not identify a regular Fedora GRUB/BLS entry')
    entry = Path('/boot/loader/entries', f'{ident[1]}.conf')
    original = entry.read_text()
    if not any(line.split() in (['linux', f'/{kernel[1]}'], ['linux', f'/boot/{kernel[1]}'])
               for line in original.splitlines()):
        raise SystemExit('The Fedora boot entry points to another kernel')
    updated = ''.join(line for line in original.splitlines(keepends=True)
                      if line.split() != ['initrd', ARTWORK])
    if updated == original:
        return
    shutil.copy2(entry, Path(backup) / entry.name)
    with tempfile.NamedTemporaryFile(dir=entry.parent, delete=False) as staged:
        temporary = Path(staged.name)
        try:
            staged.write(updated.encode())
            staged.flush()
            shutil.copystat(entry, temporary)
            os.replace(temporary, entry)
        finally:
            temporary.unlink(missing_ok=True)


if __name__ == '__main__':
    main()
