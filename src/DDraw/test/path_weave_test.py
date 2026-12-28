#!/usr/bin/env python3
"""Groups sent over many kinds of ground in a running game: do the paths they are given weave for nothing?

    path_weave_test.py                       the grounds of GROUNDS, a game or two each
    path_weave_test.py --only bumps          those with this in their name; "army" for the two with armies
    path_weave_test.py --map "Painted Desert" --class large    a map of the game's own, instead
    path_weave_test.py --sizes 12,40 --seed 3
    path_weave_test.py --formation           each unit keeps its place in the group, as with a player's click
    path_weave_test.py --swap                the groups change places two by two, and meet on the way
    path_weave_test.py --original            without crowd costs, as after the player's Ctrl+F12

Each game is a level made here from path_shape_test.cpp's ground of that name (its heights and obstacles; the pictures are
plain). Four groups, from a handful to a hundred units, or two of an army's size, are each sent twice across it with one
order. While they walk, every unit's path is read from the game's memory, and path_shape_test.cpp
judges it on the same ground: a path weaves for nothing when it swings left and right 4 times or more where a straight one
was free.

Units in each other's way make paths weave under the engine's own scheduler too, and keep some from arriving. So where more
than MARGIN paths in 100 weave or fewer than MOST units arrive, the same game is played again with the engine's (the
control): ours may weave no more than MARGIN beyond it, FEWER less may arrive, and a unit may not wait LATER times as long
for its next path.

With crowd costs, each game ends with a check of their maps. While every unit walks, by an attack ordered
twice, they are turned off and on, as with the player's Ctrl+F12: every path must leave the maps and come back. Then every
unit is stopped, and none may be left.

All units of a group are sent to one point, which crowds them more than a player's click does (--formation).

It needs a build with the debug pipe and tadr-cli (docs/testing.md), g++ or MSVC, and a game folder.
Exit code: 0 passed, 1 failed, 2 could not run.
"""
import argparse
import contextlib
import json
import math
import os
import pathlib
import re
import statistics
import struct
import subprocess
import sys
import tempfile
import time

import path_shape_test
from game_instances import HEADLESS, CannotRun, Games, add_arguments, names

GROUNDS = [            # of path_shape_test.cpp, with one of its classes
    ('flat', 'small'), ('flat', 'large'), ('flat-rocks', 'small'), ('flat-woods', 'large'), ('flat-base', 'small'),
    ('bumps', 'small'), ('bumps-rocks', 'small'), ('bumps-woods', 'large'), ('rough', 'climber'), ('hills-rocks', 'small'),
    ('craters', 'small'), ('terraces', 'small'),
]
ARMIES = [('flat-rocks', 'small'), ('rough', 'climber')]        # the grounds that armies cross too
SIZES = '8,30,60,100'
ARMY = '600,500'        # in each other's way for most of the walk
UNIT_OF = {'small': 'ARMPW', 'large': 'CORMIST', 'climber': 'ARMFLEA'}
LEVEL = 'TADR paths'
MARGIN = 3.0            # paths in 100 that may weave beyond the engine's
FEWER = 5.0             # units in 100 that may arrive less (MEASURED 2026-12-27: two seeds differ by 2 to 4)
LATER = 1.5             # times the engine's ticks between two paths of a unit
MOST = 95.0             # of 100 arrived, there is no need of the engine's game
SETTLED = 3             # ticks after which a unit's path is that of the search its course names: a stamp comes before its path
LOOK = 15               # ticks between two looks at the units' paths: a unit asks again after 60 (0x44F271)
EDGE = 128              # px from the map's edge that --formation keeps every unit's goal
# A human (Arm) and a computer player (Core), in no ally group. All ten are named: a seat left out keeps what it was
SEATS = [f'--player={seat}' for seat in ('0:1:0:0:::5', '1:2:1:1:::5', *(f'{n}:0' for n in range(2, 10)))]
FROZEN = 30             # seconds without a tick

GAME_TIME, UNITS, UNIT_STRIDE = 0x38A47, 0x14357, 0x118      # tamem.h


# ---------------------------------------------------------------- the level

def picture(palette):
    """The nearest palette index of a colour."""
    colours = [palette[i:i + 3] for i in range(0, 1024, 4)]
    return lambda r, g, b: min(range(256), key=lambda i: sum((a - c) ** 2 for a, c in zip(colours[i], (r, g, b))))


def tnt(ground, near):
    """The ground (a file of path_shape_test --ground) as a .tnt: heights as they are, an obstacle a void cell, as the
    engine lets nothing pass one. Tiles: a shade by the height, darker on a slope, black under an obstacle."""
    w, h, sea = struct.unpack_from('<3I', ground)
    height, solid = ground[12:12 + w * h], ground[12 + w * h:12 + 2 * w * h]
    tiles, index, entries = bytearray(), {}, []
    shade = [bytes([near(60 + 9 * s, 70 + 8 * s, 40 + 5 * s)]) for s in range(16)]
    wet, rock = bytes([near(30, 60, 110)]), bytes([near(18, 14, 12)])

    def quarter(x, z):
        i = z * w + x
        if solid[i]:
            return rock
        if height[i] < sea:
            return wet
        around = [height[min(z + b, h - 1) * w + min(x + a, w - 1)] for a in (0, 1) for b in (0, 1)]
        return shade[max(0, min(15, height[i] // 17 - (max(around) - min(around)) // 4 + 3))]

    for z in range(0, h - 1, 2):
        for x in range(0, w - 1, 2):
            key = (quarter(x, z), quarter(x + 1, z), quarter(x, z + 1), quarter(x + 1, z + 1))
            if key not in index:
                index[key] = len(index)
                tiles += (key[0] * 16 + key[1] * 16) * 16 + (key[2] * 16 + key[3] * 16) * 16
            entries.append(index[key])
    side = 252
    small = b''.join(quarter(x * w // side, z * h // side) for z in range(side) for x in range(side))
    at = 0x40
    parts = [struct.pack(f'<{len(entries)}H', *entries),
             b''.join(struct.pack('<BHB', height[i], 0xFFFC if solid[i] else 0xFFFF, 0) for i in range(w * h)),
             bytes(tiles), b'', struct.pack('<2I', side, side) + small]
    offsets = []
    for p in parts:
        offsets.append(at)
        at += len(p)
    head = struct.pack('<12I', 0x2000, w, h, offsets[0], offsets[1], offsets[2], len(index), 0, offsets[3], sea, offsets[4], 1)
    return head.ljust(0x40, b'\0') + b''.join(parts)


def ota(w, h):
    starts = ''.join(f'[special{i}]{{specialwhat=StartPos{i + 1};XPos={x};ZPos={z};}}\n' for i, (x, z) in enumerate(
        ((640, 640), (w * 16 - 640, h * 16 - 640))))
    return (f'[GlobalHeader]\n{{\nmissionname={LEVEL};\nmissiondescription=Made by path_weave_test.py;\nplanet=Green Planet;\n'
            f'lineofsight=1;\nmapping=1;\ntidalstrength=10;\nsolarstrength=20;\nlavaworld=0;\nkillmul=50;\ntimemul=0;\n'
            f'minwindspeed=100;\nmaxwindspeed=1000;\ngravity=112;\nmaxunits=500;\nwaterdoesdamage=0;\nwaterdamage=0;\n'
            f'numplayers=2;\nsize={w // 32} x {h // 32};\nmemory=16 mb;\nuseonlyunits=;\nSCHEMACOUNT=1;\n[Schema 0]\n{{\nType=Network 1;\n'
            f'aiprofile=DEFAULT;\nSurfaceMetal=3;\nMohoMetal=30;\nHumanMetal=1000;\nComputerMetal=1000;\nHumanEnergy=1000;\n'
            f'ComputerEnergy=1000;\nMeteorWeapon=;\n[specials]\n{{\n{starts}}}\n}}\n}}\n').replace('\n', '\r\n').encode('latin1')


def ground_of(vfs, level):
    """A map of the game's as a ground: its heights, and the cells its blocking features and voids stand on. What the .ota
    adds is left out."""
    found = vfs.open(f'maps/{level.lower()}.tnt')
    if not found:
        raise CannotRun(f'the game has no map {level!r}')
    blob = found[0]
    defs = {}
    for _, archive in vfs.archives:
        for key in sorted(archive.files):
            if key.startswith('features/') and key.endswith('.tdf'):
                text = re.sub(r'//[^\n]*|/\*.*?\*/', '', archive.read(key).decode('latin1'), flags=re.S)
                for name, body in re.findall(r'\[([^\]\n]+)\]\s*\{([^{}]*)\}', text):
                    keys = {k.strip().lower(): v.strip() for k, v in re.findall(r'([\w ]+)=([^;]*);', body)}
                    number = lambda k, other: int(m.group()) if (m := re.match(r'-?\d+', keys.get(k, ''))) else other
                    defs.setdefault(name.strip().lower(), (number('blocking', 0), number('footprintx', 1), number('footprintz', 1)))
    version, w, h = struct.unpack_from('<3I', blob)
    cells, count, records = (struct.unpack_from('<I', blob, o)[0] for o in (0x10, 0x1C, 0x20))
    if version != 0x2000:
        raise CannotRun(f'{level}: not a version 2 map')
    features = [defs.get(blob[records + 0x84 * i + 4:records + 0x84 * i + 0x84].split(b'\0')[0].decode('latin1').strip().lower(), (1, 1, 1))
                for i in range(count)]
    height, solid = bytes(blob[cells:cells + 4 * w * h:4]), bytearray(w * h)
    for i in range(w * h):
        word = struct.unpack_from('<H', blob, cells + 4 * i + 1)[0]
        if word == 0xFFFC:
            solid[i] = 1
        elif word < count and features[word][0]:
            for z in range(i // w, min(h, i // w + features[word][2])):
                for x in range(i % w, min(w, i % w + features[word][1])):
                    solid[z * w + x] = 1
    return struct.pack('<3I', w, h, struct.unpack_from('<I', blob, 0x24)[0] & 0xFF) + height + bytes(solid)


# ---------------------------------------------------------------- a game

@contextlib.contextmanager
def plain_drawing(games, name):
    """cnc-ddraw drawing with GDI: headless there is no graphics card, and its OpenGL would take every core."""
    ini = games.core.find_entry(games.folder(name), 'ddraw.ini') if HEADLESS else None
    before = ini.read_bytes() if ini else None
    if ini:
        games.core.set_ini_keys(ini, 'ddraw', {'renderer': 'gdi'})
    try:
        yield
    finally:
        if ini:
            games.core.replace_file(ini, before)


class Play:
    """One ground: its level, and games on it in which the groups are made and sent twice."""

    def __init__(self, games, name, shape, work, ground, cls, real, formation=False, swap=False, original=False):
        from tadrdrive import scenario
        self.games, self.core, self.scenario, self.name, self.inst = games, games.core, scenario, name, games.core.Inst(name)
        self.shape, self.cls, self.unit = shape, cls, UNIT_OF[cls]
        self.formation, self.swap, self.original = formation, swap, original
        self.file = pathlib.Path(work) / 'ground'
        self.level = self.make_level(ground, real)

    def program(self, *args, **more):
        r = subprocess.run([str(self.shape), *map(str, args)], capture_output=True, text=True, **more)
        if r.returncode:
            raise CannotRun(f"path_shape_test {' '.join(map(str, args))}: {r.stdout}{r.stderr}")
        return r.stdout

    def make_level(self, ground, real):
        """Write the ground's file; the map's name in the game."""
        from tadrdrive.archive import Vfs
        folder = self.games.folder(self.name)
        with Vfs(folder) as vfs:
            if real:
                self.file.write_bytes(ground_of(vfs, ground))
                return ground
            palette = vfs.open('palettes/palette.pal')[0]
        self.program('--ground', ground, self.file)
        blob = self.file.read_bytes()
        maps = self.core.find_entry(folder, 'maps') or folder / 'maps'
        maps.mkdir(exist_ok=True)
        self.core.replace_file(maps / f'{LEVEL}.tnt', tnt(blob, picture(palette)))
        self.core.replace_file(maps / f'{LEVEL}.ota', ota(*struct.unpack_from('<2I', blob)))
        return LEVEL

    # what the game's memory says
    def number(self, at):
        return self.core.read_u32(self.pipe, at)

    def tick(self):
        return self.number(self.main + GAME_TIME)

    def look(self, slots, paths):
        """Add to `paths`, by the unit and the tick of the search, the corners (px) of each path not seen before.

        TADR's scheduler stamps a unit when it chooses it: the path may come a tick later, and one not searched by then
        has its old stamp back."""
        now = self.tick()
        for unit in slots:
            if unit not in self.course:
                self.course[unit] = self.number(self.number(self.units + unit * UNIT_STRIDE))
            tail = self.core.read_bytes(self.pipe, self.course[unit] + 0x4C, 0x1C)     # corners 16 to 19, their count, the tick, the flags
            count, asked, flags = struct.unpack_from('<3I', tail, 0x10)
            if flags & 1 and 3 <= count <= 20 and asked + SETTLED <= now and (unit, asked) not in paths:
                words = struct.unpack('<40h', self.core.read_bytes(self.pipe, self.course[unit] + 0x0C, 0x40) + tail[:0x10])
                paths[unit, asked] = list(zip(words[0:2 * count:2], words[1:2 * count:2]))

    def apply(self, lines, units=0, clear=0):
        """The units made, in the order of the lines."""
        r = self.scenario._scn_apply(self.inst, f'v1 seed=0 clear={clear} onerror=abort units={units} feats=0\n' + '\n'.join(lines) + '\nend\n')
        if r.get('errors'):
            raise RuntimeError(f"scenario: {r['errors'][:3]}")
        return [u['engine_index'] for _, u in sorted(r['units'].items(), key=lambda u: int(u[0]))]

    def run(self, sizes, seed, engine=False):
        """A game, served by the engine's scheduler if `engine`: what its paths were like."""
        plan = json.loads(self.program('--plan', self.file, self.cls, seed, sizes))
        if self.swap:
            for a, b in zip(plan[::2], plan[1::2]):
                a['legs'][1:], b['legs'][1:] = [b['legs'][0], a['legs'][0]], [a['legs'][0], b['legs'][0]]
        os.environ['TADR_PIPE_ENGINE_PATHS'] = '1' if engine else '0'
        try:
            try:
                self.games.cli('launch', self.name, *HEADLESS, '--map', self.level, '--speed', 0, *SEATS)
                self.games.cli('skirmish', self.name, '--mapping', 'mapped', '--los', 'permanent')
            except RuntimeError as e:       # never in a game, which says nothing of the paths; a crash is told below
                raise CannotRun(e) from None
            self.pipe = self.core.Pipe(self.inst)
            crowd = not engine and self.crowd()
            self.main = self.number(self.core.MAIN_PTR)
            self.units, self.course = self.number(self.main + UNITS), {}
            place = lambda i, unit, owner, x, z: f'unit {i} {unit} {owner} {x} {z} - {seed * 67 % 360} - hold - - hold -'
            # a unit each in two corners, where no group goes, so that neither side has lost
            width, height = struct.unpack('<2I', self.file.read_bytes()[:8])
            self.apply(['objective off', 'player 1 ai=off', place(0, 'ARMPW', 0, width * 16 - 400, height * 16 - 400),
                        place(1, 'CORAK', 1, 400, 400)], units=2, clear=1)
            for g in plan:
                g['slots'] = self.apply([place(i, self.unit, 0, x, z) for i, (x, z) in enumerate(g['units'])], units=len(g['units']))
            result = self.judged(*self.walk(plan))
            if crowd:
                self.check_bookings(plan)
            self.check_served(engine)
            return result
        except SystemExit:                  # tadrdrive's, which has said why
            raise RuntimeError('the game or its pipe was lost') from None
        finally:
            self.games.stop([self.name])
            if report := self.core.ta_report(self.games.errors(self.name)):
                raise RuntimeError(self.core.crash_summary(self.inst, report))

    def crowd(self):
        """Whether the game's paths have crowd costs, which --original turns off."""
        said = self.pipe.ask('crowd_paths 0' if self.original else 'crowd_paths')
        if said.startswith('ERR unknown command'):
            return False                    # a build without them
        if f'on={int(not self.original)} ' not in said:
            raise CannotRun(f'crowd_paths: {said}')
        return not self.original

    def check_bookings(self, plan):
        """The paths on the crowd's maps, as the switch is turned and as the units stop."""
        def booked(ask, until, wrong):
            said, limit = self.pipe.ask(ask), self.tick() + 600         # an army's searches take their time
            while not until(now := {k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', said)}):
                if self.tick() > limit:
                    raise RuntimeError(f'{wrong}: {said}')
                self.wait(self.tick() + 5)
                said = self.pipe.ask('crowd_paths')
            return now
        none = lambda now: now['routes'] == now['booked'] == 0
        units = [(g, s) for g in plan for s in g['slots']]
        for _ in range(2):          # an attack's goal is wide: the second time set goal keeps the path and asks for no search (0x44F310)
            self.apply([f"order @{s}:{self.unit} attack pos {g['legs'][1][0]} {g['legs'][1][1]}" for g, s in units])
            self.wait(self.tick() + 30)
        walking = booked('crowd_paths', lambda now: now['routes'] > len(units) / 3, 'few units have a path booked')['routes']
        booked('crowd_paths 0', none, 'crowd costs are off, and paths are left on the maps')
        booked('crowd_paths 1', lambda now: now['routes'] > walking / 2, 'crowd costs are on again, and few units have a path booked')
        self.apply([f'order @{s}:{self.unit} stop' for _, s in units])
        booked('crowd_paths', none, 'paths are left on the maps of units that stand')

    def check_served(self, engine):
        """By the DLL's log, the scheduler asked for served the whole game."""
        log = [line for line in self.games.log(self.name) if '[Pathfinder]' in line]
        said = lambda what: next((line for line in log if what in line), None)
        if not said('[Pathfinder] installed'):
            raise RuntimeError(f"TADR's pathfinder is not installed: {log}")
        if engine and not said('TADR_PIPE_ENGINE_PATHS asks'):
            raise CannotRun("the DLL does not know TADR_PIPE_ENGINE_PATHS: build it again")
        if not engine and (gave_up := said("the engine's scheduler serves")):
            raise RuntimeError(gave_up)

    def walk(self, plan):
        """(every path the units were given, by the unit and the tick of its search; the share of the walks that were ended)"""
        paths, arrived = {}, 0
        width, height = struct.unpack('<2I', self.file.read_bytes()[:8])
        self.wait(self.tick() + 60)
        for leg in (1, 2):
            goal = {}
            for g in plan:
                (x, z), (x0, z0) = g['legs'][leg], g['legs'][0]
                on = lambda at, cells: min(max(at, EDGE), cells * 16 - EDGE)
                to = [(on(x + a - x0, width), on(z + b - z0, height), 80) if self.formation else (x, z, g['rest']) for a, b in g['units']]
                self.apply([f'order @{s}:{self.unit} move pos {a} {b}' for s, (a, b, _) in zip(g['slots'], to)])
                goal.update(zip(g['slots'], to))
            walking, limit = set(goal), self.tick() + 2400
            while (now := self.tick()) < limit and len(walking) > 0.03 * len(goal):
                for u in self.core.roster(self.pipe)['units']:
                    s = u['engine_index']
                    if s in walking and math.dist(u['world'][:2], goal[s][:2]) < goal[s][2]:
                        walking.remove(s)
                self.look(walking, paths)
                self.wait(now + LOOK)
            arrived += len(goal) - len(walking)
        return paths, arrived / (2 * len(goal))

    def wait(self, until):
        last, since = 0, time.monotonic()
        while (now := self.tick()) < until:
            if now != last:
                last, since = now, time.monotonic()
            elif time.monotonic() - since > FROZEN:     # the pipe answers for a game that hangs
                raise RuntimeError(f'the game stands still at tick {now}')
            time.sleep(0.05)

    def judged(self, paths, arrived):
        lines = ''.join(' '.join(f'{x},{z}' for x, z in corners) + '\n' for corners in paths.values())
        verdicts = [[float(v) for v in line.split()] for line in self.program('--judge', self.file, self.cls, input=lines).splitlines()]
        long = [(weaves, length, base) for weaves, length, base in verdicts if length > 40 and base]
        if len(long) < 40:
            raise RuntimeError(f'only {len(long)} long paths were seen')
        weave, length, base = map(sum, zip(*long))
        searches = sorted(paths)
        waits = [b[1] - a[1] for a, b in zip(searches, searches[1:]) if a[0] == b[0]]
        return {'paths': len(long), 'weave': 100 * weave / len(long), 'longer': 100 * (length / base - 1), 'arrived': 100 * arrived,
                'wait': statistics.median(waits or [0])}


def title(ground, cls, sizes):
    return f"{ground}, {cls}{', army' if sizes == ARMY else ''}"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    add_arguments(p)
    p.add_argument('--only', default='', help='the grounds with this in their name')
    p.add_argument('--map', help="a map of the game's own")
    p.add_argument('--class', dest='cls', default='small', choices=UNIT_OF, help="--map's units")
    p.add_argument('--sizes', help=f'units in each group (default {SIZES}, and {ARMY} for the armies)')
    p.add_argument('--formation', action='store_true', help='each unit keeps its place in the group')
    p.add_argument('--swap', action='store_true', help='the groups change places two by two')
    p.add_argument('--original', action='store_true', help='without crowd costs')
    p.add_argument('--seed', type=int, default=1, help='another choice of places')
    a = p.parse_args()
    grounds = [(*g, a.sizes or SIZES) for g in GROUNDS] + [(*g, ARMY) for g in ARMIES if not a.sizes]
    chosen = [(a.map, a.cls, a.sizes or SIZES)] if a.map else [g for g in grounds if a.only in title(*g)]
    if not chosen:
        p.error(f'no ground has {a.only!r} in its name')
    failed = []
    try:
        games = Games(a.cli, a.game)
        name = names(1)[0]
        games.ready([name])
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work, plain_drawing(games, name):
            shape = path_shape_test.build(work)
            for ground, cls, sizes in chosen:
                where = title(ground, cls, sizes)
                play = Play(games, name, shape, work, ground, cls, bool(a.map), a.formation, a.swap, a.original)
                try:
                    ours = play.run(sizes, a.seed)
                    control = play.run(sizes, a.seed, engine=True) if ours['weave'] > MARGIN or ours['arrived'] < MOST else None
                except RuntimeError as e:
                    ok, said = False, str(e)
                else:
                    ok = not control or (ours['weave'] <= control['weave'] + MARGIN and ours['arrived'] >= control['arrived'] - FEWER
                                         and ours['wait'] <= control['wait'] * LATER)
                    said = (f"{ours['weave']:5.1f}% of {ours['paths']} long paths weave for nothing"
                            + (f" (the engine's: {control['weave']:.1f}% of {control['paths']})" if control else '')
                            + f", {ours['longer']:+.1f}% longer than alone at the base weight; {ours['arrived']:.0f}% arrived"
                            + (f" (the engine's: {control['arrived']:.0f}%)" if control else '')
                            + f", a new path every {ours['wait']:.0f} ticks" + (f" ({control['wait']:.0f})" if control else ''))
                if not ok:
                    failed.append(where)
                print(f"{'ok  ' if ok else 'FAIL'} {where:<24} {said}", flush=True)
    except CannotRun as e:
        print(f'could not run: {e}')
        if not failed:
            return 2
    print(f"{len(failed)} of {len(chosen)} grounds fail: {'; '.join(failed)}" if failed else f'no worse than the engine on {len(chosen)} grounds')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
