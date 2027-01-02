"""The script trace the debug-pipe build writes (src/DDraw/ScriptTrace.h), read and compared."""


def lines(path):
    """(tick, unit number, text) of each whole line of a trace."""
    with open(path, encoding="latin-1") as f:
        for line in f:
            parts = line.rstrip("\r\n").split(" ", 2)
            if len(parts) == 3:
                yield int(parts[0]), int(parts[1]), parts[2]


def read(path) -> dict:
    """{unit type: [(tick, text), ...]} for the first unit of each type the trace names."""
    lives, names, by_type = {}, {}, {}
    for tick, unit, text in lines(path):
        if text.startswith("U "):
            names[unit] = text[2:]
            if names[unit] not in by_type:
                by_type[names[unit]] = lives[unit] = []
            else:
                lives.pop(unit, None)           # a second unit of the type: not followed
        elif unit in lives:
            lives[unit].append((tick, text))
            if text == "Z":
                del lives[unit]
    return by_type


INPUTS = "CQ"       # what the engine asks; every other line is what the script did
# A start whose first word is a unit's number, which is another for the twin: read as "unit".
UNITS = ("TransportPickup", "TransportDrop")


def plain(text) -> str:
    """A line as the two units of a pair must both have it."""
    parts = text.split(" ")
    if parts[0] == "C" and len(parts) > 3 and parts[1] in UNITS:
        parts[3] = "unit"
    return " ".join(parts)


def asked(events) -> set:
    """The names of everything the engine started or asked of the unit."""
    return {text.split(" ")[1] for _, text in events if text[0] in INPUTS}


def relative(events, ticks=None, by_start=False):
    """The lines counted from the unit's first tick, those of its first `ticks` ticks if given.
    by_start: each line counted instead from the last script the engine started before it, and a
    start's own line from nothing: for a unit the engine does not ask at the same ticks as its
    twin (an aircraft drifts as it hovers, by the game's random numbers)."""
    start = events[0][0] if events else 0
    out, since = [], start
    for tick, text in events:
        if ticks is not None and tick - start > ticks:
            break
        if by_start and text[0] == "C":
            since = tick
            out.append((0, plain(text)))
        else:
            out.append((tick - (since if by_start else start), plain(text)))
    return out


LOOSE = 20          # ticks: how far apart the two units of a loose case may do the same thing


SCAN = 2            # ticks: how far apart the engine's weapon scan may reach two units made in one tick


def _scanned(a, b, ticks) -> dict:
    """compare()'s `scanned`: the lines taken by what they say. Every line that is not a piece's
    must come as often for both units, its nth time within SCAN ticks of the twin's nth; and each
    piece must go through the same positions in the same order."""
    result = {"lines": (len(a), len(b)), "same": True, "first": None, "asked": False, "before": []}
    end = (ticks if ticks is not None else max([t for t, _ in a + b] or [0])) - 2 * SCAN

    def by_text(lines):
        out = {}
        for i, (tick, text) in enumerate(lines):
            key = " ".join(text.split()[:2]) if text[0] == "P" else text
            out.setdefault(key, []).append((i, tick, text))
        return out

    def wrong(i, x, y):
        if result["same"] or i < result["first"][0]:
            result.update(same=False, first=(i, x, y), before=a[max(0, i - 4):i],
                          asked=bool(x and y and x[1][0] in INPUTS and y[1][0] in INPUTS))

    ga, gb = by_text(a), by_text(b)
    for key in sorted(set(ga) | set(gb)):
        xs, ys = ga.get(key, []), gb.get(key, [])
        for (i, tx, text_x), (_, ty, text_y) in zip(xs, ys):
            if text_x != text_y or key[0] != "P" and abs(tx - ty) > SCAN:
                wrong(i, (tx, text_x), (ty, text_y))
                break
        # The compared time ends a tick or two apart for each: one may have a last line more.
        more = xs[len(ys):] or ys[len(xs):]
        if more and (more[0][1] < end or len(more) > 2 * SCAN):
            if len(xs) > len(ys):
                wrong(more[0][0], (more[0][1], more[0][2]), None)
            else:
                wrong(xs[-1][0] + 1 if xs else len(a), None, (more[0][1], more[0][2]))
    return result


def _without(lines, names):
    """The lines but for the engine's questions of those names, and the answer after each."""
    out, skip = [], False
    for line in lines:
        words = line[1].split()
        if skip and words[0] == "R":
            skip = False
            continue
        skip = words[0] == "Q" and words[1] in names
        if not skip:
            out.append(line)
    return out


def compare(cob, lua, ticks=None, by_start=False, loose=False, scanned=False, without=(), any_order=False) -> dict:
    """The two units' lines, each counted from its own first tick. `first` is the first line that
    differs (index, the COB unit's, the Lua unit's); `asked` says the engine itself asked the two
    different things there, so what follows cannot be held against the script.
    loose: for a script that works with where its unit points, which no two units do alike (two on
    the .cob neither: abtest.py --cob-twins). The pieces' lines are left out, and the others must
    be the same in the same order, each within LOOSE ticks of its twin's.
    scanned: for a unit that fires at will. The engine gives a weapon with no order its target when
    its weapon scan comes to the unit (0x4089A0: so many units a tick, from a cursor that is never
    set back), which can be a tick later for one of two units made together; from there that
    weapon's lines are as much later, among the other weapons' that are not."""
    a, b = relative(cob, ticks, by_start), relative(lua, ticks, by_start)
    if without:         # what the engine asks the one and not the other, by the case's design
        a, b = _without(a, without), _without(b, without)
    if any_order:       # the same lines at the same ticks, in whatever order within a tick
        a, b = sorted(a), sorted(b)
    if scanned:
        return _scanned(a, b, ticks)
    if loose:
        a, b = ([line for line in lines if line[1][0] != "P"] for lines in (a, b))
        n = min(len(a), len(b))
        if len(a) == len(b) or abs(len(a) - len(b)) <= 2 and n > 4:      # the compared time ends a little apart for each
            a, b = a[:n], b[:n]
        first = next((i for i, (x, y) in enumerate(zip(a, b)) if x[1] != y[1] or abs(x[0] - y[0]) > LOOSE), None)
        if first is None and len(a) != len(b):
            first = min(len(a), len(b))
        result = {"lines": (len(a), len(b)), "same": first is None, "first": None, "asked": False, "before": []}
        if first is not None:
            result["first"] = (first, a[first] if first < len(a) else None, b[first] if first < len(b) else None)
            result["before"] = a[max(0, first - 4):first]
        return result
    if by_start:
        # The engine asks the two at its own ticks, so the compared time ends in the middle of
        # another start for each: what follows the last start both have begun is compared as far
        # as both go, and one unit may have begun up to three starts more than the other (an order
        # ends with as many, a few ticks apart for two aircraft), no more.
        starts = [[i for i, (_, text) in enumerate(lines) if text[0] == "C"] for lines in (a, b)]
        if abs(len(starts[0]) - len(starts[1])) <= 3 and min(map(len, starts)) > 1:
            n = min(map(len, starts))
            ends = [s[n] if len(s) > n else len(lines) for s, lines in zip(starts, (a, b))]
            tail = min(ends[0] - starts[0][n - 1], ends[1] - starts[1][n - 1])
            a, b = a[:starts[0][n - 1] + tail], b[:starts[1][n - 1] + tail]
    first = next((i for i, (x, y) in enumerate(zip(a, b)) if x != y), None)
    if first is None and len(a) != len(b):
        first = min(len(a), len(b))
    result = {"lines": (len(a), len(b)), "same": first is None, "first": None, "asked": False, "before": []}
    if first is not None:
        x = a[first] if first < len(a) else None
        y = b[first] if first < len(b) else None
        result["first"] = (first, x, y)
        result["asked"] = bool(x and y and x[1][0] in INPUTS and y[1][0] in INPUTS)
        result["before"] = a[max(0, first - 4):first]
    return result


def describe(event) -> str:
    return "nothing more" if event is None else f"tick +{event[0]}: {event[1]}"
