"""Scenarios: a JSON *situation* -- 200 units fighting, a wreck of a chosen type, the camera
already on it -- compiled into a private wire file that the DLL applies by calling the engine's own
creation functions (the pipe's `scenario_apply`, PipeScenario.cpp; the wire's parser is
tasim_wire.cpp). Nothing is addressed by numeric id: units, features, orders and switches are all
name-keyed and resolved against the live game.

The compiler -- schema, names, expansion, wire -- is pure Python and runs with no Wine and no
game: it is the one component that decides what reaches the engine. `scenario validate` and
`scenario expand` are that half alone; `scenario apply` and `order` hand its wire to a running
game. A scenario file is `ta-scenario/1` and means the same thing to every tool that reads one.
"""
import difflib
import hashlib
import json
import math
import os
import re
from pathlib import Path

from . import plat
from .catalog import cat_load
from .core import SKILL, Inst, Pipe, die, eye, json_reply, out

# A bare name is a file here; the skill's own scenarios.
SCENARIOS = SKILL / "scenarios"
RES_RX = re.compile(r"(\d{3,4})\s*[xX*]\s*(\d{3,4})")

SCN_FORMAT = "ta-scenario/1"

# The engine's own order names and the command types its order mapper
# ScriptAction_Type2Index 0x43F0E0 takes for them. The types are reference only and
# never reach the wire: the wire carries the name, and the DLL's ORDERTYPES
# (tasim_wire.cpp) maps it to the type it hands the mapper in the live game. `stop`
# is type 10, the STOP button's own action; type 1 is the right click's contextual
# default. There is no attack-move in Total Annihilation; `attack` at a coordinate
# is the idiom.
SCN_ORDERS = {"stop": 10, "move": 2, "attack": 3, "blast": 4, "unload": 5, "load": 6,
              "defend": 7, "repair": 8, "patrol": 9, "teleport": 11, "reclaim": 12,
              "capture": 13, "mobilebuild": 14, "buildweapon": 256}
SCN_ORDER_ALIASES = {"guard": "defend"}
SCN_ORDERS_ALONE = {"stop"}                 # the only order that takes no target
# `buildweapon` is no command of the mapper (tasim_wire.h, TASIM_CMD_BUILDWEAPON): the stockpile
# build of slot 0's weapon, a `count` of missiles and no target, as the build menu's MAKENUKE /
# MAKEANTI button queues it. The count's ceiling is the stock BuildWeapon stops at.
SCN_ORDERS_COUNT = {"buildweapon"}
SCN_STOCK_MAX = 200
SCN_NO_ATTACK_MOVE = {"attack-move", "attackmove", "attack_move"}

SCN_STANCES = ("hold", "manoeuvre", "roam")
# the fire state, (UnitStateMask & 0x300000) >> 20: 0 hold fire, 1 return fire, 2 fire at will
SCN_FIRES = ("hold", "return", "at_will")
SCN_STANCE_ALIASES = {"maneuver": "manoeuvre", "manoeuver": "manoeuvre",
                      "maneouvre": "manoeuvre"}

# SoftwareDebugMode bits, u16 at TAdynmemStruct+0x37F2F (tamem.h).
SCN_SWITCHES = {"drop": 0x1, "cheats": 0x2, "selboxes": 0x4, "invulnfeatures": 0x8,
                "noshake": 0x10, "clock": 0x40, "doubleshot": 0x80, "halfshot": 0x100,
                "radar": 0x200, "shootall": 0x400}
SCN_SWITCH_DEFAULTS = {"shootall": True}    # the universal player convention

# SKIRMISH's two map toggles, by the names the screen uses. They are part of the
# situation -- a scenario shot for a film wants the whole map in full colour, one
# written to measure scouting wants the fog -- so they belong in the file rather
# than in whatever flags the last person happened to type.
SCN_LOS = {"permanent": 0, "true": 1, "circular": 2}

SCN_SIDES = {"arm": 0, "core": 1}           # --player's side numbering
# `ai` is the game's own AI
SCN_CONTROLLERS = {"off": 0, "human": 1, "ai": 2}
# The SKIRMISH screen's seats, Player0..Player9: the engine's ten player records
SCN_SEATS = 10
# The SKIRMISH screen's Difficulty gadget stages, as main+0x37EEE holds them
SCN_DIFFICULTY = {"easy": 0, "medium": 1, "hard": 2}
# A seat's AllyGroup when a scenario names none: no group. The SKIRMISH Start's test 0x479760 takes the
# first enabled seat (controller nonzero) whose group is not 5 and refuses the Start when every enabled
# seat has that group, so 5 belongs to no alliance (DISASSEMBLED 0x479760..0x4797D9). Written for every
# seat a scenario lists, so a scenario never inherits the group an earlier one left in the registry.
SCN_NO_ALLY = 5
# The StartLocation gadget's choice, as the loader reads it: the settings block's +0x118 nonzero is
# fixed starts, seat i at StartPos(i+1) (0x49790E)
SCN_STARTS = {"random": 0, "fixed": 1}

SCN_PATTERNS = ("grid", "line", "random")
SCN_HANDLE_RX = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,31}")
SCN_WORLD_MAX = 65535       # world coordinates are the integer half of a 16.16 dword
SCN_MAX_LIMIT = 1500        # the most units a player may be given (setup.unit_limit's ceiling)
SCN_DEFAULT_LIMIT = 1500    # ...which is also the cap assumed when no unit_limit is written
SCN_MAX_ENTITIES = 15000    # ten players at the ceiling; the DLL bounds its own tables again


class _ScnRandom:
    """xorshift32 — five lines, so an expansion is byte-identical on any Python.

    The stdlib's Mersenne Twister would do the job, but a scenario's expansion is
    a published artifact: an agent compares two runs, on two machines, months
    apart. That is not a promise `random`'s stream makes; this one does.
    """

    def __init__(self, seed: int):
        self.state = (seed & 0xFFFFFFFF) or 0x9E3779B9   # 0 is xorshift's fixed point

    def next(self) -> int:
        x = self.state
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        self.state = x
        return x

    def between(self, lo: int, hi: int) -> int:
        """Inclusive both ends. Jitter is decoration; the modulo bias is fine."""
        return lo if hi <= lo else lo + self.next() % (hi - lo + 1)


# ---------------------------------------------------------------- schema layer

def _scn_kind(v) -> str:
    if isinstance(v, bool):
        return "a boolean"
    return {dict: "an object", list: "a list", str: "a string", int: "a number",
            float: "a number", type(None): "null"}.get(type(v), "?")


def _scn_suggest(word: str, known) -> str:
    near = difflib.get_close_matches(str(word), [str(k) for k in known], 1, 0.6)
    return f" — did you mean {near[0]!r}?" if near else ""


def _scn_keys(node, where: str, required=(), optional=()):
    """Unknown keys are fatal: these files are written by agents, and a typo'd
    "unit" for "units" under a permissive schema is an empty map and a lost
    afternoon."""
    if not isinstance(node, dict):
        die(f"{where}: expected an object, got {_scn_kind(node)}")
    known = tuple(required) + tuple(optional)
    for k in node:
        if k not in known:
            die(f"{where}: unknown key {k!r}{_scn_suggest(k, known)} "
                f"(allowed: {', '.join(sorted(known))})")
    for k in required:
        if node.get(k) is None:
            die(f"{where}: missing required key {k!r}")


def _scn_list(node, key, where):
    v = node.get(key)
    if v is None:
        return []
    if not isinstance(v, list):
        die(f"{where}.{key}: expected a list, got {_scn_kind(v)}")
    return v


def _scn_int(node, key, where, lo, hi, default=None):
    v = node.get(key)
    if v is None:
        return default
    if isinstance(v, bool) or not isinstance(v, int):
        die(f"{where}.{key}: expected a whole number, got {_scn_kind(v)}")
    if not lo <= v <= hi:
        die(f"{where}.{key}: {v} is outside {lo}..{hi}")
    return v


def _scn_str(node, key, where, choices=None, default=None, upper=False,
             aliases=None, raw=False):
    v = node.get(key)
    if v is None:
        return default
    if not isinstance(v, str):
        die(f"{where}.{key}: expected a string, got {_scn_kind(v)}")
    if raw:
        return v
    v = v.upper() if upper else v.lower()
    if aliases:
        v = aliases.get(v, v)
    if choices is not None and v not in choices:
        die(f"{where}.{key}: {node[key]!r} is not a known "
            f"{key}{_scn_suggest(v, choices)} (known: {', '.join(sorted(choices))})")
    return v


def _scn_bool(node, key, where, default=None):
    v = node.get(key)
    if v is None:
        return default
    if not isinstance(v, bool):
        die(f"{where}.{key}: expected true or false, got {_scn_kind(v)}")
    return v


def _scn_point(node, key, where, required=False, bounded=True):
    v = node.get(key)
    if v is None:
        if required:
            die(f"{where}: missing required key {key!r} ([x, y] world coordinates)")
        return None
    if (not isinstance(v, list) or len(v) != 2
            or any(isinstance(c, bool) or not isinstance(c, int) for c in v)):
        die(f"{where}.{key}: expected [x, y] whole numbers, got {_scn_kind(v)}")
    if bounded:
        for c in v:
            if not 0 <= c <= SCN_WORLD_MAX:
                die(f"{where}.{key}: {v} is off the map "
                    f"(world coordinates run 0..{SCN_WORLD_MAX})")
    return list(v)


def _scn_facing(node, where, default=None):
    v = _scn_int(node, "facing", where, -360, 360, None)
    if v is None:
        return default
    # Degrees, 0 = TA's own default build facing (heading word 0x8000). The DLL
    # converts; the file never speaks in heading words.
    return v % 360


def _scn_type(node, where, catalogue_names, what: str, warnings=None):
    """A unit or feature type name, matched case-insensitively against the live
    catalogue when one is loaded (validation layer 2) and returned in the
    catalogue's own spelling.

    With no catalogue the author's spelling is kept exactly as written. TA's own
    tables disagree with each other — units are `ARMPW`, wrecks are
    `armlab_dead` — so inventing a case here would be inventing a name.

    `warnings` is passed only when the file said `on_error: "skip"`, and then an
    unknown name is a warning rather than a refusal: the name goes through to the
    wire untouched and the DLL drops that one entity. Layer 3 re-checks every
    name anyway — it must, the file is on disk — so best-effort belongs there,
    where it can be per-entity, rather than here, where it could only be all or
    nothing.
    """
    given = _scn_str(node, "type", where, raw=True)
    if not given or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,31}", given):
        die(f"{where}.type: {node.get('type')!r} is not a {what} name "
            f"(letters, digits and _ , like ARMPW)")
    if catalogue_names is None:
        return given
    if given.upper() not in catalogue_names:
        msg = (f"{where}.type: no {what} named {given!r} in this "
               f"game{_scn_suggest(given.upper(), catalogue_names)}")
        if warnings is None:
            die(msg)
        warnings.append(msg + " — on_error is skip, so the game will drop it")
        return given
    return catalogue_names[given.upper()]


def _scn_orders(node, where, default=None):
    """Order list. Targets stay symbolic here; they are resolved once every
    handle in the file is known."""
    if "orders" not in node:
        return list(default or [])
    orders = []
    for i, o in enumerate(_scn_list(node, "orders", where)):
        w = f"{where}.orders[{i}]"
        _scn_keys(o, w, required=("cmd",), optional=("to", "target", "after", "count", "queue"))
        raw = o["cmd"]
        cmd = raw.lower() if isinstance(raw, str) else raw
        if cmd in SCN_NO_ATTACK_MOVE:
            die(f"{w}.cmd: no such order — Total Annihilation has none. Use "
                f'{{"cmd": "attack", "to": [x, y]}}: units advance on the spot and '
                f"engage what they meet.")
        cmd = _scn_str({"cmd": cmd}, "cmd", w, choices=SCN_ORDERS,
                       aliases=SCN_ORDER_ALIASES)
        to = _scn_point(o, "to", w)
        target = _scn_str(o, "target", w, raw=True)
        count = _scn_int(o, "count", w, 1, SCN_STOCK_MAX)
        if cmd in SCN_ORDERS_COUNT:
            if to or target or count is None:
                die(f"{w}: {cmd!r} takes a \"count\" (1..{SCN_STOCK_MAX}) and no target")
        elif count is not None:
            die(f"{w}: only buildweapon takes a \"count\"")
        elif cmd in SCN_ORDERS_ALONE:
            if to or target:
                die(f"{w}: {cmd!r} takes no target")
        elif (to is None) == (target is None):
            die(f"{w}: {cmd!r} needs exactly one of \"to\" (a coordinate) "
                f"or \"target\" (an entity handle)")
        # `after`: the ticks the applier waits before it issues the order, under a watch
        # that cancels it if its unit (or a unit target) dies first (PipeScenario.cpp,
        # delayed orders). 0 is the order at the apply.
        after = _scn_int(o, "after", w, 0, 255, 0)
        order = {"cmd": cmd, "to": to, "target": target, "after": after}
        if count is not None:
            order["count"] = count
        # `queue`: TA's Shift, so the order joins the list instead of replacing it. Shift on an
        # order matching one already listed cancels that one and adds nothing, so a queue never
        # repeats a target; whether the target is a unit waits for the handles, in
        # _scn_validate.
        if _scn_bool(o, "queue", w, False):
            if not orders:
                die(f"{w}.queue: the first order of a list has nothing to join")
            if to is not None or count is not None or target is None:
                die(f"{w}.queue: only an order on a unit \"target\" can be queued")
            if any(p["target"] == target for p in orders):
                die(f"{w}.queue: {target!r} is already a target of this list, and Shift would "
                    f"cancel that order instead of adding this one")
            if after < orders[-1]["after"]:
                die(f"{w}.queue: after {after} is below the previous order's {orders[-1]['after']}, "
                    f"whose plain issue would wipe this one")
            order["queue"] = True
        orders.append(order)
    return orders


def _scn_pattern(node, where):
    p = node.get("pattern")
    if p is None:
        die(f"{where}: missing required key 'pattern' "
            f"({{\"kind\": \"grid\", \"cols\": 20, \"spacing\": 24}})")
    w = f"{where}.pattern"
    if not isinstance(p, dict):
        die(f"{w}: expected an object, got {_scn_kind(p)}")
    kind = _scn_str(p, "kind", w, choices=SCN_PATTERNS)
    if kind is None:
        die(f"{w}: missing required key 'kind' ({', '.join(SCN_PATTERNS)})")
    if kind == "grid":
        _scn_keys(p, w, required=("kind", "cols", "spacing"), optional=("jitter",))
    elif kind == "line":
        _scn_keys(p, w, required=("kind", "spacing"), optional=("angle", "jitter"))
    else:
        _scn_keys(p, w, required=("kind", "size"), optional=("jitter",))
    out = {"kind": kind,
           "cols": _scn_int(p, "cols", w, 1, 1000),
           "spacing": _scn_int(p, "spacing", w, 1, 4096),
           # `angle` is a *layout* direction in world degrees (0 = +x, 90 = +y).
           # `facing` is TA's own convention; the two are deliberately not one knob.
           "angle": _scn_int(p, "angle", w, -360, 360, 0) % 360,
           "jitter": _scn_int(p, "jitter", w, 0, 4096, 0),
           "size": None}
    if kind == "random":
        size = _scn_point(p, "size", w, required=True, bounded=False)
        if size[0] < 1 or size[1] < 1:
            die(f"{w}.size: expected a [width, height] rectangle of at least 1x1")
        out["size"] = size
    return out


def _scn_entity_body(node, where, default=None):
    """The per-entity attributes a unit carries, and a group hands to its members."""
    d = default or {}
    return {
        "facing": _scn_facing(node, where, d.get("facing")),
        "height": _scn_int(node, "height", where, 0, SCN_WORLD_MAX, d.get("height")),
        "health": _scn_int(node, "health", where, 1, 100, d.get("health")),
        "nanoframe": _scn_int(node, "nanoframe", where, 0, 100, d.get("nanoframe")),
        "kills": _scn_int(node, "kills", where, 0, 65535, d.get("kills")),
        "stance": _scn_str(node, "stance", where, choices=SCN_STANCES,
                           aliases=SCN_STANCE_ALIASES, default=d.get("stance")),
        "fire": _scn_str(node, "fire", where, choices=SCN_FIRES, default=d.get("fire")),
        "stock": _scn_int(node, "stock", where, 0, SCN_STOCK_MAX, d.get("stock")),
        "cloaked": _scn_bool(node, "cloaked", where, d.get("cloaked")),
        "orders": _scn_orders(node, where, d.get("orders")),
    }


def _scn_setup(doc, label):
    """Everything a launch needs before the game exists (`scenario play`). `apply` ignores
    most of it."""
    setup = {"map": None, "res": None, "unit_limit": None, "clear_existing": True,
             "clear_features": False, "objective": None,
             "los": None, "mapping": None, "difficulty": None, "starts": None, "commander_death": None,
             "switches": dict(SCN_SWITCH_DEFAULTS), "players": []}
    node = doc.get("setup")
    if node is None:
        return setup
    w = f"{label}: setup"
    _scn_keys(node, w, optional=("map", "res", "unit_limit", "clear_existing",
                                 "clear_features", "objective", "switches", "players",
                                 "los", "mapping", "difficulty", "starts", "commander_death"))
    setup["map"] = _scn_str(node, "map", w, raw=True)
    res = _scn_str(node, "res", w, raw=True)
    if res is not None:
        m = RES_RX.fullmatch(res)
        if not m:
            die(f"{w}.res: {res!r} must look like 1024x768")
        setup["res"] = [int(m.group(1)), int(m.group(2))]
    # The game reads UnitLimit from the mod's options file; 20..1500 is the range a
    # launch writes there, so a larger number here would be accepted, reported, and
    # then not take effect.
    setup["unit_limit"] = _scn_int(node, "unit_limit", w, 20, SCN_MAX_LIMIT)
    setup["clear_existing"] = _scn_bool(node, "clear_existing", w, True)
    # Every feature of the level burned through the engine's own BurnAll walker, indestructible
    # ones and geothermal vents included, after the unit clear and before the creates.
    setup["clear_features"] = _scn_bool(node, "clear_features", w, False)
    # The level's end test: "off" disarms it (a level with no units runs on), "on" re-arms it.
    setup["objective"] = _scn_str(node, "objective", w, choices=("off", "on"))
    # Both default to None = "leave the screen as it is"; `mapping` then falls
    # back to SCN_MAPPING_DEFAULT.
    setup["los"] = _scn_str(node, "los", w, choices=SCN_LOS)
    setup["mapping"] = _scn_bool(node, "mapping", w)
    # None leaves the screen's own Difficulty, the player's remembered SkirmishDifficulty
    setup["difficulty"] = _scn_str(node, "difficulty", w, choices=SCN_DIFFICULTY)
    # None leaves the screen's own StartLocation; "fixed" puts seat i at the map's StartPos(i+1)
    setup["starts"] = _scn_str(node, "starts", w, choices=SCN_STARTS)
    # SKIRMISH's commander toggle: true, a commander's death kills its side; false, the game goes
    # on; None leaves the screen's own
    setup["commander_death"] = _scn_bool(node, "commander_death", w)

    switches = node.get("switches")
    if switches is not None:
        sw = f"{w}.switches"
        _scn_keys(switches, sw, optional=tuple(SCN_SWITCHES))
        for name in switches:
            state = _scn_bool(switches, name, sw)
            if state is not None:           # null is "unset", as everywhere else
                setup["switches"][name] = state

    slots = {}
    for i, p in enumerate(_scn_list(node, "players", w)):
        pw = f"{w}.players[{i}]"
        _scn_keys(p, pw, required=("slot",),
                  optional=("controller", "side", "color", "metal", "energy", "ai",
                            "storage", "ally_group", "share_metal", "share_energy"))
        slot = _scn_int(p, "slot", pw, 0, SCN_SEATS - 1)
        if slot in slots:
            die(f"{pw}.slot: player {slot} is already declared")
        slots[slot] = True
        setup["players"].append({
            "slot": slot,
            "controller": _scn_str(p, "controller", pw, choices=SCN_CONTROLLERS,
                                   default="ai"),
            "side": _scn_str(p, "side", pw, choices=SCN_SIDES),
            "color": _scn_int(p, "color", pw, 0, 9),
            "metal": _scn_int(p, "metal", pw, 0, 1000000),
            "energy": _scn_int(p, "energy", pw, 0, 1000000),
            # 5 is the engine's "no group" (SCN_NO_ALLY), so a scenario names 0..4.
            "ally_group": _scn_int(p, "ally_group", pw, 0, 4),
            "share_metal": _scn_int(p, "share_metal", pw, -1, 1000000),
            "share_energy": _scn_int(p, "share_energy", pw, -1, 1000000),
            # "off": the console's AI toggle on an AI seat at the apply; the seat's units
            # keep their orders and no planner runs
            "ai": _scn_str(p, "ai", pw, choices=("off",)),
            "storage": _scn_storage(p, pw),
        })
    return setup


def _scn_storage(p, where):
    """A seat's base storage, {"metal": M, "energy": E}: the seat setup's own writes, which
    the economy pass adds to the storage it recomputes, so a level set beside it survives
    the pass's clamp. Both or neither, non-negative numbers."""
    v = p.get("storage")
    if v is None:
        return None
    w = f"{where}.storage"
    _scn_keys(v, w, required=("metal", "energy"))
    out = {}
    for k in ("metal", "energy"):
        x = v[k]
        if (isinstance(x, bool) or not isinstance(x, (int, float)) or not math.isfinite(x)
                or x < 0 or x > 1e30):
            die(f"{w}.{k}: expected a number of 0 or more, got {x!r}")
        out[k] = x
    return out


def _scn_names(catalogue, key):
    """{UPPERCASE: the catalogue's own spelling}, or None when it carries no list.

    Entries may be bare strings or objects with a "name" — the catalogue also
    carries footprints, and layer 2 should not care which it got. The canonical
    spelling matters: TA's own tables are inconsistent (units are `ARMPW`, wrecks
    are `armlab_dead`), and the engine's name lookups are not promised to be
    case-insensitive, so what reaches the wire is what the game called it.
    """
    seq = (catalogue or {}).get(key)
    if not seq:
        return None
    names = {}
    for e in seq:
        name = str(e.get("name", "") if isinstance(e, dict) else e)
        if name:
            names.setdefault(name.upper(), name)
    return names


def _scn_footprints(catalogue):
    """{NAME: (x, y)} for every catalogue entry that carries one, in map squares."""
    feet = {}
    for e in (catalogue or {}).get("units") or []:
        foot = e.get("footprint") if isinstance(e, dict) else None
        if foot and len(foot) == 2 and max(foot) > 0:
            feet[str(e.get("name", "")).upper()] = (int(foot[0]), int(foot[1]))
    return feet


# A footprint cell is 16 world units — the same square the feature map is built
# out of.
SCN_CELL = 16


def _scn_spacing_warning(group, feet):
    """A grid tighter than the units are wide is not the layout the file asks for:
    the engine pushes the overlap apart and the formation comes out ragged."""
    pattern = group["pattern"]
    spacing = pattern["spacing"]
    if not spacing or pattern["kind"] == "random":
        return None
    worst, worst_type = 0, None
    for c in group["composition"]:
        foot = feet.get(c["type"].upper())
        if foot and max(foot) * SCN_CELL > worst:
            worst, worst_type = max(foot) * SCN_CELL, c["type"]
    if worst <= spacing:
        return None
    return (f"group {group['id']!r}: spacing {spacing} is tighter than {worst_type}'s "
            f"{'x'.join(str(c) for c in feet[worst_type.upper()])} footprint ({worst} world "
            f"units) — the engine will push them apart and the layout will drift")


def _scn_validate(doc, label, catalogue=None, launching=False):
    """Layers 1 and 2: strict schema, then names checked against the live game.

    Returns a normalized document — every default filled in, every name
    canonical — plus the warnings worth printing but not worth refusing over.
    """
    cat = catalogue or {}
    unit_names = _scn_names(cat, "units")
    feat_names = _scn_names(cat, "features")
    map_names = _scn_names(cat, "maps")
    footprints = _scn_footprints(cat)
    warnings = []

    _scn_keys(doc, label, required=("format",),
              optional=("description", "seed", "on_error", "setup", "groups",
                        "units", "features", "camera", "source"))
    if doc["format"] != SCN_FORMAT:
        die(f"{label}: format {doc['format']!r} is not {SCN_FORMAT!r}")

    norm = {"format": SCN_FORMAT,
            "description": _scn_str(doc, "description", label, raw=True) or "",
            "source": _scn_str(doc, "source", label, raw=True),
            "seed": _scn_int(doc, "seed", label, 0, 0xFFFFFFFF, _scn_seed(doc)),
            "on_error": _scn_str(doc, "on_error", label, choices=("abort", "skip"),
                                 default="abort"),
            "setup": _scn_setup(doc, label),
            "groups": [], "units": [], "features": [], "camera": None,
            "warnings": warnings}

    # `on_error: "skip"` reaches layer 2 as "warn, do not refuse" — see _scn_type.
    lenient = warnings if norm["on_error"] == "skip" else None

    # Measured 2026-09-01: the applier's write lands, and TA recomputes storage
    # from the units a player owns and clamps current to it within about a
    # second. So the number holds only if the scenario also gives that player the
    # storage to hold it — say so once, where an author reads it, rather than
    # letting `apply` look like it worked.
    for p in norm["setup"]["players"]:
        if ((p["metal"] is not None or p["energy"] is not None) and not launching
                and p["storage"] is None):
            warnings.append(
                f"setup.players slot {p['slot']}: metal/energy is a launch-time "
                f"setting — `scenario play` writes Player{p['slot']}Metal/Energy and "
                f"TA reads them as the starting level *and* the storage. `apply` "
                f"cannot: in a running game the engine recomputes storage from the "
                f"player's own units every tick and clamps the level to it, so the "
                f"figure is gone within a second (the result reports what survived); "
                f"a \"storage\" beside it holds it")

    slots = {p["slot"] for p in norm["setup"]["players"]}
    # A slot with controller "off" gets no unit table from the engine, so the
    # first unit created for it faults inside UNITS_AllocateUnit reading a null
    # base (measured: TotalA.exe UNITS_SetHotKeyGroup+0x8d, illegal read at
    # 0x1C). It is a hard crash on load with nothing in the log to explain it,
    # so refuse here rather than let the game die.
    off_slots = {p["slot"] for p in norm["setup"]["players"]
                 if p["controller"] == "off"}
    handles = {}

    def claim(name, kind, where, authored=True):
        # Synthesized handles carry a '#', which an author's never can — so a file
        # that names nothing can still be reported entity by entity, with no
        # chance of colliding with a handle somebody wrote.
        if authored and not SCN_HANDLE_RX.fullmatch(name):
            die(f"{where}.id: {name!r} is not a handle "
                f"(letters, digits, . _ - ; 32 characters)")
        if name in handles:
            die(f"{where}.id: duplicate handle {name!r} "
                f"(already used by a {handles[name]})")
        handles[name] = kind
        return name

    def owner_of(node, where, default=None):
        owner = _scn_int(node, "owner", where, 0, 9, default)
        if owner is None:
            die(f"{where}: missing required key 'owner' (a player slot)")
        if slots and owner not in slots:
            die(f"{where}.owner: player {owner} is not declared in setup.players "
                f"(declared: {', '.join(str(s) for s in sorted(slots))})")
        if owner in off_slots:
            die(f"{where}.owner: player {owner} has controller 'off', and an off "
                f"player owns no unit table — creating a unit for it CRASHES TA "
                f"in UNITS_AllocateUnit. Give slot {owner} controller 'ai' (or "
                f"'human'), or hand the unit to another slot")
        return owner

    if norm["setup"]["map"] and map_names is not None:
        found = map_names.get(norm["setup"]["map"].upper())
        if not found:
            die(f"{label}: setup.map: no map named {norm['setup']['map']!r} in this "
                f"game{_scn_suggest(norm['setup']['map'].upper(), map_names)}")
        norm["setup"]["map"] = found

    for i, g in enumerate(_scn_list(doc, "groups", label)):
        w = f"{label}: groups[{i}]"
        _scn_keys(g, w, required=("at", "composition", "pattern"),
                  optional=("id", "owner", "facing", "height", "health", "nanoframe",
                            "kills", "stance", "fire", "stock", "cloaked", "orders"))
        given = _scn_str(g, "id", w, raw=True)
        gid = claim(given or f"group{i}", "group", w, bool(given))
        composition = []
        for j, c in enumerate(_scn_list(g, "composition", w)):
            cw = f"{w}.composition[{j}]"
            _scn_keys(c, cw, required=("type", "count"))
            composition.append({"type": _scn_type(c, cw, unit_names, "unit", lenient),
                                "count": _scn_int(c, "count", cw, 1, SCN_MAX_ENTITIES)})
        if not composition:
            die(f"{w}.composition: expected at least one {{type, count}}")
        norm["groups"].append({"id": gid, "owner": owner_of(g, w),
                               "at": _scn_point(g, "at", w, required=True),
                               "pattern": _scn_pattern(g, w),
                               "composition": composition,
                               **_scn_entity_body(g, w)})
        tight = _scn_spacing_warning(norm["groups"][-1], footprints)
        if tight:
            warnings.append(tight)

    for i, u in enumerate(_scn_list(doc, "units", label)):
        w = f"{label}: units[{i}]"
        _scn_keys(u, w, required=("type", "pos"),
                  optional=("id", "owner", "facing", "height", "health", "nanoframe",
                            "kills", "stance", "fire", "stock", "cloaked", "orders"))
        given = _scn_str(u, "id", w, raw=True)
        norm["units"].append({"id": claim(given or f"#u{i}", "unit", w, bool(given)),
                              "type": _scn_type(u, w, unit_names, "unit", lenient),
                              "owner": owner_of(u, w),
                              "pos": _scn_point(u, "pos", w, required=True),
                              **_scn_entity_body(u, w)})

    for i, f in enumerate(_scn_list(doc, "features", label)):
        w = f"{label}: features[{i}]"
        _scn_keys(f, w, required=("type", "pos"), optional=("id", "facing", "height"))
        given = _scn_str(f, "id", w, raw=True)
        norm["features"].append({
            "id": claim(given or f"#f{i}", "feature", w, bool(given)),
            "type": _scn_type(f, w, feat_names, "feature", lenient),
            "pos": _scn_point(f, "pos", w, required=True),
            "facing": _scn_facing(f, w),
            "height": _scn_int(f, "height", w, 0, SCN_WORLD_MAX)})

    cam = doc.get("camera")
    if cam is not None:
        w = f"{label}: camera"
        _scn_keys(cam, w, optional=("at", "center_on", "pin"))
        at = _scn_point(cam, "at", w)
        on = _scn_str(cam, "center_on", w, raw=True)
        if (at is None) == (on is None):
            die(f"{w}: expected exactly one of \"at\" (a coordinate) or "
                f"\"center_on\" (an entity or group handle)")
        if on is not None and on not in handles:
            die(f"{w}.center_on: no entity named {on!r} in this "
                f"scenario{_scn_suggest(on, handles)}")
        # Both mean the centre of the window, never the eye origin.
        norm["camera"] = {"at": at, "center_on": on,
                          "pin": _scn_bool(cam, "pin", w, False)}

    # Order targets resolve last, so a scenario may name an entity declared below it.
    for holder in norm["groups"] + norm["units"]:
        for o in holder["orders"]:
            t = o["target"]
            if t is None:
                continue
            if t not in handles:
                die(f"{label}: {holder['id']}: order {o['cmd']!r} targets "
                    f"{t!r}, which nothing declares{_scn_suggest(t, handles)}")
            if handles[t] == "group":
                die(f"{label}: {holder['id']}: order {o['cmd']!r} targets the group "
                    f"{t!r} — a group is not an entity; target one of its members' "
                    f"neighbours by handle, or give a coordinate with \"to\"")
            if t == holder["id"]:
                die(f"{label}: {holder['id']}: order {o['cmd']!r} targets itself")
            if o.get("queue") and handles[t] != "unit":
                die(f"{label}: {holder['id']}: queued order {o['cmd']!r} targets the "
                    f"{handles[t]} {t!r}; only an order on a unit can be queued")
    return norm


def _scn_seed(doc) -> int:
    """An unseeded scenario is still deterministic: the seed is a hash of the file's
    content, minus the seed field itself, so reformatting does not reshuffle it."""
    body = {k: v for k, v in doc.items() if k != "seed"}
    blob = json.dumps(body, sort_keys=True, separators=(",", ":"),
                      default=str).encode()
    return int.from_bytes(hashlib.sha256(blob).digest()[:4], "big")


# ------------------------------------------------------------- expansion layer

def _scn_round(v: float) -> int:
    """Half up, always: Python's banker's rounding would make a grid asymmetric."""
    return int(math.floor(v + 0.5))


def _scn_points(pattern, at, n, rnd):
    """The seeded, deterministic half of bulk authoring — `at` is the *centre* of
    the formation, matching what `at` means everywhere else in the file."""
    ax, ay = at
    spacing = pattern["spacing"] or 0
    pts = []
    if pattern["kind"] == "grid":
        cols = min(pattern["cols"], n) or 1          # 3 units, cols=20: one short row
        rows = -(-n // cols)
        for i in range(n):
            col, row = i % cols, i // cols
            pts.append((ax + (col - (cols - 1) / 2) * spacing,
                        ay + (row - (rows - 1) / 2) * spacing))
    elif pattern["kind"] == "line":
        rad = math.radians(pattern["angle"])
        dx, dy = math.cos(rad), math.sin(rad)
        for i in range(n):
            t = (i - (n - 1) / 2) * spacing
            pts.append((ax + t * dx, ay + t * dy))
    else:
        w, h = pattern["size"]
        for _ in range(n):
            pts.append((rnd.between(ax - w // 2, ax + w // 2),
                        rnd.between(ay - h // 2, ay + h // 2)))
    jitter = pattern["jitter"]
    if not jitter:
        return [(_scn_round(x), _scn_round(y)) for x, y in pts]
    return [(_scn_round(x) + rnd.between(-jitter, jitter),
             _scn_round(y) + rnd.between(-jitter, jitter)) for x, y in pts]


def _scn_unit_record(handle, type_name, owner, pos, body, group=None):
    return {"id": handle, "type": type_name, "owner": owner, "pos": list(pos),
            "height": body["height"], "facing": body["facing"],
            "health": body["health"], "nanoframe": body["nanoframe"],
            "kills": body["kills"],
            "stance": body["stance"], "fire": body["fire"], "stock": body["stock"],
            "cloaked": body["cloaked"],
            "orders": body["orders"], "group": group}


def _scn_expand(norm):
    """Groups become units. From here on the DLL only ever sees a flat list."""
    rnd = _ScnRandom(norm["seed"])
    units = []
    for g in norm["groups"]:
        types = [c["type"] for c in g["composition"] for _ in range(c["count"])]
        for i, (t, pos) in enumerate(zip(types, _scn_points(g["pattern"], g["at"],
                                                            len(types), rnd))):
            units.append(_scn_unit_record(f"{g['id']}#{i}", t, g["owner"], pos, g,
                                          group=g["id"]))
    for u in norm["units"]:
        units.append(_scn_unit_record(u["id"], u["type"], u["owner"], u["pos"], u))

    features = [dict(f) for f in norm["features"]]
    exp = {"format": norm["format"], "description": norm["description"],
           "seed": norm["seed"], "on_error": norm["on_error"],
           "setup": norm["setup"], "units": units, "features": features,
           "camera": _scn_camera(norm, units, features),
           "counts": {"units": len(units), "features": len(features),
                      "by_owner": {}},
           "warnings": list(norm["warnings"])}
    _scn_check(exp, norm)
    return exp


def _scn_camera(norm, units, features):
    """`center_on` a group compiles to a coordinate; an entity stays a handle, so
    the DLL can centre on where the unit actually landed after the terrain snap."""
    cam = norm["camera"]
    if cam is None:
        return None
    if cam["at"] is not None or cam["center_on"] is None:
        return {"at": cam["at"], "on": None, "pin": cam["pin"]}
    on = cam["center_on"]
    for g in norm["groups"]:
        if g["id"] == on:
            return {"at": list(g["at"]), "on": None, "pin": cam["pin"]}
    for kind, seq in (("unit", units), ("feat", features)):
        for ordinal, e in enumerate(seq):
            if e["id"] == on:
                return {"at": None, "on": [kind, ordinal, on], "pin": cam["pin"]}
    die(f"camera.center_on: {on!r} resolves to nothing")   # unreachable: validated


def _scn_check(exp, norm):
    """Post-expansion limits: the checks that only a flat list can answer."""
    label = norm.get("label", "scenario")
    total = len(exp["units"]) + len(exp["features"])
    if total > SCN_MAX_ENTITIES:
        die(f"{label}: {total} entities is over the {SCN_MAX_ENTITIES} ceiling")
    for u in exp["units"]:
        for c in u["pos"]:
            if not 0 <= c <= SCN_WORLD_MAX:
                die(f"{label}: {u['id']} lands at {u['pos']}, off the map "
                    f"(world coordinates run 0..{SCN_WORLD_MAX})")
    by_owner = {}
    for u in exp["units"]:
        by_owner[u["owner"]] = by_owner.get(u["owner"], 0) + 1
    exp["counts"]["by_owner"] = {str(k): by_owner[k] for k in sorted(by_owner)}
    limit = exp["setup"]["unit_limit"]
    for owner, n in sorted(by_owner.items()):
        if limit is not None and n > limit:
            die(f"{label}: player {owner} would get {n} units, over "
                f"setup.unit_limit {limit}")
        if limit is None and n > SCN_DEFAULT_LIMIT:
            exp["warnings"].append(
                f"player {owner} gets {n} units, over the default per-player cap of "
                f"{SCN_DEFAULT_LIMIT} — set setup.unit_limit or the engine drops the rest")


# ------------------------------------------------------------------- wire layer
#
# A private, versioned, line-oriented file the CLI writes and the DLL scans with
# a small fixed-vocabulary parser (tasim_wire.cpp). No user hand-writes it and
# nothing promises it is stable: it changes freely whenever the DLL does. `-` is
# "unset, use the engine's default"; the DLL re-validates every field regardless,
# because the file is on disk and can be stale or truncated. A `#` line is a
# comment.

def _f(v) -> str:
    """A wire column: `-` is "unset — use the engine's own default"."""
    return "-" if v is None else str(v)


def _scn_wire(exp) -> str:
    setup = exp["setup"]
    lines = ["# scenario wire v1 — written by `tadr-cli scenario`, read once by the DLL.",
             f"v1 seed={exp['seed']} clear={int(setup['clear_existing'])} "
             f"onerror={exp['on_error']} units={len(exp['units'])} "
             f"feats={len(exp['features'])}"]
    if setup["map"]:
        lines.append(f"map {setup['map']}")             # rest of line: no escaping
    if setup["unit_limit"] is not None:
        lines.append(f"limit {setup['unit_limit']}")
    if setup["switches"]:
        lines.append("sw " + " ".join(f"{k}={int(bool(v))}"
                                      for k, v in sorted(setup["switches"].items())))
    if setup.get("clear_features"):
        lines.append("clearfeat 1")
    if setup.get("objective"):
        lines.append(f"objective {setup['objective']}")
    for p in setup["players"]:
        keys = []
        if p["metal"] is not None or p["energy"] is not None:
            keys += [f"metal={_f(p['metal'])}", f"energy={_f(p['energy'])}"]
        if p.get("share_metal") is not None or p.get("share_energy") is not None:
            keys += [f"share_metal={_f(p.get('share_metal'))}",
                     f"share_energy={_f(p.get('share_energy'))}"]
        if p.get("ai") == "off":
            keys.append("ai=off")
        if p.get("storage") is not None:
            keys += [f"mstore={p['storage']['metal']!r}",
                     f"estore={p['storage']['energy']!r}"]
        if keys:
            lines.append(f"player {p['slot']} " + " ".join(keys))

    lines.append("# unit <ord> <type> <owner> <x> <y> <height> <facing> <hp%> "
                 "<stance> <nano%> <kills> <fire> <stock>")
    for i, u in enumerate(exp["units"]):
        # `cloak=1` is `cloaked`: a key after the columns rather than a column, so a wire
        # without it keeps its bytes
        cloak = " cloak=1" if u.get("cloaked") else ""
        lines.append(f"unit {i} {u['type']} {u['owner']} {u['pos'][0]} {u['pos'][1]} "
                     f"{_f(u['height'])} {_f(u['facing'])} {_f(u['health'])} "
                     f"{_f(u['stance'])} {_f(u['nanoframe'])} {_f(u['kills'])} "
                     f"{_f(u.get('fire'))} {_f(u.get('stock'))}{cloak}")
    for i, f in enumerate(exp["features"]):
        lines.append(f"feat {i} {f['type']} {f['pos'][0]} {f['pos'][1]} "
                     f"{_f(f['height'])} {_f(f['facing'])}")

    # Orders come after every entity: the DLL creates the whole situation first,
    # so an order can name a unit that is spawned later in the same tick.
    ords = {u["id"]: i for i, u in enumerate(exp["units"])}
    fords = {f["id"]: i for i, f in enumerate(exp["features"])}
    for i, u in enumerate(exp["units"]):
        for o in u["orders"]:
            after = f" after={o['after']}" if o.get("after") else ""
            after += " queue" if o.get("queue") else ""
            if o.get("count"):
                lines.append(f"order {i} {o['cmd']} count {o['count']}{after}")
            elif o["to"]:
                lines.append(f"order {i} {o['cmd']} pos {o['to'][0]} {o['to'][1]}{after}")
            elif o["target"] in ords:
                lines.append(f"order {i} {o['cmd']} unit {ords[o['target']]}{after}")
            elif o["target"] in fords:
                lines.append(f"order {i} {o['cmd']} feat {fords[o['target']]}{after}")
            else:
                lines.append(f"order {i} {o['cmd']}{after}")
    cam = exp["camera"]
    if cam:
        pin = int(bool(cam["pin"]))
        if cam["at"]:
            lines.append(f"cam pos {cam['at'][0]} {cam['at'][1]} pin={pin}")
        else:
            kind, ordinal, _ = cam["on"]
            lines.append(f"cam {kind} {ordinal} pin={pin}")
    lines.append("end")
    return "\n".join(lines) + "\n"


# ------------------------------------------------------------------ scenario cli

def _scn_path(name: str) -> Path:
    """A bare name is the skill's scenarios/<name>.json; a path is anything with a path
    separator or ending .json."""
    if "/" in name or os.sep in name or name.endswith(".json"):
        return Path(name).expanduser()
    return SCENARIOS / f"{name}.json"


def _scn_read(name: str):
    path = _scn_path(name)
    if not path.exists():
        die(f"no such scenario {name!r} ({path})")
    try:
        doc = json.loads(path.read_text())
    except json.JSONDecodeError as e:
        die(f"{path.name}: not valid JSON: {e.msg} (line {e.lineno} column {e.colno})")
    if not isinstance(doc, dict):
        die(f"{path.name}: the top level must be an object, got {_scn_kind(doc)}")
    return path, doc


def _scn_catalogue(path):
    """The unit/feature/map lists of a file — validation layer 2, which an
    instance's cached catalogue (`--instance`) also feeds. Absent means layer 2
    does not run.
    """
    if not path:
        return None
    p = Path(path).expanduser()
    if not p.exists():
        die(f"no such catalogue {str(path)!r}")
    try:
        cat = json.loads(p.read_text())
    except json.JSONDecodeError as e:
        die(f"{p.name}: not valid JSON: {e.msg} (line {e.lineno})")
    if not isinstance(cat, dict):
        die(f"{p.name}: expected an object with 'units' / 'features' / 'maps'")
    return cat


def compile_file(name, catalogue_path=None, instance=None, launching=False):
    """A scenario file, by name or path, validated and expanded: the flat document the wire is
    written from. `launching` is a compile for a launch, which carries a seat's metal and energy
    itself, so their apply-time warning is not given."""
    path, doc = _scn_read(name)
    catalogue = _scn_catalogue(catalogue_path)
    if instance:
        catalogue = cat_load(Inst(instance))
        if not catalogue:
            die(f"no catalogue cached for {instance!r} — ask a running game for one: "
                f"tadr-cli units {instance}; tadr-cli features {instance}")
    norm = _scn_validate(doc, path.name, catalogue, launching)
    norm["label"] = path.name
    exp = _scn_expand(norm)
    exp["name"] = path.stem
    exp["path"] = str(path)
    return exp


def cmd_scenario_validate(args):
    exp = compile_file(args.scenario, args.catalogue, args.instance)
    res = {"name": exp["name"], "path": exp["path"], "ok": True,
           "seed": exp["seed"], "counts": exp["counts"], "setup": exp["setup"],
           "warnings": exp["warnings"],
           "catalogue": args.instance or args.catalogue or None}
    c = exp["counts"]
    plural = lambda n, word: f"{n} {word}{'' if n == 1 else 's'}"    # noqa: E731
    human = (f"{exp['name']}: ok — {plural(c['units'], 'unit')}, "
             f"{plural(c['features'], 'feature')}, seed {exp['seed']}"
             + (f", map {exp['setup']['map']!r}" if exp["setup"]["map"] else "")
             + ("" if (args.catalogue or args.instance)
                else "  (no catalogue: names unchecked)"))
    for w in exp["warnings"]:
        human += f"\nwarning: {w}"
    out(res, args.json, human=human)


def cmd_scenario_expand(args):
    exp = compile_file(args.scenario, args.catalogue, args.instance)
    if args.wire:
        print(_scn_wire(exp), end="")
        return
    lines = []
    for i, u in enumerate(exp["units"]):
        lines.append(f"u{i:<5} {u['type']:<12} own={u['owner']} "
                     f"pos={u['pos'][0]},{u['pos'][1]} "
                     f"face={'-' if u['facing'] is None else u['facing']}  {u['id']}")
    for i, f in enumerate(exp["features"]):
        lines.append(f"f{i:<5} {f['type']:<12}          "
                     f"pos={f['pos'][0]},{f['pos'][1]} "
                     f"face={'-' if f['facing'] is None else f['facing']}  {f['id']}")
    cam = exp["camera"]
    if cam:
        lines.append("cam    " + (f"pos={cam['at'][0]},{cam['at'][1]}" if cam["at"]
                                   else f"on={cam['on'][2]} ({cam['on'][0]} "
                                        f"{cam['on'][1]})"))
    for w in exp["warnings"]:
        lines.append(f"warning: {w}")
    out(exp, args.json, human="\n".join(lines))


def _scn_apply(inst: Inst, wire: str) -> dict:
    """The wire applied by the running game: the pipe's scenario_apply reads it from the game
    folder and answers with the result as JSON, on one line."""
    plat.require_running(inst)
    name = f"tadr_scenario.{os.getpid()}.wire"
    (inst.gamedir / name).write_text(wire)
    try:
        return json_reply(Pipe(inst).ask(f"scenario_apply {name}"), "scenario_apply")
    finally:
        (inst.gamedir / name).unlink(missing_ok=True)


def _scn_rekey(res: dict, exp: dict) -> dict:
    """Ordinals back to handles.

    The DLL keys its answer by ordinal because that is all it knows — handle
    strings never reach the engine. Putting the author's own names back is the
    CLI's job, and it happens before an agent ever sees the result.
    """
    for kind, key in (("units", "units"), ("features", "features")):
        rows = res.get(kind)
        if not isinstance(rows, dict):
            continue
        named = {}
        for ordinal, row in rows.items():
            try:
                handle = exp[key][int(ordinal)]["id"]
            except (ValueError, IndexError, KeyError):
                handle = f"#{ordinal}"
            row["ordinal"] = int(ordinal) if str(ordinal).isdigit() else ordinal
            named[handle] = row
        res[kind] = named
    return res


def _scn_apply_run(inst: Inst, exp: dict, catalogue) -> dict:
    """Write the wire, read the answer, put the handles back, hold the camera."""
    res = _scn_apply(inst, _scn_wire(exp))
    res["name"] = inst.name
    res["scenario"] = exp["name"]
    res["catalogue"] = catalogue
    _scn_rekey(res, exp)

    # `pin` holds the camera through the pipe's eye hold, at the eye the applier
    # actually set rather than one re-derived from the projection here.
    at = res.get("eye")
    if res.get("pin") and at:
        eye(Pipe(inst), at[0], at[1])
    return res


def _scn_apply_lines(res: dict, exp: dict):
    """What the engine did, in words."""
    want = res.get("requested") or {}
    nu, nf = want.get("units", 0), want.get("features", 0)
    lines = [f"applied {res.get('applied', 0)} of {nu + nf} "
             f"({nu} unit{'' if nu == 1 else 's'} + "
             f"{nf} feature{'' if nf == 1 else 's'}), "
             f"{res.get('failed', 0)} failed, {res.get('cleared', 0)} cleared"]
    if res.get("kept_remote"):
        lines.append(f"kept {res['kept_remote']} units of seats another machine runs "
                     f"(a network game clears only this machine's)")
    orders = res.get("orders") or {}
    if orders.get("issued") or orders.get("failed"):
        lines.append(f"orders: {orders.get('issued', 0)} issued, "
                     f"{orders.get('failed', 0)} failed")
    if res.get("camera"):
        lines.append(f"camera: {res['camera']} (eye {res.get('eye')}"
                     + (", pinned" if res.get("pin") else "") + ")")
    for w in exp.get("warnings") or []:
        lines.append(f"warning: {w}")
    for e in res.get("errors") or []:
        lines.append(f"error: {e}")
    if res.get("errors_dropped"):
        lines.append(f"... and {res['errors_dropped']} more errors")
    return lines


# ------------------------------------------------------------------- order
#
# Giving a unit an order without touching the mouse. `tadr-cli click --right`
# aims a contextual click at a screen pixel and lets the engine guess the order
# from whatever the cursor is over; this names the order and the target
# outright, and reaches the engine's own constructor through the applier that
# scenarios already use (ScriptAction_Type2Index -> ORDERS_NewMainOrder2Unit).
# So it has no screen in it at all: no camera, no zoom, no selection dance, no
# Interface Type, and a target that is off-screen or under fog is the same as
# one in the middle of the view.
#
# It is only as much of a validator as the engine's mapper: `ScriptAction_Type2Index`
# says "this unit cannot take that order" by writing action 0 into its result
# and the DLL reports that as a failed order. What the
# mapper accepts and the unit then cannot act on is issued, not caught.
# There is no ownership check either: the applier hands the engine whatever unit
# the caller named, which is how a scenario orders units it spawned for another
# player.
#
# Clicking stays the way to test the INTERFACE — that a click selects, that the
# cursor is right, that the panel answers. This is the way to set up a
# situation.

def _order_subject(args) -> str:
    """`sel`, or `@<index>` with the caller's claim about the slot.

    The index is UnitInGameIndex, which the engine RECYCLES when a unit dies, so
    a scenario never names a unit by it. `--expect` is what makes it safe to use
    here anyway: the DLL checks
    the slot still holds that unit type before it orders, on the game thread,
    so a recycled index is an error instead of an order to a stranger. Pass the
    `type` the roster reported next to the `engine_index` you are using.
    """
    if args.sel and args.unit is not None:
        die("--sel and --unit are two different subjects; pass one")
    if not args.sel and args.unit is None:
        die("say who the order is for: --sel (everything selected) or "
            "--unit <engine_index> (from `tadr-cli roster`)")
    if args.sel:
        if args.expect:
            die("--expect guards a --unit index; --sel needs no guard")
        return "sel"
    if args.unit < 0:
        die(f"--unit {args.unit}: an engine index is not negative")
    return f"@{args.unit}" + (f":{_order_type(args.expect, '--expect')}"
                              if args.expect else "")


def _order_cmd(raw: str) -> str:
    cmd = raw.lower()
    if cmd in SCN_NO_ATTACK_MOVE:
        die(f"{raw!r}: no such order — Total Annihilation has none. Use "
            f"`attack pos <x> <y>`: units advance on the spot and engage what "
            f"they meet.")
    cmd = SCN_ORDER_ALIASES.get(cmd, cmd)
    if cmd not in SCN_ORDERS:
        die(f"{raw!r}: no such order. TA has: " + " ".join(sorted(SCN_ORDERS)))
    return cmd


def _order_target(cmd: str, words, expect_target: str) -> str:
    """`pos <x> <y>` in WORLD units, `unit <engine_index>`, `count <n>` for buildweapon, or
    nothing."""
    if cmd in SCN_ORDERS_COUNT:
        if len(words) != 2 or words[0] != "count" or not _is_int(words[1]) or \
                not 1 <= int(words[1]) <= SCN_STOCK_MAX:
            die(f"{cmd!r} wants `count <n>`, n 1..{SCN_STOCK_MAX}, and no target")
        if expect_target:
            die(f"{cmd!r} takes no target, so --expect-target guards nothing")
        return f"count {int(words[1])}"
    if words and words[0] == "count":
        die("only buildweapon takes a count")
    if cmd in SCN_ORDERS_ALONE:
        if words:
            die(f"{cmd!r} takes no target")
        if expect_target:
            die(f"{cmd!r} takes no target, so --expect-target guards nothing")
        return ""
    if not words:
        die(f"{cmd!r} needs a target: `pos <x> <y>` (world units, not screen) "
            f"or `unit <engine_index>`")
    kind, rest = words[0], words[1:]
    if kind == "pos":
        if len(rest) != 2 or not all(_is_int(w) for w in rest):
            die("pos wants two whole world coordinates: pos <x> <y>")
        if expect_target:
            die("--expect-target guards a `unit` target, not a position")
        return f"pos {rest[0]} {rest[1]}"
    if kind == "unit":
        if len(rest) != 1 or not _is_int(rest[0]) or int(rest[0]) < 0:
            die("unit wants one engine index: unit <engine_index>")
        return f"unit @{rest[0]}" + (
            f":{_order_type(expect_target, '--expect-target')}" if expect_target else "")
    if kind == "feat":
        die("a feature that this session did not create is named by where it "
            "is: `reclaim pos <x> <y>`. TA reclaims through the map cell, so "
            "the position reaches the same engine path.")
    die(f"target must be `pos <x> <y>` or `unit <engine_index>`, got {kind!r}")


def _is_int(w: str) -> bool:
    """Exactly what the wire parser's `req()` (tasim_wire.cpp) accepts: optional
    `-`, then digits.

    Python's `int()` is looser — `+5`, ` 7 `, `1_0` all parse here and are then
    refused by the DLL with a message about the wire, which reads like a bug in
    the verb. Refuse them where the user can see why.
    """
    return bool(re.fullmatch(r"-?[0-9]+", w))


def _order_type(name: str, flag: str) -> str:
    """A unit type for a guard, checked before it becomes a wire token.

    The wire is line- and space-delimited, so an unvalidated name is the one
    place in this verb where input reaches the wire parser unchecked: a
    newline in `--expect` splits the order line into two the DLL parses
    separately. TA's unit names are letters, digits and underscore.
    """
    if not re.fullmatch(r"[A-Za-z0-9_]{1,31}", name):
        die(f"{flag} {name!r}: a unit type is 1-31 characters of letters, "
            f"digits or underscore, e.g. ARMCOM")
    return name


def cmd_order(args):
    inst = Inst(args.name)
    subject = _order_subject(args)
    cmd = _order_cmd(args.cmd)
    target = _order_target(cmd, args.target, args.expect_target)
    line = f"order {subject} {cmd}" + (f" {target}" if target else "")
    wire = ("# scenario wire v1 — written by `tadr-cli order`.\n"
            "v1 seed=0 clear=0 onerror=skip units=0 feats=0\n"
            f"{line}\n"
            "end\n")
    res = _scn_apply(inst, wire)
    orders = res.get("orders") or {}
    issued, failed = orders.get("issued", 0), orders.get("failed", 0)
    lines = [f"{cmd}: {issued} issued, {failed} failed"]
    for e in res.get("errors") or []:
        lines.append(f"error: {e}")
    res = dict(res, wire=line)
    out(res, args.json, human="\n".join(lines))
    if failed or not issued:
        raise SystemExit(1)


def cmd_scenario_apply(args):
    """Apply a scenario to a game that is already running.

    `apply` is the mutation verb: it ignores `setup`'s launch half (map,
    resolution, players) because those are decided before a game exists, and
    stacks the situation onto whatever is on screen. `play` is the one that
    launches first.
    """
    inst = Inst(args.name)
    catalogue = args.instance or (args.name if cat_load(inst) else None)
    exp = compile_file(args.scenario, args.catalogue, catalogue)
    res = _scn_apply_run(inst, exp, args.catalogue or catalogue or None)
    lines = _scn_apply_lines(res, exp)
    lines[0] = f"{exp['name']}: {lines[0]}"
    out(res, args.json, human="\n".join(lines))
    if not res.get("ok"):
        raise SystemExit(1)


def player_flags(setup) -> list:
    """setup.players -> the `--player` launch flags,
    `N:ctl[:side[:color[:metal[:energy[:ally]]]]]`.

    One numbering, one path: the same strings a human would type, so a scenario
    and a hand-driven launch cannot disagree about what slot 0 means.

    Every seat is written, as the registry persists across launches and is
    seeded from the player's own (Windows): a seat the file does not list is
    open (controller 0), whatever an earlier game left there, and a listed
    seat's ally group is 5 ("no group") when the scenario names none.
    """
    listed = {p["slot"] for p in setup["players"]}
    flags = [f"{n}:{SCN_CONTROLLERS['off']}" for n in range(SCN_SEATS) if n not in listed]
    for p in setup["players"]:
        group = SCN_NO_ALLY if p["ally_group"] is None else p["ally_group"]
        fields = [SCN_CONTROLLERS[p["controller"]],
                  "" if p["side"] is None else SCN_SIDES[p["side"]],
                  p["color"], p["metal"], p["energy"], group]
        spec = f"{p['slot']}:" + ":".join("" if f is None else str(f) for f in fields)
        flags.append(spec.rstrip(":"))
    return flags

