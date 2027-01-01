"""A unit script in a small language, written out twice: as a COB program, and as the Lua script
a modder would port it to. The A/B test runs both in a game and compares what the units do.

    s = Script(pieces=["base", "turret"])
    s.function("Create", body=[("turn", "turret", "y", 16384, 9102), ("waitturn", "turret", "y")])
    s.cob()  -> the .cob file's bytes
    s.lua()  -> the .lua file's text

Every number is in COB's own units, as a .cob holds it: an angle of 65536 a turn, a distance of
163840 a world unit, a sleep in milliseconds. The Lua text converts where the Lua functions take
degrees, world units and seconds, and keeps its sums in whole numbers as COB does.

Statements (tuples):
    ("turn" | "move", piece, axis, target, speed)       speed None: at once
    ("spin", piece, axis, speed, acceleration)          ("stopspin", piece, axis, deceleration)
    ("show" | "hide" | "cache" | "dontcache" | "shade" | "dontshade", piece)
    ("waitturn" | "waitmove", piece, axis)              ("sleep", milliseconds)
    ("start" | "call", function, [arguments])
    ("signal", mask)   ("mask", mask)                   whole-number masks; one tag a bit in Lua
    ("emit", piece, type)   ("explode", piece, flags)   whole-number type and flags
    ("set", variable, value)   ("if", test, then, otherwise)   ("while", test, body)
    ("return", value)
    ("setvalue", id, value)                             COB's set, by the value's number
    ("attach", variable, piece | None)   ("drop", variable)    the unit a transport's function was given; None: out of sight
    ("discard", value)                                  the value worked out and dropped (0x10024000)
    ("pops2", piece, a, b)                              two values popped into the piece's slot 0x480E90, which does nothing (0x10009000)
    ("nop", piece)                                      the piece's slot 0x480EA0, which does nothing (0x1000A000)
Values: a whole number, a variable's name, (op, a, b) with op one of + - * / < <= > >= == != and or
& | ^ xor, ("not", a), ("~", a), ("rand", low, high), ("health",), ("buildleft",), ("get", id [, a, b, c, d]),
("cargo", variable): 1 when the unit that variable holds is carried by this one, and ("carrier",): the number of the
unit carrying this one, 0 when none. COB's `xor` is the engine's bitwise one (0x4B1875), so it is written bit.bxor.

Every instruction of the engine's runner has a form here but 0x10063000, which writes into the runner's own frame
(docs/engine-map/cob.md) and which TADR's interpreter refuses in any file: a unit on such a .cob is not made.

The engine's functions keep COB's names here (MoveRate2, setSFXoccupy, SetSpeed, QueryNanoPiece ..)
and the Lua text is written with the Lua ones (MoveRate, WaterState, Wind or Metal, NanoFrom ..).
A variable that holds a unit (TransportPickup's) is a unit in Lua and a number in COB: it goes to
attach and drop and into no sum.

A mask is written as COB means it: set-signal-mask replaces the whole mask, so it is self:Unlisten()
and then a self:Listen for each bit.

What COB can say and this does not write in Lua, because the Lua functions of this phase have no
word for it, is refused with an error: a mask that is not a constant.
"""
import cobfile

OP = {
    "move": 0x10001000, "turn": 0x10002000, "spin": 0x10003000, "stopspin": 0x10004000,
    "show": 0x10005000, "hide": 0x10006000, "cache": 0x10007000, "dontcache": 0x10008000,
    "movenow": 0x1000B000, "turnnow": 0x1000C000, "shade": 0x1000D000, "dontshade": 0x1000E000,
    "emit": 0x1000F000, "waitturn": 0x10011000, "waitmove": 0x10012000, "sleep": 0x10013000,
    "const": 0x10021001, "local": 0x10021002, "static": 0x10021004, "frame": 0x10022000,
    "poplocal": 0x10023002, "popstatic": 0x10023004,
    "+": 0x10031000, "-": 0x10032000, "*": 0x10033000, "/": 0x10034000,
    "rand": 0x10041000, "get": 0x10042000, "getwith": 0x10043000,
    "<": 0x10051000, "<=": 0x10052000, ">": 0x10053000, ">=": 0x10054000, "==": 0x10055000, "!=": 0x10056000,
    "and": 0x10057000, "or": 0x10058000, "not": 0x1005A000,
    "start": 0x10061000, "call": 0x10062000, "jump": 0x10064000, "return": 0x10065000,
    "jumpzero": 0x10066000, "signal": 0x10067000, "mask": 0x10068000, "explode": 0x10071000,
    "setvalue": 0x10082000, "attach": 0x10083000, "drop": 0x10084000,
    "&": 0x10035000, "|": 0x10036000, "^": 0x10037000, "~": 0x10038000, "xor": 0x10059000,
    "discard": 0x10024000, "pops2": 0x10009000, "nop": 0x1000A000, "cargo": 0x10044000, "carrier": 0x10045000,
}
AXES = {"x": 0, "y": 1, "z": 2}
GET_HEALTH, GET_BUILD_LEFT = 4, 17

EMITS = {0: "vtol", 1: "thrust", 2: "wake", 3: "wake2", 4: "reversewake", 5: "reversewake2", 257: "smoke", 258: "blacksmoke", 259: "bubbles"}
EXPLODES = ["shatter", "explode", "fall", "smoke", "fire", "bitmap"]      # bits 0 to 5

# The engine's own names, and how the Lua file takes each: its Lua name, the Lua parameters, and the
# lines that turn them into the words the COB script gets. One under its COB name in the Lua file too
# has no Lua function that takes its place word for word; the host calls it with COB's words.
STARTED = {
    "Create": ("Create", "", []), "Activate": ("Activate", "", []), "Deactivate": ("Deactivate", "", []),
    "StartMoving": ("StartMoving", "", []), "StopMoving": ("StopMoving", "", []),
    "TargetCleared": ("TargetLost", "weapon", ["local {0} = weapon.index - 1"]),
    "RockUnit": ("Rocked", "direction, {0}, {1}", ["{0}, {1} = RA({0}), RA({1})"]),
    "HitByWeapon": ("Hit", "direction, {0}, {1}", ["{0}, {1} = RA({0}), RA({1})"]),
    "SetMaxReloadTime": ("SetMaxReloadTime", "{0}", []),
    "setSFXoccupy": ("SurfaceChanged", "{0}", []),
    "StartBuilding": ("StartBuilding", "{0}, {1}", ["{0}, {1} = RA({0}) % 65536, RA({1}) % 65536"]),
    "StopBuilding": ("StopBuilding", "", []),
    "TakeDamage": ("TakeDamage", "{0}", []),
    "BeginTransport": ("StartTransport", "height", ["local {0} = floor(height * 163840 + 0.5)"]),
    "EndTransport": ("StopTransport", "", []),
    "TransportPickup": ("Pickup", "{0}", []),
    "TransportDrop": ("Drop", "{0}, x_, z_", ["local {1} = x_ * 65536 + z_"]),      # COB's second word: the place, x in its high half
}
# The engine's queries beside the weapons': the Lua name, and what a parameter holds when the
# script is asked (the engine's own answer, which stays where the script sets nothing).
QUERIED = {"QueryNanoPiece": ("NanoFrom", 0), "QueryBuildInfo": ("QueryBuildInfo", -1), "QueryTransport": ("QueryTransport", -1),
           "QueryLandingPad": ("QueryLandingPad", -1)}
# Lua has one function where the engine has several names: the functions written under their own
# names, and the one that passes its call on.
RATES = ["MoveRate1", "MoveRate2", "MoveRate3"]
WEAPONS = ["Primary", "Secondary", "Tertiary"] + [f"Weapon{n}" for n in range(4, 17)]      # past the third: ExtraWeapons.cpp's names
PRELUDE = '''-- Written by src/units/test/ingame/program.py from the same description as the .cob beside it.
local script = Game.UnitScript{{}}
{pieces}
local floor = math.floor
local function A(u) return u * 360 / 65536 end              -- COB's angle to degrees
local function D(u) return u / 163840 end                   -- COB's distance to world units
local function RA(degrees) return floor(degrees * 65536 / 360 + 0.5) end
local function B(yes) return yes and 1 or 0 end
local EMIT = {{ [0] = "vtol", "thrust", "wake", "wake2", "reversewake", "reversewake2", [257] = "smoke", [258] = "blacksmoke", [259] = "bubbles" }}
local function XP(flags)                                    -- COB's explode flags, as the words Explode takes
	local words, names = {{}}, {{ "shatter", "explode", "fall", "smoke", "fire", "bitmap" }}
	for b = 0, 5 do if bit.band(flags, bit.lshift(1, b)) ~= 0 then words[#words + 1] = names[b + 1] end end
	for b = 0, 4 do if bit.band(flags, bit.lshift(256, b)) ~= 0 then words.bitmap = b + 1 break end end
	return words
end
local function AT(self, unit, n)                            -- COB's attach: a piece by its number, below 0 out of sight
	if n < 0 then return self:Attach(unit, "hidden") end
	return self:Attach(unit, PIECE[n])
end
local function CARGO(self, unit)                            -- COB's 0x10044000: the unit is in this one's carried list
	return (type(unit) ~= "number" and unit and unit.layer == "carried" and unit.host == self) and 1 or 0
end
local function CARRIER(self)                                -- COB's 0x10045000: the number of the unit carrying this one
	return self.layer == "carried" and self.host and self.host.id or 0
end
local function div(a, b)                                    -- COB's: toward zero
	if b == 0 then return 1000 end
	local q = a / b
	return q < 0 and math.ceil(q) or floor(q)
end
'''


class Refused(Exception):
    pass


class Function:
    def __init__(self, name, params, locals_, body):
        self.name, self.params, self.locals, self.body = name, list(params), list(locals_), list(body)
        self.vars = self.params + self.locals


class Script:
    def __init__(self, pieces, statics=(), general=False):
        """general: the weapon callbacks as script:Aim(weapon, ..), Fire, AimFrom and FireFrom; else
        by COB's names (AimPrimary ..), which the Lua host takes too."""
        self.pieces, self.statics, self.general = list(pieces), list(statics), general
        self.functions = []
        self.real = None            # the pieces' names in the model, where `pieces` are not those (decompile.py)
        self.lua_names = {}         # a function's name in the Lua file, where it is not its own

    def function(self, name, params=(), body=(), locals=()):
        self.functions.append(Function(name, params, locals, body))
        return self

    def _index(self, name):
        for i, f in enumerate(self.functions):
            if f.name == name:
                return i
        raise KeyError(f"no function {name}")

    # ---- COB ----------------------------------------------------------------------------------

    def cob(self) -> bytes:
        scripts, at = [], 0
        for f in self.functions:
            words = self._cob_function(f, at)
            scripts.append((f.name, words))
            at += len(words)
        return cobfile.pack(scripts, self.pieces, len(self.statics))

    def _cob_function(self, f, base):
        out = [OP["frame"]] * len(f.vars)

        def value(e):
            if isinstance(e, bool):
                e = int(e)
            if isinstance(e, int):
                out.extend([OP["const"], e & 0xFFFFFFFF])
            elif isinstance(e, str):
                if e in f.vars:
                    out.extend([OP["local"], f.vars.index(e)])
                else:
                    out.extend([OP["static"], self.statics.index(e)])
            elif e[0] in ("not", "~", "cargo"):
                value(e[1]); out.append(OP[e[0]])
            elif e[0] == "carrier":
                out.append(OP["carrier"])
            elif e[0] == "rand":
                value(e[1]); value(e[2]); out.append(OP["rand"])
            elif e[0] in ("health", "buildleft"):
                value(GET_HEALTH if e[0] == "health" else GET_BUILD_LEFT); out.append(OP["get"])
            elif e[0] == "get":
                value(e[1])
                if len(e) == 2:
                    out.append(OP["get"])
                else:
                    for operand in (list(e[2:]) + [0, 0, 0, 0])[:4]:
                        value(operand)
                    out.append(OP["getwith"])
            else:
                value(e[1]); value(e[2]); out.append(OP[e[0]])

        def block(body):
            for s in body:
                statement(s)

        def statement(s):
            k = s[0]
            if k in ("turn", "move"):
                piece, axis = self.pieces.index(s[1]), AXES[s[2]]
                if s[4] is None:
                    value(s[3]); out.extend([OP[k + "now"], piece, axis])
                else:
                    value(s[4]); value(s[3]); out.extend([OP[k], piece, axis])
            elif k == "spin":
                value(s[4]); value(s[3]); out.extend([OP["spin"], self.pieces.index(s[1]), AXES[s[2]]])
            elif k == "stopspin":
                value(s[3]); out.extend([OP["stopspin"], self.pieces.index(s[1]), AXES[s[2]]])
            elif k in ("show", "hide", "cache", "dontcache", "shade", "dontshade"):
                out.extend([OP[k], self.pieces.index(s[1])])
            elif k in ("waitturn", "waitmove"):
                out.extend([OP[k], self.pieces.index(s[1]), AXES[s[2]]])
            elif k in ("sleep", "signal", "mask"):
                value(s[1]); out.append(OP[k])
            elif k in ("start", "call"):
                for a in s[2]:
                    value(a)
                out.extend([OP[k], self._index(s[1]), len(s[2])])
            elif k in ("emit", "explode"):
                value(s[2]); out.extend([OP[k], self.pieces.index(s[1])])
            elif k == "setvalue":
                value(s[1]); value(s[2]); out.append(OP["setvalue"])
            elif k == "attach":
                value(s[1])
                value(s[2][1] if isinstance(s[2], tuple) else -1 if s[2] is None else self.pieces.index(s[2]))
                value(0); out.append(OP["attach"])
            elif k == "drop":
                value(s[1]); out.append(OP["drop"])
            elif k == "discard":
                value(s[1]); out.append(OP["discard"])
            elif k == "pops2":
                value(s[2]); value(s[3]); out.extend([OP["pops2"], self.pieces.index(s[1])])
            elif k == "nop":
                out.extend([OP["nop"], self.pieces.index(s[1])])
            elif k == "set":
                value(s[2])
                if s[1] in f.vars:
                    out.extend([OP["poplocal"], f.vars.index(s[1])])
                else:
                    out.extend([OP["popstatic"], self.statics.index(s[1])])
            elif k == "if":
                value(s[1]); out.extend([OP["jumpzero"], 0]); hole = len(out) - 1
                block(s[2])
                if len(s) > 3 and s[3]:
                    out.extend([OP["jump"], 0]); end = len(out) - 1
                    out[hole] = base + len(out)
                    block(s[3])
                    out[end] = base + len(out)
                else:
                    out[hole] = base + len(out)
            elif k == "while":
                top = base + len(out)
                value(s[1]); out.extend([OP["jumpzero"], 0]); hole = len(out) - 1
                block(s[2])
                out.extend([OP["jump"], top])
                out[hole] = base + len(out)
            elif k == "return":
                value(s[1]); out.append(OP["return"])
            else:
                raise KeyError(f"no statement {k}")

        block(f.body)
        out.extend([OP["const"], 0, OP["return"]])
        return out

    # ---- Lua ----------------------------------------------------------------------------------

    def lua(self) -> str:
        quoted = ", ".join(f'"{p}"' for p in self.real or self.pieces)
        pieces = "local PIECE = {}"                 # a model with no piece a script names
        if self.pieces and self.pieces[0].startswith("PIECE["):     # by their numbers: a function has room for 60 names of its file
            pieces += f"\ndo\n\tlocal all = {{ Game.Pieces({quoted}) }}\n\tfor i = 1, #all do PIECE[i - 1] = all[i] end\nend"
        elif self.pieces:
            pieces = f"local {', '.join(self.pieces)} = Game.Pieces({quoted})\n"
            pieces += f"local PIECE = {{ [0] = {self.pieces[0]}{''.join(', ' + p for p in self.pieces[1:])} }}"
        text = PRELUDE.format(pieces=pieces)
        weapons = {}
        for f in self.functions:
            text += "\n" + self._lua_function(f, weapons)
        if self.general:
            for lua, cob in (("Aim", "Aim"), ("Fire", "Fire"), ("AimFrom", "AimFrom"), ("FireFrom", "Query")):
                having = [w for w in range(len(WEAPONS)) if (cob, w) in weapons]
                if not having:
                    continue
                more = ", heading, pitch" if lua == "Aim" else ""
                text += f"\nfunction script:{lua}(weapon{more})\n"
                for w in having:
                    text += f"\tif weapon.index == {w + 1} then return self:{weapons[(cob, w)]}({more[2:]}) end\n"
                text += "end\n"
        mine = [f.name for f in self.functions]
        if any(r in mine for r in RATES):
            text += "\nfunction script:PaceChanged(n)\n"
            for n, r in enumerate(RATES):
                if r in mine:
                    text += f"\tif n == {n + 1} then return self:_{r}() end\n"
            text += "end\n"
        if "SetSpeed" in mine:              # the wind's two calls are one in Lua; an extractor gets the first alone
            text += "\nfunction script:MetalChanged(amount) return self:_SetSpeed(amount) end\n"
            text += "function script:WindChanged(speed, heading)\n"
            if "SetDirection" in mine:
                text += "\tself:_SetDirection(RA(heading) % 65536)\n"
            text += "\treturn self:_SetSpeed(speed * 16)\nend\n"            # COB's word is the speed << 4 (0x437973)
        return text

    def _lua_function(self, f, weapons):
        name, params, head, result = f.name, ", ".join(f.params), [], None
        for w, word in enumerate(WEAPONS):
            if name in ("Aim" + word, "Fire" + word, "AimFrom" + word, "Query" + word):
                kind = name[:-len(word)]
                if self.general:
                    weapons[(kind, w)] = name = "_" + name
                if kind == "Aim":            # a script that reads neither angle has no word for it
                    head = [f"{p} = RA({p})" for p in f.params[:2]]
                elif kind in ("AimFrom", "Query"):
                    params, result = "", f.params[0] if f.params else 0
        init = {}
        if name in STARTED:
            name, form, lines = STARTED[name]
            given = list(f.params) + ["_"] * 2
            params, head = form.format(*given), [line.format(*given) for line in lines]
        elif name in RATES or name in ("SetSpeed", "SetDirection"):
            name = "_" + name
        elif name in QUERIED:
            name, first = QUERIED[name]
            params, result = "", list(f.params)
            init = {p: first for p in f.params}
        elif name == "SweetSpot":
            params, result = "", f.params[0] if f.params else 0
        elif name == "Killed":
            params, result = f.params[0] if f.params else "", f.params[1] if len(f.params) > 1 else None
        else:
            name = self.lua_names.get(name, name)
        fresh = [v for v in f.vars if v not in [p.strip() for p in params.split(",")] and not any(h.startswith(f"local {v} ") for h in head)]
        lines = [f"function script:{name}({params})"]
        lines += ["\t" + h for h in head]
        if fresh:
            lines.append(f"\tlocal {', '.join(fresh)} = {', '.join(str(init.get(v, 0)) for v in fresh)}")

        def value(e):
            if isinstance(e, bool):
                e = int(e)
            if isinstance(e, int):
                return str(e) if e >= 0 else f"({e})"
            if isinstance(e, str):
                return e if e in f.vars else f"(self.{e} or 0)"
            if e[0] == "not":
                return f"B({value(e[1])} == 0)"
            if e[0] == "rand":
                return f"Game.Random({value(e[1])}, {value(e[2])})"
            if e[0] == "health":
                return "floor(self.health * 100 / self.maxHealth)"
            if e[0] == "buildleft":
                return "floor((1 - self.progress) * 100 + 0.5)"
            if e[0] == "get":
                return f"self:Get({', '.join(value(x) for x in e[1:])})"
            if e[0] == "~":
                return f"bit.bnot({value(e[1])})"
            if e[0] == "cargo":
                return f"CARGO(self, {value(e[1])})"
            if e[0] == "carrier":
                return "CARRIER(self)"
            a, b = value(e[1]), value(e[2])
            if e[0] in ("&", "|", "^"):
                return f"bit.{ {'&': 'band', '|': 'bor', '^': 'bxor'}[e[0]] }({a}, {b})"
            if e[0] == "xor":                   # the engine's is the bitwise word (0x4B1875)
                return f"bit.bxor({a}, {b})"
            if e[0] in "+-*":
                return f"({a} {e[0]} {b})"
            if e[0] == "/":
                return f"div({a}, {b})"
            if e[0] in ("and", "or"):
                return f"B({a} ~= 0 {e[0]} {b} ~= 0)"
            return f"B({a} {'~=' if e[0] == '!=' else e[0]} {b})"

        def test(e):
            if isinstance(e, tuple) and e[0] in ("<", "<=", ">", ">=", "==", "!="):
                return f"{value(e[1])} {'~=' if e[0] == '!=' else e[0]} {value(e[2])}"
            return f"{value(e)} ~= 0"

        def bits(mask, what):
            if not isinstance(mask, int) or mask < 0:
                raise Refused(f"{f.name}: {what} {mask!r} has no word in the Lua functions yet")
            return [1 << b for b in range(32) if mask >> b & 1]

        def returned(e):
            if result is None:
                return f"return {value(e)}"
            if isinstance(result, list):
                if name == "QueryLandingPad":
                    return "return { " + ", ".join(f"PIECE[{r}]" for r in result) + " }"
                return f"return PIECE[{result[0]}]"
            return f"return PIECE[{result}]" if name != "Killed" else f"return {result}"

        def block(body, depth):
            pad = "\t" * depth
            for s in body:
                k = s[0]
                if k in ("turn", "move"):
                    unit = "A" if k == "turn" else "D"
                    speed = "" if s[4] is None else f", {unit}({value(s[4])})"
                    lines.append(f'{pad}self:{k.capitalize()}({s[1]}, "{s[2]}", {unit}({value(s[3])}){speed})')
                elif k == "spin":
                    lines.append(f'{pad}self:Spin({s[1]}, "{s[2]}", A({value(s[3])}), A({value(s[4])}))')
                elif k == "stopspin":
                    lines.append(f'{pad}self:StopSpin({s[1]}, "{s[2]}", A({value(s[3])}))')
                elif k in ("show", "hide", "cache", "dontcache", "shade", "dontshade"):
                    word = {"dontcache": "DontCache", "dontshade": "DontShade"}.get(k, k.capitalize())
                    lines.append(f"{pad}self:{word}({s[1]})")
                elif k in ("waitturn", "waitmove"):
                    lines.append(f'{pad}self:{"WaitTurn" if k == "waitturn" else "WaitMove"}({s[1]}, "{s[2]}")')
                elif k == "sleep":
                    lines.append(f"{pad}self:Sleep({value(s[1])} / 1000)")
                elif k == "start":
                    lines.append(f"{pad}self:Start(self.{self._lua_name(s[1])}{''.join(', ' + value(a) for a in s[2])})")
                elif k == "call":
                    lines.append(f"{pad}self:Call(self.{self._lua_name(s[1])}{''.join(', ' + value(a) for a in s[2])})")
                elif k == "signal":
                    lines.extend(f"{pad}self:Signal({b})" for b in bits(s[1], "signal"))
                elif k == "mask":
                    lines.append(f"{pad}self:Unlisten()")
                    lines.extend(f"{pad}self:Listen({b})" for b in bits(s[1], "set-signal-mask"))
                elif k == "emit":
                    if isinstance(s[2], int) and s[2] not in EMITS:
                        raise Refused(f"{f.name}: emit type {s[2]!r} has no word in the Lua functions yet")
                    word = f'"{EMITS[s[2]]}"' if isinstance(s[2], int) else f"EMIT[{value(s[2])}]"
                    lines.append(f"{pad}self:Emit({s[1]}, {word})")
                elif k == "explode":
                    if not isinstance(s[2], int):
                        lines.append(f"{pad}self:Explode({s[1]}, XP({value(s[2])}))")
                        continue
                    if s[2] & ~0x1F3F:
                        raise Refused(f"{f.name}: explode flags {s[2]!r} have no word in the Lua functions yet")
                    words = [f'"{w}"' for b, w in enumerate(EXPLODES) if s[2] >> b & 1]
                    words += [f"bitmap = {b + 1}" for b in range(5) if s[2] >> (8 + b) & 1][:1]
                    lines.append(f"{pad}self:Explode({s[1]}, {{ {', '.join(words)} }})")
                elif k == "setvalue":
                    lines.append(f"{pad}self:Set({value(s[1])}, {value(s[2])})")
                elif k == "attach":
                    if isinstance(s[2], tuple) and s[2][0] == "numbered":     # the piece by a number worked out as the script runs
                        lines.append(f"{pad}AT(self, {s[1]}, {value(s[2][1])})")
                    else:
                        lines.append(f"{pad}self:Attach({s[1]}, {chr(34) + 'hidden' + chr(34) if s[2] is None else s[2]})")
                elif k == "drop":
                    lines.append(f"{pad}self:Detach({s[1]})")
                elif k == "discard":
                    lines.append(f"{pad}do local _ = {value(s[1])} end")
                elif k == "pops2":
                    lines.append(f"{pad}do local _, _ = {value(s[2])}, {value(s[3])} end     -- COB's 0x10009000 on {s[1]}: nothing")
                elif k == "nop":
                    lines.append(f"{pad}-- COB's 0x1000A000 on {s[1]}: nothing")
                elif k == "set":
                    lines.append(f"{pad}{s[1] if s[1] in f.vars else 'self.' + s[1]} = {value(s[2])}")
                elif k == "if":
                    lines.append(f"{pad}if {test(s[1])} then")
                    block(s[2], depth + 1)
                    if len(s) > 3 and s[3]:
                        lines.append(f"{pad}else")
                        block(s[3], depth + 1)
                    lines.append(f"{pad}end")
                elif k == "while":
                    lines.append(f"{pad}while {test(s[1])} do")
                    block(s[2], depth + 1)
                    lines.append(f"{pad}end")
                elif k == "return":
                    lines.append(f"{pad}do {returned(s[1])} end")
                else:
                    raise KeyError(f"no statement {k}")

        block(f.body, 1)
        lines.append("\t" + returned(0))
        lines.append("end")
        return "\n".join(lines) + "\n"

    def _lua_name(self, name):
        """A script's own function as the Lua file names it."""
        if name in STARTED:
            return STARTED[name][0]
        if name in RATES or name in ("SetSpeed", "SetDirection"):
            return "_" + name
        if name in QUERIED:
            return QUERIED[name][0]
        if self.general and any(name == kind + w for kind in ("Aim", "Fire", "AimFrom", "Query") for w in WEAPONS):
            return "_" + name
        return self.lua_names.get(name, name)
