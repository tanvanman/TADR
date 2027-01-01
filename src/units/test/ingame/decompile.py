"""A stock .cob read back into program.py's statements, so that program.py can write the Lua script
a modder would port it to. The A/B test then runs a stock unit's own .cob beside that port.

    script = decompile.read(cob_bytes)      -> a program.Script; .lua() is the port
    decompile.Refused                        what the bytes say that this does not read back

It reads what Scriptor writes from a .bos: every statement leaves the stack empty, an `if` is a
jump-if-zero over its body (and a jump over its `else`), a `while` a jump-if-zero out and a jump
back to the test. Anything else is refused, with the function and the word it stopped at: a file
of another compiler, or one a hex editor changed, need not fit.

Nothing made here is written into the repository: a port of a game's script is the game's.
"""
import re

import cobfile
import program
from program import OP, Refused

BINARY = {OP[k]: k for k in ("+", "-", "*", "/", "<", "<=", ">", ">=", "==", "!=", "and", "or", "&", "|", "^", "xor")}
PIECE_AXIS = {OP[k]: k for k in ("move", "turn", "spin", "stopspin", "movenow", "turnnow", "waitturn", "waitmove")}
PIECE = {OP[k]: k for k in ("show", "hide", "cache", "dontcache", "shade", "dontshade", "emit")}
PIECE[OP["explode"]] = "explode"
PIECE.update({OP["pops2"]: "pops2", OP["nop"]: "nop"})
AXES = "xyz"
KEYWORDS = set("and break do else elseif end false for function goto if in local nil not or repeat return then true until while".split())
# What the engine passes each function it calls by name: the count of its parameters.
PASSED = {"TargetCleared": 1, "RockUnit": 2, "HitByWeapon": 2, "SetMaxReloadTime": 1, "setSFXoccupy": 1, "StartBuilding": 2,
          "TakeDamage": 1, "BeginTransport": 1, "TransportPickup": 1, "TransportDrop": 2, "SetSpeed": 1, "SetDirection": 1,
          "QueryNanoPiece": 1, "QueryBuildInfo": 1, "QueryTransport": 1, "QueryLandingPad": 8, "SweetSpot": 1, "Killed": 2}
for _w in program.WEAPONS:
    PASSED.update({"Aim" + _w: 2, "Query" + _w: 1, "AimFrom" + _w: 1})
# Names the Lua host calls with words of its own, or has for the unit's fields: a script's helper of such a name gets another.
TAKEN = set("""Aim Fire AimFrom FireFrom Steer Damaged Hit Rocked TargetLost OrderChanged SharedChanged WindChanged MetalChanged PaceChanged
               SurfaceChanged Mounted Became Loaded Reloaded Message Pickup Drop StartTransport StopTransport NanoFrom ChooseTarget
               ChooseHardpoint CanFire CanCallIn UnitBegun UnitFinished UnitCancelled UnitArrived UnitLeft UnitLost UnitIdle UnitRepaired
               id info name title owner mine health maxHealth progress kills x y z vx vy vz heading layer order host hardpoint role weapons
               building buildProgress on armored busy buildStance yardOpen buggerOff fireState moveState queue menu longestReload metalMake
               metalUse energyMake energyUse hardpoints""".split())


def identifier(name, taken):
    word = re.sub(r"[^A-Za-z0-9_]", "_", name)
    if not word or word[0].isdigit() or word in KEYWORDS or word in ("self", "script", "Game", "PIECE", "floor", "A", "D", "RA", "B", "div"):
        word = "p_" + word
    while word in taken:
        word += "_"
    taken.add(word)
    return word


def folded(op, a, b):
    """A sum of two numbers the compiler left in the code, worked out as the engine would."""
    if not (isinstance(a, int) and isinstance(b, int)) or op in ("/", "xor"):
        return (op, a, b)
    value = {"+": a + b, "-": a - b, "*": a * b, "&": a & b, "|": a | b, "^": a ^ b, "<": a < b, "<=": a <= b, ">": a > b, ">=": a >= b,
             "==": a == b, "!=": a != b, "and": bool(a and b), "or": bool(a or b)}[op]
    value = int(value) & 0xFFFFFFFF
    return value - (1 << 32) if value & 0x80000000 else value


def read(blob: bytes) -> program.Script:
    cob = cobfile.parse(blob)
    code, starts, names = cob["code"], cob["starts"], cob["names"]
    taken = set()
    pieces = [identifier(p, taken) for p in cob["pieces"]]
    if len(pieces) > 40:            # a Lua function reaches 60 names of its file: the pieces go by their numbers
        pieces = [f"PIECE[{n}]" for n in range(len(pieces))]
    statics = [f"s{i}" for i in range(cob["statics"])]
    order = sorted(range(len(starts)), key=lambda i: starts[i])
    ends = {i: (starts[order[n + 1]] if n + 1 < len(order) else len(code)) for n, i in enumerate(order)}
    lua_names = [("_" + n if n in TAKEN else n) for n in names]
    if len(set(lua_names)) != len(lua_names):
        raise Refused("two functions of one name")

    # how many words each function is given: by the engine, or by the script's own calls
    given = {i: PASSED[n] for i, n in enumerate(names) if n in PASSED}
    for at, word in enumerate(code):
        if word in (OP["start"], OP["call"]) and at + 2 < len(code) and code[at + 1] < len(names):
            given[code[at + 1]] = max(given.get(code[at + 1], 0), code[at + 2])

    script = program.Script(pieces, statics=statics)
    script.real = cob["pieces"]
    for i, name in enumerate(names):
        start, end = starts[i], ends[i]
        first = 0                   # the locals the function begins with: its parameters are the first of them
        while start + first < end and code[start + first] == OP["frame"]:
            first += 1
        params = min(given.get(i, 0), first)
        frames = first              # a .bos can declare a local anywhere: each is the next, in the code's order
        at = start + first
        while at < end:
            frames += code[at] == OP["frame"]
            at += 1 + (2 if code[at] in PIECE_AXIS or code[at] in (OP["start"], OP["call"]) else
                       1 if code[at] in PIECE or code[at] in (OP["const"], OP["local"], OP["static"], OP["poplocal"], OP["popstatic"],
                                                           OP["jump"], OP["jumpzero"]) else 0)
        variables = [f"p{n}" for n in range(params)] + [f"v{n}" for n in range(frames - params)]
        loops = [0]

        def refuse(at, why):
            raise Refused(f"{name} at word {at} ({code[at]:#x}): {why}")

        def block(at, stop):
            """The statements of code[at:stop], which is whole statements."""
            out, stack, begun = [], [], at

            def pop():
                if not stack:
                    refuse(at, "a value is used that no instruction left")
                return stack.pop()

            def piece(n):
                if n >= len(pieces):
                    refuse(at, f"piece {n} of {len(pieces)}")
                return pieces[n]

            while at < stop:
                word = code[at]
                if not stack:
                    begun = at
                if word == OP["const"]:
                    value = code[at + 1]
                    stack.append(value - (1 << 32) if value & 0x80000000 else value); at += 2
                elif word == OP["local"]:
                    if code[at + 1] >= len(variables):
                        refuse(at, "a local the function does not have")
                    stack.append(variables[code[at + 1]]); at += 2
                elif word == OP["static"]:
                    if code[at + 1] >= len(statics):
                        refuse(at, "a static the file does not have")
                    stack.append(statics[code[at + 1]]); at += 2
                elif word in BINARY:
                    b, a = pop(), pop()
                    stack.append(folded(BINARY[word], a, b)); at += 1
                elif word == OP["not"]:
                    stack.append(("not", pop())); at += 1
                elif word == OP["~"]:
                    stack.append(("~", pop())); at += 1
                elif word == OP["cargo"]:
                    stack.append(("cargo", pop())); at += 1
                elif word == OP["carrier"]:
                    stack.append(("carrier",)); at += 1
                elif word == OP["discard"]:
                    out.append(("discard", pop())); at += 1
                elif word == OP["rand"]:
                    high, low = pop(), pop()
                    stack.append(("rand", low, high)); at += 1
                elif word == OP["get"]:
                    stack.append(("get", pop())); at += 1
                elif word == OP["getwith"]:
                    operands = [pop() for _ in range(4)][::-1]
                    stack.append(("get", pop(), *operands)); at += 1
                elif word in PIECE_AXIS:
                    kind, which, axis = PIECE_AXIS[word], piece(code[at + 1]), code[at + 2]
                    if axis > 2:
                        refuse(at, f"axis {axis}")
                    axis = AXES[axis]
                    if kind in ("move", "turn"):
                        target, speed = pop(), pop()
                        out.append((kind, which, axis, target, speed))
                    elif kind in ("movenow", "turnnow"):
                        out.append((kind[:-3], which, axis, pop(), None))
                    elif kind == "spin":
                        speed, acceleration = pop(), pop()
                        out.append(("spin", which, axis, speed, acceleration))
                    elif kind == "stopspin":
                        out.append(("stopspin", which, axis, pop()))
                    else:
                        out.append((kind, which, axis))
                    at += 3
                elif word in PIECE:
                    kind, which = PIECE[word], piece(code[at + 1])
                    if kind == "pops2":
                        b, a = pop(), pop()
                        out.append(("pops2", which, a, b))
                    else:
                        out.append((kind, which, pop()) if kind in ("emit", "explode") else (kind, which))
                    at += 2
                elif word in (OP["sleep"], OP["signal"], OP["mask"], OP["return"]):
                    kind = {OP["sleep"]: "sleep", OP["signal"]: "signal", OP["mask"]: "mask", OP["return"]: "return"}[word]
                    out.append((kind, pop())); at += 1
                elif word in (OP["start"], OP["call"]):
                    target, count = code[at + 1], code[at + 2]
                    if target >= len(names):
                        refuse(at, "a function the file does not have")
                    arguments = [pop() for _ in range(count)][::-1]
                    out.append(("start" if word == OP["start"] else "call", names[target], arguments)); at += 3
                elif word == OP["poplocal"]:
                    if code[at + 1] >= len(variables):
                        refuse(at, "a local the function does not have")
                    out.append(("set", variables[code[at + 1]], pop())); at += 2
                elif word == OP["popstatic"]:
                    if code[at + 1] >= len(statics):
                        refuse(at, "a static the file does not have")
                    out.append(("set", statics[code[at + 1]], pop())); at += 2
                elif word == OP["setvalue"]:
                    value, which = pop(), pop()
                    out.append(("setvalue", which, value)); at += 1
                elif word == OP["attach"]:
                    _, where, unit = pop(), pop(), pop()
                    if not isinstance(unit, str) or (isinstance(where, int) and where >= len(pieces)):
                        refuse(at, "an attach of what is no variable, or to what is no piece")
                    out.append(("attach", unit, ("numbered", where) if not isinstance(where, int) else None if where < 0 else pieces[where]))
                    at += 1
                elif word == OP["drop"]:
                    unit = pop()
                    if not isinstance(unit, str):
                        refuse(at, "a drop of what is no variable")
                    out.append(("drop", unit)); at += 1
                elif word == OP["jumpzero"]:
                    test, target = pop(), code[at + 1]
                    if stack or not at + 2 <= target <= stop:
                        refuse(at, "a jump out of its block")
                    back = target >= at + 4 and code[target - 2] == OP["jump"] and code[target - 1]
                    if back is not False and back == begun:                 # while: the body ends with a jump to the test
                        loops[0] += 1
                        out.append(("while", test, block(at + 2, target - 2)))
                        loops[0] -= 1
                        at = target
                    elif back is not False and target <= back <= stop:      # if with an else: the body ends with a jump over it
                        out.append(("if", test, block(at + 2, target - 2), block(target, back)))
                        at = back
                    else:
                        out.append(("if", test, block(at + 2, target), []))
                        at = target
                elif word == OP["frame"]:
                    if loops[0]:
                        refuse(at, "a local declared in a loop: COB makes one more each time round")
                    at += 1
                else:
                    refuse(at, "an instruction this does not read back")
            if stack:
                refuse(stop - 1, "a value is left that no statement takes")
            return out

        body = block(start + first, end)
        if body and body[-1] == ("return", 0):      # the one every function ends with
            body.pop()
        script.function(name, params=variables[:params], locals=variables[params:], body=body)
    script.lua_names = dict(zip(names, lua_names))
    return script
