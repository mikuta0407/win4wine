#!/usr/bin/env python3
"""The install instructions name the latest release tag (or the one being released)."""
from pathlib import Path
import re
import subprocess
import unittest

ROOT = Path(__file__).resolve().parents[1]
DOCS = ["README.md", "INSTALL.md", ".github/readme/README.en.md", ".github/readme/INSTALL.en.md"]
TAG = re.compile(r"(?:git clone --branch|git checkout) (v\d+\.\d+\.\d+)\b")


def version(tag):
    return tuple(int(part) for part in tag[1:].split("."))


class ReleaseTagTests(unittest.TestCase):
    def test_docs_name_the_latest_release(self):
        named = {doc: TAG.findall((ROOT / doc).read_text()) for doc in DOCS}
        for doc, tags in named.items():
            self.assertTrue(tags, f"{doc} names no release tag")
        found = {tag for tags in named.values() for tag in tags}
        self.assertEqual(len(found), 1, f"the docs name different tags: {named}")
        tag = found.pop()
        result = subprocess.run(["git", "-C", str(ROOT), "tag", "--list", "v[0-9]*"],
                                capture_output=True, text=True)
        if result.returncode:
            self.skipTest("not a git checkout")
        tags = [t for t in result.stdout.split() if re.fullmatch(r"v\d+\.\d+\.\d+", t)]
        if not tags:
            self.skipTest("no release tags fetched")
        latest = max(tags, key=version)
        # Before the release's tag exists, its commit names it already.
        self.assertGreaterEqual(version(tag), version(latest),
                                f"the docs name {tag}; the latest release is {latest}")


if __name__ == "__main__":
    unittest.main()
