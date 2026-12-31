#!/usr/bin/env python3
"""Every test of TADR in one place: list them, run them, find the ones for a change. Run by hand; not CI.

    tests.py list                        every test: what it needs, how long it takes, what it checks
    tests.py run offline                 all that need no game, side by side
    tests.py run vote net-play           these, one after another when they need a game
    tests.py run net-fuzz -- --seed 7    one, with options of its own after the --
    tests.py changed [--run] [BASE]      the tests for what this branch changes (against the newest of
                                         upstream/master, origin/master and master, unless BASE is named)
    tests.py check                       every test file is listed here, and docs/testing.md agrees
    tests.py map                         write the table in docs/testing.md from the list below

--game DIR is the folder you play from; --exe FILE a stock TotalA.exe (default: the one in --game).
Exit code: 0 all passed, 1 one failed, 2 none failed but one you named could not run.
"""
import argparse
import concurrent.futures
import fnmatch
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import time

import drawn_move_toolchain as toolchain
from game_instances import ROOT, CannotRun, add_arguments

HERE = pathlib.Path(__file__).resolve().parent
DOC = ROOT / 'docs/testing.md'
MARKS = '<!-- tests.py map: begin -->', '<!-- tests.py map: end -->'
WINE_MSVC = pathlib.Path(os.environ.get('MSVC_BIN', pathlib.Path.home() / '.local/opt/msvc/bin/x86'))
WINE_PREFIX = os.environ.get('MSVC_WINEPREFIX', str(pathlib.Path.home() / '.local/opt/msvc-wineprefix'))


class Test:
    """`files` are the test's own, under src/DDraw/test (a * matches), the one that is started first; `watch` the sources it is for, under src/DDraw.
    One that begins with src/ is under the repository's root."""
    def __init__(self, name, needs, seconds, what, files, watch, command):
        self.name, self.needs, self.seconds, self.what = name, needs, seconds, what
        self.files, self.watch, self.command = files.split(), watch.split(), command

    @property
    def offline(self):
        return 'game' not in self.needs


def from_root(path, folder):
    return path if path.startswith('src/') else folder + path


# ---------------------------------------------------------------- how a test is started

def cpp(test, a, work):
    """A C++ test of its own: built and run (g++ with sanitizers, or MSVC)."""
    return [str(toolchain.compile(toolchain.pick('auto'), HERE / test.files[0], work / 'test', optimize=True))]


def hpi_file(test, a, work):
    """With zlib where g++ has it: without it, only the archives' stored blocks are tried."""
    source = HERE / test.files[0]
    if toolchain.pick('auto') == 'gcc':
        flags = ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter', '-O2', '-g', '-fsanitize=address,undefined']
        if subprocess.run(['g++', *flags, '-DWITH_ZLIB', str(source), '-lz', '-o', str(work / 'test')], capture_output=True).returncode == 0:
            return [str(work / 'test')]
    return cpp(test, a, work)


def script(test, a, work):
    return [sys.executable, str(ROOT / from_root(test.files[0], 'src/DDraw/test/'))]


def windows(test, a, work):
    if os.name != 'nt':
        raise CannotRun('needs Windows')
    return script(test, a, work)


def win32(work, *args):
    """Build a 32-bit Windows program in `work` with MSVC, or msvc-wine; how to start it."""
    exe = work / 'test.exe'
    env = dict(os.environ)
    if os.name == 'nt':
        cl, env = toolchain.cl(), toolchain.msvc_env()
    elif (WINE_MSVC / 'cl').exists():
        cl = str(WINE_MSVC / 'cl')
        env.update(WINEPREFIX=WINE_PREFIX, WINEDEBUG='-all')
    else:
        raise CannotRun(f'needs MSVC, or msvc-wine ($MSVC_BIN; not in {WINE_MSVC})')
    r = subprocess.run([cl, '/nologo', f'/Fe{exe.name}', *args], cwd=work, env=env, capture_output=True, text=True)
    if r.returncode:
        raise RuntimeError(r.stdout + r.stderr)
    return [str(exe)] if os.name == 'nt' else ['env', f'WINEPREFIX={WINE_PREFIX}', 'WINEDEBUG=-all', 'wine', str(exe)]


def cobvm(test, a, work):
    if os.name == 'nt':
        return script(test, a, work)
    return win32(work, '/std:c++17', '/EHa', '/O2', '/MT', '/utf-8', '/DTDRAW_CONFIG_OTA', str(HERE / 'cobvm_test.cpp'))


def factory_exit_depth(test, a, work):
    return win32(work, '/std:c++17', '/EHsc', '/O2', '/MT', '/DTDRAW_CONFIG_PROTA', str(HERE / test.files[0]))


def stock_exe(a):
    exe = a.exe or next((f for f in (pathlib.Path(a.game).iterdir() if a.game else ()) if f.name.lower() == 'totala.exe'), None)
    if not exe:
        raise CannotRun("needs the game's exe: --exe FILE or --game DIR")
    return pathlib.Path(exe).resolve()


def against_exe(test, a, work, *modules):
    exe = stock_exe(a)
    ddraw = HERE.parent
    sources = [HERE / test.files[0], *(ddraw / m for m in modules),
               *(ddraw / 'hook' / n for n in ('etc.cpp', 'Hook.cpp', 'InlineHook.cpp'))]
    return [*win32(work, '/EHsc', '/Gz', '/MT', '/Zp8', '/D_MBCS', '/DTDRAW_CONFIG_OTA', *map(str, sources),
                   '/link', '/BASE:0x10000000', '/STACK:0x10000000,0x10000', '/FIXED', '/DYNAMICBASE:NO',
                   'user32.lib', 'advapi32.lib'), str(exe)]


def transport_exe(test, a, work):
    return against_exe(test, a, work, 'NetTransportGuard.cpp', 'FunctionPatch.cpp')


def tdf_parse(test, a, work):
    """With the flags its header names: the engine's records are packed, and it frees them its own way."""
    source = str(HERE / test.files[0])
    if toolchain.pick('auto') != 'gcc':
        return win32(work, '/std:c++17', '/EHsc', '/O2', source)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', '-fno-sanitize=alignment', source,
                    '-o', str(work / 'test')], check=True)
    return ['env', 'ASAN_OPTIONS=detect_leaks=0', str(work / 'test')]


def tdf_parse_exe(test, a, work):
    exe = stock_exe(a)
    return [*win32(work, '/std:c++17', '/EHsc', '/O2', str(HERE / test.files[0]), '/link', '/BASE:0x3C0000', '/FIXED'),
            '--engine', str(exe)]


def player_info_exe(test, a, work):
    return against_exe(test, a, work, 'PlayerInfoGuard.cpp')


def in_game(test, a, work):
    return [*script(test, a, work), '--cli', a.cli, *(['--game', a.game] if a.game else [])]


def game_folder(test, a, work):
    return [*script(test, a, work), *(['--game', a.game] if a.game else [])]


def by_hand(test, a, work):
    raise CannotRun('started by hand: see docs/testing.md')


# ---------------------------------------------------------------- the tests
# needs: g++ (or MSVC), Windows, MSVC (or msvc-wine), TotalA.exe, "1 game".."3 games", "a game by hand"

NET = 'net_fuzz.py net_fuzz.json NetFuzz.cpp NetFuzz.h'
GUARDS = 'StockCode.h Net*.cpp Net*.h PlayerInfo*.* UnitMessage*.* UnitState*.* PeerMessageChecks.h'
PREQUEUE = 'FactoryPrequeue.*'
MEX = 'MexUpgrade*.* TABugFix.cpp tahook.cpp'
LUA = 'src/lua/* src/units/host.*'

TESTS = [
    Test('net-frame', 'g++', 5, 'Unpacking a network frame: what the engine unpacks, and never out of its buffers',
         'net_frame_test.cpp', 'NetFrame.h', cpp),
    Test('net-transport', 'MSVC, TotalA.exe', 15, "The transport checks against the exe's own receive code",
         'net_transport_exe_test.cpp exe_image.h', 'NetTransportGuard.* NetFrame.h StockCode.h FunctionPatch.*', transport_exe),
    Test('player-info', 'g++', 5, 'Names, colours, sides, limits and unit lists other players send',
         'player_info_rules_test.cpp', 'PlayerInfo*.*', cpp),
    Test('player-info-exe', 'MSVC, TotalA.exe', 15, "The unit types of a battle room, against the exe's own receive code",
         'player_info_exe_test.cpp exe_image.h', 'PlayerInfo*.* StockCode.h', player_info_exe),
    Test('unit-message', 'g++', 5, 'Which messages about units are refused, and that no honest one is',
         'unit_message_test.cpp', 'UnitMessage*.*', cpp),
    Test('unit-state', 'g++', 15, 'The unit state stream (0x2C)',
         'unit_state_message_test.cpp', 'UnitState*.*', cpp),
    Test('peer-message', 'g++', 5, "tdraw's own messages: whiteboard, votes, .take, file checks",
         'peer_message_checks_test.cpp', 'PeerMessageChecks.h whiteboard.*', cpp),
    Test('net-play', '2 and 3 games', 460, 'Real network games: a fight, transports, .take, a watcher and a vote; the peers agree and '
         'nothing honest is dropped. By name also a TA Forever recording', 'net_play_test.py',
         GUARDS + ' TakeClaim.* VoteReject.* ChallengeResponse.*', in_game),
    Test('net-fuzz', '2 games', 90, 'A running game is given altered messages: no crash, no freeze, no damaged heap', NET,
         GUARDS + ' CobVm.* CobInterpreter.cpp WeaponFiredExt.*', in_game),
    Test('extra-weapons', '1 game', 240, 'Units of up to sixteen weapons: aiming, targets, script threads, saved games. '
         'With `-- --join INSTANCE` six network games too',
         'extra_weapons/ingame.py extra_weapons/cobclone.py extra_weapons/README.md extra_weapons/scenarios/*.json',
         'ExtraWeapons.* WeaponFiredExt.* TargetCandidates.* TerrainFireGate.* VeterancyHack.* CobInterpreter.*', in_game),
    Test('vote', '1 game', 60, 'Who counts in a vote to reject a player, and when it carries',
         'vote_quorum_test.py', 'VoteReject.*', in_game),
    Test('vote-self', 'a game by hand', 0, 'A timeout vote never rejects the local player (Windows, a two-player game you started)',
         'vote_self_test.py', 'VoteReject.*', by_hand),
    Test('lua-units', 'MSVC', 20, 'Lua unit scripts without the game: every function and every deliberate fault of a script',
         'src/units/test/host_test.py src/units/test/host_test.c src/units/test/units/*', LUA + ' src/3rdparty/luajit/*', script),
    Test('lua-units-game', '1 game', 330, 'Lua unit scripts in the game: beside the same COB scripts, turrets, drones, forms, reloads, saved '
         'games. With `-- --join INSTANCE` network games too',
         'src/units/test/ingame/abtest.py src/units/test/ingame/*', LUA + ' LuaUnits.* LuaDrones.* LuaExtensions.* LuaFacts.* LuaCommands.* CobInterpreter.* ExtraWeapons.* UnitMessageGuard.cpp', game_folder),
    Test('lua-widgets', 'MSVC', 20, 'HUD widgets in Lua without the game: every function, every deliberate fault of a widget, and the reference against the code',
         'src/widgets/test/host_test.py src/widgets/test/host_test.c src/widgets/test/README.md src/widgets/test/*/*',
         'src/lua/* src/widgets/*.c src/widgets/*.h src/3rdparty/luajit/*', script),
    Test('lua-widgets-game', '1 game', 240, 'The HUD over the hardware renderer, in the game: widgets lie over the units, and with the Minimalistic '
         'Left Sidebar the units are where the map is, and there is one pointer. ProTA or, with `-- --mod tazero` or `escalation`, another',
         'src/widgets/test/ingame/renderer_test.py src/widgets/test/ingame/*',
         'src/widgets/draw.* FloatingHud.* HudWidgets.* HudSettings.* HardwareFrameBridge.* iddrawsurface.*', game_folder),
    Test('cobvm', 'MSVC', 15, 'The unit script interpreter, with a faulting page after every block',
         'run_cobvm_tests.py cobvm_test.cpp', 'CobVm.* CobInterpreter.cpp', cobvm),
    Test('tnt-file', 'g++', 5, 'What the map file check passes, the engine can load',
         'tnt_file_test.cpp', 'TntFile.h LeBytes.h', cpp),
    Test('tdf-parse', 'g++', 10, 'The parser of text files (.ota, .fbi, .tdf, .gui): fixed cases and random text, no stray access',
         'tdf_parse_test.cpp', 'TdfParse.h OtaFile.h', tdf_parse),
    Test('tdf-parse-exe', 'MSVC, TotalA.exe', 15, "The same texts through the exe's own parser: the same trees, or both refuse",
         'tdf_parse_test.cpp', 'TdfParse.h OtaFile.h', tdf_parse_exe),
    Test('word-wrap', 'g++', 5, "The word wrap of briefings and message boxes, against the engine's own steps",
         'word_wrap_test.cpp', 'WordWrap.h', cpp),
    Test('hpi-file', 'g++', 10, 'Archives (.hpi, .ufo, .ccx, .gp3): what is left of a damaged one, the engine can follow and unpack',
         'hpi_file_test.cpp', 'HpiFile.h ArchiveGuard.* LeBytes.h EngineFiles.h', hpi_file),
    Test('gaf-file', 'g++', 10, 'Pictures (.gaf): what the check passes, the engine can load and draw',
         'gaf_file_test.cpp', 'GafFile.h SpriteGuard.* ByteClaims.h LeBytes.h', cpp),
    Test('model-file', 'g++', 10, 'Models (.3do): what is left of a damaged one, the engine can load and draw',
         'model_file_test.cpp', 'ModelFile.h ModelGuard.* ByteClaims.h LeBytes.h', cpp),
    Test('pcx-file', 'g++', 5, 'Pictures (.pcx): read no further than the file, and a whole one as the engine reads it',
         'pcx_file_test.cpp', 'PcxFile.h PictureGuard.* pcxread.* PCX.CPP PCX.H LeBytes.h', cpp),
    Test('wav-file', 'g++', 5, "Sounds (.wav): the search for a sound's chunks always ends, and finds what the engine finds",
         'wav_file_test.cpp', 'WavFile.h SoundGuard.*', cpp),
    Test('fnt-file', 'g++', 5, 'Fonts (.fnt): every letter of a mended one can be drawn, and a whole one draws as it did',
         'fnt_file_test.cpp', 'FntFile.h FontGuard.* LeBytes.h', cpp),
    Test('list-file', 'g++', 5, 'Lists of unit limits (.lst): read no further than the file, and a whole one gives its limits',
         'list_file_test.cpp', 'ListFile.h ListGuard.*', cpp),
    Test('palette-file', 'g++', 5, 'Palettes and colour tables: never more copied than the file has',
         'palette_file_test.cpp', 'PaletteFile.h PaletteGuard.*', cpp),
    Test('megamap-features', 'g++', 5, 'Which map features are baked onto the megamap, excluding battle smudges',
         'megamap_feature_filter_test.cpp', 'MegamapFeatureFilter.h UnitMinimap.cpp MappedMAP.cpp mappedmap.h fullscreenminimap.cpp', cpp),
    Test('drawn-move', 'g++', 50, 'Drawn move formations: the geometry and the input, against a fake engine',
         'run_drawn_move_tests.py drawn_move_geometry_test.cpp drawn_move_input_test.py drawn_move_input_cases.h '
         'drawn_move_test_engine.h drawn_move_toolchain.py drawn_move_bench.py drawn_move_bench_cases.h',
         'DrawnMove*.* Widgets/VirtualKeyField.cpp dialog.cpp MegamapControl.cpp tahook.cpp config*.h',
         script),
    Test('path-shape', 'g++', 10, 'The paths a group is given, on 43 kinds of ground and goal: at the weights the rule picks they weave and '
         "wander no more than at the engine's, and none made straight is longer or worse. With crowd costs a group of 200 spreads out, two that change places keep apart, and every booking is given back",
         'path_shape_test.py path_shape_test.cpp', 'PathSearch.* PathWeight.h PathCrowd.h config*.h', script),
    Test('path-weave', '1 game', 2700, "Groups of 8 to 100, and armies of 1100, sent over many kinds of ground, made as maps: they weave no more than with the engine's scheduler, as many arrive, and no path stays booked once the units stand",
         'path_weave_test.py path_shape_test.py path_shape_test.cpp', 'PathSearch.* PathWeight.h PathCrowd.h Pathfinder.* config*.h', in_game),
    Test('build-rectangle', 'g++', 5, 'The order buildings of a dragged rectangle are laid in',
         'build_rectangle_geometry_test.cpp', 'BuildRectangle*.*', cpp),
    Test('chat-font', 'Windows', 0, 'The chat font: every size, drawn as GDI draws it',
         'chat_font_test.py chat_font_test.cpp', 'ChatFont.* ddraw.rc resource.h', windows),
    Test('prequeue', 'g++', 5, 'Selecting an unfinished factory: eligibility, the gates, rollback',
         'factory_prequeue_test.py', PREQUEUE, script),
    Test('prequeue-selection', 'g++', 5, 'Which selections take a factory',
         'factory_prequeue_selection_test.py', PREQUEUE + ' ExternQuickKey.* HardCodeFunctions.cpp MegamapControl.cpp',
         script),
    Test('prequeue-native', 'Windows', 0, "Selection and card code: the exe's bytes through the real hooks",
         'factory_prequeue_native_test.py', PREQUEUE + ' hook/*', windows),
    Test('mex', 'g++', 15, 'Extractor upgrades: placement, footprint, clearance, cancelling',
         'mex_upgrade_test.py', MEX + ' ConstructionKickout.cpp Megamap*.cpp', script),
    Test('mex-config', 'g++', 5, 'Which mods have extractor upgrades, and what the switch requires',
         'mex_upgrade_config_test.py', 'config*.h', script),
    Test('mex-menu', 'g++', 5, 'Finding the build menus', 'mex_upgrade_menu_io_test.py', 'MexUpgrade*.*',
         script),
    Test('mex-queue', 'g++', 5, 'Clearing the old extractor, with the engine\'s queue rules', 'mex_upgrade_queue_test.py',
         'MexUpgrade*.*', script),
    Test('mex-row', 'g++', 5, 'Rows of extractors: which slot asks for what', 'mex_upgrade_row_io_test.py', MEX,
         script),
    Test('mex-abi', 'Windows', 0, 'The prepared click inside a native caller', 'mex_upgrade_prepared_abi_test.py',
         'TABugFix.cpp', windows),
    Test('factory-exit-depth', 'MSVC', 5, 'Pass-A factory-exit depth grouping, shadows, submarine compositing, and restore',
         'factory_exit_depth_test.cpp', 'FactoryExitDepth*.*', factory_exit_depth),
]

# In the test folder, and not a test: what the tests share, and checks of a DLL you built
OTHER = {'tests.py', 'game_instances.py', 'verify_drawn_move_build.py', 'verify_mex_upgrade.py',
         'CHAT_FONT_TESTING.md', 'DRAWN_MOVE_TESTING.md'}


# ---------------------------------------------------------------- running

def run_one(test, a, extra):
    """(passed, failed or not run; seconds; what it said)"""
    began = time.monotonic()
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        try:
            r = subprocess.run([*test.command(test, a, pathlib.Path(folder)), *extra], cwd=ROOT, text=True, errors='replace',
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            state, said = {0: 'passed', 2: 'not run'}.get(r.returncode, 'FAILED'), r.stdout
        except (CannotRun, SystemExit) as e:        # the toolchain exits when there is no compiler
            state, said = 'not run', str(e)
        except (RuntimeError, subprocess.CalledProcessError) as e:
            state, said = 'FAILED', f'does not build: {e}'
    return state, time.monotonic() - began, said.strip()


def run(chosen, named, a, extra):
    results = {}

    def report(test, result):
        results[test.name] = result
        state, seconds, said = result
        last = said.splitlines()[-1][:110] if said else ''
        print(f'{state:<8} {test.name:<20} {seconds:4.0f} s  {last}', flush=True)
        if state == 'FAILED' or (state == 'not run' and test.name in named) or a.verbose:
            print('    ' + said[-6000:].replace('\n', '\n    '), flush=True)

    offline = [t for t in chosen if t.offline]
    with concurrent.futures.ThreadPoolExecutor(max_workers=a.jobs) as pool:
        waiting = {pool.submit(run_one, t, a, extra): t for t in sorted(offline, key=lambda t: -t.seconds)}
        for done in concurrent.futures.as_completed(waiting):
            report(waiting[done], done.result())
    for test in chosen:                             # one at a time: each has the machine to itself
        if not test.offline:
            print(f'...      {test.name} ({test.needs}, about {test.seconds} s)', flush=True)
            report(test, run_one(test, a, extra))
    count = {s: [n for n, r in results.items() if r[0] == s] for s in ('passed', 'FAILED', 'not run')}
    print(f"\n{len(count['passed'])} passed, {len(count['FAILED'])} failed, {len(count['not run'])} not run"
          + ''.join(f"\n{s}: {', '.join(n)}" for s, n in count.items() if n and s != 'passed'))
    return 1 if count['FAILED'] else 2 if set(count['not run']) & set(named) else 0


def git(*args):
    return subprocess.run(['git', '-C', str(ROOT), *args], capture_output=True, text=True).stdout.split()


def changed_files(base):
    if not base:
        merges = [m[0] for r in ('upstream/master', 'origin/master', 'master') if (m := git('merge-base', 'HEAD', r))]
        base = max(merges, key=lambda c: int(git('log', '-1', '--format=%ct', c)[0]), default='HEAD')
    elif not git('rev-parse', '--verify', '--quiet', base + '^{commit}'):
        sys.exit(f'tests.py: no commit {base}')
    return sorted({*git('diff', '--name-only', base), *git('ls-files', '--others', '--exclude-standard')})


def for_files(files):
    """The tests for these files, each with the files that call for it."""
    found = {}
    for test in TESTS:
        globs = [from_root(w, 'src/DDraw/') for w in test.watch] + [from_root(f, 'src/DDraw/test/') for f in test.files]
        if hit := [f for f in files if any(fnmatch.fnmatchcase(f, g) for g in globs)]:
            found[test.name] = hit
    return found


# ---------------------------------------------------------------- the map

def duration(test):
    return '' if not test.seconds else f'{test.seconds} s' if test.seconds < 120 else f'{test.seconds // 60} min'


def table():
    rows = ['| Test | Run it when you change | Needs | About | What it checks |', '|---|---|---|---|---|']
    for t in TESTS:
        rows.append(f"| `{t.name}` | {', '.join(f'`{w}`' for w in t.watch)} | {t.needs} | {duration(t)} | {t.what} |")
    return '\n'.join(rows)


def with_table(text):
    begin, end = (text.index(m) for m in MARKS)
    return text[:begin + len(MARKS[0])] + '\n' + table() + '\n' + text[end:]


def check():
    problems = []
    listed = {f for t in TESTS for f in t.files if not f.startswith('src/')} | OTHER
    there = {f.relative_to(HERE).as_posix() for f in HERE.rglob('*') if f.is_file() and f.parent.name != '__pycache__'}
    problems += [f'src/DDraw/test/{f} is not listed in tests.py' for f in sorted(there)
                 if not any(fnmatch.fnmatchcase(f, g) for g in listed)]
    problems += [f'tests.py lists {f}, which is not in src/DDraw/test' for f in sorted(listed) if not fnmatch.filter(there, f)]
    sources = [str(f.relative_to(HERE.parent)).replace(os.sep, '/') for f in HERE.parent.rglob('*') if f.is_file()]
    problems += [f'{t.name}: no file of src/DDraw matches {w}' for t in TESTS for w in t.watch if not w.startswith('src/') and not fnmatch.filter(sources, w)]
    problems += [f'{t.name}: there is no {f}' for t in TESTS for f in t.files + t.watch if f.startswith('src/') and not any(ROOT.glob(f))]
    # a test elsewhere in the repository belongs on the map too, by the path of its folder
    text = DOC.read_text(encoding='utf-8')
    for folder in sorted({str(pathlib.PurePosixPath(f).parent) for f in git('ls-files', '--cached', '--others', '--exclude-standard')
                          if re.search(r'(^|/)tests?/', f) and not f.startswith('src/DDraw/test/')}):
        if not any(str(p) in text for p in (pathlib.PurePosixPath(folder), *pathlib.PurePosixPath(folder).parents)
                   if re.search(r'(^|/)tests?(/|$)', str(p))):
            problems.append(f'docs/testing.md does not mention {folder}')
    if with_table(text) != text:
        problems.append('the table in docs/testing.md is not what tests.py lists: run tests.py map')
    print('\n'.join(problems) or f'{len(TESTS)} tests, every file listed, docs/testing.md agrees')
    return 1 if problems else 0


def main():
    argv, extra = sys.argv[1:], []
    if '--' in argv:
        at = argv.index('--')
        argv, extra = argv[:at], argv[at + 1:]
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('do', choices=('list', 'run', 'changed', 'check', 'map'))
    p.add_argument('names', nargs='*', help='run: tests, offline or all; changed: the commit to compare with')
    add_arguments(p)
    p.add_argument('--exe', help='a stock TotalA.exe')
    p.add_argument('--run', action='store_true', help='changed: run them')
    p.add_argument('--jobs', type=int, default=max(1, min(8, (os.cpu_count() or 2) // 2)), help='offline tests at once')
    p.add_argument('-v', '--verbose', action='store_true', help='print all that every test says')
    a = p.parse_args(argv)
    known = {t.name: t for t in TESTS}

    if a.do == 'list':
        for t in TESTS:
            print(f'{t.name:<20} {t.needs:<17} {duration(t):>6}  {t.what}')
        return 0
    if a.do == 'check':
        return check()
    if a.do == 'map':
        DOC.write_text(with_table(DOC.read_text(encoding='utf-8')), encoding='utf-8', newline='\n')
        return check()
    if a.do == 'changed':
        found = for_files(changed_files(a.names[0] if a.names else None))
        for name, files in found.items():
            print(f"{name:<20} {known[name].needs:<17} {duration(known[name]):>6}  for {', '.join(pathlib.PurePath(f).name for f in files[:4])}"
                  + (f' and {len(files) - 4} more' if len(files) > 4 else ''))
        if not found:
            print('no test is listed for what changed')
        if not a.run or not found:
            return 0
        print()
        return run([known[n] for n in found], set(), a, extra)

    groups = {'offline': [t.name for t in TESTS if t.offline], 'all': list(known)}
    if not a.names:
        p.error('run what? ' + ', '.join([*groups, *known]))
    if unknown := [n for n in a.names if n not in known and n not in groups]:
        p.error(f"no such test: {', '.join(unknown)} (tests.py list)")
    chosen = dict.fromkeys(n for given in a.names for n in groups.get(given, [given]))
    if extra and len(chosen) != 1:
        p.error('options after -- go with one test')
    return run([known[n] for n in chosen], {n for n in a.names if n in known}, a, extra)


if __name__ == '__main__':
    sys.exit(main())
