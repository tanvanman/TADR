#!/usr/bin/env python3
"""Check explicit per-mod extractor gates and prepare disposable CI headers."""
import argparse
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent
PROFILES = ('ESCALATION', 'PROTA', 'OTA', 'TAZERO', 'BTA', 'MAYHEM', 'TWILIGHT')
PATTERN = rb'(?m)^#define MEX_UPGRADE_ENABLE [^\r\n]*'


def select(data, value):
    assert len(re.findall(PATTERN, data)) == 1, 'Define MEX_UPGRADE_ENABLE explicitly once'
    return re.sub(PATTERN, b'#define MEX_UPGRADE_ENABLE ' + str(value).encode(), data)


def preprocess(root, profile):
    return subprocess.run(shlex.split(os.environ.get('CXX', 'g++')) + [
        '-E', '-dM', '-x', 'c++', '-I', str(root), '-DTDRAW_CONFIG_' + profile, '-'],
        input='#include "config.h"\n', text=True, capture_output=True)


def test():
    with tempfile.TemporaryDirectory(prefix='mex-config-') as folder:
        root = Path(folder)
        for path in (ROOT / 'config.h', *ROOT.glob('config_*.h')):
            shutil.copyfile(path, root / path.name)
        for profile in PROFILES:
            path = root / ('config_' + profile.lower() + '.h')
            original = path.read_bytes()
            select(original, 0)
            result = preprocess(root, profile)
            assert result.returncode == 0, result.stderr
            expected = 1 if profile == 'ESCALATION' else 0
            assert '#define MEX_UPGRADE_ENABLE ' + str(expected) in result.stdout
            for value in (0, 1):
                path.write_bytes(select(original, value))
                result = preprocess(root, profile)
                assert result.returncode == 0, result.stderr
                assert '#define MEX_UPGRADE_ENABLE ' + str(value) in result.stdout
            path.write_bytes(original)
        path = root / 'config_escalation.h'
        original = path.read_bytes()
        for value in (-1, 2):
            path.write_bytes(select(original, value))
            result = preprocess(root, 'ESCALATION')
            assert result.returncode != 0 and 'MEX_UPGRADE_ENABLE' in result.stderr
        path.write_bytes(re.sub(PATTERN + rb'\r?\n', b'', original))
        result = preprocess(root, 'ESCALATION')
        assert result.returncode != 0 and 'MEX_UPGRADE_ENABLE' in result.stderr
        no_hook = re.sub(rb'(?m)^#define TA_HOOK_ENABLE 1', b'#define TA_HOOK_ENABLE 0', original)
        # Isolate the extractor dependency: grid placement and drawn moves also
        # require TA_HOOK_ENABLE, independently of this feature.
        no_hook = re.sub(rb'(?m)^#define GRID_BUILDING_ENABLE 1', b'#define GRID_BUILDING_ENABLE 0', no_hook)
        no_hook = re.sub(rb'(?m)^#define DRAWN_MOVE_FORMATIONS_ENABLE 1', b'#define DRAWN_MOVE_FORMATIONS_ENABLE 0', no_hook)
        path.write_bytes(select(no_hook, 0))
        assert preprocess(root, 'ESCALATION').returncode == 0
        path.write_bytes(select(no_hook, 1))
        assert preprocess(root, 'ESCALATION').returncode != 0
    print('Seven explicit extractor defaults, on/off builds and invalid-gate checks passed')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--prepare-profile', choices=PROFILES)
    parser.add_argument('--value', type=int, choices=(0, 1))
    args = parser.parse_args()
    if args.prepare_profile:
        if args.value is None:
            parser.error('--value is required')
        path = ROOT / ('config_' + args.prepare_profile.lower() + '.h')
        path.write_bytes(select(path.read_bytes(), args.value))
    else:
        test()


if __name__ == '__main__':
    main()
