"""The script trace the debug-pipe build writes (src/DDraw/ScriptTrace.h), read and compared."""


def read(path) -> dict:
    """{unit type: [(tick, text), ...]} for the first unit of each type the trace names."""
    lives, names, by_type = {}, {}, {}
    with open(path, encoding="latin-1") as f:
        for line in f:
            parts = line.rstrip("\r\n").split(" ", 2)
            if len(parts) < 3:
                continue
            tick, unit, text = int(parts[0]), int(parts[1]), parts[2]
            if text.startswith("U "):
                names[unit] = text[2:]
                if names[unit] not in by_type:
                    by_type[names[unit]] = lives[unit] = []
                else:
                    lives.pop(unit, None)       # a second unit of the type: not followed
            elif unit in lives:
                lives[unit].append((tick, text))
                if text == "Z":
                    del lives[unit]
    return by_type


INPUTS = "CQ"       # what the engine asks; every other line is what the script did


def relative(events, ticks=None):
    """The lines counted from the unit's first tick, those of its first `ticks` ticks if given."""
    start = events[0][0] if events else 0
    return [(tick - start, text) for tick, text in events if ticks is None or tick - start <= ticks]


def compare(cob, lua, ticks=None) -> dict:
    """The two units' lines, each counted from its own first tick. `first` is the first line that
    differs (index, the COB unit's, the Lua unit's); `asked` says the engine itself asked the two
    different things there, so what follows cannot be held against the script."""
    a, b = relative(cob, ticks), relative(lua, ticks)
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
