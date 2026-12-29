# Working on TADR

TADR changes a running `TotalA.exe`: `src/DDraw` builds `tdraw.dll` (C++), `src/Recorder416` is the recorder the mods use, without its encryption (`prebuilt/recorder` has builds with it), and `src/Recorder` a later line of it that they don't (both Delphi; see [its README](src/Recorder416/README.md)).

## The engine map

[`docs/engine-map/`](docs/engine-map/README.md) describes the exe: what is at which address, what it does, and how that is known. **Look there before you disassemble, hook or patch anything.**

- Find an address, and TADR's hooks near it: `python3 docs/engine-map/engine_map.py find 0x43AFC0` (`py` on Windows)
- Find a topic: start at the [README](docs/engine-map/README.md)'s list of pages, or `grep -n "wreck" docs/engine-map/*.md`. Not `grep -r`: the index would flood you.
- Pages are up to 330 KB. Never load a whole page; read the section you need.
- Nearly all of it was copied from the [Impure Patch](https://github.com/Code-Herder/ta-impure-patch), another mod of the same exe. On those pages "we", "the recorder", "the wiki", `tagpu` and `tacli` are that project's, not TADR's; only on `survey.md` is "the recorder" TADR's.
- Not there? The Impure Patch's [engine pages](https://github.com/Code-Herder/ta-impure-patch/tree/main/research/notes/engine) are a parallel map that is updated often, so they may explain addresses ours doesn't. They are a source of leads, not proof: check what you find there against the exe before you rely on it or add it to our map.
- The exe is the only ground truth. It has the last word over TADR's source, this map and the Impure Patch.
- Trust an entry as its tag says. Check `INFERRED` ones before you rely on them.

## Every commit updates the map

Do this before every commit, even when it teaches nothing new. The details are in the map's README, [Keeping it up to date](docs/engine-map/README.md#keeping-it-up-to-date).

1. `python3 docs/engine-map/engine_map.py check` lists the commits the map doesn't cover yet, and the engine addresses it doesn't explain.
2. Read only those commits' diffs, except the ones marked `(updated the map)`. Don't rescan the repository.
3. Add what they and your change teach about the engine, checked against the exe. Where TADR and the exe disagree, record it in [`tadr-mismatches.md`](docs/engine-map/tadr-mismatches.md) and say whether it can cause a bug.
4. `python3 docs/engine-map/engine_map.py stamp`, then `git add docs/engine-map` and put it in the same commit.

## Testing

CI only builds; it runs no tests. You run them, by hand. [`docs/testing.md`](docs/testing.md) is the map of all of them, and one script runs them:

- `python3 src/DDraw/test/tests.py changed` names the tests for what your branch changes; add `--run` to run them.
- `python3 src/DDraw/test/tests.py run offline` runs all that need no game, in about a minute: the network checks, the script interpreter, map files, unit paths, drawn moves, extractor upgrades, factory orders.
- `run vote`, `run net-play`, `run net-fuzz` and `run path-weave` start real games through `tadr-cli`: votes, whole network games whose peers must agree, a game fed altered network messages, and groups sent over many kinds of ground. Build the DLL first and run one at a time.
- No test covers it? Check it in the game with `tadr-cli` (the tadr-drive skill, below), and add a test if it can be automated: the map says how.

Say in the pull request what you ran, what failed and what you could not run.

## Also read

- [CONTRIBUTING.md](CONTRIBUTING.md) before you change code: one change per pull request, per-mod switches, rules for patching, files not to edit.
- [`src/DDraw/tamem.h`](src/DDraw/tamem.h) for the engine's structures. Search it; it is long.
- [The tadr-drive skill](.agents/skills/tadr-drive/SKILL.md) to run the game and test a change in it.
