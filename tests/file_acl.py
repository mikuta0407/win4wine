#!/usr/bin/env python3
"""Access lists of files and folders, set and read through file-acl-test.exe (tests/file-acl.c), and the
rights they give on Linux. Run in a container or virtual machine, not on the computer that works on the change,
with the XP session running and WINE and WINEPREFIX set:

    tests/file_acl.py PROBE [--task N] [--case NAME ...]

PROBE is the built file-acl-test.exe. Prints PASS or FAIL per case, and exits with the number of failures.
--task N runs only the cases of the steps up to N, the steps in which LunaticOS made the change (each case names
its step). The descriptions of the Wine patches from advapi32-dacl-protection to
advapi32-external-inherit-walk in the series say which cases pass.

The home folder must be 0700 (exit 2 otherwise). Everything is made under ~/acl-test, where a case's objects
are in ROOT/p755/CASE (or ROOT/p700/CASE), and ROOT is removed at the end after giving the user write access.
Two deviations from the plan's words, for independence between cases: C24 and C25 keep their outside files
(outside.txt, outside2.txt) in the case's own folder, not in ROOT; the symlink and the hard link point there.
"""
import argparse
import collections
import errno
import importlib.util
import os
from pathlib import Path
import re
import select
import shutil
import stat
import struct
import subprocess
import sys

CHECKOUT = Path(__file__).resolve().parents[1]


def load(name, relative):
    spec = importlib.util.spec_from_file_location(name, CHECKOUT / relative)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


acl = load('posix_acl', 'tests/lib/posix_acl.py')
wdacl = load('wine_dacl', 'tests/lib/wine_dacl.py')

SID_USER = 'S-1-5-21-0-0-0-1000'
SID_ALIAS = {'SY': 'S-1-5-18', 'WD': 'S-1-1-0', 'BA': 'S-1-5-32-544', 'BU': 'S-1-5-32-545',
             'PU': 'S-1-5-32-547', 'AU': 'S-1-5-11', 'CO': 'S-1-3-0', 'OW': 'S-1-3-4'}
RIGHT_ALIAS = {'FA': 0x1f01ff, 'FR': 0x120089, 'FW': 0x120116, 'FX': 0x1200a0, 'RC': 0x20000,
               'SD': 0x10000, 'WD': 0x40000, 'WO': 0x80000, 'RP': 0x10, 'WP': 0x20, 'DT': 0x40,
               'LC': 0x80, 'LO': 0x100, 'CR': 0x100, 'GA': 0x10000000, 'GR': 0x80000000,
               'GW': 0x40000000, 'GX': 0x20000000}
ACE_RE = re.compile(r'\((A|D);([A-Z]*);([^;]*);;;([^)]*)\)')
FLAG_RE = re.compile(r'OI|CI|NP|IO|ID')
DENY = 'D'
C1_SDDL = 'D:(A;OICI;FA;;;SY)(A;OICI;FA;;;U)'


class Fail(Exception):
    """A case's expectation does not hold."""


Ace = collections.namedtuple('Ace', 'type flags rights sid')


def rights_value(text):
    if re.fullmatch(r'0x[0-9a-fA-F]+', text):
        return int(text, 16)
    if re.fullmatch(r'[0-9]+', text):
        return int(text)
    value = 0
    for token in re.findall(r'[A-Z]{2}', text):
        if token not in RIGHT_ALIAS:
            return text  # not known here: compared as text, so the case fails and shows it
        value |= RIGHT_ALIAS[token]
    return value


def parse_dacl(text):
    """(aces, protected) of an SDDL answer. Well-known SIDs and rights are compared as numbers."""
    head = text.split('(', 1)[0]
    protected = head.startswith('D:') and 'P' in head
    aces = [Ace(kind, frozenset(FLAG_RE.findall(flags)), rights_value(rights), SID_ALIAS.get(sid, sid))
            for kind, flags, rights, sid in ACE_RE.findall(text)]
    return aces, protected


def expect(got, want, what):
    if got != want:
        raise Fail('%s: expected %r, got %r' % (what, want, got))


def expect_mode(path, want):
    got = stat.S_IMODE(os.stat(path).st_mode)
    if got != want:
        raise Fail('mode of %s: expected %04o, got %04o' % (os.path.basename(path), want, got))


def expect_default(path, user, group, other):
    want = [(acl.USER_OBJ, None, user), (acl.GROUP_OBJ, None, group), (acl.OTHER, None, other)]
    expect(acl.read(path, acl.DEFAULT), want, 'default ACL of %s' % os.path.basename(path))


def has_xattr(path, name):
    try:
        os.getxattr(path, name)
    except OSError as e:
        if e.errno == errno.ENODATA:
            return False
        raise
    return True


def stored(path):
    """The stored list of PATH as (control, entries), or None."""
    return wdacl.read(path)


def expect_in(entries, entry, what):
    if entry not in entries:
        raise Fail('%s: %r is not in %r' % (what, entry, entries))


def make_dir(path, mode):
    os.mkdir(path)
    os.chmod(path, mode)
    return path


def make_file(path, mode):
    fd = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o600)
    os.close(fd)
    os.chmod(path, mode)
    return path


def sddl(text):
    """The SDDL with the user's SID for the alias U (SDDL has no alias for it here)."""
    return re.sub(r';U\)', ';%s)' % SID_USER, text)


def win(path):
    """A Linux path as a Windows program names it: Z: is /."""
    return 'Z:' + path.replace('/', '\\')


class Probe:
    """The probe, with one command per line and one answer per command."""

    def __init__(self, command, log):
        env = dict(os.environ, WIN4WINE_EXTERNAL_SHELL='1')
        self.process = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=log, env=env, text=True, bufsize=1)

    def call(self, *fields):
        self.process.stdin.write('\t'.join(fields) + '\n')
        self.process.stdin.flush()
        ready, _, _ = select.select([self.process.stdout], [], [], 60)
        if not ready:
            raise Fail('the probe did not answer %s within 60 s' % fields[0])
        line = self.process.stdout.readline()
        if not line:
            raise Fail('the probe ended after %s' % fields[0])
        return line.rstrip('\n').split('\t')

    def ok(self, *fields):
        """The answer's SDDL, or None for a plain ok. A Win32 error is a failure."""
        answer = self.call(*fields)
        if answer[0] == 'ok':
            return answer[1] if len(answer) > 1 else None
        raise Fail('%s: the probe answered %s' % (fields[0], '\t'.join(answer)))

    def dacl(self, *fields):
        """(aces, protected, sddl) of a command that answers with a list."""
        text = self.ok(*fields)
        if text is None:
            raise Fail('%s: no list in the answer' % fields[0])
        aces, protected = parse_dacl(text)
        return aces, protected, text

    def set(self, path, how, text):
        self.ok('set', win(path), how, sddl(text))

    def close(self):
        try:
            self.call('quit')
        except (Fail, OSError, ValueError):
            pass
        self.process.stdin.close()
        self.process.wait(timeout=30)


class Ctx:
    def __init__(self, probe, root, p700, p755, base):
        self.probe = probe
        self.root = root
        self.p700 = p700
        self.p755 = p755
        self.base = base

    def path(self, name):
        return os.path.join(self.base, name)


CASES = []


def case(name, task):
    def register(function):
        CASES.append((name, task, function))
        return function
    return register


def simple(name, task, kind, mode, text, want, default=None, protected=False):
    """A case that makes one object with MODE, sets TEXT as protected, and expects WANT (and a default ACL)."""
    def run(ctx):
        path = ctx.path('obj')
        if kind == 'd':
            make_dir(path, mode)
        else:
            make_file(path, mode)
        ctx.probe.set(path, 'protected', text)
        expect_mode(path, want)
        if default is not None:
            expect_default(path, *default)
        if protected:
            _, is_protected, _ = ctx.probe.dacl('get', win(path))
            expect(is_protected, True, 'protected after get')
    CASES.append((name, task, run))


simple('C1', 6, 'd', 0o755, C1_SDDL, 0o700, (7, 0, 0), protected=True)
simple('C2', 6, 'f', 0o644, 'D:(A;;FA;;;SY)(A;;FA;;;U)', 0o600)
simple('C3', 6, 'd', 0o700, C1_SDDL + '(A;OICI;0x1200a9;;;WD)', 0o755, (7, 5, 5))
simple('C4', 6, 'd', 0o700, C1_SDDL + '(A;OICI;0x1301bf;;;WD)', 0o777, (7, 7, 7))
simple('C5', 6, 'f', 0o600, 'D:(A;;FA;;;U)(A;;FA;;;WD)', 0o666)
simple('C6', 6, 'f', 0o755, 'D:(A;;FA;;;U)(A;;0x1200a9;;;WD)', 0o755)
simple('C7', 6, 'f', 0o700, 'D:(A;;FA;;;U)(A;;0x1200a9;;;WD)', 0o744)
simple('C8', 6, 'd', 0o755, 'D:(A;OICI;FA;;;U)(A;OICI;FA;;;BA)', 0o700, (7, 0, 0))
simple('C9', 6, 'd', 0o755, 'D:(A;OICI;FA;;;U)(A;OICI;0x1200a9;;;BU)', 0o700, (7, 0, 0))


@case('A', 6)
def case_a(ctx):
    """Writing a list back unchanged changes nothing: modes, no attributes, the same list."""
    for parent in (ctx.p700, ctx.p755):
        objects = [('d', m) for m in (0o700, 0o750, 0o755, 0o770, 0o775, 0o777)]
        objects += [('f', m) for m in (0o600, 0o640, 0o644, 0o664)]
        for kind, mode in objects:
            name = '%s-%s-%04o' % (os.path.basename(parent), kind, mode)
            path = os.path.join(parent, 'A-' + name)
            if kind == 'd':
                make_dir(path, mode)
            else:
                make_file(path, mode)
            _, _, before = ctx.probe.dacl('get', win(path))
            ctx.probe.ok('roundtrip', win(path), '1')
            _, _, after = ctx.probe.dacl('roundtrip', win(path), '50')
            expect_mode(path, mode)
            for attribute in (wdacl.ATTRIBUTE, acl.ACCESS):
                expect(has_xattr(path, attribute), False, 'attribute %s of %s' % (attribute, name))
            expect(after, before, 'list after 50 round trips of %s' % name)


@case('C10', 6)
def case_c10(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    ctx.probe.set(path, 'protected', 'D:(D;OICI;FW;;;WD)(A;OICI;FA;;;U)(A;OICI;FA;;;WD)')
    expect_mode(path, 0o555)
    stored_list = stored(path)
    if stored_list is None:
        raise Fail('no stored list on the folder')
    expect(any(e[0] == wdacl.DENY and e[3] == 'S-1-1-0' for e in stored_list[1]), True,
           'a deny entry for Everyone in the stored list')


@case('C11', 6)
def case_c11(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    ctx.probe.set(path, 'protected', 'D:(A;OICI;FA;;;U)(A;;0x1200a9;;;S-1-22-1-65534)')
    expect_mode(path, 0o750)
    expect_in(acl.read(path), (acl.USER, 65534, 5), 'access ACL of the folder')
    expect_in(acl.read(path), (acl.MASK, None, 5), 'access ACL of the folder')
    expect_default(path, 7, 0, 0)


@case('C12', 6)
def case_c12(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o750)
    aces, protected, _ = ctx.probe.dacl('get', win(path))
    expect(protected, True, 'protected')
    gid = os.stat(path).st_gid
    expect(any(a.sid == 'S-1-22-2-%d' % gid for a in aces), True, 'an entry for the group %d' % gid)
    ctx.probe.ok('roundtrip', win(path), '1')
    expect_mode(path, 0o750)


@case('C13', 6)
def case_c13(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    acl.write(path, [(acl.USER_OBJ, None, 7), (acl.USER, 65534, 5), (acl.GROUP_OBJ, None, 5),
                     (acl.OTHER, None, 0)])
    expect_mode(path, 0o750)
    aces, _, text = ctx.probe.dacl('get', win(path))
    named = [a for a in aces if a.sid == 'S-1-22-1-65534']
    expect(len(named) == 1 and named[0].type == 'A' and named[0].rights == 0x1200a9
           and not named[0].flags & {'OI', 'CI'}, True,
           'allow read and execute for the named visitor, without OI or CI, in %r' % named)
    ctx.probe.set(path, 'protected', text + '(A;OICI;0x1200a9;;;WD)')
    expect_in(acl.read(path), (acl.USER, 65534, 5), 'named entry after the set')
    expect_in(acl.read(path), (acl.OTHER, None, 5), 'other after the set')
    expect_mode(path, 0o755)


@case('C17', 5)
def case_c17(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    text = C1_SDDL + ''.join('(A;;0x1200a9;;;S-1-5-21-1-2-3-%d)' % n for n in range(1, 201))
    ctx.probe.set(path, 'protected', text)
    aces, _, _ = ctx.probe.dacl('get', win(path))
    expect(len(aces), 202, 'entries of the list of 202')


@case('C19', 5)
def case_c19(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    os.setxattr(path, wdacl.ATTRIBUTE, struct.pack('<I', 0) + struct.pack('<BBHHH', 2, 0, 8, 50, 0))
    aces, _, _ = ctx.probe.dacl('get', win(path))
    expect(any(a.sid == 'S-1-1-0' for a in aces), True, 'a list made from the mode (with WD)')
    ctx.probe.ok('get', win(ctx.root))


@case('C20', 5)
def case_c20(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    ctx.probe.set(path, 'protected', C1_SDDL)
    control = stored(path)[0]
    expect(bool(control & wdacl.NEW_RULES), True, 'the mark 0x80000000 in the stored control flags')
    _, _, text = ctx.probe.dacl('get', win(path))
    head = text.split('(', 1)[0]
    expect(head in ('D:P', 'D:PAI'), True, 'text before the first entry of the list')


@case('C18', 6)
def case_c18(ctx):
    path = ctx.path('obj')
    make_file(path, 0o644)
    ctx.probe.set(path, 'protected', 'D:(A;;FR;;;U)')
    expect_mode(path, 0o400)
    aces, _, _ = ctx.probe.dacl('get', win(path))
    expect(aces, [Ace('A', frozenset(), 0x120089, SID_USER)], 'the list that was set')


@case('C21', 6)
def case_c21(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o750)
    gid = os.stat(path).st_gid
    ctx.probe.ok('hold', win(path))
    first, _, _ = ctx.probe.dacl('holdget')
    os.chmod(path, 0o755)
    second, _, _ = ctx.probe.dacl('holdget')
    ctx.probe.ok('close')
    expect(any(a.sid == 'S-1-22-2-%d' % gid for a in first) and not any(a.sid == 'S-1-1-0' for a in first),
           True, 'first answer: the group entry, and no WD')
    expect(any(a.sid == 'S-1-1-0' for a in second) and not any(a.sid == 'S-1-22-2-%d' % gid for a in second),
           True, 'second answer, after chmod 0755: WD, and no group entry')


@case('C22', 6)
def case_c22(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o2775)
    ctx.probe.set(path, 'protected', 'D:(A;OICI;FA;;;U)(A;OICI;0x1200a9;;;WD)')
    expect_mode(path, 0o2755)


@case('C23', 6)
def case_c23(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    ctx.probe.set(path, 'protected', C1_SDDL)
    sub = os.path.join(path, 'sub')
    text = os.path.join(path, 'f.txt')
    ctx.probe.ok('mkdir', win(sub))
    ctx.probe.ok('create', win(text))
    py_dir = os.path.join(path, 'pyd')
    py_file = os.path.join(path, 'pyf')
    os.mkdir(py_dir)
    fd = os.open(py_file, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o666)
    os.close(fd)
    expect_mode(sub, 0o700)
    expect_mode(text, 0o600)
    expect_mode(py_dir, 0o700)
    expect_mode(py_file, 0o600)


def _tree_setup(ctx, parent):
    """X and Y, 0755, with no stored lists; returns Y."""
    x = make_dir(os.path.join(parent, 'x'), 0o755)
    return make_dir(os.path.join(x, 'y'), 0o755)


@case('C14', 7)
def case_c14(ctx):
    y = _tree_setup(ctx, ctx.base)
    ctx.probe.set(y, 'unprotected', 'D:(A;OICI;FA;;;U)')
    expect_mode(y, 0o755)
    aces, protected, _ = ctx.probe.dacl('get', win(y))
    expect(protected, False, 'protected')
    expect(any(a.sid == 'S-1-1-0' and 'ID' in a.flags for a in aces), True, 'WD inherited (ID)')


@case('C15', 7)
def case_c15(ctx):
    y = _tree_setup(ctx, ctx.base)
    ctx.probe.set(y, 'unprotected', 'D:(A;OICI;FA;;;U)')
    counts = []
    for _ in range(5):
        _, _, text = ctx.probe.dacl('get', win(y))
        ctx.probe.set(y, 'unprotected', text)
        aces, _, _ = ctx.probe.dacl('get', win(y))
        counts.append(len(aces))
    expect(counts[-1], counts[0], 'entries after the 5th set, against the 1st')


@case('C16', 7)
def case_c16(ctx):
    # The parent is private (0700, a list with the owner only), so what it passes on to h is the owner's alone
    parent = os.path.join(ctx.p700, 'C16')
    make_dir(parent, 0o700)
    ctx.probe.set(parent, 'protected', 'D:(A;OICI;FA;;;U)')
    h = make_dir(os.path.join(parent, 'h'), 0o755)
    sizes = []
    for _ in range(5):
        ctx.probe.set(h, 'unprotected', 'D:(A;OICI;FA;;;U)(A;OICI;0x1200a9;;;WD)')
        expect_mode(h, 0o755)
        expect_default(h, 7, 5, 5)
        sizes.append(len(os.getxattr(h, wdacl.ATTRIBUTE)))
        ctx.probe.set(h, 'unprotected', 'D:(A;OICI;FA;;;U)')
        expect_mode(h, 0o700)
        expect_default(h, 7, 0, 0)
    expect(sizes[-1], sizes[0], 'size of the stored list after the 5th share, against the 1st')


def build_tree(base):
    tree = make_dir(os.path.join(base, 'T'), 0o755)
    make_file(os.path.join(tree, 'a.txt'), 0o644)
    make_file(os.path.join(tree, '.hidden'), 0o644)
    make_file(os.path.join(tree, 'run.sh'), 0o755)
    sub = make_dir(os.path.join(tree, 'sub'), 0o755)
    make_file(os.path.join(sub, 'b.txt'), 0o664)
    outside = make_file(os.path.join(base, 'outside.txt'), 0o644)
    outside2 = make_file(os.path.join(base, 'outside2.txt'), 0o644)
    os.symlink(outside, os.path.join(tree, 'link'))
    os.link(outside2, os.path.join(tree, 'hard'))
    return tree


@case('C24', 8)
def case_c24(ctx):
    tree = build_tree(ctx.base)
    ctx.probe.ok('reset', win(tree), sddl('D:(A;OICI;FA;;;SY)(A;OICI;FA;;;U)'))
    sub = os.path.join(tree, 'sub')
    expect_mode(tree, 0o700)
    expect_mode(os.path.join(tree, 'a.txt'), 0o600)
    expect_mode(os.path.join(tree, '.hidden'), 0o600)
    expect_mode(os.path.join(tree, 'run.sh'), 0o700)
    expect_mode(sub, 0o700)
    expect_mode(os.path.join(sub, 'b.txt'), 0o600)
    expect_mode(os.path.join(ctx.base, 'outside.txt'), 0o644)
    expect_mode(os.path.join(tree, 'hard'), 0o600)  # the same file as outside2.txt: that changes too
    expect_default(tree, 7, 0, 0)
    expect_default(sub, 7, 0, 0)
    aces, protected, _ = ctx.probe.dacl('get', win(sub))
    expect(protected, False, 'protected on the subfolder')
    expect(any('ID' in a.flags for a in aces), True, 'inherited entries on the subfolder')


@case('C25', 8)
def case_c25(ctx):
    tree = build_tree(ctx.base)
    ctx.probe.ok('reset', win(tree), sddl('D:(A;OICI;FA;;;SY)(A;OICI;FA;;;U)'))
    ctx.probe.ok('reset', win(tree), sddl('D:(A;OICI;FA;;;U)(A;OICI;FA;;;WD)'))
    expect_mode(os.path.join(tree, 'a.txt'), 0o666)
    expect_mode(os.path.join(tree, 'sub'), 0o777)
    expect_mode(os.path.join(tree, '.hidden'), 0o600)
    expect_mode(os.path.join(tree, 'hard'), 0o600)


def shown(ctx, path):
    """(inherited, aces, protected) of PATH's list: inherited when every entry carries ID."""
    aces, protected, _ = ctx.probe.dacl('get', win(path))
    return all('ID' in a.flags for a in aces), aces, protected


@case('C29', 13)
def case_c29(ctx):
    """A file or folder without a stored list shows as inheriting when it has what its folder passes on, and as
    its own (protected) when it was closed further or opened up on Linux. Writing the inherited list back changes
    nothing."""
    folder = make_dir(ctx.path('obj'), 0o755)
    for kind, name, mode, follows in (('f', 'f644', 0o644, True), ('f', 'f600', 0o600, False),
                                      ('f', 'f666', 0o666, False), ('d', 'd755', 0o755, True),
                                      ('d', 'd700', 0o700, False)):
        path = (make_file if kind == 'f' else make_dir)(os.path.join(folder, name), mode)
        inherited, aces, protected = shown(ctx, path)
        expect((inherited, protected), (follows, not follows), '%s: (inherited, protected)' % name)
        _, _, before = ctx.probe.dacl('get', win(path))
        _, _, after = ctx.probe.dacl('roundtrip', win(path), '3')
        expect(after, before, '%s: list after writing it back' % name)
        expect_mode(path, mode)
        for attribute in (wdacl.ATTRIBUTE, acl.ACCESS):
            expect(has_xattr(path, attribute), False, 'attribute %s of %s' % (attribute, name))


@case('C30', 13)
def case_c30(ctx):
    """A list stored before the mark is judged by the old rules: shown while the old code would give the same mode."""
    path = make_dir(ctx.path('obj'), 0o770)
    ace = lambda sid_bytes: struct.pack('<BBHI', 0, 3, 8 + len(sid_bytes), 0x1f01ff) + sid_bytes
    system = struct.pack('<BB6BI', 1, 1, 0, 0, 0, 0, 0, 5, 18)
    user = struct.pack('<BB6B5I', 1, 5, 0, 0, 0, 0, 0, 5, 21, 0, 0, 0, 1000)
    entries = ace(system) + ace(user)
    os.setxattr(path, wdacl.ATTRIBUTE, struct.pack('<IBBHHH', 0, 2, 0, 8 + len(entries), 2, 0) + entries)
    aces, _, _ = ctx.probe.dacl('get', win(path))
    expect([a.sid for a in aces], ['S-1-5-18', SID_USER], 'the old list on a folder of mode 0770')
    os.chmod(path, 0o755)
    aces, _, _ = ctx.probe.dacl('get', win(path))
    expect(any(a.sid == 'S-1-1-0' for a in aces), True, 'after chmod 0755, a list with WD')


@case('C31', 13)
def case_c31(ctx):
    """An entry that only lets someone pass through (the visitors', on a folder above a share) leaves the list valid."""
    path = make_dir(ctx.path('obj'), 0o755)
    ctx.probe.set(path, 'protected', C1_SDDL)
    acl.set_user(path, 65534, 1)
    aces, _, _ = ctx.probe.dacl('get', win(path))
    expect([a.sid for a in aces], ['S-1-5-18', SID_USER], 'the stored list')
    acl.set_user(path, 65534, 5)
    aces, _, _ = ctx.probe.dacl('get', win(path))
    expect(any(a.sid == 'S-1-22-1-65534' for a in aces), True, 'a list made from the ACL once the entry reads too')


def share_tree(base):
    folder = make_dir(os.path.join(base, 'S'), 0o755)
    make_file(os.path.join(folder, 'f'), 0o644)
    make_file(os.path.join(folder, 'closed'), 0o600)
    make_file(os.path.join(folder, '.dot'), 0o644)
    make_file(os.path.join(make_dir(os.path.join(folder, 'sub'), 0o755), 'i'), 0o644)
    make_file(os.path.join(make_dir(os.path.join(folder, 'private'), 0o755), 'j'), 0o644)
    make_file(os.path.join(make_dir(os.path.join(folder, 'shut'), 0o700), 'k'), 0o644)
    return folder


WRITABLE = 'D:(A;OICI;FA;;;U)(A;OICI;0x1301bf;;;WD)'


@case('C32', 14)
def case_c32(ctx):
    """A change to a folder's inheritable entries reaches what follows it, and nothing that was closed."""
    folder = share_tree(ctx.base)
    at = lambda name: os.path.join(folder, name)
    ctx.probe.ok('reset', win(at('private')), sddl('D:(A;OICI;FA;;;SY)(A;OICI;FA;;;U)'))
    ctx.probe.set(folder, 'unprotected', WRITABLE)
    for name, mode in (('.', 0o777), ('f', 0o666), ('sub', 0o777), ('sub/i', 0o666), ('closed', 0o600),
                       ('.dot', 0o644), ('private', 0o700), ('private/j', 0o600), ('shut', 0o700), ('shut/k', 0o644)):
        expect_mode(at(name), mode)
    expect_default(at('sub'), 7, 7, 7)
    expect(shown(ctx, at('sub/i'))[0], True, 'sub/i inherits')
    # taken back: what followed is closed again
    ctx.probe.set(folder, 'protected', 'D:(A;OICI;FA;;;U)')
    for name, mode in (('.', 0o700), ('f', 0o600), ('sub', 0o700), ('sub/i', 0o600), ('closed', 0o600),
                       ('.dot', 0o644), ('private', 0o700), ('private/j', 0o600)):
        expect_mode(at(name), mode)
    # and opened again: what was closed by that follows still, what was closed on its own stays
    ctx.probe.set(folder, 'protected', WRITABLE)
    for name, mode in (('f', 0o666), ('sub/i', 0o666), ('closed', 0o600), ('private', 0o700), ('shut', 0o700)):
        expect_mode(at(name), mode)


@case('C33', 14)
def case_c33(ctx):
    """Nothing inside is touched when the inheritable entries stay as they are, or none are passed on."""
    folder = share_tree(ctx.base)
    at = lambda name: os.path.join(folder, name)
    _, _, text = ctx.probe.dacl('get', win(folder))
    ctx.probe.set(folder, 'protected', text)
    ctx.probe.set(folder, 'protected', text + '(A;;0x1301bf;;;S-1-22-1-65534)')
    for name in ('f', 'closed', 'sub', 'sub/i'):
        expect(has_xattr(at(name), wdacl.ATTRIBUTE), False, 'a stored list on %s' % name)
    expect_mode(at('f'), 0o644)


@case('C28', 10)
def case_c28(ctx):
    """Generic rights are stored as the file rights they stand for, as on NTFS: XP's Sharing tab writes GENERIC_ALL
    and ticks "private" only when it reads the file rights back. An entry that is only passed on keeps them."""
    path = ctx.path('obj')
    make_dir(path, 0o755)
    ctx.probe.set(path, 'protected', 'D:(A;OICI;GA;;;SY)(A;OICI;GA;;;U)(A;OICIIO;GA;;;CO)')
    expect_mode(path, 0o700)
    aces, _, text = ctx.probe.dacl('get', win(path))
    expect([a.rights for a in aces], [0x1f01ff, 0x1f01ff, 0x10000000], 'rights of the list that was set')
    expect([e[2] for e in stored(path)[1]], [0x1f01ff, 0x1f01ff, 0x10000000], 'rights in the stored list')
    ctx.probe.set(path, 'protected', text)
    _, _, again = ctx.probe.dacl('get', win(path))
    expect(again, text, 'the list after writing it back')


@case('C26', 13)
def case_c26(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    ctx.probe.set(path, 'protected', C1_SDDL)
    os.chmod(path, 0o755)
    aces, _, _ = ctx.probe.dacl('get', win(path))
    expect(any(a.sid == 'S-1-1-0' for a in aces), True, 'a list made from the mode (with WD), not the stored one')


@case('C27', 13)
def case_c27(ctx):
    path = ctx.path('obj')
    make_dir(path, 0o755)
    ctx.probe.set(path, 'protected', C1_SDDL)
    child = os.path.join(path, 'x')
    os.mkdir(child)
    aces, _, _ = ctx.probe.dacl('get', win(child))
    expect(any('ID' in a.flags for a in aces), True, 'entries with ID, as inherited from the folder above')


def cleanup(path):
    """Gives the user write access to everything under PATH, then removes it."""
    if not os.path.lexists(path):
        return
    for dirpath, dirnames, filenames in os.walk(path):
        for name in dirnames:
            full = os.path.join(dirpath, name)
            if not os.path.islink(full):
                os.chmod(full, 0o700)
        os.chmod(dirpath, 0o700)
        for name in filenames:
            full = os.path.join(dirpath, name)
            if not os.path.islink(full):
                os.chmod(full, 0o600)
    shutil.rmtree(path)


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('probe', help='the built file-acl-test.exe')
    parser.add_argument('--task', type=int, help='only the cases of tasks up to this')
    parser.add_argument('--case', nargs='+', help='only these cases')
    args = parser.parse_args(argv)

    home = os.path.expanduser('~')
    if stat.S_IMODE(os.stat(home).st_mode) != 0o700:
        print('The home folder must be 0700 (chmod 700 ~): it is %04o' % stat.S_IMODE(os.stat(home).st_mode))
        return 2
    wine = os.environ.get('WINE', 'wine')
    root = os.path.join(home, 'acl-test')
    old_umask = os.umask(0o022)
    log_path = os.path.join(home, 'file-acl-probe.log')
    with open(log_path, 'a') as log:
        try:
            cleanup(root)
            os.mkdir(root)
            os.chmod(root, 0o755)
            p700 = make_dir(os.path.join(root, 'p700'), 0o700)
            p755 = make_dir(os.path.join(root, 'p755'), 0o755)
            probe = Probe([wine, os.path.abspath(args.probe)], log)
            failures = 0
            try:
                for name, task, run in CASES:
                    if args.task is not None and task > args.task:
                        continue
                    if args.case and name not in args.case:
                        continue
                    base = make_dir(os.path.join(p755, name), 0o755)
                    ctx = Ctx(probe, root, p700, p755, base)
                    try:
                        run(ctx)
                        print('PASS %s' % name)
                    except Fail as e:
                        failures += 1
                        print('FAIL %s: %s' % (name, e))
                    except Exception as e:  # a case must not stop the others: its failure is reported
                        failures += 1
                        print('FAIL %s: %s: %s' % (name, type(e).__name__, e))
            finally:
                probe.close()
            print('%d failures' % failures)
            return failures
        finally:
            os.umask(old_umask)
            cleanup(root)


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
