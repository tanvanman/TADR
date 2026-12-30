#!/usr/bin/env python3
"""The paths a group gets, over many kinds of ground: do they weave where the engine's would not? (path_shape_test.cpp)

    path_shape_test.py [options]     the test, or with path_shape_test.cpp's own options:
                                     --list, --times 1.25,3, --straight, --only TEXT, --trips N

Needs g++ or MSVC, no game. Exit code: 0 passed, 1 failed, 2 could not run.
"""
import pathlib
import subprocess
import sys
import tempfile

import drawn_move_toolchain as toolchain
from game_instances import CannotRun

HERE = pathlib.Path(__file__).resolve().parent
# PathSearch.cpp uses one thing of MSVC's own
INTRIN = '''#pragma once
#include <cstdint>
#define __forceinline inline __attribute__((always_inline))
static inline unsigned char _BitScanForward(unsigned long* at, uint32_t bits)
{
	if (!bits)
		return 0;
	*at = (unsigned long)__builtin_ctz(bits);
	return 1;
}
'''


def build(work):
    """path_shape_test.cpp, built; with OTA's switches, which every config has alike."""
    work = pathlib.Path(work)
    compiler = toolchain.pick('auto')
    if compiler == 'msvc':
        try:
            toolchain.cl()
        except SystemExit as e:
            raise CannotRun(e) from None
    includes = []
    if compiler == 'gcc':
        (work / 'gcc').mkdir(exist_ok=True)
        (work / 'gcc/intrin.h').write_text(INTRIN)
        includes = [work / 'gcc']
    return toolchain.compile(compiler, HERE / 'path_shape_test.cpp', work / 'path-shape', includes=includes,
                             defines=['TDRAW_CONFIG_OTA'], optimize=True, sanitize=False)


def main():
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work:
        return subprocess.run([str(build(work)), *sys.argv[1:]]).returncode


if __name__ == '__main__':
    try:
        sys.exit(main())
    except CannotRun as e:
        print(f'could not run: {e}')
        sys.exit(2)
