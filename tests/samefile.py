#!/usr/bin/env python3
"""Check prefix/samefile.py, which lets prefix/stage.py skip reading files that have not changed.

A pair is compared once and then remembered; a changed, replaced, missing or same-sized
file, one whose mtime was put back, and a broken store are all noticed. No Wine, no X.
"""
import json
import os
from pathlib import Path
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'prefix'))
import samefile  # noqa: E402

reads = 0
real = samefile.equal


def counted(*args, **kw):
    global reads
    reads += 1
    return real(*args, **kw)


def check(what, good):
    if not good:
        raise SystemExit(f'FAIL {what}')
    print('PASS', what)


def again(prefix):
    """As the next login: what is remembered comes from the file only."""
    global reads
    samefile.save()
    samefile.use(prefix)
    reads = 0


samefile.equal = counted
with tempfile.TemporaryDirectory() as directory:
    prefix = Path(directory)
    a, b = prefix / 'a.dll', prefix / 'b.dll'
    a.write_bytes(b'one' * 1000)
    b.write_bytes(b'one' * 1000)
    check('without use(): compared every time', samefile.same(a, b) and samefile.same(a, b) and reads == 2)
    again(prefix)
    check('first time: compared', samefile.same(a, b) and reads == 1)
    again(prefix)
    check('next login: not read', samefile.same(a, b) and reads == 0)
    stat = b.stat()
    time.sleep(0.02)
    b.write_bytes(b'two' * 1000)  # the same size
    os.utime(b, ns=(stat.st_atime_ns, stat.st_mtime_ns))
    again(prefix)
    check('same size and mtime, other contents: noticed', not samefile.same(a, b) and reads == 1)
    again(prefix)
    check('and still at the next login', not samefile.same(a, b) and reads == 1)
    new = prefix / 'new'
    new.write_bytes(a.read_bytes())
    new.replace(b)
    check('replaced with the right one: the same again', samefile.same(a, b))
    again(prefix)
    check('and remembered', samefile.same(a, b) and reads == 0)
    time.sleep(0.02)
    a.write_bytes(b'new' * 1000)
    again(prefix)
    check('a new source: noticed', not samefile.same(a, b) and reads == 1)
    b.unlink()
    check('a missing target: not the same', not samefile.same(a, b))
    b.write_bytes(a.read_bytes())
    for text in ('not json', '[1, 2]', '{"x": 5}'):
        (prefix / samefile.NAME).write_text(text)
        samefile._changed = False
        samefile.use(prefix)
        reads = 0
        check(f'store {text!r}: compared', samefile.same(a, b) and reads == 1)
    again(prefix)
    check('the store is valid JSON again', isinstance(json.loads((prefix / samefile.NAME).read_text()), dict))
