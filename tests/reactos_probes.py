#!/usr/bin/env python3
"""Run the probes (tests/*.c) that must pass in a ReactOS shell session.

    tests/reactos_probes.py CONFIG [NAME...]

Run on the display of a session that session/supervisor.c --config CONFIG
started (session.json "shell": "reactos"); build the probes first
(tests/build.sh). A probe passes with exit code 0, a PASS and no FAIL. Not in the
list: those for another shell's look or medium, those that want arguments, and
those that only print values to compare with Windows."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
PROBES = '''
caption-ncactivate clip-exit com-server-start computer-name console-scroll cursor-while-drawing direct-drawing
expand-paths find-file-names foreign-child foreign-icons halftone-clip listview-positions menu-owner-draw
minimized-menu mono-advance msi-descriptor nc-context-menu ncm-frames no-redraw notify-icon
ole-clipboard-thread open-folders os-edition print-window richedit-repaint setupapi-delreg shell-counters
shown-file-system shreg-set-path size-grip size-move-snap stretch-centres suspend-while-calling
system-menu system-menu-hook text-vcenter transparent-shrink ui-state uniscribe-thread windows-folder-comctl32
'''.split()
parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument('config', type=Path)
parser.add_argument('names', nargs='*', metavar='NAME', default=PROBES)
args = parser.parse_args()
config = json.loads(args.config.read_text())
env = dict(os.environ, WINEPREFIX=config['prefix'], WINEDEBUG='-all', WIN4WINE_EXTERNAL_SHELL='1',
           WIN4WINE_FOLDER_SHELL=r'C:\ros\ros-explorer.exe')
failed = []
for name in args.names:
    start = time.monotonic()
    try:
        run = subprocess.run([config['wine'], str(ROOT / f'.local/bridge/{name}-test.exe')], env=env, timeout=90,
                             stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        code, output = run.returncode, run.stdout.decode(errors='replace')
    except subprocess.TimeoutExpired as error:
        code, output = 'no end', (error.stdout or b'').decode(errors='replace')
    passed = code == 0 and 'PASS' in output and not re.search(r'^FAIL', output, re.M)
    print(f'{"ok    " if passed else "FAILED"}  {name} ({time.monotonic() - start:.1f} s)', flush=True)
    if not passed:
        failed.append(name)
        print(f'        exit code {code}', *output.splitlines(), sep='\n        ', flush=True)
print(f'{len(args.names) - len(failed)} of {len(args.names)} passed' + (f', failed: {" ".join(failed)}' if failed else ''))
raise SystemExit(bool(failed))
