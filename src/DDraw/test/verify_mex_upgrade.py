#!/usr/bin/env python3
"""Verify the extractor-only DLL and compiled-out mod profiles."""
import argparse
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument('dll', type=Path)
parser.add_argument('--enabled', type=int, choices=(0, 1), required=True)
args = parser.parse_args()
data = args.dll.read_bytes()
assert data[:2] == b'MZ', 'Expected a PE DLL'
marker = b'[MexUpgrade] build=extractor-placement-v1'
assert (marker in data) == bool(args.enabled), 'Wrong extractor feature selection'
for prefix in (b'[DrawnMove]', b'[BuildRectangle]', b'[QueuePrepend]',
               b'[AlliedCursors]', b'[UnitStatsPanel]', b'[LabBuildCycles]',
               b'[MoveOrderFeedback]', b'[MainMapRadar]', b'[MultiBuild]'):
    assert prefix not in data, 'Unrelated feature included: ' + prefix.decode()
print('Verified extractor-only DLL, enabled:', args.enabled)
