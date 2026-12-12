#!/usr/bin/env python3
"""The language of extracted XP files: Japanese, English, or German.

It is the language of the version resource of the extraction's shell32.dll,
read from the PE resource directory (no code is read or run). XP in any other
language is set up as English XP.

  media.py [--warn] ASSETS    prints the language of an extract/extract.py output;
                              --warn also warns on stderr about an untested language
"""
from pathlib import Path
import struct
import sys

RT_VERSION = 16
LANGUAGES = {0x411: 'ja', 0x409: 'en', 0x407: 'de'}
# The Unix locale of each language's session and Wine processes.
LOCALES = {'ja': 'ja_JP.UTF-8', 'en': 'en_US.UTF-8', 'de': 'de_DE.UTF-8'}


def resource_directory(path):
    """(data, base, entries, offset) of PATH's PE resources, or None without resources.

    entries(offset) lists the (name or ID, target) pairs of the directory at
    OFFSET. offset(rva) converts an RVA to an offset in data."""
    data = Path(path).read_bytes()
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    if data[pe:pe + 4] != b'PE\0\0':
        raise ValueError(f'{path}: not a PE file')
    sections, optional = struct.unpack_from('<H12xH', data, pe + 6)
    magic = struct.unpack_from('<H', data, pe + 24)[0]
    directories = pe + 24 + (96 if magic == 0x10b else 112)
    rva = struct.unpack_from('<I', data, directories + 2 * 8)[0]
    table = pe + 24 + optional
    section_table = [struct.unpack_from('<IIII', data, table + 40 * i + 8)
                     for i in range(sections)]

    def offset(rva):
        for size, address, raw_size, raw in section_table:
            if address <= rva < address + max(size, raw_size):
                return rva - address + raw
        return None

    base = offset(rva)
    if base is None:
        return None

    def entries(offset):
        named, numbered = struct.unpack_from('<12xHH', data, offset)
        return [struct.unpack_from('<II', data, offset + 16 + 8 * i) for i in range(named + numbered)]

    return data, base, entries, offset


def resource_languages(path, rtype):
    """The LANGIDs of the resources of type RTYPE in the PE file PATH."""
    directory = resource_directory(path)
    if not directory:
        return []
    _, base, entries, _ = directory
    languages = []
    for name, target in entries(base):
        if name != rtype or not target & 0x80000000:
            continue
        for _, names in entries(base + (target & 0x7fffffff)):
            if names & 0x80000000:
                languages.extend(lang for lang, _ in entries(base + (names & 0x7fffffff)))
    return languages


def resource_ids(path, rtype):
    """The names of the resources of type RTYPE in the PE file PATH, in the file's order:
    an ID, or None for a named resource (named resources come first)."""
    directory = resource_directory(path)
    if not directory:
        return []
    _, base, entries, _ = directory
    for name, target in entries(base):
        if name == rtype and target & 0x80000000:
            return [None if name & 0x80000000 else name for name, _ in entries(base + (target & 0x7fffffff))]
    return []


def string_table(path):
    """The string table of the PE file PATH (a .mui too): {ID: text}, of the
    first language it has."""
    directory = resource_directory(path)
    if not directory:
        return {}
    data, base, entries, _ = directory
    pe = struct.unpack_from('<I', data, 0x3c)[0]
    count, optional = struct.unpack_from('<H12xH', data, pe + 6)
    sections = [struct.unpack_from('<IIII', data, pe + 24 + optional + 40 * i + 8) for i in range(count)]

    def offset(rva):
        for size, address, raw_size, raw in sections:
            if address <= rva < address + max(size, raw_size):
                return rva - address + raw
        raise ValueError(f'{path}: RVA outside the image')

    table = {}
    for kind, target in entries(base):
        if kind != 6 or not target & 0x80000000:
            continue
        for block, languages in entries(base + (target & 0x7fffffff)):
            if not languages & 0x80000000:
                continue
            for _, leaf in entries(base + (languages & 0x7fffffff))[:1]:
                rva, size = struct.unpack_from('<II', data, base + leaf)
                at = offset(rva)
                for k in range(16):
                    length = struct.unpack_from('<H', data, at)[0]
                    if length:
                        table[(block - 1) * 16 + k] = data[at + 2:at + 2 + 2 * length].decode('utf-16-le')
                    at += 2 + 2 * length
    return table


def resource_payloads(path, rtype, lang):
    """Yield (name or ID, bytes) for one PE resource type and language."""
    directory = resource_directory(path)
    if not directory:
        return
    data, base, entries, offset = directory
    for kind, target in entries(base):
        if kind != rtype or not target & 0x80000000:
            continue
        for name, target in entries(base + (target & 0x7fffffff)):
            for language, leaf in entries(base + (target & 0x7fffffff)):
                if language != lang:
                    continue
                rva, size = struct.unpack_from('<II', data, base + leaf)
                start = offset(rva)
                if start is None or start + size > len(data):
                    raise ValueError(f'{path}: invalid resource extent')
                if name & 0x80000000:
                    pos = base + (name & 0x7fffffff)
                    length = struct.unpack_from('<H', data, pos)[0]
                    name = data[pos + 2:pos + 2 + 2 * length].decode('utf-16-le')
                yield name, data[start:start + size]


def tested(assets):
    """The recognized language of the extracted XP files in ASSETS, or None."""
    for lang in resource_languages(Path(assets) / 'system32/shell32.dll', RT_VERSION):
        if lang in LANGUAGES:
            return LANGUAGES[lang]
    return None


def language(assets):
    """The recognized language of ASSETS; en for XP in other languages."""
    return tested(assets) or 'en'


def warning(assets):
    """A warning when the XP files in ASSETS are in an untested language, or None."""
    if tested(assets):
        return None
    shell32 = Path(assets) / 'system32/shell32.dll'
    found = ', '.join(f'{lang:#06x}' for lang in resource_languages(shell32, RT_VERSION)) or 'none'
    return (f'Warning: this XP is not Japanese, English, or German (language of {shell32}: {found}).\n'
            'It is set up as English XP.')


if __name__ == '__main__':
    args = sys.argv[1:]
    warn = args[:1] == ['--warn']
    if len(args) != 1 + warn:
        raise SystemExit(__doc__.strip())
    if warn and (text := warning(args[-1])):
        print(text, file=sys.stderr)
    print(language(args[-1]))
