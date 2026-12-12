"""The checkout's w4w binary for the tests: built from w4w/ by w4w/build.sh
(without Go, an earlier build in .local/bin is used)."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def path():
    """The path of .local/bin/w4w, built first."""
    return subprocess.run([str(ROOT / 'w4w/build.sh'), '--path'], capture_output=True, text=True,
                          check=True).stdout.strip()
