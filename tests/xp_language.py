#!/usr/bin/env python3
"""The language detected from extracted Japanese, English, or German XP media.

  tests/xp_language.py [ja=ASSETS] [en=ASSETS] [de=ASSETS]

Each ASSETS is `w4w extract`'s output of XP media in that language; `w4w
media --warn` must name the language and warn about nothing. Without ASSETS
the test is skipped. The registry profile of each language, the language of
made-up media (also an untested one) and Quick Launch's names are checked by
`go test` in w4w/ (internal/registry, internal/media, internal/stage).
"""
from pathlib import Path
import subprocess
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent / 'lib'))
import w4w  # noqa: E402

ASSETS = {}


class Language(unittest.TestCase):
    def test_media_language(self):
        if not ASSETS:
            self.skipTest('no extracted assets given')
        tool = w4w.path()
        for expected, path in ASSETS.items():
            result = subprocess.run([tool, 'media', '--warn', path], capture_output=True, text=True, check=True)
            self.assertEqual(result.stdout.strip(), expected)
            self.assertEqual(result.stderr, '')


if __name__ == '__main__':
    for arg in sys.argv[1:]:
        name, _, path = arg.partition('=')
        ASSETS[name] = path
    unittest.main(argv=sys.argv[:1])
