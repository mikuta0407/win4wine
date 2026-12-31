#!/usr/bin/env python3
"""Two programs that ask a Linux helper at the same time each get their own
answer (xp-explorer/helpers/linuxhelper.h, tests/helper-requests.c).

    tests/helper_requests.py [--wine WINE]

WINE is .local/wine-install/bin/wine without it. It makes a prefix of its own
in .local and needs Xvfb, mingw-w64 and /run/user/UID.
"""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
HELPER = '''#!/bin/sh
# Reads the request, which goes at once, and answers with its value.
request=$(cat "$1"); rm -f "$1"
result=$(printf '%s\\n' "$request" | sed -n 's/^result=//p')
sleep 0.1
printf 'ok\\n%s\\n' "$(printf '%s\\n' "$request" | grep '^value=')" > "$result.new"
mv "$result.new" "$result"
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--wine', type=Path, default=ROOT / '.local/wine-install/bin/wine')
    wine = parser.parse_args().wine.resolve()
    with tempfile.TemporaryDirectory(prefix='helper-requests-', dir=ROOT / '.local') as directory:
        base = Path(directory)
        program = base / 'helper-requests-test.exe'
        subprocess.run(['i686-w64-mingw32-gcc', '-std=gnu11', '-O2', '-municode', '-D__USE_MINGW_ANSI_STDIO=0',
                        f'-I{os.environ.get("WIN4WINE_HELPER_HEADER", ROOT / "xp-explorer/helpers")}',
                        str(ROOT / 'tests/helper-requests.c'), '-o', str(program)], check=True)
        helper = base / 'test-helper'
        helper.write_text(HELPER)
        helper.chmod(0o755)
        read_fd, write_fd = os.pipe()
        xvfb = subprocess.Popen(['Xvfb', '-displayfd', str(write_fd), '-nolisten', 'tcp'], pass_fds=(write_fd,),
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.close(write_fd)
        with os.fdopen(read_fd) as number:
            display = ':' + number.readline().strip()
        env = {**os.environ, 'WINEPREFIX': str(base / 'prefix'), 'WINEDEBUG': '-all', 'DISPLAY': display,
               'WINEDLLOVERRIDES': 'mscoree,mshtml=;winemenubuilder.exe=d'}
        try:
            subprocess.run([wine, 'wineboot', '-i'], env=env, check=True, timeout=300, stdout=subprocess.DEVNULL,
                           stderr=subprocess.DEVNULL)
            status = subprocess.run([wine, program], env=env, timeout=120).returncode
        finally:
            subprocess.run([wine.with_name('wineserver'), '-k'], env=env)
            subprocess.run([wine.with_name('wineserver'), '-w'], env=env)
            xvfb.terminate()
            xvfb.wait()
    raise SystemExit(status != 0)


if __name__ == '__main__':
    main()
