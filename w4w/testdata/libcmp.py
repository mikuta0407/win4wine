#!/usr/bin/env python3
"""Prints what the Python modules' library functions return, in the format of
testdata/libcmp/main.go, so that `diff` compares them with the Go port:

  python3 w4w/testdata/libcmp.py CASE ARG... > py.txt
  go run ./testdata/libcmp CASE ARG... > go.txt     (in w4w/)
"""
import hashlib
import json
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# Inserted in turn at the front: extract/ comes first, so `media` is
# extract/media.py (xp-explorer/scripts/media.py is checked with its CLI).
for d in ('xp-explorer/scripts', 'prefix', 'extract'):
    sys.path.insert(0, str(ROOT / d))


def out(text):
    sys.stdout.buffer.write(text.encode('utf-8', 'surrogatepass'))


def main(case, *args):
    if case == 'resource-ids':
        import media
        out(json.dumps(media.resource_ids(args[0], int(args[1]))) + '\n')
    elif case == 'string-table':
        import media
        table = media.string_table(args[0])
        for k in sorted(table):
            out(f'{k}\t{table[k]!r}\n')
    elif case == 'payloads':
        import media
        for name, data in media.resource_payloads(args[0], int(args[1]), int(args[2], 0)):
            out(f'{name!r}\t{len(data)}\t{hashlib.sha256(data).hexdigest()}\n')
    elif case == 'languages':
        import media
        out(json.dumps(media.resource_languages(args[0], int(args[1]))) + '\n')
    elif case == 'reginst':
        import xpreg
        out(xpreg.reginst(args[0], *args[1:]))
    elif case == 'hive-entries':
        # FILE ROOT PREFIXES(|-separated) [INSTALL(|-separated)]
        import xpreg
        install = tuple(args[3].split('|')) if len(args) > 3 and args[3] else None
        extra = {'10': r'C:\windows', '11': r'C:\windows\system32'}
        out(xpreg.hive_entries(xpreg.read_inf(args[0]), args[1], tuple(args[2].split('|')), extra=extra,
                               install=install, renames=(('iexplore.exe', 'xp-iexplore.exe'),),
                               exclude=(r'Software\Microsoft\Windows\CurrentVersion\Run',)))
    elif case == 'hive-entries-reginst':
        # DLL ROOT PREFIXES ENCODING
        import xpreg
        text = xpreg.reginst(args[0], args[3])
        out(xpreg.hive_entries(text, args[1], tuple(args[2].split('|')), extra={'_SYS_MOD_PATH': r'C:\x\y.dll'}))
    elif case == 'convert':
        import xpreg
        keys = xpreg.convert(xpreg.reginst(args[0]), Path(args[0]).name, args[1].split(','),
                             renames=(('shell32.dll', 'xpshell.dll'),))
        for k, v in keys.items():
            out(f'[{k}]\n' + ''.join(x + '\n' for x in v))
    elif case == 'hive-export':
        # HIVE SOURCE TARGET RECURSE
        import hive
        h = hive.Hive(args[0])
        lines = []
        hive.export(h, args[1], args[2], lines, skip_keys={'enum'}, skip_values={'start'},
                    recurse=args[3] == '1',
                    value=lambda key, name, kind, data: (kind, data[::-1]) if kind == 3 else (kind, data))
        out('\n'.join(lines) + '\n')
    elif case == 'manifests':
        # ICONSDLL|- RUNTIME(0/1) MANIFEST...
        import manifests
        import media
        icons = None
        if args[0] != '-':
            icons = {Path(p).name.lower(): media.resource_ids(p, 14) for p in args[0].split('|')}
        runtime = dict(manifests.RUNTIME, **{'runtime.system32': r'C:\windows\syswow64'}) if args[1] == '1' else None
        text, missing = manifests.convert(args[2:], icons, runtime)
        out(text)
        out(json.dumps(missing) + '\n')
    elif case == 'components':
        # ASSETS PREFIX
        import xp_components
        copies, infs, items = xp_components.plan(Path(args[0]), Path(args[1]), 'someone')
        for path, targets in copies:
            out(f'{path} -> {[str(t) for t in targets]}\n')
        for item in items:
            out(json.dumps({k: (list(v) if isinstance(v, tuple) else v) for k, v in sorted(item.items())},
                           ensure_ascii=False) + '\n')
        out(xp_components.links_input(items))
        for text in xp_components.registry(infs, 'someone'):
            out(text)
        out(xp_components.overrides())
        out(xp_components.midi_registry())
        out(json.dumps(xp_components.source_files(infs)) + '\n')
        out(str(xp_components.templates(Path(args[1]), 'someone')) + '\n')
    elif case == 'components-install':
        # ASSETS PREFIX: installs into PREFIX, prints the calls and the files
        import xp_components
        calls = []
        xp_components.install(Path(args[0]), Path(args[1]), 'someone', lambda t: calls.append('regedit ' + t),
                              lambda t: calls.append('links ' + t), lambda t: calls.append('register ' + t))
        for c in calls:
            out(c + '\n')
        for d, dirs, files in sorted(os.walk(args[1])):
            for f in sorted(files):
                p = os.path.join(d, f)
                out(f'{p} {hashlib.sha256(open(p, "rb").read()).hexdigest()}\n')
            for f in sorted(dirs):
                out(os.path.join(d, f) + '/\n')
    elif case == 'samefile':
        # OP...: use:DIR, same:A:B, save
        import samefile
        for op in args:
            kind, _, rest = op.partition(':')
            if kind == 'use':
                samefile.use(Path(rest))
            elif kind == 'same':
                a, b = rest.split(':')
                out(f'{samefile.same(Path(a), Path(b))}\n')
            elif kind == 'save':
                samefile.save()
        samefile.save()
    elif case == 'network':
        # TRAY [win2k]
        import xp_network
        components = xp_network.WIN2K_COMPONENTS if args[1:] == ('win2k',) else xp_network.COMPONENTS
        out(repr(xp_network.registry(args[0], components)) + '\n')
    elif case == 'registry':
        # LANGUAGE EXISTS(0/1)
        import registry
        calls = []
        registry.install(lambda *a: calls.append(registry.shell_view(a)), lambda k, n: args[1] == '1', args[0])
        registry.install_classic_fonts(lambda *a: calls.append(registry.shell_view(a)), lambda k, n: args[1] == '1', args[0])
        for c in calls:
            out(json.dumps(list(c), ensure_ascii=False) + '\n')
        out(json.dumps(registry.font_profile_defaults()) + '\n')
        out(json.dumps(list(registry.shell_view(('reg', 'add', 'x', '/reg:64')))) + '\n')
        out(json.dumps(list(registry.shell_view(('wineboot', '-u')))) + '\n')
    elif case == 'fields':
        import xpreg
        import xp_components
        import xp_network
        for line in Path(args[0]).read_text(encoding='latin-1').splitlines():
            out(json.dumps([xpreg.fields(line), xp_components.fields(line), xp_network.fields(line),
                            xp_components.strip(line)]) + '\n')
    else:
        raise SystemExit(f'unknown case {case}')


if __name__ == '__main__':
    try:
        main(*sys.argv[1:])
    except Exception as e:
        sys.stderr.write(f'error: {type(e).__name__}: {e}\n')
        sys.exit(1)
