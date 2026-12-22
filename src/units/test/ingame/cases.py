"""The A/B cases: one small unit script each, run by a unit on its COB program and by a twin on the
Lua text written from the same description (program.py). A case names the stock unit whose model
and weapons carry it, and what the game does to the unit: its `stimulus`.

    None       the unit stands alone and holds its fire
    "attack"   a sturdy enemy building in reach, and the order to attack it
    "weak"     the same with a building that dies at once, so the target clears
    "hit"      an enemy laser tower ordered to attack the unit, which holds its fire
    "die"      the same with the unit at 5 % health
    "move"     the order to move away
    "hurt"     the unit at 60 % health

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
                 fire="hold", reach=0):
        """ticks: how many game ticks of the two units' lives are compared.
        differs: why the Lua unit is known not to do as the COB one, for a case kept to show it.
        fire: the unit's fire state. On "hold" it shoots the target it is ordered to and nothing
        after; on "at_will" it goes on to whatever enemy is in reach, another test's among them, so
        such a case ends (ticks) before its own target is gone.
        reach: for a unit that fires at will, its longest weapon's range: the other tests' units
        are kept out of it."""
        self.name, self.functions, self.base, self.stimulus = name, functions, base, stimulus
        self.general, self.statics, self.ticks, self.differs, self.fire, self.reach = general, statics, ticks, differs, fire, reach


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
    add("call-order", [inner, outer, ("Create", [], [("start", "Outer", [500]), ("call", "Outer", [900]), mark(flare, 2)])], ticks=60,
        differs="a called function runs inside its caller, at once; COB runs it as a script of its own, after the threads started before it in the tick")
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
    add("emit", [("Create", [], [("set", "n", 0), ("while", ("<", "n", 3), [
        ("emit", base, 257), ("sleep", 100), ("emit", turret, 258), ("emit", barrel, 0), ("sleep", 67), ("emit", flare, 259),
        ("emit", base, 1), ("emit", base, 2), ("set", "n", ("+", "n", 1))])], ["n"])], ticks=40)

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
    add("hit", gun() + hits, stimulus="hit", ticks=600)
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
    return out
