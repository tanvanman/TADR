# The engine map

What we know about `TotalA.exe`: which function or variable is at which address, what it does, and how that was found out. Use it before disassembling anything, and add to it when you learn something new.

**Nearly all of it is the work of the [Impure Patch](#where-it-came-from-the-impure-patch)**, another mod of the same exe. Its pages were copied here, and the addresses TADR uses were added.

**Covers TADR up to commit:** the one named in [covered/](covered/), after the date. `engine_map.py check` shows it and what is new since.

| | |
|---|---|
| **Exe** | Total Annihilation 3.1, retail, md5 `8e74a1dffa1f5988624c52048f5b20cd` |
| **Addresses** | as loaded, image base `0x400000` |
| **`main`** | `*(void**)0x511DE8`, the game's big structure (`TAdynmemStruct` in [tamem.h](../../src/DDraw/tamem.h)); `main+0x…` is a field of it |

- [Find something](#find-something)
- [The pages](#the-pages)
- [How to read an entry](#how-to-read-an-entry)
- [Keeping it up to date](#keeping-it-up-to-date)
- [Where it came from: the Impure Patch](#where-it-came-from-the-impure-patch)

## Find something

**You have an address.** Ask the script, from the repository's root (on Windows, `py` instead of `python3`):

```sh
python3 docs/engine-map/engine_map.py find 0x43AFC0
```

It shows every line of the map that names the address, with its section, TADR's uses of it, and TADR's other uses in the same function. To browse instead, the [address index](address-index.md) lists every address in the map, grouped by function.

**You have a topic.** Open its page below and unfold *Contents* at the top, or search the pages:

```sh
grep -n "wreck" docs/engine-map/*.md
```

Don't search with `grep -r`: it adds `index/`, which only repeats headings, in very long lines.

**It isn't here.** Look in [the Impure Patch's repository](#its-repository-a-parallel-map): its map may have grown since it was copied. Then check what you find against the exe.

**The pages are long**, up to 330 KB. Read the section you need rather than the whole page.

## The pages

### The engine

*Copied from the Impure Patch.*

| Page | What it covers |
|---|---|
| [Units](units.md) | unit and player records, creation, the unit cap, build lists, death, transport |
| [Orders and the AI](orders.md) | the order module, what each order does, resurrect, the AI's orders and building sites |
| [Weapons](weapons.md) | choosing and firing weapons, weapon IDs, damage, veterancy, projectiles, effects, the nano spray |
| [The map](map.md) | terrain, features and wrecks, wind, footprints, fog and line of sight |
| [The simulation](sim.md) | the game tick and its rate, the phases of a step, how a level starts and ends |
| [Multiplayer](network.md) | messages, unit identity and sync between players, player data |
| [Unit scripts](cob.md) | the COB engine: scripts, opcodes, piece animation, get and set |
| [Drawing](render.md) | the frame, units and their shadows, rasterisers, order markers |
| [The interface](ui.md) | screens, dialogs, gadgets, menus, chat, the palette, loading |
| [Input and the camera](input.md) | mouse, keyboard, clicks, the cursor, the camera |
| [Data keys](keys.md) | every key the engine reads from unit, weapon, feature, map and side files |
| [Memory](memory.md) | the allocator, the `main` structure, per-map arrays, what is freed when |
| [The process](process.md) | start-up, threads, the crash filter, DirectDraw, archives, the registry, sound |
| [Recording a game](recorder.md) | what a demo recorder and a replay need from the engine |

### TADR

*Written here.*

| Page | What it covers |
|---|---|
| [TADR's own addresses](tadr-sites.md) | addresses TADR uses that the copied pages don't explain |
| [Where TADR and the exe disagree](tadr-mismatches.md) | wrong descriptions and declarations in TADR, and whether each can cause a bug |

### Overview

| Page | What it covers |
|---|---|
| [Survey](survey.md) | the exe itself, what other projects published, known patch offsets, limits, console commands; copied from the Impure Patch |
| [Address index](address-index.md) | every address the map names, by function, and what explains it (generated) |

## How to read an entry

**A tag in square brackets says how a fact was established**, often with the date:

| Tag | Meaning |
|---|---|
| `DISASSEMBLED`, `BINARY-VERIFIED` | read in the exe's code |
| `MEASURED` | seen in a running game, or counted in a file |
| `SOURCE` | read in the source of TADR or another project |
| `VERIFIED` | checked: against the exe on the engine pages, in the source it cites in the survey |
| `CORPUS` | a name taken from TADR or another project |
| `CLAIMED` | somebody said so; not checked |
| `INFERRED` | a conclusion, or a name made up for the map; check it before you rely on it |
| `CORRECTED` | an earlier version of the entry was wrong; this one replaces it |

**Notation**

- `0xA..0xB` is a range. `+0x10C` is an offset in the structure being discussed.
- `ret 8` means that the function removes 8 bytes of arguments itself (`stdcall`); a plain `ret` leaves them to the caller (`cdecl`).
- A link that starts with **[Impure GitHub]** leaves this repository for the [Impure Patch](#where-it-came-from-the-impure-patch)'s. Links without a label stay here, or name the site they lead to.
- "Player record" is `PlayerStruct`, "unit record" `UnitStruct`, "unit def" `UnitDefStruct`.

**The copied pages speak for the Impure Patch.** On them:

- "We", "our", "this project", "the recorder" and "the wiki" are the Impure Patch's, not TADR's. **The exception is the [survey](survey.md): there "the recorder" is TADR's own**, and the patch sites listed for it are live.
- `tagpu…`, `tacli`, and files under `tools/` or `research/`, are in its repository. So are the patches it describes, but **some were ported to TADR**, such as the zeroed script statics in `CobStatics.cpp`. `engine_map.py find` shows under "in TADR's source" whether TADR uses a place too.
- "The pristine build", "stock" and "retail" are the unmodified exe named at the top of this page.

They describe the same exe, so what they say about the engine applies to TADR too.

**Mods with their own exe**, such as Escalation, can differ. Check the bytes before you patch.

## Keeping it up to date

**Every commit updates the map**, even one that teaches nothing new. The commit named in [covered/](covered/) says how far the map goes, so only newer commits need reading, never the whole repository.

1. **See what is new.**

   ```sh
   python3 docs/engine-map/engine_map.py check
   ```

   This lists the commits since then, the merges among them that carry edits of their own, and the engine addresses in TADR's source, your uncommitted work included, that the map doesn't explain. It also lists new places in functions the map knows, broken links between pages, and an index or contents list that is out of date.

2. **Read those commits' diffs**, except the ones marked `(updated the map)`. For a listed merge, read `git show --cc`. Look for anything learned about the engine: a place's purpose, a structure field, what an argument means, a fact that corrects an entry.

3. **Write down what they and your change teach.**
   - Check it against the exe. If you can't, tag it `INFERRED`.
   - If the function has an entry, extend that entry. Add a section only for something nobody has described, with the address in its heading. If you learn a function's name or start, put it in [names.tsv](names.tsv).
   - Facts about the engine go on the page of their subject. Something only TADR uses can go in [tadr-sites.md](tadr-sites.md). A place TADR merely hooks needs no entry: `find` shows it.
   - If TADR's source and the exe disagree, add it to [tadr-mismatches.md](tadr-mismatches.md) and say whether it can cause a bug.
   - Tag how you know it, with the date: `[DISASSEMBLED 2026-12-18]`. Put the tag in the text, not in the heading: links use the heading.
   - If you link to another repository, say which in the link's text: `[[Impure GitHub] multiplayer slice](https://…)`. `build` and `stamp` add that label for the Impure Patch; for any other, write it yourself.

4. **Stamp it, and commit the map with your change.**

   ```sh
   python3 docs/engine-map/engine_map.py stamp
   ```

   This rebuilds the contents lists and the index, then names the current commit in `covered/`, in place of the one before. `git add docs/engine-map` takes all of it. It refuses to while `check` has something missing or broken.

**Why it names the commit before yours:** a commit can't contain its own hash. The next `check` lists your commit once more, marked as having updated the map.

**Merging branches needs nothing special.** Each stamp is an empty file of its own, so two branches' stamps don't conflict; after the merge `covered/` names both commits, and the map covers everything up to either. A change to TADR's code alone doesn't touch the index. Two branches that both add to the map can still conflict, where they changed the same lines: in the index, keep either side and run `engine_map.py build`. `check` says if a clean merge left it out of date.

## Where it came from: the Impure Patch

The [Impure Patch](https://github.com/Code-Herder/ta-impure-patch) is a separate mod of the same exe. Its authors mapped the engine, and this map started as a copy of theirs.

| Part of this map | Whose work |
|---|---|
| The 14 engine pages and the survey | the Impure Patch's, copied on 2026-12-18 |
| [TADR's own addresses](tadr-sites.md) and [Where TADR and the exe disagree](tadr-mismatches.md) | written here, for TADR |
| The address index, `names.tsv` and `engine_map.py` | made here; many of the names come from TADR's source |

The copied pages name about nine tenths of the addresses. Most of the rest are places TADR hooks or patches inside functions those pages cover.

What was changed in the copies: links now lead to the page here, or to GitHub if the page wasn't copied; each page got an introduction and a contents list; the survey's list of projects and its gaps were brought up to date; and errors found here were corrected, each tagged `CORRECTED`. The copied pages are MIT licensed, copyright 2026 Code-Herder.

### Its repository: a parallel map

The Impure Patch keeps its own map and updates it often, so it may explain addresses this one doesn't. It is known to be fairly reliable, but it is no more reliable than the exe itself, and changes there aren't reviewed here. **Use it for leads, and check each one against the exe** before you rely on it or add it to this map, whatever its tag says.

Look there when this map doesn't explain an address, or when you doubt an entry that may have been corrected since.

| What | Where in its repository |
|---|---|
| Engine pages, one per subject | [research/notes/engine](https://github.com/Code-Herder/ta-impure-patch/tree/main/research/notes/engine) |
| Survey of the exe | [exe-reverse-engineering.md](https://github.com/Code-Herder/ta-impure-patch/blob/main/research/notes/exe-reverse-engineering.md) |
| Notes on each of its modules, with the engine facts behind them | [research/notes/modules](https://github.com/Code-Herder/ta-impure-patch/tree/main/research/notes/modules) |
| How it treats TADR's features and fixes | [research/notes/tadr-port](https://github.com/Code-Herder/ta-impure-patch/tree/main/research/notes/tadr-port) |
| Every place it hooks | [hook-map.md](https://github.com/Code-Herder/ta-impure-patch/blob/main/research/notes/modules/hook-map.md) |

**Two sources that agree may be one source.** A copied page and its original are the same evidence. So are a name in TADR and the same name in the Impure Patch's `tools/ta_symbols.txt`, because most of that list was extracted from TADR. Only the exe confirms either.

### Bringing over what is new

**Includes the Impure Patch's map up to commit:** [`bee842fd55a2ce817d31edcd1935a064b4bd99e2`](https://github.com/Code-Herder/ta-impure-patch/compare/bee842fd55a2ce817d31edcd1935a064b4bd99e2...main)

Do this when you want its latest findings; it isn't part of every commit.

1. Follow the link above: it shows what changed there since. Look at the files under `research/notes/engine/`.
2. Check each new fact against the exe, then add it to the same page here, tagged with how you checked it. Leave out what you can't check. Keep what was added or corrected here, and make each link lead to a page here, or to GitHub if there is none.
3. Put the new commit in the line above, in the text and in the link.

If you learn something about the engine here, offer it there too.
