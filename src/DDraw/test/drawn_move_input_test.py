#!/usr/bin/env python3
"""Run DrawnMove.cpp against a fake engine (MSVC or g++).

Not covered: SEH unwinding, engine addresses, network packets.
"""
from pathlib import Path
import argparse
import os
import re
import subprocess
import sys
import tempfile
from itertools import product

sys.path.insert(0, str(Path(__file__).resolve().parent))
import drawn_move_toolchain as toolchain  # noqa: E402

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--mod', choices=('OTA', 'PROTA', 'ESCALATION', 'BTA',
                                     'MAYHEM', 'TAZERO', 'TWILIGHT'),
                    default='ESCALATION')
parser.add_argument('--feature', choices=('on', 'off', 'both'), default='both',
                    help='Exercise the enabled implementation, disabled no-op controls, or both')
parser.add_argument('--compiler', choices=('auto', 'gcc', 'msvc'), default='auto')
parser.add_argument('--quick', action='store_true',
                    help='Only the release/preview/megamap variants that ship (4 builds instead of 18)')
args = parser.parse_args()
compiler = toolchain.pick(args.compiler)

root = Path(__file__).resolve().parent
# The megamap gate must pass double-click presses too.
overview = (root.parent / 'MegamapControl.cpp').read_text(encoding='utf-8', errors='replace')
gate_start = overview.index('#if DRAWN_MOVE_FORMATIONS_ENABLE', overview.index('bool MegaMapControl::Message('))
gate = overview[gate_start:overview.index('#endif', gate_start)]
press_condition = gate[:gate.index('{')]
assert all(message in press_condition for message in (
    'WM_LBUTTONDOWN', 'WM_RBUTTONDOWN', 'WM_LBUTTONDBLCLK', 'WM_RBUTTONDBLCLK'))
# Regression: megamap hover work runs only for a possible formation press.
assert 'DrawnMove::WantsPress()' in press_condition, 'a press without Alt must stay native on the megamap'
assert gate.index('DrawnMove::WantsPress()') < gate.index('MouseMove('), 'megamap hover refresh must be gated'
assert 'DrawnMove::Message(' in gate
# The battlefield route only spends key-state calls on a press.
hook = (root.parent / 'tahook.cpp').read_text(encoding='utf-8', errors='replace')
hook_gate = hook[hook.index('#if DRAWN_MOVE_FORMATIONS_ENABLE', hook.index('bool CTAHook::Message(')):]
hook_gate = hook_gate[:hook_gate.index('#endif')]
assert 'const bool allowFormation = press &&' in hook_gate
source = (root.parent / 'DrawnMove.cpp').read_text(encoding='utf-8')
source = '\n'.join(line for line in source.splitlines() if not line.startswith('#include') or line == '#include "config.h"')
source = source.replace('__try', '').replace('__finally', '')


def run(binary):
    subprocess.run([str(binary)], check=True, env={**os.environ, 'ASAN_OPTIONS': 'detect_leaks=0'})


with tempfile.TemporaryDirectory() as temp:
    path = Path(temp)
    # Variants come from temporary copies of config*.h, never compiler overrides.
    for header in (root.parent).glob('config*.h'):
        (path / header.name).write_bytes(header.read_bytes())
    profile = root.parent / ('config_' + args.mod.lower() + '.h')
    profile_text = profile.read_text(encoding='utf-8', errors='replace')
    variants = []
    if args.feature != 'off':
        if args.quick:
            variants.extend((1, 0, megamap, 1, 0) for megamap in (0, 1))
        else:
            variants.extend((1, debug, megamap, preview, no_orders)
                            for debug, megamap, preview, no_orders in product((0, 1), repeat=4))
    if args.feature != 'on':
        variants.extend((0, 0, megamap, 1, 0) for megamap in (0, 1))
    for number, (enabled, debug, megamap, preview, no_orders) in enumerate(variants, 1):
        print(f'[{number}/{len(variants)}] {compiler}: feature={enabled} debug={debug} '
              f'megamap={megamap} preview={preview} no_orders={no_orders}', flush=True)
        selected, count = re.subn(r'(#define\s+DRAWN_MOVE_FORMATIONS_ENABLE\s+)[01]\b',
                                  lambda match: match.group(1) + str(enabled), profile_text)
        assert count == 1
        (path / profile.name).write_text(selected, encoding='utf-8')
        variant = source.replace('#include "config.h"',
                                 f'#include "config.h"\n#undef USEMEGAMAP\n#define USEMEGAMAP {megamap}')
        (path / 'test.cpp').write_text(
            '#include "drawn_move_test_engine.h"\n' + variant +
            '\n#include "drawn_move_input_cases.h"\n', encoding='utf-8')
        defines = [f'TDRAW_CONFIG_{args.mod}', f'DRAWN_MOVE_TEST_PREVIEW={preview}',
                   f'DRAWN_MOVE_TEST_NO_ORDERS={no_orders}'] + (['_DEBUG'] if debug else [])
        binary = toolchain.compile(compiler, path / 'test.cpp', path / 'test',
                                   includes=(path, root, root.parent), defines=defines)
        data = binary.read_bytes()
        # A disabled build has no feature code or log text.
        assert (b'[DrawnMove] compiled-megamap=' in data) == bool(enabled)
        # The no-orders diagnostic exists only in debug builds.
        assert (b'DrawnMoveTestNoOrders' in data) == bool(enabled and debug)
        run(binary)
    # Without config.h the module must fail to build, not silently drop the megamap.
    (path / 'missing_config.cpp').write_text(
        '#include "drawn_move_test_engine.h"\n' + source.replace('#include "config.h"', ''), encoding='utf-8')
    if compiler == 'gcc':
        check = subprocess.run(['g++', '-E', '-I', str(root), '-I', str(root.parent),
                                str(path / 'missing_config.cpp')], capture_output=True, text=True)
        output = check.stderr
    else:
        check = subprocess.run([toolchain.cl(), '/nologo', '/E', '/I' + str(root), '/I' + str(root.parent),
                                str(path / 'missing_config.cpp')], capture_output=True, text=True,
                               env=toolchain.msvc_env())
        output = check.stdout + check.stderr
    assert check.returncode != 0 and 'DrawnMove requires config.h' in output
    print(f'{args.mod}: missing-configuration compilation guard test passed')
    # Ctrl+F2: only fields whose default is Alt take it, and only with the switch on.
    field = (root.parent / 'Widgets' / 'VirtualKeyField.cpp').read_text(encoding='utf-8', errors='replace')
    assert '#include "../config.h"' in field and '#ifndef DRAWN_MOVE_FORMATIONS_ENABLE\n#error' in field
    assert 'm_takesAlt(vk_value == VK_MENU)' in field
    dialog = (root.parent / 'dialog.cpp').read_text(encoding='utf-8', errors='replace')
    alt_fields = re.findall(r'make_shared<VirtualKeyField>\(.*VK_MENU, "(\w+)"\)', dialog)
    assert alt_fields == ['ClickSnapOverrideKey', 'DrawnMoveKey']
    body = field[field.index('bool VirtualKeyField::DoMessage('):field.index('std::string VirtualKeyField::ToString()')]
    for enabled, takes_alt in product((0, 1), repeat=2):
        (path / 'field.cpp').write_text(
            f'#include "drawn_move_test_engine.h"\n#define DRAWN_MOVE_FORMATIONS_ENABLE {enabled}\n'
            'class DialogBase;\nstruct VirtualKeyField { bool m_focused=false; int m_vk=0;\n'
            f'    const bool m_takesAlt={takes_alt};\n'
            '    bool DoMessage(DialogBase*, HWND, UINT, WPARAM, LPARAM); };\n' + body +
            '''int main() {
    VirtualKeyField f;
    auto send=[&](UINT message, WPARAM key) { return f.DoMessage(nullptr,nullptr,message,key,0); };
    for (UINT message : {WM_KEYDOWN,WM_SYSKEYDOWN,WM_CHAR}) assert(!send(message,VK_MENU) && f.m_vk==0);
    f.m_focused=true;
    assert(send(WM_KEYDOWN,'Q') && f.m_vk=='Q');
    const bool accepted=DRAWN_MOVE_FORMATIONS_ENABLE && f.m_takesAlt;
    assert(send(WM_SYSKEYDOWN,VK_MENU) == accepted);
    const int expected=accepted ? int(VK_MENU) : int('Q');
    assert(f.m_vk==expected);
    assert(!send(WM_SYSKEYDOWN,0x73) && f.m_vk==expected);   // Alt+F4
    assert(send(WM_CHAR,'x') && f.m_vk==expected);
    return 0;
}
''', encoding='utf-8')
        run(toolchain.compile(compiler, path / 'field.cpp', path / f'field{enabled}{takes_alt}', includes=(path, root, root.parent),
                              defines=['DRAWN_MOVE_TEST_PREVIEW=1', 'DRAWN_MOVE_TEST_NO_ORDERS=0']))
    print('key fields: Alt accepted only with the switch on, in the Snap Override and Formation Key fields')
