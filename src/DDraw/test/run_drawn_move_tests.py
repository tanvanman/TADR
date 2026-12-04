#!/usr/bin/env python3
"""All drawn-move checks.

    python src/DDraw/test/run_drawn_move_tests.py [--bench] [--dll src/DDraw/Public/tdraw.dll]

Geometry tests, then DrawnMove.cpp against a fake engine in every build variant.
--bench adds timings; --dll checks that a built tdraw.dll has the feature on the megamap.
"""
from pathlib import Path
import argparse
import subprocess
import sys
import tempfile

here = Path(__file__).resolve().parent
sys.path.insert(0, str(here))
import drawn_move_toolchain as toolchain  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument('--compiler', choices=('auto', 'gcc', 'msvc'), default='auto')
parser.add_argument('--quick', action='store_true', help='Input test: shipping variants only')
parser.add_argument('--bench', action='store_true', help='Also run the timing benchmark')
parser.add_argument('--dll', help='Also check this built tdraw.dll')
args = parser.parse_args()
compiler = toolchain.pick(args.compiler)

print('== 1/3 geometry ==', flush=True)
with tempfile.TemporaryDirectory() as temp:
    binary = toolchain.compile(compiler, here / 'drawn_move_geometry_test.cpp', Path(temp) / 'geometry')
    subprocess.run([str(binary)], check=True)

print('== 2/3 input (production DrawnMove.cpp, fake engine) ==', flush=True)
subprocess.run([sys.executable, str(here / 'drawn_move_input_test.py'), '--compiler', compiler]
               + (['--quick'] if args.quick else []), check=True)

if args.bench:
    print('== 3/3 benchmark ==', flush=True)
    subprocess.run([sys.executable, str(here / 'drawn_move_bench.py'), '--compiler', compiler], check=True)

if args.dll:
    data = Path(args.dll).read_bytes()
    marker = b'[DrawnMove] compiled-megamap=enabled'
    if marker not in data:
        raise SystemExit(f'FAIL: {args.dll} lacks {marker.decode()}')
    print(f'{args.dll}: drawn-move formations with the megamap route')
print('All drawn move checks passed')
