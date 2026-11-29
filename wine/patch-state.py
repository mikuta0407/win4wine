#!/usr/bin/env python3
"""Detect an ordered, overlapping patch series without changing local edits."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def git_apply(source, patch, *options, check=False):
    # A source without its own .git (an unpacked tarball) must not be taken
    # for a subdirectory of an enclosing repository: git apply would then
    # skip every path outside it and still succeed.
    env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(Path(source).resolve().parent))
    result = subprocess.run(
        ["git", "-C", str(source), "apply", *options, str(patch)],
        text=True, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    if result.returncode and not check:
        raise RuntimeError(f"{patch.name}: {result.stderr.strip()}")
    return result.returncode == 0


def patch_paths(source, patches):
    if not patches:
        return set()
    paths = set()
    # Ask Git for both sides so binary patches and renames are included.
    for direction in ([], ["--reverse"]):
        result = subprocess.run(
            ["git", "-C", str(source), "apply", "--numstat", "-z",
             *direction, *map(str, patches)], capture_output=True)
        if result.returncode:
            raise RuntimeError(os.fsdecode(result.stderr).strip())
        for entry in result.stdout.split(b"\0"):
            if not entry:
                continue
            name = os.fsdecode(entry.split(b"\t", 2)[2])
            path = Path(name)
            if path.is_absolute() or ".." in path.parts:
                raise RuntimeError(f"Unsafe patch path: {name}")
            paths.add(path)
    return paths


def series_text(directory, profile):
    series = (directory / "series").read_text()
    if profile:
        series += (directory / f"series.{profile}").read_text()
    return series


def patch_list(directory, series):
    return [directory / line.strip() for line in series.splitlines()
            if line.strip() and not line.lstrip().startswith("#")]


def ensure_series(source, directory, apply=False, profile=None):
    source, directory = Path(source).resolve(), Path(directory).resolve()
    patches = patch_list(directory, series_text(directory, profile))
    missing = []
    with tempfile.TemporaryDirectory(prefix="win4wine-patches-") as temp:
        scratch = Path(temp)
        subprocess.run(["git", "init", "-q", str(scratch)], check=True)
        for relative in patch_paths(scratch, patches):
            original, copied = source / relative, scratch / relative
            if original.is_file():
                copied.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(original, copied)
        # Later patches can modify earlier hunks. Undo them on the copy first.
        for patch in reversed(patches):
            if git_apply(scratch, patch, "--reverse", "--check", check=True):
                git_apply(scratch, patch, "--reverse")
            else:
                missing.append(patch)
        # Validate the entire reconstruction before touching the real source.
        for patch in patches:
            git_apply(scratch, patch, "--check")
            git_apply(scratch, patch)
    missing.reverse()
    if apply:
        for patch in missing:
            git_apply(source, patch, "--check")
            git_apply(source, patch)
    return [patch.name for patch in missing]


def digest(directories, profile=None):
    """A digest of the series and patches in DIRECTORIES, to tell a build's patches."""
    hasher = hashlib.sha256()
    for directory in directories:
        series = series_text(directory, profile)
        hasher.update(series.encode())
        for patch in patch_list(directory, series):
            name = patch.relative_to(directory).as_posix()
            hasher.update(name.encode() + b"\0" + patch.read_bytes())
    return hasher.hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, nargs="?")
    parser.add_argument("patches", type=Path, nargs="?")
    parser.add_argument("--apply", action="store_true")
    parser.add_argument("--digest", type=Path, nargs="+", metavar="PATCHES",
                        help="print a digest of these patch directories and exit")
    parser.add_argument("--profile", choices=("win2k",), help="apply the Win2k overlay")
    args = parser.parse_args()
    if args.digest:
        print(digest(args.digest, args.profile))
        return
    if not args.source or not args.patches:
        parser.error("give the source and the patch directory")
    try:
        missing = ensure_series(args.source, args.patches, args.apply, args.profile)
    except (OSError, RuntimeError) as error:
        parser.exit(1, f"Patch series validation failed: {error}\n")
    for name in missing:
        print(f"{'Applied' if args.apply else 'Missing'} {name}")


if __name__ == "__main__":
    main()
