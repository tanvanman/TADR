"""What the tests that need a running game share: tadr-cli, and instances of this checkout's own.

An instance keeps the DLL it was made for. So each checkout has its own, named after its path: a test
never runs another checkout's build, and two checkouts can be tested without getting in each other's way.
"""
import hashlib
import json
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
DDRAW = ROOT / 'src/DDraw'
HEADLESS = [] if os.name == 'nt' else ['--headless']
# What the log says when a check on network messages has acted
GUARD_ACTED = re.compile(r'\[(NetTransport|PlayerInfo|UnitMessage|UnitState)Guard\](?! installed)'
                         r'|ignoring command|which nothing here bears out|stopped a thread')


class CannotRun(Exception):
    """The test could not be run, which says nothing about the change: exit code 2."""


def add_arguments(parser):
    parser.add_argument('--game', help="the folder you play from, to make the instances the first time "
                                       "(default: the one in tadr-cli's local.json)")
    parser.add_argument('--cli', default=os.environ.get('TADR_CLI', str(ROOT / '.agents/skills/tadr-drive/scripts/tadr-cli')),
                        help='tadr-cli (default: $TADR_CLI, else the checkout\'s)')


def names(count, fuzz=False):
    """This checkout's instances: short, as an instance's name is its player's nickname."""
    digest = hashlib.sha256(str(ROOT).encode()).hexdigest()[:4]
    return [f"{'f' if fuzz else 't'}{digest}-{letter}" for letter in 'abcdef'[:count]]


def start_with(peers, options, ours, at='READY0', watchers=0):
    """tadr-cli mp start with `options`, and `ours(tadr_cli)` called before its first step that names the gadget `at`:
    READY0 is in the battle room once everyone has joined, MULTI at the main menu once every game is launched."""
    # mp start has no option for who is allied or watches, so its own steps are called here, with ours added
    from tadrdrive import netgame
    from tadrdrive.cli import run_verb
    step, roster, called = netgame.tadr_cli, netgame.roster, []

    def with_ours(*args):
        if at in args and not called:
            called.append(1)
            ours(step)
        return step(*args)

    def with_watchers(pipe):        # it waits for a unit of every player, and a watcher has none
        r = roster(pipe)
        r['units'] = [*r['units'], *({'owner': 90 + i} for i in range(watchers))]
        return r
    netgame.tadr_cli, netgame.roster = with_ours, with_watchers
    try:
        run_verb('mp', 'start', *peers, *options, *HEADLESS)
    except SystemExit as e:
        if e.code:
            raise RuntimeError(f'mp start: {e.code}') from None
    finally:
        netgame.tadr_cli, netgame.roster = step, roster
    if not called:
        raise RuntimeError(f"mp start: no step named {at}; tadr-cli's lobby walk has changed")


class Games:
    def __init__(self, cli, game=None, mod='ota', fuzz=False):
        python = pathlib.Path(cli).with_name('tadr-cli.py')
        sys.path.insert(0, str(pathlib.Path(cli).resolve().parent))
        from tadrdrive import core      # the tool's own answers on where an instance keeps what
        self.core = core
        self.argv = [sys.executable, str(python)] if python.exists() else [cli]
        self.game, self.mod, self.fuzz = game, mod, fuzz
        self.dll = DDRAW / f"Public/{mod}-tadr_debug_pipe{'-tadr_net_fuzz' if fuzz else ''}/tdraw.dll"

    def cli(self, *args, timeout=240, check=True):
        r = subprocess.run([*self.argv, *map(str, args)], capture_output=True, text=True, timeout=timeout)
        said = (r.stdout + r.stderr).strip()
        if check and r.returncode:
            raise RuntimeError(f"tadr-cli {' '.join(map(str, args))}: {said[-400:]}")
        return said

    def folder(self, name):
        """The game's folder in the instance."""
        return self.core.Inst(name).gamedir

    def log(self, name):
        """The lines of tdrawlog.txt, without their first column."""
        file = self.folder(name) / 'tdrawlog.txt'
        return [t.split('--- ')[-1] for t in file.read_text(errors='replace').splitlines()] if file.exists() else []

    def errors(self, name):
        """ErrorLog.txt: crashes, and faults the game survived."""
        file = self.core.error_log(self.core.Inst(name))
        return file.read_text(errors='replace') if file.exists() else ''

    def crashed(self, name):
        return bool(self.core.ta_report(self.errors(name)))

    def ready(self, wanted):
        """Make the instances that do not exist yet; refuse one that runs or was made for another build."""
        if not self.dll.exists():
            raise CannotRun(f'{self.dll} is not built: see "Building for the game tests" in docs/testing.md')
        newer = [f for pattern in ('*.cpp', '*.h') for f in DDRAW.rglob(pattern)
                 if f.stat().st_mtime > self.dll.stat().st_mtime and (f.parent.name != 'test' or f.stem == 'NetFuzz')]
        if newer:
            print(f'NOTE: {newer[0].relative_to(ROOT)} is newer than the DLL under test: build it again '
                  f'to test your last change', flush=True)
        there = {i['name']: i for i in json.loads(self.cli('ls', '--json'))}
        for name in wanted:
            if name not in there:
                print(f'making the instance {name}', flush=True)
                try:
                    self.cli('create', name, '--mod', self.mod, '--tadr', ROOT, '--dll', self.dll,
                             *(['--game', self.game] if self.game else []))
                except RuntimeError as e:
                    raise CannotRun(f'{e}\n(--game names the folder you play from)') from None
            elif there[name]['running']:
                raise CannotRun(f'{name} is already running')
            elif pathlib.Path(there[name]['dll']) != self.dll:
                raise CannotRun(f"{name} was made for {there[name]['dll']}, not for {self.dll}")

    def stop(self, wanted):
        for name in wanted:
            self.cli('stop', name, check=False)
