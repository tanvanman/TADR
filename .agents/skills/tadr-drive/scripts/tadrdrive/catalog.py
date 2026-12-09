"""`units` and `features`: what a scenario is allowed to name.

The authority is the game's own definition tables, so these verbs ask a running game (the pipe's
`units` and `features`, PipeCatalogue.cpp) and cache the answer per instance: a mod changes what
exists, and the catalogue changes with it. `maps` (ui.py) folds its list into the same cache, and
the scenario compiler checks names against it (`scenario validate --instance`).
"""
import time
from pathlib import Path

from . import plat
from .core import Inst, Pipe, catalogue, die, out, read_json, write_json


def cat_path(inst: Inst) -> Path:
    """The merged per-instance cache. Lives beside instance.json, not in the game folder: it is
    tadr-cli's own bookkeeping, not something the game reads."""
    return inst.dir / "catalogue.json"


def cat_load(inst: Inst) -> dict:
    return read_json(cat_path(inst))


def cat_merge(inst: Inst, key: str, rows) -> dict:
    """Fold one table into the cache and write it back whole."""
    cat = cat_load(inst)
    cat[key] = rows
    cat["cached"] = time.strftime("%Y-%m-%d %H:%M:%S")
    write_json(cat_path(inst), cat)
    return cat


def _cat_report(args, kind: str):
    """`units` or `features`: one table walk, cached and reported."""
    inst = Inst(args.name)
    plat.require_running(inst)
    snap = catalogue(Pipe(inst), kind)
    rows = snap.get(kind, [])
    note = snap.get("note")
    if snap.get("stride_check") == "MISMATCH":
        # The walk cross-checks its own base and stride against a live unit. If that fails the
        # table is not where we think it is, and every name in it is a guess -- refuse rather
        # than cache a plausible-looking lie.
        die(f"{kind}: the definition table failed its own stride check — "
            f"do not trust these names")
    cat_merge(inst, kind, rows)
    res = {"name": inst.name, kind: rows, "count": len(rows),
           "declared": snap.get("declared"), "note": note,
           "stride_check": snap.get("stride_check"),
           "cache": str(cat_path(inst))}
    for fingerprint in ("weapons", "feature_defs"):
        if fingerprint in snap:
            res[fingerprint] = snap[fingerprint]
    if "commanders" in snap:
        # every living unit whose type has `commander` set, fog or not: {owner, type}; every
        # owner with a living unit at all; every seat in the game. All three are empty until a
        # level is in play (`in_play`).
        res["in_play"] = snap.get("in_play")
        res["commanders"] = snap["commanders"]
        res["unit_owners"] = snap.get("unit_owners", [])
        res["players"] = snap.get("players", [])
    if args.json:
        out(res, True)
        return
    if res.get("commanders"):
        print("commanders: " + ", ".join(f"{c['type']} own={c['owner']}" for c in res["commanders"]))
    if not rows:
        print(f"no {kind} yet{': ' + note if note else ''} — "
              f"the tables fill when a game loads")
        return
    if not any(max(r.get("footprint") or [0]) for r in rows):
        # Startup parses enough of each FBI to name it; the rest -- description, footprint --
        # lands when a game loads. At the menu ARMPW reads 0x0, in game 2x2 (and its table
        # index moves).
        print("cached at the menu: names only. Descriptions and footprints fill "
              "when a game loads — re-read then for the footprint checks.")
    for r in rows[:args.limit] if args.limit else rows:
        foot = r.get("footprint") or []
        print(f"{r['name']:<16} {'x'.join(str(c) for c in foot):<7} "
              f"{(r.get('side') or ''):<5} {r.get('desc', '')[:44]}")
    if args.limit and len(rows) > args.limit:
        print(f"... {len(rows) - args.limit} more (--limit 0 for all, --json for data)")


def cmd_units(args):
    """The live unit catalogue: what a scenario's unit `type` may name."""
    _cat_report(args, "units")


def cmd_features(args):
    """The live feature catalogue -- where wreck names come from (`ARMCOM_DEAD`)."""
    _cat_report(args, "features")
