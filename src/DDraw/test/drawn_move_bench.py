#!/usr/bin/env python3
"""Time DrawnMove.cpp (optimised) against the fake engine: idle, per mouse move
and frame while dragging, and per release for 2..1500 units. Module cost only."""
from pathlib import Path
import argparse
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import drawn_move_toolchain as toolchain  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--compiler', choices=('auto', 'gcc', 'msvc'), default='auto')
args = parser.parse_args()
compiler = toolchain.pick(args.compiler)

root = Path(__file__).resolve().parent
source = (root.parent / 'DrawnMove.cpp').read_text(encoding='utf-8')
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include') or line == '#include "config.h"')
source = source.replace('__try', '').replace('__finally', '')
with tempfile.TemporaryDirectory() as temp:
    path = Path(temp)
    for header in (root.parent).glob('config*.h'):
        (path / header.name).write_bytes(header.read_bytes())
    profile = path / 'config_escalation.h'
    text, count = re.subn(r'(#define\s+DRAWN_MOVE_FORMATIONS_ENABLE\s+)[01]\b', r'\g<1>1',
                          profile.read_text(encoding='utf-8', errors='replace'))
    assert count == 1
    profile.write_text(text, encoding='utf-8')
    (path / 'bench.cpp').write_text('#include "drawn_move_test_engine.h"\n#include <random>\n' + source +
                                    '\n#include "drawn_move_bench_cases.h"\n', encoding='utf-8')
    binary = toolchain.compile(compiler, path / 'bench.cpp', path / 'bench', includes=(path, root, root.parent),
                               defines=['TDRAW_CONFIG_ESCALATION', 'DRAWN_MOVE_TEST_PREVIEW=1'],
                               optimize=True, sanitize=False)
    subprocess.run([str(binary)], check=True)
