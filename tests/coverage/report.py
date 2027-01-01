"""The report of tests/coverage/run.sh: report.py FOLDER reads FOLDER/counts (and
FOLDER/base.json), and writes FOLDER/coverage.json, summary.md and notice.txt."""
from collections import defaultdict
import json
from pathlib import Path
import subprocess
import sys

NOISE = 5  # lines of a file that differ from run to run, as the tests' timing does


def go_files(profile):
    """{file: [covered, all]} statements; each test binary has lines for each block"""
    blocks = {}
    for line in profile.read_text().splitlines()[1:]:
        place, statements, count = line.rsplit(' ', 2)
        blocks[place] = int(statements), blocks.get(place, (0, False))[1] or count != '0'
    files = defaultdict(lambda: [0, 0])
    for place, (statements, ran) in blocks.items():
        file = files[place.rsplit(':', 1)[0].removeprefix('win4wine/')]
        file[0] += statements * ran
        file[1] += statements
    return dict(files)


def c_files(summary):
    return {file['filename']: [file['line_covered'], file['line_total']]
            for file in json.loads(summary.read_text())['files']}


def total(files, folder=''):
    """The percentage of the files in FOLDER, or None"""
    counts = [count for name, count in files.items() if name.startswith(folder)]
    lines = sum(count[1] for count in counts)
    return 100 * sum(count[0] for count in counts) / lines if lines else None


def change(new, old):
    if new is None or old is None:
        return f'{new:.1f}% (new)' if old is None else f'{old:.1f}% → gone'
    return f'{old:.1f}% → {new:.1f}% ({round(new - old, 1) + 0.0:+.1f})'


def main():
    folder = Path(sys.argv[1])
    commit = subprocess.check_output(['git', 'rev-parse', '--short', 'HEAD'], text=True).strip()
    parts = {'Linux programs (C), lines': c_files(folder / 'counts/c.json'),
             'w4w (Go), statements': go_files(folder / 'counts/go.out')}
    (folder / 'coverage.json').write_text(json.dumps({'commit': commit, 'parts': parts}))
    base = folder / 'base.json'
    base = json.loads(base.read_text()) if base.exists() else None

    def show(part, name=''):
        new = total(parts[part], name)
        return change(new, total(base['parts'].get(part, {}), name)) if base else f'{new:.1f}%'

    notice = '; '.join(f'{part}: {show(part)}' for part in parts)
    lines = ['## Test coverage', '',
             f'Compared with `{base["commit"]}`.' if base else 'There is no earlier run to compare with.', '',
             '| | Coverage |', '|---|---|']
    for part, files in parts.items():
        lines.append(f'| **{part}** | **{show(part)}** |')
        if 'C)' in part:
            lines += [f'| `{name}` | {show(part, name)} |' for name in sorted({file.split('/')[0] + '/' for file in files})]
    lines += ['', 'Not measured: the Windows programs in C, and the Wine patches. The tests that need Wine or '
                  "Windows' files do not run here, so more is tested than this shows. "
                  'A tenth of a percent can differ from run to run.']
    if base:
        moved = []
        for part, files in parts.items():
            old = base['parts'].get(part, {})
            for name in files.keys() | old.keys():
                now, before = files.get(name), old.get(name)
                if now and before and now[1] == before[1] and abs(now[0] - before[0]) <= NOISE:
                    continue
                if now != before:
                    percents = [100 * count[0] / count[1] if count and count[1] else None for count in (now, before)]
                    if percents != [None, None]:
                        moved.append((-abs((percents[0] or 0) - (percents[1] or 0)), name, change(*percents)))
        lines += ['', '### Files that changed most', '']
        lines += [f'- `{name}`: {text}' for _, name, text in sorted(moved)[:10]] or ['None.']
    lines += ['', '<details><summary>The files with the most that no test runs</summary>', '', '| File | Not run | Coverage |',
              '|---|---|---|']
    files = [(all_ - covered, name, 100 * covered / all_) for part in parts.values()
             for name, (covered, all_) in part.items() if all_]
    lines += [f'| `{name}` | {missed} | {percent:.1f}% |' for missed, name, percent in sorted(files, reverse=True)[:15]]
    lines += ['', '</details>', '']
    (folder / 'summary.md').write_text('\n'.join(lines))
    (folder / 'notice.txt').write_text(notice + '\n')
    print(notice)


main()
