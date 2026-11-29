#!/usr/bin/env python3
"""H64 class-key planting checks for win2k.py: the CLASS_KEYS table
holds the reference install's Icon / Installer32 / EnumPropPages32
values, every module it names is staged or a named gap, and
class_keys() plants exactly the missing values (never overwriting
an existing one) through the same reg helper registrations() uses.

Run: python3 -B tests/test-classkeys.py (fixtures are temporary
directories; the fake wine answers reg query from a state file
named by W2K_FAKE_STATE and logs reg add calls to W2K_FAKE_LOG).
"""
import hashlib
import json
import os
import re
import sys
import tempfile
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'prefix'))
import win2k

checks = []


def check(name, cond):
    print(('PASS' if cond else 'FAIL'), name)
    checks.append(cond)


FAKE_WINE = '''#!/usr/bin/env python3
"""Answer `reg query` from a JSON state file, log `reg add` calls."""
import json
import os
import sys
from pathlib import Path

state_path = Path(os.environ['W2K_FAKE_STATE'])
log_path = Path(os.environ['W2K_FAKE_LOG'])
args = sys.argv[1:]
state = json.loads(state_path.read_text()) if state_path.is_file() else {}
if args[:2] == ['reg', 'query']:
    key, name = args[2], args[4]
    sys.exit(0 if state.get(key, {}).get(name) is not None else 1)
if args[:2] == ['reg', 'add']:
    key, name, value = args[2], args[4], args[8]
    state.setdefault(key, {})[name] = value
    state_path.write_text(json.dumps(state))
    with log_path.open('a') as log:
        log.write(f'{key}\\t{name}\\t{value}\\n')
    sys.exit(0)
sys.exit(2)
'''

GUID = re.compile(r'^\{[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}\}$')

# The reference export's class keys, in order: 37 keys, 34 with an
# Icon, three genuinely without one.
check('37 class keys', len(win2k.CLASS_KEYS) == 37)
check('GUIDs well-formed and unique',
      all(GUID.match(guid) for guid, *_ in win2k.CLASS_KEYS)
      and len({guid for guid, *_ in win2k.CLASS_KEYS}) == 37)
check('34 Icon values',
      sum(1 for _, icon, _, _ in win2k.CLASS_KEYS if icon is not None) == 34)
check('no-Icon classes are MultiFunction, MediumChanger, NtApm',
      {guid for guid, icon, _, _ in win2k.CLASS_KEYS if icon is None}
      == {'{4D36E971-E325-11CE-BFC1-08002BE10318}',
          '{CE5939AE-EBDE-11D0-B181-0000F8753EC4}',
          '{D45B1C18-C8FA-11D1-9F77-0000F805F530}'})
check('21 Installer32 values',
      sum(1 for *_, installer, _ in win2k.CLASS_KEYS if installer is not None) == 21)
check('10 EnumPropPages32 values',
      sum(1 for *_, pages in win2k.CLASS_KEYS if pages is not None) == 10)
check('Icon values are integers as strings',
      all(icon is None or re.fullmatch(r'-?\d+', icon)
          for _, icon, _, _ in win2k.CLASS_KEYS))
check('Installer32 / EnumPropPages32 name module,function',
      all(value is None or re.fullmatch(r'[^,]+\.[a-zA-Z]{3},[A-Za-z0-9_]+', value)
          for _, _, installer, pages in win2k.CLASS_KEYS
          for value in (installer, pages)))

# Every module a value names must be staged by the product -- or be
# the one named gap (storprop.dll, DRIVER.CAB only; see CLASS_KEYS).
staged = {name.lower() for name in
          win2k.CLASS_DLLS + win2k.CPL_DLLS + win2k.PANEL_DLLS + win2k.PRINTER_DLLS
          + tuple(stem for stem in win2k.CPLS)}
named = set()
for _, _, installer, pages in win2k.CLASS_KEYS:
    for value in (installer, pages):
        if value is not None:
            named.add(value.split(',', 1)[0].rsplit('.', 1)[0].lower())
check('every named module is staged or the storprop gap',
      named - staged == {'storprop'})
check('CLASS_NAMES names exactly the two valueless classes',
      win2k.CLASS_NAMES
      == {'{4D36E971-E325-11CE-BFC1-08002BE10318}': 'MultiFunction',
          '{CE5939AE-EBDE-11D0-B181-0000F8753EC4}': 'MediumChanger'})
check('CLASS_DLLS has no Wine builtin (no override needed)',
      all(name not in ('shell32', 'browseui', 'shdocvw', 'shlwapi')
          for name in win2k.CLASS_DLLS))

# Pin the table against silent drift: any change to the reference
# data must update this digest deliberately, with its reason.
canonical = '\n'.join('|'.join(str(v) if v is not None else ''
                               for v in row)
                      for row in win2k.CLASS_KEYS)
digest = hashlib.sha256(canonical.encode()).hexdigest()
check('table digest matches the reference export',
      digest == '43d7ddd8612216f678f7061b6f04e3e68ca4ab17eb9f72e00db5a0c61141925a')


def read_adds(log):
    if not log.is_file():
        return []
    return [line.split('\t') for line in log.read_text().splitlines()]


with tempfile.TemporaryDirectory() as td:
    root = Path(td)
    wine = root / 'fake-wine.py'
    wine.write_text(FAKE_WINE)
    wine.chmod(0o755)
    state, log = root / 'state.json', root / 'adds.log'
    os.environ['W2K_FAKE_STATE'] = str(state)
    os.environ['W2K_FAKE_LOG'] = str(log)
    prefix = win2k.Prefix(root / 'prefix', wine, 'ja')
    prefix.class_keys()
    adds = read_adds(log)
    check('fresh prefix plants 67 values (34 Icon + 21 Installer32 + 10 pages + 2 Class)',
          len(adds) == 67)
    check('all 37 class keys exist after the first pass',
          len(json.loads(state.read_text())) == 37)
    check('exactly the two valueless classes get a Class value',
          sorted((key.rsplit('\\', 1)[1], value)
                 for key, name, value in adds if name == 'Class')
          == [('{4D36E971-E325-11CE-BFC1-08002BE10318}', 'MultiFunction'),
              ('{CE5939AE-EBDE-11D0-B181-0000F8753EC4}', 'MediumChanger')])
    check('plants under Control\\Class with the GUID key',
          all(key.startswith(r'HKLM\SYSTEM\CurrentControlSet\Control\Class\{')
              and key.endswith('}') for key, _, _ in adds))
    check('Icon values land as written',
          all(any(guid == key.rsplit('\\', 1)[1] and name == 'Icon' and value == icon
                  for key, name, value in adds)
              for guid, icon, _, _ in win2k.CLASS_KEYS if icon is not None))
    log.unlink()
    prefix.class_keys()
    check('second pass plants nothing', read_adds(log) == [])
    # A value already present -- the user's, or setup's own -- is
    # never put back, while its key's other values still plant.
    present = json.loads(state.read_text())
    disk = r'HKLM\SYSTEM\CurrentControlSet\Control\Class\{4D36E967-E325-11CE-BFC1-08002BE10318}'
    del present[disk]['EnumPropPages32']
    present[disk]['Icon'] = '-1'
    state.write_text(json.dumps(present))
    prefix.class_keys()
    check('existing Icon is not overwritten, missing page still plants',
          read_adds(log) == [[disk, 'EnumPropPages32', 'StorProp.Dll,DiskPropPageProvider']])

print(f'{sum(checks)}/{len(checks)} checks passed')
sys.exit(0 if all(checks) else 1)
