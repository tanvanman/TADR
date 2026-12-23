#!/usr/bin/env python3
"""CobVm's offline test (cobvm_test.cpp): the fixed run, or fuzzing by hand.

    python src/DDraw/test/run_cobvm_tests.py                          the fixed run, about 5 s
    python src/DDraw/test/run_cobvm_tests.py --fuzz 600 [--jobs 8]    random cases, 600 s a job
    python src/DDraw/test/run_cobvm_tests.py --repro load 1234        one case of a finding, verbose
      --corpus DIR   also every .cob file under DIR: scripts you extracted from mods you have
                     (with --fuzz or --repro: the fixed run uses its own files only)
      --out DIR      keep the script file of each finding there
      --seed N       the first seed of a fuzz run (else from the clock), to run one again

The fixed run is the same cases every time, so a failure is the change, not the seed: run it on any
change to CobVm.cpp. Fuzzing tries new cases every run and suits someone changing the interpreter;
a finding prints its mode, its seed and whether its objects had more records than the engine's
eight, for --repro (with the same --corpus): --repro load 1234 more.

It builds CobVm.cpp alone, so CobInterpreter.cpp -- the engine hooks, the unit-id bound, the script
file's lifetime across the engine's read and release, the refused-type gate -- is not exercised here;
the in-game VERIFY build and the game runs cover it.

Windows, Python 3.10 or later, and MSVC (found by vswhere, on every run: the compiler's version is
part of the build's key) only: the test catches a stray access with guard pages and
structured exceptions. It builds CobVm.cpp with OTA's config, where COB_INTERPRETER_ENABLE is on;
the file is the same in every config. The binary is kept in the user's temp folder, named by a hash
of everything it is built from, so a run with nothing changed skips the compile.
"""
from pathlib import Path
import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import time

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import drawn_move_toolchain as toolchain  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
mode = parser.add_mutually_exclusive_group()
mode.add_argument('--fuzz', type=int, metavar='SECONDS', help='fuzz for SECONDS in each job')
mode.add_argument('--repro', nargs='+', metavar=('MODE', 'SEED'),
                  help='run one case again, verbose: the mode, the seed and the word after it (more or eight) of a finding')
parser.add_argument('--jobs', type=int, help='fuzz in this many processes (default 1)')
parser.add_argument('--seed', type=int, help='the first fuzz seed')
parser.add_argument('--corpus', help='a folder of .cob files to add to the pool')
parser.add_argument('--out', help='a folder for the script file of each finding')
args = parser.parse_args()

if args.repro and len(args.repro) not in (2, 3):
    parser.error('--repro takes MODE SEED [more|eight]')
if args.fuzz is None and (args.jobs is not None or args.seed is not None):
    parser.error('--jobs and --seed go with --fuzz')

if sys.version_info < (3, 10):
    raise SystemExit('run_cobvm_tests.py needs Python 3.10 or later')
if os.name != 'nt':
    raise SystemExit('cobvm_test runs on Windows: it catches stray accesses with guard pages and structured exceptions')

extra = []
if args.corpus:
    extra += ['--corpus', str(Path(args.corpus).resolve())]
if args.out:
    Path(args.out).mkdir(parents=True, exist_ok=True)
    extra += ['--out', str(Path(args.out).resolve())]

# One build kept in the user's temp folder, named by a hash of everything it is built from: its
# sources, every header it could include, how this script builds it, the toolchain's flags and the
# compiler's version. It is built in a folder of its own and moved into place, so a half-built build is
# never run; when two runs build the same one, the second uses the first's. Its symbols follow it when
# they can, are only for debugging, and name the source files of the checkout that built it. Builds
# unused for a week are removed.
BUILD = dict(compiler='msvc', source=here / 'cobvm_test.cpp', defines=('TDRAW_CONFIG_OTA',), optimize=True)
vcvars = toolchain._vcvars()
SOURCES = [here / 'cobvm_test.cpp', here.parent / 'CobVm.cpp', here / 'drawn_move_toolchain.py',
           vcvars.parent / 'Microsoft.VCToolsVersion.default.txt', *sorted(here.parent.glob('*.h'))]
# the source by name: its bytes are in SOURCES, and checkouts of the same tree share one build
key = hashlib.sha256(repr(sorted((k, v.name if isinstance(v, Path) else str(v)) for k, v in BUILD.items())).encode() +
                     str(vcvars).encode())
for source in SOURCES:
    key.update(source.name.encode() + (source.read_bytes() if source.exists() else b''))
cache = Path(tempfile.gettempdir()) / 'cobvm_test'
name = f'cobvm_test-{key.hexdigest()[:16]}'
binary = cache / f'{name}.exe'
try:
    os.utime(binary)                # its time is its last use: Windows rarely keeps access times
except FileNotFoundError:
    cache.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=cache, ignore_cleanup_errors=True) as work:
        built = toolchain.compile(output=Path(work) / name, **BUILD)
        try:
            os.replace(built, binary)
        except OSError:             # the same build, landed by another run and running there
            if not binary.exists():
                raise
        else:
            try:
                os.replace(built.with_suffix('.pdb'), binary.with_suffix('.pdb'))
            except OSError:
                pass
# Builds unused for a week, symbols whose build is gone, and build folders left behind (their cleanup
# can fail while a scanner holds a file); a file another job is running is skipped.
def stale(path):
    return time.time() - path.stat().st_mtime > 7 * 24 * 3600


for path in cache.iterdir():
    try:
        if path.is_dir() and path.name.startswith('tmp') and stale(path):
            shutil.rmtree(path, ignore_errors=True)
        elif path.suffix == '.exe' and stale(path):
            path.unlink()
            path.with_suffix('.pdb').unlink(missing_ok=True)
        elif path.suffix == '.pdb' and not path.with_suffix('.exe').exists() and stale(path):
            path.unlink()
    except OSError:
        pass

if args.repro:
    sys.exit(subprocess.run([str(binary), 'repro', *args.repro, *extra]).returncode)
if args.fuzz is None:
    sys.exit(subprocess.run([str(binary), *extra]).returncode)
# Each job takes its own run of seeds, 10^12 apart: no two jobs try the same case.
base = args.seed if args.seed is not None else int.from_bytes(os.urandom(4), 'little') * 10**6
jobs = [subprocess.Popen([str(binary), 'fuzz', str(args.fuzz), str(base + k * 10**12), *extra],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        for k in range(max(1, args.jobs or 1))]
failed = 0
for k, job in enumerate(jobs):
    out, _ = job.communicate()
    print(f'== job {k} ==\n{out}', end='', flush=True)
    failed += job.returncode != 0
sys.exit(1 if failed else 0)
