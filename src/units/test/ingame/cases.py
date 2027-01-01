"""The A/B cases: one small unit script each, run by a unit on its COB program and by a twin on the
Lua text written from the same description (program.py). A case names the stock unit whose model
and weapons carry it, and what the game does to the unit: its `stimulus`.

    None       the unit stands alone and holds its fire
    "attack"   a sturdy enemy building in reach, and the order to attack it
    "foes"     three sturdy enemy buildings in reach at three distances, and no order
    "weak"     the same with a building that dies at once, so the target clears
    "hit"      an enemy laser tower ordered to attack the unit, which holds its fire
    "die"      the same with the unit at 5 % health
    "stun"     an enemy that paralyses, ordered to attack the unit
    "move"     the order to move away
    "hurt"     the unit at 60 % health
    "repair"   a half-built building of the unit's side beside it, and the order to work on it
    "load"     a kbot of the unit's side beside it, and the order to load it
    "ride"     a hover transport of the unit's side beside it, with the order to load the unit
    "pad"      a fighter of the unit's side beside it, badly damaged
    "guard"    a construction vehicle of the unit's side below it on the map, with the order to guard the unit
    "airguard" the same with a construction aircraft
    "build"    nothing beside it; `then` ("build", UNIT) clicks its build menu's button for the unit
    "room"     nothing beside it and no order: flat ground to move on, 220 to its right and 130 up the map
    "sky"      the same, where the land is of one height for 400 pixels around its room: an aircraft's
               altitude is over the highest ground near it. Left out on a map with no such land

A case with `sea` stands in deep water, and is left out on a map that has none.

`pieces` are the carrier's own, in its .cob's order; a case uses them by index so it runs on any
carrier with that many.

No case has a damaged unit fire. The engine spreads a damaged unit's shots at random (the turret
fire handler 0x49D580 takes the unit's health into the spread: docs/engine-map/keys.md,
`accuracy`), and the random numbers are one stream for the whole game, so two units never draw the
same. For the same reason no case uses COB's `rand`.
"""
DEG = 182           # one degree, truncated, as Scriptor writes <1>
UNIT = 163840       # one world unit, [1]


class Case:
    def __init__(self, name, functions, base="ARMSTUMP", stimulus=None, general=False, statics=(), ticks=300, differs=None,
                 fire="hold", reach=0, then=None, expect=(), by_start=False, sea=False, stock=False, loose=False, settings=None,
                 lua_more="", more_weapons=False, without=(), any_order=False):
        """ticks: how many game ticks of the two units' lives are compared.
        differs: why the Lua unit is known not to do as the COB one, for a case kept to show it.
        fire: the unit's fire state. On "hold" it shoots the target it is ordered to and nothing
        after; on "at_will" it goes on to whatever enemy is in reach, another test's among them, so
        such a case ends (ticks) before its own target is gone. The weapons with no order get their
        target from the engine's weapon scan, a tick apart for two units at times, so the two are
        compared line by line as what each says, within two ticks (trace.compare, scanned).
        reach: for a unit that fires at will, its longest weapon's range: the other tests' units
        are kept out of it.
        then: the unit's second order, given to every such unit in one pause SECOND_ACT ticks in
        (abtest.py): ("unload", dx, dy) at a place from where the unit was made; ("land",) for the
        aircraft beside it, on the unit.
        expect: names the engine must start or ask of the unit, or the case shows nothing.
        by_start: the lines are counted from each script the engine starts, not from the unit's
        first tick (trace.relative): for a unit the engine asks at its own ticks.
        sea: the unit is made in deep water.
        settings: lines of the stock unit's .fbi to change for the two types, or to add, {key: value};
        a value "=Key" is the stock unit's own value for that key.
        lua_more: text for the end of the Lua twin's file alone: what COB has no word for, and
        must change nothing.
        more_weapons: the unit has more than three weapons: left out of a build without them.
        without: questions of the engine that are not compared, by their names: what the case's
        Lua twin is not asked, by its design.
        any_order: the lines of one tick are compared in whatever order they come: for what the
        Lua twin does in its script's turn and the COB one's order does after it.
        loose: the pieces' lines are not compared, and the others may be some ticks apart
        (trace.compare): for a script that works with where its unit points.
        stock: the COB unit runs the stock unit's own .cob, and its twin that script read back and
        written in Lua (decompile.py); `functions` is not used."""
        self.name, self.functions, self.base, self.stimulus = name, functions, base, stimulus
        self.general, self.statics, self.ticks, self.differs, self.fire, self.reach = general, statics, ticks, differs, fire, reach
        self.then, self.expect, self.by_start, self.sea, self.stock, self.loose = then, tuple(expect), by_start, sea, stock, loose
        self.settings, self.lua_more, self.more_weapons, self.without = settings, lua_more, more_weapons, tuple(without)
        self.any_order = any_order


ASKED = """
function script:ChooseTarget(weapon, targets) return targets[1] end
function script:CanFire(weapon) return true end
"""


# Scripts of COB alone for a check's other types (`-- part: JAMMED CORLLT cob:jammed`, checks/lib.lua):
# what a message of a Lua script's starts in a unit with no Lua. The pieces by their numbers.
def parts(name, p):
    """The functions of the script, for a unit whose pieces are p."""
    if name == "shield":        # COB values 20 (armored) and 6 (busy), which a script reads in the unit's fields
        return [("Create", [], [mark(p[0], 1)]),
                ("Msg_shield", ["yes", "n"], [("setvalue", 20, "yes"), ("setvalue", 6, ("==", "n", 3))])]
    if name == "jammed":        # a tower whose weapon is not ready while it is jammed: it waits in its aim, for the
        # engine asks a weapon that answered 0 no second time while its target stands still (docs/engine-map/cob.md)
        return [("Create", [], [("set", "jam", 0)]),
                ("Msg_jam", ["yes"], [("set", "jam", "yes")]),
                ("AimPrimary", ["heading", "pitch"], [("signal", 2), ("mask", 2), ("turn", p[-1], "y", "heading", None), ("while", "jam", [("sleep", 100)]), ("return", 1)]),
                ("AimFromPrimary", ["piecenum"], [("set", "piecenum", len(p) - 1)]),
                ("QueryPrimary", ["piecenum"], [("set", "piecenum", 1)])]
    raise KeyError(f"no part {name}")


def mark(piece, n):
    """A change the trace shows at the tick it happens: the piece turned at once to n."""
    return ("turn", piece, "x", n, None)


def cases(pieces_of):
    """pieces_of(base) -> the carrier's piece names, or None when the game has no such unit. The list of Case."""
    out = []
    p = pieces_of("ARMSTUMP")
    base, flare, turret, barrel = p[0], p[1], p[2], p[3]

    def add(name, functions, **more):
        out.append(Case(name, functions, **more))

    # ---- pieces ---------------------------------------------------------------------------------
    for label, target, speed in (("quarter", 16384, 50 * DEG), ("back", 49152, 150 * DEG), ("half", 32768, 20 * DEG),
                                 ("almost", 65535, DEG), ("fast", 300, 5000000), ("slowest", 20000, 29), ("none", 20000, 0)):
        add(f"turn-{label}", [("Create", [], [
            ("turn", turret, "y", target, speed), ("turn", barrel, "x", target, speed), ("turn", base, "z", target, speed),
            ("waitturn", turret, "y"), ("waitturn", barrel, "x"), ("waitturn", base, "z"), mark(flare, 1),
            ("turn", turret, "y", 0, speed * 2), ("waitturn", turret, "y"), mark(flare, 2)])],
            ticks=260 if speed > 100 else 120)
    add("turn-now", [("Create", [], [("turn", turret, "y", 12345, None), ("sleep", 100), ("turn", turret, "y", -12345, None),
                                     ("sleep", 100), ("turn", turret, "y", 70000, None), ("turn", barrel, "z", 65536, None)])])
    add("turn-again", [("Create", [], [("turn", turret, "y", 30000, 60 * DEG), ("sleep", 500), ("turn", turret, "y", 5000, 90 * DEG),
                                       ("sleep", 200), ("turn", turret, "y", 60000, 200 * DEG), ("waitturn", turret, "y"),
                                       ("turn", turret, "y", 60000, 10 * DEG), ("waitturn", turret, "y"), mark(flare, 1)])])
    for label, target, speed in (("out", 5 * UNIT, 10 * UNIT), ("in", -3 * UNIT, 2 * UNIT), ("fast", 2 * UNIT, 500 * UNIT),
                                 ("odd", 393217, 16383), ("none", UNIT, 0)):
        add(f"move-{label}", [("Create", [], [
            ("move", barrel, "z", target, speed), ("move", turret, "y", target, speed), ("move", base, "x", target, speed),
            ("waitmove", barrel, "z"), ("waitmove", turret, "y"), mark(flare, 1),
            ("move", barrel, "z", 0, speed), ("waitmove", barrel, "z"), mark(flare, 2)])], ticks=150)
    add("move-now", [("Create", [], [("move", barrel, "z", -2 * UNIT, None), ("sleep", 100), ("move", barrel, "z", 3 * UNIT, 4 * UNIT),
                                     ("sleep", 200), ("move", barrel, "z", 0, None)])], ticks=60)
    for label, speed, up, down in (("steady", 100 * DEG, 0, 0), ("ramp", 200 * DEG, 5 * DEG, 10 * DEG), ("back", -150 * DEG, 20 * DEG, 0),
                                   ("slow", 3 * DEG, 0, DEG)):
        add(f"spin-{label}", [("Create", [], [("spin", turret, "y", speed, up), ("spin", barrel, "z", speed, up), ("sleep", 2000),
                                              ("stopspin", turret, "y", down), ("stopspin", barrel, "z", 0), ("sleep", 2000),
                                              ("turn", turret, "y", 0, 90 * DEG), ("waitturn", turret, "y"), mark(flare, 1)])], ticks=260)
    add("spin-turn", [("Create", [], [("turn", turret, "y", 40000, 40 * DEG), ("sleep", 300), ("spin", turret, "y", 90 * DEG, 0),
                                      ("sleep", 600), ("turn", turret, "y", 1000, 300 * DEG), ("waitturn", turret, "y"), mark(flare, 1),
                                      ("spin", turret, "y", 50 * DEG, 2 * DEG), ("sleep", 300), ("turn", turret, "y", 0, None)])])
    add("flags", [("Create", [], [("hide", turret), ("sleep", 100), ("show", turret), ("dontcache", barrel), ("sleep", 100),
                                  ("cache", barrel), ("dontshade", base), ("sleep", 100), ("shade", base), ("hide", flare),
                                  ("show", flare), ("hide", barrel), ("dontcache", turret), ("dontshade", turret)])], ticks=40)
    add("wait-idle", [("Create", [], [("waitturn", turret, "y"), mark(flare, 1), ("waitmove", barrel, "z"), mark(flare, 2),
                                      ("turn", turret, "y", 9000, 90 * DEG), ("waitturn", turret, "x"), mark(flare, 3),
                                      ("waitturn", turret, "y"), mark(flare, 4), ("waitturn", turret, "y"), mark(flare, 5)])], ticks=90)

    # ---- time -----------------------------------------------------------------------------------
    sleeps = [0, 1, 30, 33, 34, 66, 67, 100, 150, 333, 700, 999, 1000, 1001, 2345]
    add("sleep", [("Create", [], [s for i, ms in enumerate(sleeps) for s in (("sleep", ms), mark(flare, i + 1))])], ticks=250)
    add("sleep-sums", [("Create", [], [("set", "n", 7), ("while", ("<", "n", 400), [("sleep", "n"), mark(flare, "n"),
                                                                                   ("set", "n", ("+", ("*", "n", 2), 3))])], ["n"])], ticks=60)

    # ---- sums -----------------------------------------------------------------------------------
    sums = [("/", 7, 2), ("/", -7, 2), ("/", 7, -2), ("/", 100000, 3), ("*", 46341, 3), ("-", 0, 40000), ("+", 65535, 70000),
            ("<", 3, 4), (">=", 4, 4), ("!=", 5, 5), ("and", 2, 4), ("or", 0, 0), ("not", 0), ("not", 9), ("/", 9, 0),
            ("*", ("-", 0, 300), ("/", 1000, 7)), ("-", ("<", 1, 2), ("==", 3, 3))]
    add("sums", [("Create", [], [s for e in sums for s in (("turn", turret, "y", e, None), ("move", barrel, "z", e, None), ("sleep", 34))])],
        ticks=60)
    # the bitwise words, `>` and COB's xor, which is the bitwise one too (0x4B1875)
    bits = [("&", 0xF0F0, 0x3C3C), ("&", -1, 12345), ("&", -8, 0x7FFF), ("|", 0x0F00, 0x00F0), ("|", -65536, 255),
            ("^", 0x5555, 0xFF), ("^", -1, 7), ("~", 0), ("~", 12345), ("~", -40000), (">", 4, 3), (">", 3, 3), (">", -1, 0),
            ("xor", 2, 1), ("xor", 3, 3), ("xor", 0, 5), ("xor", 6, -1), ("&", ("~", 255), ("|", 4096, 300))]
    add("bits", [("Create", [], [s for e in bits for s in (("turn", turret, "y", e, None), ("move", barrel, "z", e, None), ("sleep", 34))] + [
        ("set", "n", 0), ("while", (">", 5, "n"), [
            mark(flare, ("+", "n", 1)),
            ("if", (">", "n", 2), [("turn", base, "y", ("*", "n", 1000), None)], [("turn", base, "x", ("*", "n", 1000), None)]),
            ("sleep", 34), ("set", "n", ("+", "n", 1))])], ["n"])], ticks=80)
    # three words that change nothing but the stack: a value dropped, two popped into a piece's slot that
    # does nothing (0x480E90), and that slot's neighbour with none (0x480EA0); the script goes on after each
    add("stack-words", [("Create", [], [mark(flare, 1), ("discard", ("+", 40, 2)), mark(flare, 2), ("pops2", turret, 7, ("*", 3, 4)),
                                        mark(flare, 3), ("nop", barrel), mark(flare, 4), ("sleep", 34),
                                        ("turn", turret, "y", ("+", 100, 200), None), ("discard", ("get", 4)), ("nop", base),
                                        ("pops2", barrel, ("-", 0, 5), ("health",)), mark(flare, 5)])], ticks=40)
    add("statics", [("Count", ["by"], [("set", "total", ("+", "total", "by")), mark(flare, "total")]),
                    ("Create", [], [("set", "i", 0), ("while", ("<", "i", 12), [
                        ("call", "Count", [("*", "i", 100)]),
                        ("if", ("==", ("-", "i", ("*", ("/", "i", 3), 3)), 0), [("turn", turret, "y", "total", None)],
                         [("turn", barrel, "x", ("-", 0, "total"), None)]),
                        ("sleep", 34), ("set", "i", ("+", "i", 1))])], ["i"])], statics=["total"], ticks=40)

    # ---- threads --------------------------------------------------------------------------------
    worker = ("Worker", ["piece_mark", "wait"], [mark(turret, "piece_mark"), ("sleep", "wait"),
                                                  ("move", barrel, "z", ("*", "piece_mark", 10), None), ("sleep", "wait"),
                                                  ("set", "done", ("+", "done", 1)), ("turn", base, "y", ("*", "done", 1000), None)])
    add("start-after", [("Create", [], [mark(flare, 1), ("start", "Worker", [100, 100]), mark(flare, 2), ("start", "Worker", [200, 250]),
                                        ("sleep", 34), mark(flare, 3), ("start", "Worker", [300, 34])]), worker], statics=["done"], ticks=40)
    add("start-before", [worker, ("Create", [], [mark(flare, 1), ("start", "Worker", [100, 100]), ("start", "Worker", [200, 34]),
                                                 mark(flare, 2), ("sleep", 200), ("start", "Worker", [300, 34]), mark(flare, 3)])],
        statics=["done"], ticks=40)
    inner = ("Inner", ["piece_n"], [mark(barrel, "piece_n"), ("sleep", 100), mark(barrel, ("+", "piece_n", 1))])
    outer = ("Outer", ["n"], [mark(turret, "n"), ("call", "Inner", [("*", "n", 2)]), mark(turret, ("+", "n", 1)), ("sleep", 67),
                              ("call", "Inner", [("*", "n", 3)]), mark(turret, ("+", "n", 2))])
    add("call", [inner, outer, ("Create", [], [("call", "Outer", [10]), mark(flare, 1), ("sleep", 34), ("call", "Inner", [77]),
                                              ("call", "Outer", [900]), mark(flare, 2)])], ticks=60)
    # A called script has a turn of its own, after the threads started before it in the tick: self:Call's too.
    add("call-order", [inner, outer, ("Create", [], [("start", "Outer", [500]), ("call", "Outer", [900]), mark(flare, 2)])], ticks=60)
    add("signal-self", [("Create", [], [("mask", 4), mark(flare, 1), ("sleep", 100), ("signal", 4), mark(flare, 2)])], ticks=30,
        differs="Signal never ends the thread that calls it; COB's signal ends its own script when its mask matches")
    loop = lambda name, mask, piece, step: (name, [], [("mask", mask), ("set", "n", 0), ("while", 1, [
        ("set", "n", ("+", "n", step)), ("turn", piece, "y", "n", None), ("sleep", 67)])], ["n"])
    add("signal", [loop("LoopA", 4, turret, 100), loop("LoopB", 8, barrel, 300), loop("LoopC", 12, base, 500),
                   ("Create", [], [("start", "LoopA", []), ("start", "LoopB", []), ("start", "LoopC", []), ("sleep", 400), ("signal", 4),
                                   mark(flare, 1), ("sleep", 400), ("start", "LoopA", []), ("sleep", 200), ("signal", 8), mark(flare, 2),
                                   ("sleep", 300), ("signal", 12), mark(flare, 3)])], ticks=70)
    add("signal-children", [("Child", ["piece_step"], [("set", "n", 0), ("while", 1, [("set", "n", ("+", "n", "piece_step")),
                                                                                    ("turn", barrel, "y", "n", None), ("sleep", 100)])], ["n"]),
                            ("Parent", [], [("mask", 2), ("start", "Child", [111]), ("sleep", 250), mark(turret, 7), ("sleep", 5000),
                                            mark(turret, 8)]),
                            ("Create", [], [("start", "Parent", []), ("sleep", 700), ("signal", 2), mark(flare, 1), ("sleep", 300),
                                            ("start", "Child", [5]), ("sleep", 300), ("signal", 2), mark(flare, 2)])], ticks=70)

    beat = lambda name, piece, step, first: (name, [], [*first, ("set", "n", 0), ("while", 1, [
        ("set", "n", ("+", "n", step)), ("turn", piece, "y", "n", None), ("sleep", 67)])], ["n"])
    add("mask-cleared", [beat("Keeps", barrel, 100, []), beat("Drops", turret, 300, [("sleep", 100), ("mask", 0)]),
                         beat("Changes", base, 500, [("mask", 4)]),
                         ("Starter", [], [("mask", 2), ("start", "Keeps", []), ("start", "Drops", []), ("start", "Changes", []),
                                          ("sleep", 5000)]),
                         ("Create", [], [("start", "Starter", []), ("sleep", 500), ("signal", 2), mark(flare, 1), ("sleep", 400),
                                         ("signal", 4), mark(flare, 2), ("sleep", 300), mark(flare, 3)])], ticks=60)

    # ---- the unit's own state -------------------------------------------------------------------
    add("health", [("Create", [], [("set", "n", 0), ("while", ("<", "n", 5), [mark(flare, ("*", ("health",), 100)),
                                                                             mark(turret, ("buildleft",)), ("sleep", 200),
                                                                             ("set", "n", ("+", "n", 1))])], ["n"])], stimulus="hurt", ticks=40)
    add("moving", [("StartMoving", [], [mark(turret, 100), ("spin", barrel, "z", 200 * DEG, 0)]),
                   ("StopMoving", [], [mark(turret, 200), ("stopspin", barrel, "z", 10 * DEG)]),
                   ("Create", [], [mark(flare, 1)])], stimulus="move", ticks=300)
    # All three of the engine's move rates, up and down again. Its levels are the unit file's MoveRate1 and
    # MoveRate2, and by default twice the top speed, which no unit passes (0x43DA9A, 0x43DAB1).
    add("move-rates", [(f"MoveRate{n}", [], [mark(turret, n), ("set", "seen", ("+", ("*", "seen", 4), n)), ("turn", flare, "y", "seen", None)])
                       for n in (1, 2, 3)] + [("StopMoving", [], [mark(turret, 9)]), ("Create", [], [mark(flare, 1)])],
        stimulus="move", statics=["seen"], ticks=450, settings={"MoveRate1": "0.4", "MoveRate2": "0.8"},
        expect=["MoveRate1", "MoveRate2", "MoveRate3", "StopMoving"])
    add("emit", [("Create", [], [("set", "n", 0), ("while", ("<", "n", 3), [
        ("emit", base, 257), ("sleep", 100), ("emit", turret, 258), ("emit", barrel, 0), ("sleep", 67), ("emit", flare, 259),
        *[("emit", base, kind) for kind in (1, 2, 3, 4, 5)], ("set", "n", ("+", "n", 1))])], ["n"])], ticks=40)

    # ---- weapons --------------------------------------------------------------------------------
    def gun(aim_extra=(), fire_extra=(), aim_speed=90 * DEG, answer=1):
        return [
            ("RestoreAfterDelay", [], [("sleep", 3000), ("turn", turret, "y", 0, 90 * DEG), ("turn", barrel, "x", 0, 50 * DEG)]),
            ("Create", [], [("hide", flare)]),
            ("AimPrimary", ["heading", "pitch"], [("signal", 2), ("mask", 2), *aim_extra,
                                                   ("turn", turret, "y", "heading", aim_speed),
                                                   ("turn", barrel, "x", ("-", 0, "pitch"), 50 * DEG),
                                                   ("waitturn", turret, "y"), ("waitturn", barrel, "x"),
                                                   ("start", "RestoreAfterDelay", []), ("return", answer)]),
            ("FirePrimary", [], [("show", flare), ("move", barrel, "z", -393216, 500 * UNIT), ("sleep", 150), ("hide", flare),
                                 ("waitmove", barrel, "z"), ("move", barrel, "z", 0, 3 * UNIT), *fire_extra]),
            ("AimFromPrimary", ["piecenum"], [("set", "piecenum", 2)]),
            ("QueryPrimary", ["piecenum"], [("set", "piecenum", 1)]),
            ("SweetSpot", ["piecenum"], [("set", "piecenum", 0)]),
        ]
    add("gun", gun(), stimulus="attack", ticks=600)
    add("gun-general", gun(), stimulus="attack", general=True, ticks=600)
    add("gun-slow", gun(aim_speed=15 * DEG), stimulus="attack", ticks=600)
    add("gun-gated", gun(aim_extra=[("set", "asked", ("+", "asked", 1)), ("if", ("<", "asked", 4), [mark(base, "asked"), ("return", 0)])],
                         fire_extra=[("set", "fired", ("+", "fired", 1)), ("turn", base, "z", ("*", "fired", 50), None)]),
        stimulus="attack", statics=["asked", "fired"], ticks=600)
    hits = [("RockUnit", ["anglex", "anglez"], [("turn", base, "x", "anglex", 50 * DEG), ("turn", base, "z", "anglez", 50 * DEG),
                                                ("waitturn", base, "z"), ("waitturn", base, "x"), ("turn", base, "z", 0, 20 * DEG),
                                                ("turn", base, "x", 0, 20 * DEG)]),
            ("HitByWeapon", ["anglex", "anglez"], [("turn", base, "x", "anglex", 105 * DEG), ("turn", base, "z", "anglez", 105 * DEG),
                                                   ("waitturn", base, "z"), ("waitturn", base, "x"), ("turn", base, "z", 0, 30 * DEG),
                                                   ("turn", base, "x", 0, 30 * DEG)]),
            ("SetMaxReloadTime", ["time"], [("move", turret, "y", "time", None)]),
            ("TargetCleared", ["which"], [("move", turret, "x", ("+", "which", 77), None), ("stopspin", turret, "y", 0),
                                          ("turn", turret, "y", 0, 30 * DEG)])]
    add("gun-rock", gun() + hits, stimulus="attack", ticks=600)
    # The tower kills the unit in the end, and a .cob without Killed leaves the wreck to what the engine's
    # stack held (0x4865C3 stores no answer of its own), where a Lua script without one leaves the first.
    add("hit", gun() + hits + [("Killed", ["severity", "corpsetype"], [("set", "corpsetype", 1)])], stimulus="hit", ticks=600)
    add("gun-cleared", gun() + hits, stimulus="weak", general=True, ticks=600)
    for label, corpse in (("low", 1), ("high", 3)):
        add(f"killed-{label}", gun() + hits + [("Killed", ["severity", "corpsetype"], [
            ("hide", flare), ("explode", turret, 1 | 0x200), ("explode", barrel, 4 | 8 | 16 | 0x400),
            ("if", ("<=", "severity", 50), [("set", "corpsetype", corpse), ("explode", base, 32 | 0x100), ("return", 0)]),
            ("set", "corpsetype", 3), ("explode", base, 1 | 2 | 0x100)])], stimulus="die", ticks=600)

    # ---- other carriers -------------------------------------------------------------------------
    # A building with three weapons: each weapon's calls reach its own functions. Its second and
    # third weapons only shoot at will, and all three kill the target at about tick 125.
    d = pieces_of("CORDOOM")
    if d:
        flares, turrets = (d[1], d[2], d[3]), (d[5], d[15], d[16])

        def three():
            functions = [("Create", [], [("hide", flares[0]), ("hide", flares[1]), ("hide", flares[2])])]
            for w, word in enumerate(("Primary", "Secondary", "Tertiary")):
                functions += [
                    ("Aim" + word, ["heading", "pitch"], [("signal", 2 << w), ("mask", 2 << w),
                                                           ("turn", turrets[w], "y", "heading", (60 + 30 * w) * DEG),
                                                           ("waitturn", turrets[w], "y"),
                                                           ("set", "aims", ("+", "aims", 1 + 100 * w)), ("return", 1)]),
                    ("Fire" + word, [], [("show", flares[w]), ("set", "shots", ("+", "shots", 1)),
                                         ("move", turrets[w], "y", ("*", "shots", 1000), None), ("sleep", 100), ("hide", flares[w])]),
                    ("AimFrom" + word, ["piecenum"], [("set", "piecenum", d.index(turrets[w]))]),
                    ("Query" + word, ["piecenum"], [("set", "piecenum", d.index(flares[w]))])]
            return functions + [("SweetSpot", ["piecenum"], [("set", "piecenum", 0)]),
                                ("TargetCleared", ["which"], [("move", d[0], "y", ("+", "which", 5), None)])]
        add("three-weapons", three(), base="CORDOOM", stimulus="attack", statics=["aims", "shots"], ticks=115, fire="at_will", reach=600)
        add("three-general", three(), base="CORDOOM", stimulus="attack", statics=["aims", "shots"], general=True, ticks=115,
            fire="at_will", reach=600)
        add("three-cleared", three(), base="CORDOOM", stimulus="weak", statics=["aims", "shots"], general=True, ticks=72,
            fire="at_will", reach=600)
        # The two questions the game asks a Lua script about its weapons, answered as the game
        # would itself: the first target offered, and yes. Nothing may differ from the COB unit.
        add("three-asked", three(), base="CORDOOM", stimulus="attack", statics=["aims", "shots"], general=True, ticks=115,
            fire="at_will", reach=600, lua_more=ASKED)

        # Eight weapons and sixteen, the fourth on by ExtraWeapons.cpp's names in the .cob and under
        # the one Aim, Fire, AimFrom and FireFrom in Lua. Each weapon has a piece of its own. The
        # first three wait for their turrets and their shots take a moment; the others answer
        # and fire in the call, because a COB unit has eight threads for everything: with eight
        # aims that wait, the COB unit's ninth start is refused (seen: its first weapon's aim, for
        # three ticks after its shot) where the Lua unit, with 64, starts it.
        def many(count):
            own = [d[n] for n in (5, 15, 16, 7, 8, 9, 10, 11, 12, 13, 14, 17, 18, 19, 20, 21)][:count]
            functions = [("Create", [], [("hide", d[1])])]
            for w, word in enumerate(["Primary", "Secondary", "Tertiary"] + [f"Weapon{n}" for n in range(4, count + 1)]):
                waits = w < 3
                functions += [
                    ("Aim" + word, ["heading", "pitch"], [("signal", 2 << w), ("mask", 2 << w)] + (
                        [("turn", own[w], "y", "heading", (60 + 15 * w) * DEG), ("waitturn", own[w], "y")] if waits else
                        [("turn", own[w], "y", "heading", None)]) + [("set", "aims", ("+", "aims", 1)), ("return", 1)]),
                    ("Fire" + word, [], [("move", own[w], "y", 1000 * (w + 1), None)] + (
                        [("sleep", 100), ("move", own[w], "y", 0, None)] if waits else [("move", own[w], "x", 500 * (w + 1), None)])),
                    ("AimFrom" + word, ["piecenum"], [("set", "piecenum", d.index(own[w]))]),
                    ("Query" + word, ["piecenum"], [("set", "piecenum", 1 + w % 4)])]
            return functions + [("SweetSpot", ["piecenum"], [("set", "piecenum", 0)])]
        add("eight-one-aim", many(8), base="CORDOOM", stimulus="attack", statics=["aims"], general=True, ticks=115, fire="at_will",
            reach=600, more_weapons=True, lua_more=ASKED,
            settings={f"Weapon{n}": "=Weapon1" for n in range(4, 9)})
        # the most a unit can have; light lasers past the third, so that the stores last
        add("sixteen-one-aim", many(16), base="CORDOOM", stimulus="attack", statics=["aims"], general=True, ticks=115, fire="at_will",
            reach=600, more_weapons=True, lua_more=ASKED,
            settings={f"Weapon{n}": "=Weapon2" for n in range(4, 17)},
            expect=[f"{kind}Weapon{n}" for kind in ("Aim", "Fire", "AimFrom", "Query") for n in range(4, 17)])

    # A building the game switches on when it is made.
    o = pieces_of("ARMSOLAR")
    if o:
        add("activate", [("Create", [], [mark(o[1], 1)]),
                         ("Activate", [], [mark(o[2], 2), ("spin", o[3], "y", 40 * DEG, 0), ("turn", o[1], "z", 90 * DEG, 30 * DEG),
                                           ("waitturn", o[1], "z"), mark(o[2], 3)]),
                         ("Deactivate", [], [mark(o[4], 4), ("stopspin", o[3], "y", 0)])], base="ARMSOLAR", ticks=150)

    # A walker: the thread that paces the legs for as long as the game says the unit moves.
    k = pieces_of("ARMPW")
    if k:
        thigh_r, thigh_l, leg_l, leg_r, pelvis = k[8], k[9], k[10], k[11], k[7]
        stride = [("turn", thigh_r, "x", 30 * DEG, 120 * DEG), ("turn", thigh_l, "x", -30 * DEG, 120 * DEG),
                  ("move", pelvis, "y", -UNIT // 2, 2 * UNIT), ("waitturn", thigh_r, "x"),
                  ("turn", leg_r, "x", 20 * DEG, 200 * DEG), ("sleep", 100),
                  ("turn", thigh_r, "x", -30 * DEG, 120 * DEG), ("turn", thigh_l, "x", 30 * DEG, 120 * DEG),
                  ("move", pelvis, "y", 0, 2 * UNIT), ("waitturn", thigh_l, "x"),
                  ("turn", leg_l, "x", 20 * DEG, 200 * DEG), ("sleep", 100), ("set", "steps", ("+", "steps", 1))]
        add("walk", [("MotionControl", [], [("while", 1, [
                        ("if", "moving", stride, [("turn", thigh_r, "x", 0, 200 * DEG), ("turn", thigh_l, "x", 0, 200 * DEG),
                                                  ("turn", leg_r, "x", 0, 200 * DEG), ("turn", leg_l, "x", 0, 200 * DEG), ("sleep", 67)])])]),
                     ("Create", [], [("set", "moving", 0), ("start", "MotionControl", [])]),
                     ("StartMoving", [], [("set", "moving", 1)]),
                     ("StopMoving", [], [("set", "moving", 0), mark(k[0], "steps")])],
            base="ARMPW", stimulus="move", statics=["moving", "steps"], ticks=400)

    # ---- COB's values, and what the engine tells and asks each class of unit -----------------------
    # A value that depends on where the unit stands is taken as a difference, so the twins agree.
    ARMORED, ACTIVATION, MOVE_ORDERS, FIRE_ORDERS, BUILD_STANCE, BUSY, PIECE_XZ, PIECE_Y = 20, 1, 2, 3, 5, 6, 7, 8
    XZ_ATAN, XZ_HYPOT, ATAN, HYPOT, GROUND, BUGGER_OFF = 12, 13, 14, 15, 16, 19
    t, b = p.index(turret), p.index(base)
    add("values", [("Activate", [], [mark(barrel, 77)]), ("Deactivate", [], [mark(barrel, 88)]),
                   ("Create", [], [
        mark(flare, ("get", ARMORED)), ("setvalue", ARMORED, 1), mark(flare, ("+", 10, ("get", ARMORED))), ("setvalue", ARMORED, 0),
        mark(flare, ("+", 20, ("get", BUSY))), ("setvalue", BUSY, 1), mark(flare, ("+", 30, ("get", BUSY))), ("setvalue", BUSY, 0),
        mark(flare, ("+", 40, ("get", BUILD_STANCE))), ("setvalue", BUILD_STANCE, 1), mark(flare, ("+", 50, ("get", BUILD_STANCE))),
        ("setvalue", BUILD_STANCE, 0),
        mark(flare, ("+", 60, ("get", BUGGER_OFF))), ("setvalue", BUGGER_OFF, 1), mark(flare, ("+", 70, ("get", BUGGER_OFF))),
        ("setvalue", BUGGER_OFF, 0),
        mark(flare, ("+", 80, ("get", ACTIVATION))), ("setvalue", ACTIVATION, 1), ("sleep", 100), mark(flare, ("+", 90, ("get", ACTIVATION))),
        ("setvalue", ACTIVATION, 0), ("sleep", 100), mark(flare, ("+", 100, ("get", ACTIVATION))),
        mark(flare, ("+", 110, ("get", MOVE_ORDERS))), mark(flare, ("+", 120, ("get", FIRE_ORDERS))),
        mark(turret, ("-", ("get", PIECE_XZ, t), ("get", PIECE_XZ, b))), mark(turret, ("-", ("get", PIECE_Y, t), ("get", PIECE_Y, b))),
        mark(turret, ("get", XZ_ATAN, (3 << 16) | 4)), mark(turret, ("get", XZ_HYPOT, (30 << 16) | 40)),
        mark(turret, ("get", ATAN, 3000, 4000)), mark(turret, ("get", ATAN, -5, 12)), mark(turret, ("get", HYPOT, 3000, 4000)),
        mark(turret, ("-", ("get", GROUND, ("get", PIECE_XZ, b)), ("get", GROUND, ("get", PIECE_XZ, t)))),
        mark(turret, ("/", ("-", ("get", PIECE_Y, b), ("get", GROUND, ("get", PIECE_XZ, b))), 65536)), mark(flare, 1)])], ticks=60,
        expect=["Activate", "Deactivate"])
    add("damaged", [("Create", [], [mark(flare, 1)]),
                    ("TakeDamage", ["percent"], [mark(turret, "percent"), ("set", "hits", ("+", "hits", 1)), mark(barrel, "hits")]),
                    ("Killed", ["severity", "corpsetype"], [("set", "corpsetype", 2)])],
        stimulus="hit", statics=["hits"], ticks=600, expect=["TakeDamage"])

    # A construction kbot: told where its work is, asked where the spray comes from, and it says
    # when it stands ready (INBUILDSTANCE), which the engine waits for.
    ck = pieces_of("ARMCK")
    if ck:
        add("builder", [("Create", [], [mark(ck[11], 1)]),
                        ("StartBuilding", ["heading"], [mark(ck[10], 5), ("turn", ck[1], "y", "heading", 160 * DEG), ("waitturn", ck[1], "y"),
                                                        ("setvalue", BUILD_STANCE, 1), mark(ck[10], 6)]),
                        ("StopBuilding", [], [("setvalue", BUILD_STANCE, 0), mark(ck[10], 7), ("turn", ck[1], "y", 0, 160 * DEG)]),
                        ("QueryNanoPiece", ["piecenum"], [("set", "piecenum", 8)]),
                        ("Activate", [], [mark(ck[9], 2)]), ("Deactivate", [], [mark(ck[9], 3)]),
                        ("StartMoving", [], [mark(ck[4], 4)]), ("StopMoving", [], [mark(ck[4], 5)])],
            base="ARMCK", stimulus="repair", ticks=450, expect=["StartBuilding", "QueryNanoPiece", "StopBuilding"])

    # An air transport: the engine puts the passenger on the piece the script names.
    at = pieces_of("ARMATLAS")
    if at:
        add("transport-air", [("Create", [], [mark(at[2], 1)]),
                              ("BeginTransport", ["height"], [("move", at[1], "y", ("-", 0, "height"), None), mark(at[3], 2),
                                                              ("setvalue", BUSY, 1)]),
                              ("QueryTransport", ["piecenum"], [("set", "piecenum", 1)]),
                              ("EndTransport", [], [mark(at[3], 3), ("setvalue", BUSY, 0)]),
                              ("Activate", [], [mark(at[4], 4)]), ("Deactivate", [], [mark(at[4], 5)]),
                              ("StopMoving", [], [mark(at[4], 6)]),
                              ("MoveRate1", [], [mark(at[5], 1)]), ("MoveRate2", [], [mark(at[5], 2)]), ("MoveRate3", [], [mark(at[5], 3)])],
            base="ARMATLAS", stimulus="load", ticks=750, then=("unload", 0, -120), by_start=True,
            expect=["QueryTransport", "BeginTransport", "EndTransport", "MoveRate1"])

    # A hover transport: its script takes the passenger itself, and sets it down.
    th = pieces_of("ARMTHOVR")
    if th:
        add("transport-hover", [("Create", [], [mark(th[1], 1)]),
                                ("TransportPickup", ["unitid"], [("setvalue", BUSY, 1), ("turn", th[10], "y", 90 * DEG, 180 * DEG),
                                                                 mark(th[13], ("+", 10, ("cargo", "unitid"))),     # 10: not yet its cargo
                                                                 ("waitturn", th[10], "y"), ("attach", "unitid", th[18]),
                                                                 mark(th[13], ("+", 10, ("cargo", "unitid"))),     # 11: now it is
                                                                 mark(th[14], ("+", 10, ("!=", ("carrier",), 0))),
                                                                 ("turn", th[10], "y", 0, 180 * DEG), ("waitturn", th[10], "y"),
                                                                 ("setvalue", BUSY, 0), mark(th[1], 2)]),
                                # Held over the transport the passenger has no free ground under it, and the
                                # engine sets no unit down there (0x47DB70 at 0x481412): the first drop does
                                # nothing, the second, held out to the side, does.
                                ("TransportDrop", ["unitid"], [("setvalue", BUSY, 1), ("turn", th[10], "y", 90 * DEG, 180 * DEG),
                                                               ("waitturn", th[10], "y"), ("drop", "unitid"),
                                                               mark(th[13], ("+", 20, ("cargo", "unitid"))),     # 21: the drop held
                                                               ("move", th[18], "x", 24 * UNIT, None), ("sleep", 200), ("drop", "unitid"),
                                                               mark(th[13], ("+", 20, ("cargo", "unitid"))),     # 20: it is down
                                                               ("move", th[18], "x", 0, None),
                                                               ("setvalue", BUSY, 0), mark(th[1], 3)]),
                                ("setSFXoccupy", ["state"], [mark(th[11], ("+", 40, "state"))]),
                                ("StartMoving", [], [mark(th[12], 1)]), ("StopMoving", [], [mark(th[12], 2)])],
            base="ARMTHOVR", stimulus="load", ticks=600, then=("unload", 0, -120),
            expect=["TransportPickup", "TransportDrop", "setSFXoccupy"])

    # A passenger: a hover transport comes to load it, and the script sees that it is carried
    # (COB's 0x10045000, the unit carrying it; Lua's self.layer and self.host).
    pw = pieces_of("ARMPW")
    if pw:
        add("ride", [("Create", [], [("set", "last", -1), ("set", "n", 0), ("while", ("<", "n", 400), [
            ("set", "c", ("!=", ("carrier",), 0)),
            ("if", ("!=", "c", "last"), [mark(pw[0], ("+", 20, "c")), mark(pw[1], ("*", ("carrier",), 0)), ("set", "last", "c")]),
            ("sleep", 34), ("set", "n", ("+", "n", 1))])], ["last", "n", "c"])],
            base="ARMPW", stimulus="ride", ticks=450)

    # A fighter: its speed in three steps, as the engine names them.
    fg = pieces_of("ARMFIG")
    if fg:
        add("aircraft", [("Create", [], [mark(fg[2], 1)]),
                         ("MoveRate1", [], [mark(fg[3], 1)]), ("MoveRate2", [], [mark(fg[3], 2)]), ("MoveRate3", [], [mark(fg[3], 3)]),
                         ("Activate", [], [mark(fg[4], 4)]), ("Deactivate", [], [mark(fg[4], 5)]),
                         ("StartMoving", [], [mark(fg[5], 6)]), ("StopMoving", [], [mark(fg[5], 7)])],
            base="ARMFIG", stimulus="move", ticks=450, expect=["MoveRate1", "Activate", "Deactivate"], by_start=True)

    # A repair pad, asked where an aircraft may land.
    pad = pieces_of("ARMASP")
    if pad:
        add("pad", [("Create", [], [mark(pad[2], 1)]),
                    ("QueryLandingPad", ["piecenum"], [("set", "piecenum", 1)]),
                    ("QueryNanoPiece", ["piecenum"], [("set", "piecenum", 4)]),
                    ("StartBuilding", [], [mark(pad[3], 2)]), ("StopBuilding", [], [mark(pad[3], 3)]),
                    ("Activate", [], [mark(pad[5], 4)]), ("Deactivate", [], [mark(pad[5], 5)])],
            base="ARMASP", stimulus="pad", ticks=600, then=("land",), expect=["QueryLandingPad", "QueryNanoPiece"])

    # A wind generator and a metal extractor: the engine tells each what it gets.
    wn = pieces_of("ARMWIN")
    if wn:
        add("wind", [("Create", [], [mark(wn[0], 1)]),
                     ("SetDirection", ["heading"], [("turn", wn[2], "y", "heading", 20 * DEG)]),
                     ("SetSpeed", ["speed"], [("spin", wn[1], "z", "speed", 0), ("set", "told", ("+", "told", 1)), mark(wn[0], "told")])],
            base="ARMWIN", statics=["told"], ticks=450, expect=["SetSpeed", "SetDirection"])
    mx = pieces_of("ARMMEX")
    if mx:
        add("extractor", [("Create", [], [mark(mx[0], 1)]),
                          ("SetSpeed", ["amount"], [("spin", mx[1], "y", ("*", "amount", 10), 0), mark(mx[0], 2)]),
                          ("Activate", [], [mark(mx[0], 3)]), ("Deactivate", [], [mark(mx[0], 4)])],
            base="ARMMEX", ticks=120, expect=["SetSpeed"])

    # A hovercraft: told what it is over when it sets off.
    sh = pieces_of("ARMSH")
    if sh:
        add("water-state", [("Create", [], [mark(sh[2], 1)]),
                            ("setSFXoccupy", ["state"], [mark(sh[3], ("+", 10, "state")), ("set", "told", ("+", "told", 1)), mark(sh[4], "told")]),
                            ("StartMoving", [], [mark(sh[5], 1)]), ("StopMoving", [], [mark(sh[5], 2)])],
            base="ARMSH", stimulus="move", statics=["told"], ticks=300, expect=["setSFXoccupy"])

    # ---- the files TADR's COB interpreter is tested with (src/DDraw/test/cobvm_test.cpp) ----------
    #
    # Its walker and its transport, script for script, on a stock model: what that test runs in an
    # interpreter with no game, the game runs here on a .cob and on Lua. (Its other files hold what
    # no compiler writes, to try the interpreter with: checks/edges.lua tries the Lua functions so.)
    # The walker's smoke sleeps a fixed time where the file draws one, and its shot is smoke.
    rk = pieces_of("ARMROCK")
    if rk:
        torso, gun, pelvis, lleg, rleg, shot = rk[0], rk[1], rk[4], rk[7], rk[8], rk[12]
        walker = [
            ("Create", [], [("hide", shot), ("set", "moving", 0), ("start", "SmokeUnit", []), ("start", "Walk", [])]),
            ("Walk", [], [("while", 1, [("if", "moving", [
                ("turn", lleg, "x", 0x1000, 0x8000), ("turn", rleg, "x", -0x1000, 0x8000), ("move", pelvis, "y", 0x4000, 0x10000),
                ("waitturn", lleg, "x"), ("waitmove", pelvis, "y"),
                ("turn", lleg, "x", -0x1000, 0x8000), ("turn", rleg, "x", 0x1000, 0x8000), ("move", pelvis, "y", 0, 0x10000),
                ("waitturn", rleg, "x")], [
                ("turn", lleg, "x", 0, 0x8000), ("turn", rleg, "x", 0, 0x8000), ("sleep", 100)])])]),
            ("StartMoving", [], [("set", "moving", 1)]), ("StopMoving", [], [("set", "moving", 0)]),
            ("AimPrimary", ["heading", "pitch"], [
                ("signal", 2), ("mask", 2), ("turn", torso, "y", "heading", 0x8000), ("turn", gun, "x", ("-", 0, "pitch"), 0x6000),
                ("waitturn", torso, "y"), ("waitturn", gun, "x"), ("start", "RestoreAfterDelay", []), ("return", 1)]),
            ("FirePrimary", [], [("show", shot), ("emit", shot, 257), ("sleep", 150), ("hide", shot)]),
            ("QueryPrimary", ["piecenum"], [("set", "piecenum", 12)]),
            ("AimFromPrimary", ["piecenum"], [("set", "piecenum", 0)]),
            ("Killed", ["severity", "corpsetype"], [
                ("if", ("<=", "severity", 25), [("set", "corpsetype", 1), ("explode", pelvis, 32), ("explode", gun, 33), ("return", 0)]),
                ("set", "corpsetype", 2), ("explode", torso, 1 | 4 | 8), ("explode", gun, 4 | 16)]),
            ("SmokeUnit", [], [("while", 1, [("if", ("<", ("health",), 65), [("emit", pelvis, 258)]), ("sleep", 250)])]),
            ("RestoreAfterDelay", [], [("mask", 2), ("sleep", 3000), ("turn", torso, "y", 0, 0x4000), ("turn", gun, "x", 0, 0x4000)]),
            ("HitByWeapon", ["anglex", "anglez"], [
                ("turn", pelvis, "z", "anglez", 0x8000), ("turn", pelvis, "x", "anglex", 0x8000),
                ("waitturn", pelvis, "z"), ("waitturn", pelvis, "x"), ("turn", pelvis, "z", 0, 0x2000), ("turn", pelvis, "x", 0, 0x2000)]),
            ("SweetSpot", ["piecenum"], [("set", "piecenum", 0)]),
            ("Activate", [], [("setvalue", 1, 1), ("spin", torso, "y", 0x2000, 0x100), ("stopspin", torso, "y", 0x100)])]
        add("fixture-walker-aim", walker, base="ARMROCK", stimulus="attack", statics=["moving"], ticks=450,
            expect=["AimPrimary", "FirePrimary", "QueryPrimary", "AimFromPrimary"])
        add("fixture-walker-walk", walker, base="ARMROCK", stimulus="move", statics=["moving"], ticks=300, expect=["StartMoving", "StopMoving"])
        add("fixture-walker-hit", walker, base="ARMROCK", stimulus="hit", statics=["moving"], ticks=120, expect=["HitByWeapon"])
        add("fixture-walker-die", walker, base="ARMROCK", stimulus="die", statics=["moving"], ticks=300, expect=["Killed"])
    if th:
        arm, link = th[10], th[18]
        add("fixture-transport", [
            ("Create", [], []),
            # the passenger's height is the same for the two units; where it stands is not, and is only asked
            ("TransportPickup", ["unitid"], [("setvalue", BUSY, 1), ("set", "where", ("get", 9, "unitid")),
                                             mark(th[1], ("/", ("get", 11, "unitid"), 65536)),
                                             ("turn", arm, "x", 0x2000, 0x8000), ("waitturn", arm, "x"), ("attach", "unitid", link),
                                             ("turn", arm, "x", 0, 0x8000), ("waitturn", arm, "x"), ("setvalue", BUSY, 0)]),
            ("TransportDrop", ["unitid"], [("setvalue", BUSY, 1), ("move", link, "x", 24 * UNIT, None), ("drop", "unitid"),
                                           ("move", link, "x", 0, None), ("setvalue", BUSY, 0)])],
            base="ARMTHOVR", stimulus="load", statics=["where"], ticks=600, then=("unload", 0, -120),
            expect=["TransportPickup", "TransportDrop"])
    return out


# ---- the game's own scripts, ported ----------------------------------------------------------------
#
# One stock unit of each class, on its own .cob and on that script written in Lua. Nothing is
# damaged below two thirds of its health: there SmokeUnit draws random numbers, and the two units
# of a pair never draw the same. (The fighters' MoveRate2 draws one for its roll: no fighter here.)
STOCK = [
    # (unit, stimulus, ticks, what the engine must start or ask, more)
    ("ARMSTUMP", "attack", 450, ["AimPrimary", "FirePrimary", "QueryPrimary"], {}),          # a tank
    ("ARMBULL", "weak", 450, ["AimPrimary", "FirePrimary"], {}),                             # its target dies: the turret goes back
    ("CORRAID", "attack", 300, ["AimPrimary", "FirePrimary"], {}),
    ("ARMPW", "move", 300, ["StartMoving", "StopMoving"], {}),                               # a kbot walks
    ("CORAK", "move", 300, ["StartMoving"], {}),
    ("ARMHAM", "attack", 450, ["AimPrimary", "FirePrimary"], {}),                            # a kbot that opens to fire
    ("ARMROCK", "attack", 450, ["AimPrimary", "FirePrimary"], {}),
    ("ARMSPID", "move", 300, ["StartMoving"], {}),                                           # six legs
    ("ARMCOM", "repair", 450, ["QueryNanoPiece"], {}),                                       # the commander builds
    ("ARMCOM", "move", 300, ["StartMoving"], {}),
    ("CORCOM", "attack", 300, ["AimPrimary", "FirePrimary"], {}),
    ("ARMCV", "repair", 450, ["StartBuilding", "QueryNanoPiece"], {}),                       # a construction vehicle
    ("ARMCK", "repair", 450, ["StartBuilding", "QueryNanoPiece"], {}),                       # a construction kbot
    ("ARMCA", "repair", 450, ["QueryNanoPiece"], {"by_start": True}),                        # a construction aircraft
    ("ARMLLT", "attack", 300, ["AimPrimary", "FirePrimary"], {}),                            # a tower
    ("ARMGUARD", "attack", 360, ["AimPrimary", "FirePrimary"], {}),                          # its second salvo is aimed a hair apart for each
    ("ARMRL", None, 150, [], {}),
    ("ARMSOLAR", None, 300, ["Activate"], {}),                                               # buildings that open
    ("ARMRAD", None, 300, ["Activate"], {}),
    ("ARMMAKR", None, 300, ["Activate"], {}),
    ("ARMMEX", None, 300, ["SetSpeed"], {}),
    ("ARMWIN", None, 450, ["SetSpeed", "SetDirection"], {}),
    ("ARMFUS", None, 150, [], {}),
    # The plants build: at ten times their speed, so the unit is out and the yard shut in the game's time.
    ("ARMVP", "build", 600, ["Activate", "QueryBuildInfo", "QueryNanoPiece", "StartBuilding", "StopBuilding", "Deactivate"],
     {"then": ("build", "ARMFAV"), "settings": {"WorkerTime": 1000}}),
    ("ARMLAB", "build", 600, ["Activate", "QueryBuildInfo", "QueryNanoPiece", "StartBuilding", "StopBuilding", "Deactivate"],
     {"then": ("build", "ARMPW"), "settings": {"WorkerTime": 1000}}),
    ("ARMAP", "build", 600, ["Activate", "QueryBuildInfo", "QueryNanoPiece", "StartBuilding", "StopBuilding", "Deactivate"],
     {"then": ("build", "ARMPEEP"), "settings": {"WorkerTime": 1000}}),
    ("ARMASP", "pad", 600, ["QueryLandingPad"], {"then": ("land",)}),                        # an aircraft lands on the pad
    # An air transport takes a kbot. It is not compared as it sets it down: the engine ends the carrying at a
    # tick of its own for each aircraft, with the script's smoke loop a round further on in one than in the other.
    ("ARMATLAS", "load", 280, ["QueryTransport", "BeginTransport"], {"by_start": True}),
    # A hover transport takes a kbot and sets it down. Its boom is turned by the unit's own heading
    # (get XZ_ATAN), which two hovercraft never share: what it does is compared, not each piece's angle.
    ("ARMTHOVR", "load", 600, ["TransportPickup", "TransportDrop"], {"then": ("unload", 0, -120), "loose": True}),
    ("ARMSH", "move", 300, ["StartMoving", "setSFXoccupy"], {}),                             # a hovercraft
    # Aircraft. Where one sets down, the engine stops it at a tick of its own: two bombers on the same
    # .cob stopped four ticks apart in one layout of the suite and at the same tick in the one before
    # (abtest.py --cob-twins). So each line is counted from the script the engine started before it.
    ("ARMPEEP", "move", 450, ["Activate"], {"by_start": True}),
    ("ARMTHUND", "move", 450, ["Activate"], {"by_start": True}),
    ("ARMROY", "move", 300, ["StartMoving"], {"sea": True}),                                 # ships
    ("ARMPT", "move", 300, ["StartMoving"], {"sea": True}),
    ("ARMBATS", "move", 300, ["StartMoving"], {"sea": True}),
    ("ARMSUB", "move", 300, ["StartMoving"], {"sea": True}),
    ("ARMCS", "move", 300, ["StartMoving"], {"sea": True}),
    ("ARMTSHIP", "move", 300, ["StartMoving"], {"sea": True}),
    ("ARMCARRY", None, 150, [], {"sea": True}),
    ("ARMTIDE", None, 300, ["Activate"], {"sea": True}),
    ("ARMSY", "build", 600, ["Activate", "QueryBuildInfo", "QueryNanoPiece", "Deactivate"],
     {"sea": True, "then": ("build", "ARMPT"), "settings": {"WorkerTime": 1000}}),
]


# A plant whose Lua twin builds on a piece by its own queue (script:ChooseHardpoint), where the COB one
# has the engine's factory order: the same script otherwise, so the same calls in the same order.
# With no UnitFinished, the finished unit is set down as a plant's is.
BAY = """
local PAD = script.QueryBuildInfo({})
script.hardpoints = { [PAD] = { holds = "build" } }
function script:ChooseHardpoint(name)
	if self.buildStance then return PAD end    -- as the engine's order waits for the yard to open, and asks for the pad
end
"""
BAYS = [
    ("ARMVP", "ARMFAV"), ("ARMSY", "ARMPT"),
]


def bays(has):
    """The list of Case, one for each plant of BAYS the game has."""
    return [Case(f"bay-{unit.lower()}", [], base=unit, stimulus="build", ticks=600, stock=True, lua_more=BAY, without=("QueryBuildInfo",), any_order=True,
                 expect=["Activate", "StartBuilding", "StopBuilding", "Deactivate"] if unit != "ARMSY" else ["Activate", "Deactivate"],
                 then=("build", built), sea=unit == "ARMSY", settings={"WorkerTime": 1000})
            for unit, built in BAYS if has(unit)]


def stock(has):
    """has(unit) -> whether the game has the unit. The list of Case, one for each of STOCK the game has."""
    out, seen = [], {}
    for unit, stimulus, ticks, expect, more in STOCK:
        if has(unit):
            n = seen[unit] = seen.get(unit, 0) + 1
            out.append(Case(f"stock-{unit.lower()}" + (f"-{stimulus}" if n > 1 else ""), [], base=unit, stimulus=stimulus, ticks=ticks,
                            expect=expect, stock=True, **more))
    return out
