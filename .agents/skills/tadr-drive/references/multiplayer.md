# Network games: `tadr-cli mp`

Two or more instances in one TA network game, on one machine, through the game's own lobby; and a
check of whether the peers agree on every unit. The code: `scripts/tadrdrive/netgame.py`.

```bash
tadr-cli create h1 && tadr-cli create j1               # any instances; names of 10 characters at most
tadr-cli mp start h1 j1 --map "Two Continents"         # launch both, host on h1, j1 joins, START
tadr-cli scenario apply h1 mp-host                     # each peer applies its own half
tadr-cli scenario apply j1 mp-join
tadr-cli mp check h1                                   # pause, compare, resume: AGREE, exit 0
tadr-cli stop h1; tadr-cli stop j1
```

## What it needs: DirectPlay

TA plays a network game through DirectPlay, and **Wine's own DirectPlay cannot host one**: its
TCP/IP service provider can join a session but not create one, so no Wine process can be the host.

- **Linux**: Microsoft's DirectPlay, in each peer's Wine prefix. The files are Microsoft's
  redistributables — `dplayx.dll`, `dpwsockx.dll`, `dpmodemx.dll`, `dpnet.dll`, `dpnhpast.dll`,
  `dpnhupnp.dll`, `dplaysvr.exe`, `dpnsvr.exe` — and this repository neither ships nor fetches them:
  **finding them is yours** (they come with Windows' DirectX runtime and older DirectX
  redistributables). Put the eight in one folder and name it in `local.json` as `"directplay"`
  (`references/local-config.md`). `mp start` copies them into each peer's prefix (new files, never
  through the hardlinks a prefix shares with the template) and refuses, saying this, while the
  folder is unset or incomplete.
- **Windows**: Windows' own DirectPlay, an optional feature: Control Panel → Programs → Turn
  Windows features on or off → Legacy Components → DirectPlay, or as administrator
  `dism /online /enable-feature /featurename:DirectPlay /all`. `mp start` refuses without it.

## The port

DirectPlay's name server, `dplaysvr.exe`, listens on port 47624 for the whole machine.

- **Linux** moves each network game onto a port of its own, leased from 61000..61199 (none in the
  kernel's ephemeral range, none a process already listens on): the port is written into the
  prefix's `dplaysvr.exe` and `dpwsockx.dll`, and every peer's broker holds the lease
  (`flock` on `/tmp/tacli-dplay-<port>.lock`) for the game's life, so games run side by side. The
  port's place is known for one DirectPlay build (DirectX 9's, checked by hash); another build
  plays on 47624, one network game at a time. `tadr-cli stop` ends the prefix's name server with the
  game.
- **Windows** has the one name server for the whole machine, and it lists every game hosted on
  it to every joiner, so games run side by side on 47624: each is named after its host and joined
  by that name. The name server is Windows' own and is left running.

## Two games on one Windows desktop

Each peer needs a window. Without cnc-ddraw (OTA, BTA, TA Zero and Escalation ship none) TA takes
the whole screen, and once the second peer is up the first has "no UI to read", so `mp start` fails.
Put a copy of cnc-ddraw's `ddraw.dll` and `ddraw.ini` in each instance's `game` folder first
(`references/mods.md`); `launch` then sets a window of the game's size.

## Windows Firewall

**In short:** with the user's yes, run `tadr-cli firewall NAME...` from an administrator's prompt,
once the instances exist and before their first network game: Windows then does not ask about them.
`rm` from such a prompt removes the rules with the instances. This goes for any game that is hosted,
even one that only opens the battle room (its unit restrictions, say). Where the games are started
without administrator rights, as from a scheduled task, `mp start` cannot add the rules: add them
first from a prompt that has the rights, which an administrator's SSH session does.

A network game listens for connections, so Windows Firewall asks about a program that does and has
no rule ("Windows Security Alert"). Each instance is its own path, so without rules it asks once
for each new instance, at its first network game, in a box that stays up until someone answers it.
Either answer works for games on one machine: they connect over `127.0.0.1`, which the firewall
does not filter, and `mp start` does not wait for the answer. The answer becomes a rule for that
path, which outlives the instance. Windows' own name server, `dplaysvr.exe` ("DirectPlay Helper"),
listens too, so a machine's first network game can bring one more box, once for the machine.
`tadr-cli` adds no rule for it: it is Windows' program, and a block rule would override any rule the
user made for it for other DirectPlay games. Either answer works there as well.

Whether to add rules is the user's choice, asked once and kept in `local.json` as `"firewall"`
(`references/local-config.md`); `mp start` on Windows refuses until it is set. With `true` it gives
each peer without a rule one before the launch, when it runs as administrator; without those rights
it warns, prints the `netsh` commands that add the rules and plays on, and Windows asks about the
peers. A rule netsh cannot add (the firewall service off) is a warning too. With `false` it leaves
Windows to ask.

`tadr-cli firewall NAME...` adds the rule by hand: inbound, blocking connections from other
machines to the instance's `TotalA.exe`, every profile. A rule is the machine's, so its name is
`tadr-cli NAME` and a digest of the exe's path: another user's instance of the same name, or one
under another `TADR_DRIVE_HOME`, has a rule of its own. `--remove` takes it away, and `rm` removes
it with the instance. Adding or removing a rule needs administrator rights (a prompt opened with Run
as administrator). Without them `firewall` fails, and its error names the `netsh` commands for the
instances that need a change, to run in such a prompt (cmd or PowerShell, unless a note under them
names one); it succeeds when none needs one. `rm` without them leaves the rule and prints the
command that removes it. Under Wine there is no firewall to ask, and `firewall` refuses.

## `tadr-cli mp start HOST JOIN...`

Launches every peer (the instances exist and are not running), then walks each through the menus
as a player would, every step a `tadr-cli ui` verb: MULTI, the TCP/IP provider (found by `TCP/IP` in
its name, which is the system's language's — "Connexion Internet TCP/IP pour DirectPlay" on a
French Windows), the address `127.0.0.1`, then the host creates the game, named after its
instance in capitals, and each joiner picks that game by name from the list (pressing Update
until it shows) and joins, in the order given; with `--map` the host picks the map in the battle
room; every player readies and the host presses START. Each player's nickname is its instance's name in capitals.

It returns once **every peer sees a unit of every player**. Before that a peer has not yet brought
a remote commander alive, and a unit another peer creates in that window lands in the
commander's slot (`[UnitIdentity] MORF` in the log): the commander becomes that unit, and the game
is lost when it dies. So apply scenarios only after `mp start` returns.

`--allies` allies every player with every other (each presses the Ally button of every other row);
`--unit-limit N` and `--speed` are written on every peer; `--headless` puts each on a private
display (Linux). A failed walk stops every peer it launched.

## Scenarios on a network game

Each peer applies its own half: `owner` 0 is always the peer that applies it, and TADR announces
each unit to the other peers from inside its create. A network game applies only to what the
applying machine runs: a unit for another machine's seat, any feature, an order to another
machine's unit and another seat's `metal`/`energy` are refused by name, and so are the keys whose
writes the peers would never see — a unit's `facing`, `health`, `nanoframe`, `fire`, `stock` and
`kills`, and more (`references/scenarios.md`, *What TADR refuses in a network game*). The network
halves carry none of them. Keep every army clear of the map's start positions: TA seats the players at
different starts from game to game, and a commander that dies ends the game for its player.

- `mp-host` / `mp-join`: 30 ARMPW against 30 CORAK on Two Continents, on level ground at least
  3000 world units from every start position, each sent at the other.
- `mp-1500-host` / `mp-1500-join`: 1499 units each (with the commander, the 1500 cap) on Town &
  Country, sent onto the centre. Start with `--map "Town & Country" --unit-limit 1500`. The centre
  is not clear of every start: a commander can fall there and end the game a minute or two in.

## `tadr-cli mp check HOST [JOIN...]`

The peers default to the game `mp start` made on HOST. The host presses Pause, which pauses every
peer (`IsGamePaused`, main+0x38A51, reads 1 on each); each peer's roster is read twice, a second
apart, and the two must be equal, which shows the game was paused while it was read; then the
game is resumed if the check paused it. The units are matched by engine slot (`engine_index`),
which is the same slot on every peer, and the judge holds:

- each unit is its own on exactly one peer (`owner` is each peer's own numbering, 0 itself), and
  each peer's owner numbers map one to one onto every other's;
- a unit has the same type on every peer that has it;
- every copy stands within `--tol` world units (256) of its owner's copy: a copy makes its owner's
  steps as the messages come in, so a moving unit trails by a few ticks;
- a unit alive on its owner is alive on every peer. Gone on its owner and alive elsewhere is a
  death the other peer had not received when the pause landed (the pauses land a few ticks apart):
  counted, and allowed up to `--deaths` (32).

Hit points and kill counts are not judged. Exit 0 with `AGREE`, 1 with `DISAGREE` and each problem
by slot, 2 when the check could not run (a peer not in a game, the pause not reaching a peer).
`--json` gives the verdict with the counts: alive and own per peer, copies compared, copies exactly
on their owner's, the farthest and the 99th percentile offset, deaths in flight, GameTime per peer.

## What it shows

- 30 a side (`mp-host`/`mp-join`), Wine and Windows: AGREE at every check; paused mid-fight, every
  remote copy within a few world units of its owner's, and exactly on it once the fight settles.
- 1500 a side (`mp-1500-*`), Wine: AGREE, 30 s in: every remote copy exactly on its owner's. While
  aircraft are in the air a few trail by a tick or two, as the peers do not pause in the same one.
  In a build with `UNIT_SYNC_ENABLE` 0, as in every release before it, only the units in the low slots are kept current (`src/DDraw/UnitSyncTurns.h`) and
  `mp check` fails by slot: 99th percentile 687 world units and farthest 1065.
