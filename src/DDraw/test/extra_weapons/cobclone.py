"""Give a compiled COB script file a copy of its primary weapon scripts for each extra weapon.

ExtraWeapons looks weapon N (4 and up) up as AimWeaponN, FireWeaponN, QueryWeaponN and
AimFromWeaponN. Every Cavedog aim script begins `signal M; set-signal-mask M`, so two weapons that
shared one aim script would end each other's aim and only the last one started would fire. This
copies the four primary scripts once per extra weapon, moves the jumps inside each copy and gives
each copy a signal bit of its own, so the weapons aim side by side. The copies drive the pieces
the primary scripts drive: one turret, several shots.

Bytecode facts used (Cavedog COB): the code is 32-bit words; JUMP 0x10064000 and JUMP_NOT_EQUAL
0x10066000 carry an absolute word address; PUSH_CONSTANT 0x10021001 carries its value; SIGNAL
0x10067000 and SET_SIGNAL_MASK 0x10068000 pop theirs. An opcode not listed stops the copy: its
operand count would be a guess.
"""

import struct

# opcode: operand words
OPERANDS = {
    0x10001000: 2, 0x10002000: 2, 0x10003000: 2, 0x10004000: 2, 0x10005000: 1, 0x10006000: 1,
    0x10007000: 1, 0x10008000: 1, 0x1000B000: 2, 0x1000C000: 2, 0x1000D000: 1, 0x1000E000: 1,
    0x1000F000: 1, 0x10011000: 2, 0x10012000: 2, 0x10013000: 0, 0x10021001: 1, 0x10021002: 1,
    0x10021004: 1, 0x10022000: 0, 0x10023002: 1, 0x10023004: 1, 0x10031000: 0, 0x10032000: 0,
    0x10033000: 0, 0x10034000: 0, 0x10035000: 0, 0x10036000: 0, 0x10037000: 0, 0x10038000: 0,
    0x10041000: 0, 0x10042000: 0, 0x10043000: 0, 0x10051000: 0, 0x10052000: 0, 0x10053000: 0,
    0x10054000: 0, 0x10055000: 0, 0x10056000: 0, 0x10057000: 0, 0x10058000: 0, 0x10059000: 0,
    0x1005A000: 0, 0x10061000: 2, 0x10062000: 2, 0x10064000: 1, 0x10065000: 0, 0x10066000: 1,
    0x10067000: 0, 0x10068000: 0, 0x10071000: 1, 0x10072000: 1, 0x10073000: 2, 0x10082000: 0,
    0x10083000: 0, 0x10084000: 0,
}
PUSH_CONSTANT = 0x10021001
JUMPS = (0x10064000, 0x10066000)
TURN, WAIT_FOR_TURN, SLEEP, RETURN = 0x10002000, 0x10011000, 0x10013000, 0x10065000
START_SCRIPT = 0x10061000                  # operands: the script's number, how many arguments
# What a Cavedog aim script leaves behind: a thread that sleeps, then turns the weapon back to rest.
# With one of these for each weapon the script would keep half its threads for them.
# The copies do not start it, so the unit's one restoring thread is the primary weapon's.
LEFT_TO_PRIMARY = ("restoreafterdelay",)
SIGNALS = (0x10067000, 0x10068000)
PRIMARY = ("AimPrimary", "FirePrimary", "QueryPrimary", "AimFromPrimary")
ENGINE_NAMES = {2: "Secondary", 3: "Tertiary"}     # the engine's own names for weapons 2 and 3


def script_name(primary, n):
    """What weapon `n`'s copy of the primary script is called: AimSecondary, AimWeapon4."""
    stem = primary[:-len("Primary")]
    return stem + ENGINE_NAMES[n] if n in ENGINE_NAMES else "%sWeapon%d" % (stem, n)


class CobError(Exception):
    pass


def _cstr(data, at):
    return data[at:data.index(b"\0", at)].decode("latin-1")


def parse(data):
    """The parts of a .cob: version, statics, the code words, [name, word] per script, piece names."""
    (version, scripts, pieces, words, statics, _, at_index, at_names, at_pieces, at_code,
     _) = struct.unpack_from("<11I", data, 0)
    index = struct.unpack_from("<%dI" % scripts, data, at_index)
    names = [_cstr(data, at) for at in struct.unpack_from("<%dI" % scripts, data, at_names)]
    return {
        "version": version, "statics": statics,
        "code": list(struct.unpack_from("<%dI" % words, data, at_code)),
        "scripts": [[name, word] for name, word in zip(names, index)],
        "pieces": [_cstr(data, at) for at in struct.unpack_from("<%dI" % pieces, data, at_pieces)],
    }


def build(cob):
    """A .cob from parse()'s parts, every offset worked out again."""
    scripts, pieces, code = cob["scripts"], cob["pieces"], cob["code"]
    at_code = 11 * 4
    at_index = at_code + 4 * len(code)
    at_names = at_index + 4 * len(scripts)
    at_pieces = at_names + 4 * len(scripts)
    at_text = at_pieces + 4 * len(pieces)
    text, name_at, piece_at = bytearray(), [], []
    for name, _ in scripts:
        name_at.append(at_text + len(text))
        text += name.encode("latin-1") + b"\0"
    for name in pieces:
        piece_at.append(at_text + len(text))
        text += name.encode("latin-1") + b"\0"
    return b"".join((
        struct.pack("<11I", cob["version"], len(scripts), len(pieces), len(code), cob["statics"], 0,
                    at_index, at_names, at_pieces, at_code, at_text),
        struct.pack("<%dI" % len(code), *code),
        struct.pack("<%dI" % len(scripts), *[word for _, word in scripts]),
        struct.pack("<%dI" % len(scripts), *name_at),
        struct.pack("<%dI" % len(pieces), *piece_at),
        bytes(text)))


def _ranges(cob):
    """{name: (first word, word after the last)}: a script ends where the next one begins."""
    starts = sorted((word, name) for name, word in cob["scripts"])
    ends = [word for word, _ in starts[1:]] + [len(cob["code"])]
    return {name: (word, end) for (word, name), end in zip(starts, ends)}


def _copy(code, start, end, new_start, mask, dropped=()):
    """The words of [start, end) as they read at `new_start`. `dropped` are script numbers the
    copy does not start: a START_SCRIPT of one with no arguments becomes a jump over itself."""
    out, pushed = [], None
    at = start
    while at < end:
        op = code[at]
        if op not in OPERANDS:
            raise CobError("unknown opcode 0x%08X at word %d" % (op, at))
        args = list(code[at + 1:at + 1 + OPERANDS[op]])
        if op == START_SCRIPT and args[0] in dropped:
            if args[1] != 0:
                raise CobError("the dropped script is started with arguments at word %d" % at)
            out += [JUMPS[0], new_start + len(out) + 3, 0]      # the third word is never reached
            pushed = None
            at += 3
            continue
        if op in JUMPS and start <= args[0] < end:
            args[0] += new_start - start
        if op in SIGNALS and pushed is not None:
            out[pushed + 1] = mask
        pushed = len(out) if op == PUSH_CONSTANT else None
        out.append(op)
        out += args
        at += 1 + len(args)
    return out


def with_hogs(data, count, brief=0):
    """The .cob `data` with `count` threads that sleep for good, started by its Create after `brief`
    that sleep ten seconds: a script that leaves its weapons few."""
    cob = parse(data)
    index = {name.lower(): i for i, (name, _) in enumerate(cob["scripts"])}
    if "create" not in index:
        raise CobError("the script file has no Create")
    code, scripts = cob["code"], cob["scripts"]
    scripts[index["create"]][0] = "CreateBefore"
    for name, ms in (("Brief", 10000), ("Hog", 1000000)):
        scripts.append([name, len(code)])
        code += [PUSH_CONSTANT, ms, SLEEP, PUSH_CONSTANT, 0, RETURN]
    scripts.append(["Create", len(code)])
    code += [START_SCRIPT, len(scripts) - 3, 0] * brief + [START_SCRIPT, len(scripts) - 2, 0] * count
    code += [START_SCRIPT, index["create"], 0, PUSH_CONSTANT, 0, RETURN]
    return build(cob)


def turrets(data, weapons, speed):
    """A new script file for the model of the .cob `data`: each of `weapons` guns turns a piece of its
    own, waits for it, and turns it back three seconds later, as Cavedog's scripts do for one."""
    pieces = parse(data)["pieces"]
    if weapons >= len(pieces):
        raise CobError("the model has %d pieces for %d guns and its base" % (len(pieces), weapons))
    code, scripts = [], []

    def script(name, *words):
        scripts.append([name, len(code)])
        code.extend(words)

    push, local, done = PUSH_CONSTANT, 0x10021002, (PUSH_CONSTANT, 0, RETURN)
    script("Create", *done)
    for n in range(1, weapons + 1):
        gun, bit = n, 1 << n                    # piece 0 is left alone
        names = "Primary" if n == 1 else ENGINE_NAMES.get(n, "Weapon%d" % n)
        script("Restore%d" % n, push, 3000, SLEEP, push, speed, push, 0, TURN, gun, 1, *done)
        restore = len(scripts) - 1
        script("Aim" + names, push, bit, SIGNALS[0], push, bit, SIGNALS[1], push, speed, local, 0, TURN, gun, 1,
               WAIT_FOR_TURN, gun, 1, START_SCRIPT, restore, 0, push, 1, RETURN)
        script("Fire" + names, 0x10005000, gun, push, 150, SLEEP, *done)
        for ask in ("Query", "AimFrom"):
            script(ask + names, push, gun, 0x10023002, 0, *done)
    return build({"version": 4, "statics": 0, "code": code, "scripts": scripts, "pieces": pieces})


def with_weapons(data, weapons):
    """The .cob `data` with AimWeaponN, FireWeaponN, QueryWeaponN and AimFromWeaponN for every N in
    `weapons` (2 to 16; 2 and 3 under the engine's names, AimSecondary and AimTertiary), each a copy
    of the primary script with signal bit 1 << (4 + N)."""
    cob = parse(data)
    ranges = _ranges(cob)
    have = {name.lower() for name, _ in cob["scripts"]}
    dropped = {i for i, (name, _) in enumerate(cob["scripts"]) if name.lower() in LEFT_TO_PRIMARY}
    for n in weapons:
        for primary in PRIMARY:
            name = script_name(primary, n)
            if name.lower() in have:
                continue
            if primary not in ranges and primary.startswith("Aim"):
                continue                        # an aircraft's gun does not turn: nothing to copy
            if primary not in ranges:
                raise CobError("the script file has no %s" % primary)
            start, end = ranges[primary]
            at = len(cob["code"])
            cob["code"] += _copy(cob["code"], start, end, at, 1 << (4 + n), dropped)
            cob["scripts"].append([name, at])
            have.add(name.lower())
    out = build(cob)
    again = parse(out)
    if again["scripts"] != cob["scripts"] or again["code"] != cob["code"]:
        raise CobError("the rebuilt script file does not read back the same")
    return out
