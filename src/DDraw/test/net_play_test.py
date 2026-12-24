#!/usr/bin/env python3
"""Play real network games, unaltered, and check that the peers agree and nothing honest is dropped.

The other half of net_fuzz.py: that one shows bad messages do no harm, this one that good ones still work.
Run by hand; not part of CI. It needs the TADR_DEBUG_PIPE build of ota, and DirectPlay that can host
(tadr-drive's references/multiplayer.md).

    net_play_test.py                                all but replay, one game after another
    net_play_test.py --only fight,transport         these
    net_play_test.py --only replay --tad FILE --replayer DIR [--mod prota] [--game DIR]

  fight      two players, land, air and missiles: units die, and the peers agree on the rest
  transport  air transports load, carry and unload units, seen the same by both peers
  take       three players; an ally's game is killed, .take hands all its units but the commander over
  watcher    a player, one who drops and a watcher: the vote about the dropped one opens, and
             they are rejected when its 90 seconds are over
  replay     Linux: join the game TA Forever's replayer.exe makes of a .tad, as a player would. DIR
             holds replayer.exe and its DLLs; neither they nor recordings are in the repository

Exit code: 0 passed, 1 failed, 2 could not run.
"""
import argparse
import collections
import json
import os
import pathlib
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time

from game_instances import GUARD_ACTED, HEADLESS, CannotRun, Games, add_arguments, names

HERE = pathlib.Path(__file__).resolve().parent
MAP = 'Two Continents'
CLEAR = [6328, 7040]                    # level ground on that map, far from every start position
KNOWN = 90                              # seconds, see take()


class Failed(Exception):
    pass


def need(ok, what):
    if not ok:
        raise Failed(what)


def until(seconds, ready):
    """Wait for `ready` to be true; what it last was."""
    end = time.monotonic() + seconds
    while True:
        value = ready()
        if value or time.monotonic() > end:
            return value
        time.sleep(1)


class Match:
    def __init__(self, games, peers):
        self.games, self.peers, self.cli, self.log, self.started = games, peers, games.cli, games.log, False

    def start(self, before_ready=None, watchers=0):
        """tadr-cli mp start. `before_ready` is called in the battle room once everyone has joined."""
        if not before_ready:
            self.cli('mp', 'start', *self.peers, '--map', MAP, *HEADLESS)
            self.started = True
            return
        # mp start has no option for who is allied or watches, so its own steps are called here, with ours added
        from tadrdrive import netgame
        from tadrdrive.cli import run_verb
        step, roster, called = netgame.tadr_cli, netgame.roster, []

        def with_ours(*args):
            if 'READY0' in args and not called:
                called.append(1)
                before_ready(step)
            return step(*args)

        def with_watchers(pipe):        # it waits for a unit of every player, and a watcher has none
            r = roster(pipe)
            r['units'] = [*r['units'], *({'owner': 90 + i} for i in range(watchers))]
            return r
        netgame.tadr_cli, netgame.roster = with_ours, with_watchers
        try:
            run_verb('mp', 'start', *self.peers, '--map', MAP, *HEADLESS)
        except SystemExit as e:
            if e.code:
                raise RuntimeError(f'mp start: {e.code}') from None
        finally:
            netgame.tadr_cli, netgame.roster = step, roster
        self.started = True

    def units(self, name, type=None, owner=None):
        return [u for u in json.loads(self.cli('roster', name, '--json'))['units']
                if type in (None, u['type']) and owner in (None, u['owner'])]

    def place(self, name, at, spacing=60, **units):
        """Give a peer units of its own."""
        with tempfile.TemporaryDirectory() as folder:
            file = pathlib.Path(folder) / 'units.json'
            file.write_text(json.dumps({
                'format': 'ta-scenario/1', 'seed': 3, 'on_error': 'skip', 'setup': {'clear_existing': False},
                'groups': [{'id': 'g', 'owner': 0, 'at': at, 'pattern': {'kind': 'grid', 'cols': 5, 'spacing': spacing},
                            'composition': [{'type': t, 'count': n} for t, n in units.items()]}]}))
            self.cli('scenario', 'apply', name, file)

    def agree(self, *peers):
        said = self.cli('mp', 'check', *(peers or self.peers), check=False)
        print('   ', said.replace('\n', '\n    '), flush=True)
        need(said.endswith('AGREE') and 'DISAGREE' not in said, 'the peers do not agree')

    def clean(self, *peers):
        """No guard dropped anything, and no game crashed."""
        for name in peers or self.peers:
            lines = [t for t in self.log(name) if GUARD_ACTED.search(t)]
            need(not lines, f'{name}: a check acted on an unaltered game: ' + '; '.join(lines[:3]))
            need(not self.games.crashed(name), f'{name} crashed')


def fight(m):
    m.start()
    for name in m.peers:
        m.cli('scenario', 'apply', name, HERE / 'net_fuzz.json')
    until(20, lambda: len({len(m.units(n)) for n in m.peers}) == 1)
    before = len(m.units(m.peers[0]))
    need(before > 60, f'only {before} units were placed')
    until(45, lambda: len(m.units(m.peers[0])) < before * 0.7)
    m.agree()
    after = len(m.units(m.peers[0]))
    need(after < before, 'nobody died: this was no fight')
    m.clean()
    return f'{before} units, {after} after the fight'


def transport(m):
    m.start()
    host = m.peers[0]
    x, y = CLEAR
    m.place(host, CLEAR, 90, ARMATLAS=2, ARMCK=2)
    until(20, lambda: all(len(m.units(n, 'ARMCK')) == 2 for n in m.peers))
    ground = max(u['height'] for u in m.units(host, 'ARMCK'))
    pairs = list(zip(m.units(host, 'ARMATLAS'), m.units(host, 'ARMCK')))
    need(len(pairs) == 2, 'the transports were not placed')
    for carrier, cargo in pairs:
        m.cli('order', host, 'load', 'unit', cargo['engine_index'], '--unit', carrier['engine_index'])

    def lifted():
        return all(u['height'] > ground + 20 for n in m.peers for u in m.units(n, 'ARMCK'))
    need(until(40, lifted), 'the cargo was not picked up on every peer')
    m.agree()
    for i, (carrier, _) in enumerate(pairs):
        m.cli('order', host, 'unload', 'pos', x + 500 + 120 * i, y, '--unit', carrier['engine_index'])

    def landed():
        return all(u['world'][0] > x + 350 and u['height'] < ground + 20 for n in m.peers for u in m.units(n, 'ARMCK'))
    need(until(60, landed), 'the cargo was not set down on every peer')
    m.agree()
    m.clean()
    return 'two units picked up, carried and set down'


def take(m):
    """The recorder hands over only the units it knows to be finished. It learns that when a unit is built, or
    from the unit's turn in the state stream. Units placed by a scenario are not built, so they need KNOWN
    seconds: without them .take leaves them behind, which is the test's doing and not a fault of .take."""
    host, ally, other = m.peers
    army = {'ARMPW': 12, 'ARMCK': 3, 'ARMSOLAR': 2}

    def allied(step):
        for name in (host, ally):       # row 1 is the other one of the two, in both lists
            step('ui', name, 'click', 'ALLY1', '--timeout', 20)
    m.start(allied)
    m.place(ally, CLEAR, **army)

    def has(owner=None):
        count = collections.Counter(u['type'] for u in m.units(host, owner=owner))
        return {t: count[t] for t in army}
    need(until(20, lambda: has() == army), "the ally's units were not placed")
    need(not any(has(0).values()), 'the host already owns them')
    time.sleep(KNOWN)
    m.cli('stop', ally)
    typed = time.monotonic()

    def done():
        nonlocal typed
        said = ' '.join(m.log(host))
        if '[TakeClaim] claiming' not in said and time.monotonic() > typed + 6:
            m.cli('keys', host, 'return', 'period', 't', 'a', 'k', 'e', 'return')
            typed = time.monotonic() + 4
        return 'executing reject' in said
    need(until(90, done), '.take did not finish')
    need(until(15, lambda: has(0) == army), f"of the ally's {army} the taker got {has(0)}")
    m.agree(host, other)
    m.clean(host, other)
    return f'the taker got all {sum(army.values())} units'


def watcher(m):
    host, dropped, watching = m.peers

    def room(step):
        step('ui', host, 'click', 'WATCHING', '--timeout', 20)      # watchers are allowed
        time.sleep(1)
        for _ in range(2):                                          # Arm, Core, Watch
            step('ui', watching, 'click', 'SIDE0', '--timeout', 20)
            time.sleep(1)
    m.start(room, watchers=1)
    need(len({u['owner'] for u in m.units(host)}) == 2, 'the third player is not a watcher: it has units')
    m.cli('stop', dropped)

    def said(what):
        return next(filter(None, (re.search(what, t) for t in m.log(host))), None)
    vote = until(90, lambda: said(r'\[VoteReject\] ProposeReject: dpid=(\d+)'))
    need(vote, 'no vote opened on the dropped player')
    opened = time.monotonic()
    need(until(120, lambda: said('reject complete for dpid=' + vote[1])), 'the dropped player was never rejected')
    m.clean(host, watching)
    return f'the dropped player was rejected {time.monotonic() - opened:.0f} s after the vote opened'


def replay(m, a):
    name = m.peers[0]
    from tadrdrive import netgame, plat_linux
    from tadrdrive.cli import run_verb
    from tadrdrive.instance import Inst
    inst, step = Inst(name), netgame.tadr_cli
    setup, player = netgame.plat.NetSetup([inst]), None
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as folder:
        work = pathlib.Path(folder)
        for f in pathlib.Path(a.replayer).iterdir():
            if f.suffix.lower() in ('.exe', '.dll'):
                shutil.copy(f, work)
        shutil.copy(a.tad, work / 'game.tad')
        log = work / 'replayer.log'
        try:
            run_verb('launch', name, '--headless', hold_fds=setup.fds())
            player = subprocess.Popen(
                ['wine', 'replayer.exe', '--demourl', f'file://{work}/game.tad', '--logfile', log.name, '--loglevel', '5'],
                cwd=work, env=plat_linux.env(inst, inst.run_state()['display']), start_new_session=True,
                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            # it opens its game several times before it is ready to be joined
            need(until(60, lambda: log.exists() and '] LOBBY' in log.read_text(errors='replace')), 'the replayer made no game')
            netgame.to_lobby(name)
            netgame.field(name, 'NICKNAME', 'WATCHER')
            # it announces version 3, and TA joins only its own: say the same
            version = json.loads(step('peek', name, '*511DE8+1:1', '--json'))['peeks'][0]['addr']
            step('pipe', name, 'write_bytes', f'{version:08x}', '03')

            def listed():
                step('ui', name, 'click', 'UPDATE', '--timeout', 10)
                return any(t.strip() for t in netgame.shown(name, 'listbox:GAMENAME').get('items') or [])
            need(until(30, listed), "the replayer's game is not listed")
            step('ui', name, 'select', 'listbox:GAMENAME', '#0')
            step('ui', name, 'click', 'JOINGAME', '--timeout', 30)
            time.sleep(4)
            step('ui', name, 'click', 'SIDE0')
            step('ui', name, 'click', 'READY0', '--timeout', 10)

            def owners():
                try:
                    return collections.Counter(u['owner'] for u in m.units(name))
                except (RuntimeError, ValueError):      # still in the room, or loading
                    return {}
            need(until(120, lambda: len(owners()) > 1), 'the recorded game did not start')
            first = sum(owners().values())
            time.sleep(a.seconds)
            last = sum(owners().values())
            need(last, 'the game ended')
            m.clean()
            return f'{first} units, {last} after {a.seconds} s'
        except (netgame.Step, SystemExit) as e:
            raise RuntimeError(str(e)) from None
        finally:
            if player:
                try:
                    os.killpg(player.pid, signal.SIGTERM)
                except ProcessLookupError:
                    pass
            m.games.stop([name])
            setup.close()


PLAYERS = {'fight': (fight, 2), 'transport': (transport, 2), 'take': (take, 3), 'watcher': (watcher, 3), 'replay': (replay, 1)}


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    add_arguments(p)
    p.add_argument('--only', help='some of: ' + ','.join(PLAYERS))
    p.add_argument('--tad', help='replay: the recording')
    p.add_argument('--replayer', help='replay: the folder of replayer.exe')
    p.add_argument('--mod', default='ota', help='replay: the mod it was played with')
    p.add_argument('--seconds', type=int, default=60, help='replay: how long to watch')
    a = p.parse_args()
    chosen = a.only.split(',') if a.only else [n for n in PLAYERS if n != 'replay']
    if unknown := set(chosen) - set(PLAYERS):
        p.error(f"no such check: {', '.join(unknown)}")
    if 'replay' in chosen and (chosen != ['replay'] or not a.tad or not a.replayer or os.name == 'nt'):
        p.error('replay runs alone, on Linux, and needs --tad and --replayer')
    if chosen != ['replay'] and a.mod != 'ota':
        p.error('only replay takes another mod')

    games = Games(a.cli, a.game, a.mod)
    failed = 0
    for name in chosen:
        check, players = PLAYERS[name]
        peers = [f'{n}{a.mod[:2]}' for n in names(1)] if name == 'replay' else names(players)
        print(f'== {name}', flush=True)
        began = time.monotonic()
        try:
            games.ready(peers)
        except CannotRun as e:
            print(f'could not run: {e}')
            return 2
        match = Match(games, peers)
        try:
            verdict = 'passed: ' + (check(match, a) if name == 'replay' else check(match))
        except Failed as e:
            verdict, failed = f'FAILED: {e}', failed + 1
        except RuntimeError as e:
            # a game that crashed or stopped answering failed; one that never started may lack DirectPlay
            crashed = [n for n in peers if games.crashed(n)]
            if not crashed and not match.started:
                print(f'could not run: {e}')
                return 2
            verdict, failed = f"FAILED: {', '.join(crashed) or 'no game'} crashed: {e}", failed + 1
        finally:
            games.stop(peers)
        print(f'{name} {verdict} ({time.monotonic() - began:.0f} s)', flush=True)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
