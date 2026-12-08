"""The session's C files built into a library for the tests (through ctypes).

It needs gcc and the development files, as bridge-wm/build.sh does."""
import ctypes
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def build(sources, packages=('glib-2.0',)):
    """SOURCES (in session/, with w4w.c) built into a library: the library, or
    what is missing to build it."""
    if not shutil.which('gcc') or not shutil.which('pkg-config'):
        return 'gcc and pkg-config'
    flags = subprocess.run(['pkg-config', '--cflags', '--libs', *packages], capture_output=True, text=True)
    if flags.returncode:
        return f'the development files of {" ".join(packages)}'
    directory = tempfile.mkdtemp(prefix='w4w-test-')
    library = Path(directory) / 'libtest.so'
    built = subprocess.run(['gcc', '-std=gnu11', '-O1', '-shared', '-fPIC', '-o', str(library),
                            *(str(ROOT / 'session' / name) for name in (*sources, 'w4w.c')),
                            '-I', str(ROOT / 'session'), *flags.stdout.split(), '-lm'],
                           capture_output=True, text=True)
    if built.returncode:
        raise RuntimeError(built.stderr)
    loaded = ctypes.CDLL(str(library))
    shutil.rmtree(directory)
    return loaded
