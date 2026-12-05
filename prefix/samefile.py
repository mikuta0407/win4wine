"""Whether a staged file is still the same as its source, without reading both.

prefix/stage.py checks some 80 files before each session. Reading them all was
134 MB at every login: 6 s on the EeePC's hard disk. A pair found equal is
remembered in PREFIX/.staged.json with both files' size, times and inode;
while those stay the same, the pair is equal. Anything that writes or replaces
a file (Wine's prefix update, bridge-wm/build.sh) changes its ctime, which
programs cannot set, and then the contents are compared again.
Without use(), or with the file gone or broken, contents are always compared.
"""
import atexit
import json
import os

NAME = '.staged.json'
_store = None  # the file that keeps the pairs
_pairs = {}
_changed = False


def _stamp(path):
    s = os.stat(path)
    return [s.st_size, s.st_mtime_ns, s.st_ctime_ns, s.st_ino]


def equal(source, target):
    """Compare the contents. Not filecmp.cmp: it remembers a result by size
    and mtime within a process, also with shallow=False."""
    if os.path.getsize(source) != os.path.getsize(target):
        return False
    with open(source, 'rb') as one, open(target, 'rb') as other:
        while True:
            part = one.read(1 << 16)
            if part != other.read(1 << 16):
                return False
            if not part:
                return True


def use(prefix):
    """Remember the equal pairs in PREFIX from now on."""
    global _store, _pairs, _changed
    _store, _pairs, _changed = prefix / NAME, {}, False
    try:
        found = json.loads(_store.read_text())
        if isinstance(found, dict):
            _pairs = found
    except (OSError, ValueError):
        pass
    atexit.unregister(save)
    atexit.register(save)


def save():
    global _changed
    if not _store or not _changed:
        return
    try:
        temporary = _store.with_name(_store.name + '.tmp')
        temporary.write_text(json.dumps(_pairs, indent=0, sort_keys=True))
        temporary.replace(_store)
        _changed = False
    except OSError:
        pass  # only slower next time


def same(source, target):
    """Whether both are files with the same contents."""
    global _changed
    try:
        stamps = [_stamp(source), _stamp(target)]
    except OSError:
        return False
    key = f'{source}\n{target}'
    if _store and _pairs.get(key) == stamps:
        return True
    if not (os.path.isfile(source) and os.path.isfile(target)) or not equal(source, target):
        if _pairs.pop(key, None) is not None:
            _changed = True
        return False
    if _store:
        _pairs[key], _changed = stamps, True
    return True
