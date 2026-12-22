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
Values: a whole number, a variable's name, (op, a, b) with op one of + - * / < <= > >= == != and or,
("not", a), ("rand", low, high), ("health",), ("buildleft",).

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
    "rand": 0x10041000, "get": 0x10042000,
    "<": 0x10051000, "<=": 0x10052000, ">": 0x10053000, ">=": 0x10054000, "==": 0x10055000, "!=": 0x10056000,
    "and": 0x10057000, "or": 0x10058000, "not": 0x1005A000,
    "start": 0x10061000, "call": 0x10062000, "jump": 0x10064000, "return": 0x10065000,
    "jumpzero": 0x10066000, "signal": 0x10067000, "mask": 0x10068000, "explode": 0x10071000,
}
AXES = {"x": 0, "y": 1, "z": 2}
GET_HEALTH, GET_BUILD_LEFT = 4, 17

EMITS = {0: "vtol", 1: "thrust", 2: "wake", 257: "smoke", 258: "blacksmoke", 259: "bubbles"}
EXPLODES = ["shatter", "explode", "fall", "smoke", "fire", "bitmap"]      # bits 0 to 5

# The engine's own names, and how the Lua file takes each: its Lua name, the Lua parameters, and the
# lines that turn them into the words the COB script gets.
STARTED = {
    "Create": ("Create", "", []), "Activate": ("Activate", "", []), "Deactivate": ("Deactivate", "", []),
    "StartMoving": ("StartMoving", "", []), "StopMoving": ("StopMoving", "", []),
    "TargetCleared": ("TargetCleared", "weapon", ["local {0} = weapon.index - 1"]),
    "RockUnit": ("Rock", "direction, {0}, {1}", ["{0}, {1} = RA({0}), RA({1})"]),
    "HitByWeapon": ("HitByWeapon", "direction, {0}, {1}", ["{0}, {1} = RA({0}), RA({1})"]),
    "SetMaxReloadTime": ("SetMaxReloadTime", "seconds", ["local {0} = math.floor(seconds * 1000 + 0.5)"]),
}
WEAPONS = ["Primary", "Secondary", "Tertiary"]
PRELUDE = '''-- Written by src/units/test/ingame/program.py from the same description as the .cob beside it.
local script = TA.UnitScript{{}}
local {names} = TA.Pieces({quoted})
local PIECE = {{ [0] = {first}{rest} }}
local floor = math.floor
local function A(u) return u * 360 / 65536 end              -- COB's angle to degrees
local function D(u) return u / 163840 end                   -- COB's distance to world units
local function RA(degrees) return floor(degrees * 65536 / 360 + 0.5) end
local function B(yes) return yes and 1 or 0 end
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
            elif e[0] == "not":
                value(e[1]); out.append(OP["not"])
            elif e[0] == "rand":
                value(e[1]); value(e[2]); out.append(OP["rand"])
            elif e[0] in ("health", "buildleft"):
                value(GET_HEALTH if e[0] == "health" else GET_BUILD_LEFT); out.append(OP["get"])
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
        names = ", ".join(self.pieces)
        text = PRELUDE.format(names=names, quoted=", ".join(f'"{p}"' for p in self.pieces), first=self.pieces[0],
                              rest="".join(f", {p}" for p in self.pieces[1:]))
        weapons = {}
        for f in self.functions:
            text += "\n" + self._lua_function(f, weapons)
        if self.general:
            for lua, cob in (("Aim", "Aim"), ("Fire", "Fire"), ("AimFrom", "AimFrom"), ("FireFrom", "Query")):
                having = [w for w in range(3) if (cob, w) in weapons]
                if not having:
                    continue
                more = ", heading, pitch" if lua == "Aim" else ""
                text += f"\nfunction script:{lua}(weapon{more})\n"
                for w in having:
                    text += f"\tif weapon.index == {w + 1} then return self:{weapons[(cob, w)]}({more[2:]}) end\n"
                text += "end\n"
        return text

    def _lua_function(self, f, weapons):
        name, params, head, result = f.name, ", ".join(f.params), [], None
        for w, word in enumerate(WEAPONS):
            if name in ("Aim" + word, "Fire" + word, "AimFrom" + word, "Query" + word):
                kind = name[:-len(word)]
                if self.general:
                    weapons[(kind, w)] = name = "_" + name
                if kind == "Aim":
                    head = ["{0}, {1} = RA({0}), RA({1})".format(*f.params)]
                elif kind in ("AimFrom", "Query"):
                    params, result = "", f.params[0]
        if name in STARTED:
            name, form, lines = STARTED[name]
            params, head = form.format(*f.params), [line.format(*f.params) for line in lines]
        elif name == "SweetSpot":
            params, result = "", f.params[0]
        elif name == "Killed":
            params, result = f.params[0], f.params[1]
        fresh = [v for v in f.vars if v not in [p.strip() for p in params.split(",")] and not any(h.startswith(f"local {v} ") for h in head)]
        lines = [f"function script:{name}({params})"]
        lines += ["\t" + h for h in head]
        if fresh:
            lines.append(f"\tlocal {', '.join(fresh)} = {', '.join('0' for _ in fresh)}")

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
                return f"TA.Random({value(e[1])}, {value(e[2])})"
            if e[0] == "health":
                return "floor(self:Health() * 100 + 0.5)"
            if e[0] == "buildleft":
                return "floor(self:BuildLeft() * 100 + 0.5)"
            a, b = value(e[1]), value(e[2])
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
                    lines.append(f"{pad}TA.Sleep({value(s[1])} / 1000)")
                elif k == "start":
                    lines.append(f"{pad}self:Start(self.{self._lua_name(s[1])}{''.join(', ' + value(a) for a in s[2])})")
                elif k == "call":       # COB's caller goes on at the tick after the called script ends
                    lines.append(f"{pad}self:{self._lua_name(s[1])}({', '.join(value(a) for a in s[2])})")
                    lines.append(f"{pad}TA.Sleep(0)")
                elif k == "signal":
                    lines.extend(f"{pad}self:Signal({b})" for b in bits(s[1], "signal"))
                elif k == "mask":
                    lines.append(f"{pad}self:Unlisten()")
                    lines.extend(f"{pad}self:Listen({b})" for b in bits(s[1], "set-signal-mask"))
                elif k == "emit":
                    if s[2] not in EMITS:
                        raise Refused(f"{f.name}: emit type {s[2]!r} has no word in the Lua functions yet")
                    lines.append(f'{pad}self:Emit({s[1]}, "{EMITS[s[2]]}")')
                elif k == "explode":
                    if not isinstance(s[2], int) or s[2] & ~0x1F3F:
                        raise Refused(f"{f.name}: explode flags {s[2]!r} have no word in the Lua functions yet")
                    words = [f'"{w}"' for b, w in enumerate(EXPLODES) if s[2] >> b & 1]
                    words += [f"bitmap = {b + 1}" for b in range(5) if s[2] >> (8 + b) & 1][:1]
                    lines.append(f"{pad}self:Explode({s[1]}, {{ {', '.join(words)} }})")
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
        if self.general and any(name == kind + w for kind in ("Aim", "Fire", "AimFrom", "Query") for w in WEAPONS):
            return "_" + name
        return name
