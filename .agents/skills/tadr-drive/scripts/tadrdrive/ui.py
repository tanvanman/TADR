"""`ui` -- snapshot and drive the on-screen gadgets: menus, options, the in-game panel -- and
`maps`, which reads the skirmish map list through it.

The snapshot is the pipe's `gui`: the active screen's gadget records as JSON (PipeGui.cpp). Every
action is input through the pipe (tokens.write_tokens) followed by a fresh snapshot, and an action
reports the consequence it saw, or that it saw none.
"""
import re
import time

from . import plat
from .catalog import cat_merge, cat_path
from .core import Inst, Pipe, die, gui, out
from .tokens import write_tokens

UI_TIMEOUT = 5.0                 # Playwright's own expect() default
UI_SETTLE = 1.5                  # how long an action waits for a consequence
UI_ACTIONABLE = ("button", "button2", "listbox", "field", "slider")


def _ui_snapshot(inst: Inst, timeout: float = UI_TIMEOUT, soft: bool = False):
    """The gadget tree of the screen on top, waited for while there is none: mid-transition the
    engine pops the old screen before pushing the new one, so there is no active GUI for a frame
    or two. None with `soft` once `timeout` runs out."""
    p, deadline = Pipe(inst), time.time() + timeout
    while time.time() < deadline:
        snap = gui(p, soft=True)
        if snap:
            return snap
        time.sleep(0.05)
    return None if soft else die(f"no UI to read after {timeout:g}s")


def _ui_kind(g: dict) -> str:
    """How a gadget is presented: the engine's type, refined by what its state means."""
    t = g.get("type")
    if t in ("button", "button2"):
        stages = g.get("stages") or 0
        if stages > 2:
            return "cycle"
        if stages == 2:
            return "toggle"
        return "button"
    return "list" if t == "listbox" else t


def _ui_blocked(g: dict):
    """Playwright's actionability check: why this gadget cannot be clicked, or None."""
    if not g.get("active"):
        return "inactive"
    if g.get("grayed"):
        return "grayed out"
    if g["rect"][2] <= 0 or g["rect"][3] <= 0:
        return "zero-sized"
    return None


def _ui_keyname(code: int):
    """The `tadr-cli keys` token for a gadget's quickkey, or None if we cannot type it.

    quickkey is a u8 **ASCII** accelerator, not a virtual-key code — every value in
    the stock .GUI corpus is a letter, a digit or one of 0/8/13/32. There is
    deliberately no VK_F1..VK_F12 branch: 0x70..0x7A are 'p'..'z' here, and reading
    them as function keys would silently type the wrong thing.
    """
    if not code:
        return None
    if 0x41 <= code <= 0x5A:
        return chr(code + 32)
    if 0x61 <= code <= 0x7A:
        return chr(code)
    if 0x30 <= code <= 0x39:
        return chr(code)
    return {8: "backspace", 9: "tab", 13: "return", 27: "escape",
            32: "space"}.get(code)


def _ui_state(g: dict) -> str:
    why = _ui_blocked(g)
    if why:
        return why.split()[0]
    kind = _ui_kind(g)
    if kind == "toggle":
        return "on" if g.get("stage") else "off"
    if kind == "cycle":
        return f"{g.get('stage')}/{g.get('stages')}"
    if kind == "list":
        items = g.get("items")
        n = "?" if items is None else len(items)
        return f"sel={g.get('selected')} n={n}"
    if kind == "slider":
        if g.get("value") is None:
            return f"pos={g.get('pos')} (no value)"
        return f"val={g.get('value')}/{g.get('thick')}"
    if kind == "field":
        text = (g.get("text") or "")[:20]
        return f'"{text}"'
    return "ok"


def _ui_label(g: dict) -> str:
    """How to name a gadget in a message. Real gadgets do have empty names."""
    return g.get("name") or f"#{g['i']}"


def _ui_groups(snap: dict) -> dict:
    """assoc -> the gadgets that share it, but only where assoc means something.

    Every gadget carries an assoc, so tagging all of them would put a number on
    every row and say nothing. It only carries information where the engine acts
    on it: the radio reset at 0x4A6A40 clears every toggle sharing an assoc, and
    GUI_SliderUpdate binds a scrollbar to the listbox with the same assoc. Those
    are the two groups worth showing.
    """
    by_assoc = {}
    for g in snap.get("gadgets") or []:
        by_assoc.setdefault(g.get("assoc"), []).append(g)

    groups = {}
    for assoc, members in by_assoc.items():
        if not assoc:
            continue
        toggles = [g for g in members if _ui_kind(g) in ("toggle", "cycle")]
        sliders = [g for g in members if g["type"] == "slider"]
        if len(toggles) > 1 or (sliders and len(members) > 1):
            groups[assoc] = members
    return groups


def _ui_screen(snap: dict) -> str:
    """The screen name without its extension — the engine reports "MAINMENU.GUI"."""
    name = snap.get("gui") or ""
    return name[:-4] if name.upper().endswith(".GUI") else name


def _ui_page(snap: dict):
    """Build menus are <UNIT><page>.GUI, so the screen name carries the page number.

    How many pages exist is not knowable at runtime — page n+1 lives in a .GUI file
    that is not loaded — so this reports the current page, never a total.
    """
    m = re.fullmatch(r"(.*?)(\d+)", _ui_screen(snap))
    if not m or m.group(1).upper().endswith("MAIN"):
        # The in-game stats screen is literally "%sMAIN2.GUI" — a fixed name that
        # happens to end in a digit, not a build page.
        return (None, None)
    return m.group(1), int(m.group(2))


def _ui_render(snap: dict, show_all: bool = False) -> str:
    head = f"gui {snap['gui']}  {snap['surface'][0]}x{snap['surface'][1]}"
    _, page = _ui_page(snap)
    if page is not None:
        head += f"   page {page}"
    under = snap.get("under") or []
    head += "   under: " + (", ".join(under) if under else "-")
    lines = [head]

    binds = [f"{k}={snap[k]}" for k in ("enter", "esc", "focus") if snap.get(k)]
    if binds:
        lines.append("  ".join(binds))

    rows = [g for g in snap["gadgets"] if show_all or g["type"] in UI_ACTIONABLE]
    groups = _ui_groups(snap)
    if rows:
        head = f"{'#':>3}  {'type':<8} {'name':<16} {'click':<11} {'state':<14} key"
        lines.append(head + ("  grp" if groups else ""))
        for g in rows:
            x, y = g["click"]
            grp = f"  {g['assoc']}" if g.get("assoc") in groups else ""
            lines.append(f"{g['i']:>3}  {_ui_kind(g):<8} {g['name']:<16} "
                         f"{f'{x},{y}':<11} {_ui_state(g):<14} "
                         f"{_ui_keyname(g.get('quickkey') or 0) or '':<3}{grp}")
    else:
        lines.append("(no interactive gadgets on this screen — try --all)")

    for g in snap["gadgets"]:
        if g["type"] != "listbox":
            continue
        if g.get("items") is None:
            lines.append(f"{g['name']}: items unknown — a picture list (attribs "
                         f"{g.get('attribs')}); its entries are GAF frames and "
                         "carry no text at all")
        else:
            lines.append(f"{g['name']}: " + _ui_item_line(g))

    if not show_all:
        seen = {}
        for g in snap["gadgets"]:
            if g["type"] == "label" and (g.get("text") or "").strip():
                seen[g["text"].strip()] = None
        if seen:
            lines.append("text: " + " / ".join(seen))
    return "\n".join(lines)


def _ui_item_line(g: dict, limit: int = 8) -> str:
    """One line of listbox items, marking the selected one. `show` prints them all."""
    items = g.get("items") or []
    sel = g.get("selected")
    shown = [f"{'*' if i == sel else ''}{i} {t}" for i, t in enumerate(items[:limit])]
    tail = f" … +{len(items) - limit} more" if len(items) > limit else ""
    return (" · ".join(shown) or "(empty)") + tail


def _ui_match(snap: dict, selector: str):
    """Selector -> matching gadgets. `NAME`, `type:NAME` or `#index`."""
    want, sep, name = selector.rpartition(":")
    gadgets = snap.get("gadgets") or []
    if name.startswith("#"):
        try:
            idx = int(name[1:])
        except ValueError:
            die(f"bad index selector {selector!r}")
        hits = [g for g in gadgets if g["i"] == idx]
    else:
        hits = [g for g in gadgets if g["name"].lower() == name.lower()]
    if sep and want:
        want = want.lower()
        hits = [g for g in hits if g["type"] == want or _ui_kind(g) == want]
    return hits


def _ui_item_selectable(g: dict, idx: int):
    """Why row `idx` cannot hold the selection, or None.

    A "&G" prefix makes a row a separator that the selection slides off
    (0x4A39EA): a select silently does nothing, which is exactly the failure
    worth naming. The per-item flags at +0xD6 only draw a row grey (0x4A1DFF,
    0x4A21FD): it can still be selected.
    """
    seps = g.get("separator") or []
    if idx < len(seps) and seps[idx]:
        return "a separator row, not a selectable item"

    return None


def _ui_item_index(g: dict, selector: str) -> int:
    """Which row of a listbox a selector names. Strict, like a gadget selector."""
    items = g.get("items") or []
    if selector.startswith("#"):
        try:
            idx = int(selector[1:])
        except ValueError:
            die(f"bad item index {selector!r}")
        if not 0 <= idx < len(items):
            die(f'{g["name"]} has {len(items)} items, so #{idx} does not exist')
        return idx

    hits = [i for i, t in enumerate(items) if t.strip().lower() == selector.lower()]
    if not hits:
        listing = ", ".join(f"#{i} {t}" for i, t in enumerate(items)) or "(empty)"
        die(f'no item "{selector}" in {g["name"]}. items: {listing}')
    if len(hits) > 1:
        die(f'item "{selector}" appears {len(hits)} times in {g["name"]} '
            f"({', '.join(f'#{i}' for i in hits)}) — use #index")
    return hits[0]


def _ui_row_click(g: dict, idx: int):
    """Where to click to hit row `idx`, or a reason it cannot be reached.

    The engine draws rows at a fixed pitch from the top of the gadget
    (`rect.y + 2 + k*pitch`, 0x4A1D50), so only the rows currently scrolled into
    view exist as click targets. Like `--page` for build menus, that is reported
    rather than worked around: a session that silently scrolls stops being
    reproducible.
    """
    pitch = g.get("rowpitch") or 0
    x, y, w, h = g["rect"]
    top = g.get("top") or 0

    if pitch <= 0:
        return None, (f'{g["name"]}: the engine\'s row pitch is not readable '
                      "(no itemheight and no GUI font), so a row cannot be placed")

    visible = max((h - 2) // pitch, 1)
    if not top <= idx < top + visible:
        return None, (f'item #{idx} of {g["name"]} is scrolled out of view '
                      f"(showing #{top}..#{min(top + visible, len(g.get('items') or [])) - 1}"
                      f" of {len(g.get('items') or [])})")

    # The hit box stops four pixels short of the bottom edge (0x4A3AE6), which
    # only bites the last row of a tightly packed list.
    cy = min(y + 2 + (idx - top) * pitch + pitch // 2, y + h - 5)
    return (x + w // 2, cy), None


def _ui_slider_pos(g: dict, value: int) -> int:
    """The knobpos that makes the engine read back `value`.

    The engine's own pair: GUI_SliderGetValue 0x45BA20 truncates
    pos*thick/(range-1), and its inverse GUI_SliderSetValue 0x45B9B0 rounds the
    other way. Mirroring the ceil is what makes a set land on the value asked
    for rather than one below it.
    """
    rng, thick = g.get("range") or 0, g.get("thick") or 0
    return -((-min(value, thick) * (rng - 1)) // thick)


def _ui_slider_drag(g: dict, want: int):
    """Grab point and release point for dragging the knob to `want`.

    The knob tracks the pointer one pixel per unit — knobpos becomes
    `knobpos_at_grab + (mouse_now - mouse_at_grab)` along the live axis
    (0x4A422C) — so the release point is just the grab point shifted by the
    difference. The press has to land *on the knob*: a press on the track is a
    different gesture entirely, worth one unit per frame toward the cursor.
    """
    x, y, w, h = g["rect"]
    pos = g.get("pos") or 0
    knob = g.get("knobsize") or 0
    delta = want - pos

    if g.get("horizontal"):
        # knob spans [x + pos + 1, + knobsize]  (0x4A2407)
        grab = (x + pos + 1 + knob // 2, y + h // 2)
        return grab, (grab[0] + delta, grab[1])

    # vertical knobs start two pixels in, not one (0x4A2438)
    grab = (x + w // 2, y + pos + 2 + knob // 2)
    return grab, (grab[0], grab[1] + delta)


def _ui_bound_list(snap: dict, slider: dict):
    """The listbox a scrollbar drives, or None if the slider carries its own value.

    GUI_SliderUpdate 0x4A3EF0 scans the panel for the id-2 gadget whose assoc
    byte matches the slider's; finding one makes the slider a slave of that
    list's scroll position, which it recomputes every frame. Dragging such a
    slider is pointless — the binder overwrites it.
    """
    for g in snap.get("gadgets") or []:
        if g["type"] == "listbox" and g.get("assoc") == slider.get("assoc"):
            return g
    return None


def _ui_wait_field_text(inst: Inst, before: dict, field: dict,
                        wanted: str, timeout: float, editing: bool = False):
    """Wait for the same field to acknowledge text; queued input is not an edit."""
    deadline = time.monotonic() + timeout
    got = None
    while True:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            return None if editing else got
        snap = _ui_snapshot(inst, timeout=remaining, soft=True)
        if snap is None:
            return None
        hits = _ui_match(snap, f'#{field["i"]}')
        if (snap.get("gui") != before.get("gui") or len(hits) != 1 or
                hits[0].get("name") != field.get("name") or
                hits[0].get("id") != field.get("id")):
            die(f'{field["name"]} changed while waiting for its text')
        got = hits[0].get("text")
        if got == wanted and (not editing or snap.get("edit_index") == field["i"]):
            return got


def _ui_resolve(inst: Inst, selector: str, timeout: float,
                wait: bool = True, actionable: bool = True):
    """Resolve one gadget, auto-waiting for it to appear and become actionable.

    Strict, like Playwright: an ambiguous selector is an error rather than a guess,
    and it fails immediately because waiting cannot resolve ambiguity.
    """
    deadline = time.time() + (timeout if wait else 0.0)
    while True:
        snap = _ui_snapshot(inst)
        hits = _ui_match(snap, selector)

        if len(hits) > 1:
            where = ", ".join(f"#{g['i']} {_ui_kind(g)}:{g['name']}" for g in hits)
            die(f"selector {selector!r} matched {len(hits)} gadgets ({where}) — "
                f"disambiguate with type:name or #index")

        if len(hits) == 1:
            why = _ui_blocked(hits[0]) if actionable else None
            if why is None:
                return snap, hits[0]
        else:
            why = "not present"

        if time.time() >= deadline:
            if not hits:
                present = ", ".join(g["name"] for g in snap["gadgets"]
                                    if g["type"] in UI_ACTIONABLE) or "(none)"
                die(f'no gadget "{selector}" on {snap["gui"]}. present: {present}')
            die(f'gadget "{selector}" on {snap["gui"]} is {why}')

        time.sleep(0.1)


# What a gadget can visibly become. Deliberately narrow: a full diff would fire
# on animating timers and clocks and call that a consequence of our click.
_SETTLE_FIELDS = ("stage", "pos", "selected", "text")


def _ui_group_change(before: dict, after: dict, g: dict):
    """A change in the gadget's own assoc group, described, or None.

    Clicking a scrollbar arrow moves the *slider*, and clicking one radio button
    clears *another* — neither shows up on the gadget that was clicked. The
    engine ties both to `assoc` (0x4A6A40, 0x4A3EF0), so that group is exactly
    the right place to look, and looking no wider keeps a ticking timer
    somewhere else on screen from being reported as our doing.
    """
    was = {b["i"]: b for b in before.get("gadgets") or []}

    for now in after.get("gadgets") or []:
        if now.get("assoc") != g.get("assoc") or now["i"] not in was:
            continue
        for f in _SETTLE_FIELDS:
            if f in now and now.get(f) != was[now["i"]].get(f):
                return (f"{_ui_label(now)} {f} "
                        f"{was[now['i']].get(f)} -> {now.get(f)}")
    return None


def _ui_settle(inst: Inst, before: dict, g: dict, timeout: float = UI_SETTLE):
    """Wait for an observable consequence of an action, and report which one.

    Three things count as confirmation, in the order they are worth trusting: the
    screen changed, the gadget's own stage changed, or the engine's UIChange_f
    names the gadget we aimed at. UIChange_f is transient and a snapshot can miss
    the frame that set it, so it is the fallback rather than the primary signal.
    """
    deadline = time.time() + timeout
    while True:
        snap = _ui_snapshot(inst)
        if snap.get("gui") != before.get("gui"):
            return snap, f"screen {before.get('gui')} -> {snap.get('gui')}"
        now = _ui_match(snap, g["name"])
        if len(now) == 1 and now[0].get("stage") != g.get("stage"):
            return snap, f"stage {g.get('stage')} -> {now[0].get('stage')}"
        moved = _ui_group_change(before, snap, g)
        if moved:
            return snap, moved
        if snap.get("uichange") == g["i"]:
            return snap, "engine confirmed"
        if time.time() >= deadline:
            return snap, None
        time.sleep(0.1)


def _ui_set_stage(inst: Inst, snap: dict, g: dict, target: int, device: bool = False) -> dict:
    """Cycle a toggle to `target` and return the gadget as it then reads.

    A toggle has no "set stage" call in the engine — it advances one stage per
    click — so this clicks it round, re-reading the gadget each time because the
    array is rebuilt on every snapshot.
    """
    stages = g.get("stages") or 0
    if stages < 2:
        die(f'{g["name"]} is not a toggle (stages={stages}) — use click')
    if not 0 <= target < stages:
        die(f'{g["name"]} has {stages} stages, so stage {target} does not exist')
    for _ in range(stages + 1):
        if g.get("stage") == target:
            return g
        snap, _how = _ui_click_gadget(inst, g, snap, device=device)
        hits = _ui_match(snap, g["name"])
        if len(hits) != 1:
            die(f'{g["name"]} vanished while cycling it')
        g = hits[0]
    die(f'{g["name"]} cycled through all {stages} stages without reaching {target}')


def _ui_set_slider(inst: Inst, snap: dict, g: dict, value: int):
    """Drag a value slider's knob until the engine reads back `value`.

    The gesture is the one the engine implements, spread over four batches
    because each has to land in a different frame: the capture happens on the
    frame the button-down message arrives, and the value only moves on the pump
    iterations after it. Posting the whole gesture in one batch would leave the
    engine looking at a released button and nothing would move.
    """
    bound = _ui_bound_list(snap, g)
    if bound:
        die(f'{g["name"]} is the scrollbar for {bound["name"]}, not a value — '
            f"the engine recomputes it from that list every frame. "
            f'Move the list instead: ui select {bound["name"]} <item>')

    if g.get("nomouse"):
        die(f'{g["name"]} ignores the mouse (attribs {g.get("attribs")})')

    rng, thick = g.get("range") or 0, g.get("thick") or 0
    if rng <= 1 or thick <= 0:
        die(f'{g["name"]} has range={rng} thick={thick}, which carries no value')
    if not 0 <= value <= thick:
        die(f'{g["name"]} runs 0..{thick} and {value} is outside it')

    want = _ui_slider_pos(g, value)
    grab, release = _ui_slider_drag(g, want)

    for tokens in (f"mouse:{grab[0]},{grab[1]}", "down:lbutton",
                   f"mouse:{release[0]},{release[1]}", "up:lbutton"):
        write_tokens(inst, tokens)
        time.sleep(0.35)

    after = _ui_snapshot(inst)
    hits = _ui_match(after, g["name"])
    now = hits[0] if len(hits) == 1 else {}
    got = now.get("value")

    human = (f"{g['name']} = {got}/{thick} (knob {g.get('pos')} -> {now.get('pos')})"
             + ("" if got == value else f" — asked for {value}"))
    return {"name": g["name"], "value": got, "wanted": value,
            "pos": now.get("pos"), "thick": thick}, human


def _ui_select_row(inst: Inst, before: dict, g: dict, idx: int,
                   timeout: float) -> dict:
    """Put the selection on row `idx`, scrolling to it if it is off screen.

    A visible row is one click. An off-screen one is reached with the arrow keys:
    they are the only mechanism that moves the selection by exactly one row per
    press (List_SelectPrev/Next 0x4A9830/0x4A99C0, which also drag `top` along
    when the selection would leave the view). The scroll arrows flanking the
    scrollbar move the knob one *pixel*, which is usually no rows at all, and the
    engine offers no page-jump — so counting arrow presses is the only honest way
    down a long list, and it is what a person holding the key does too.

    Progress is polled rather than counted: a "&G" separator swallows a press
    without moving, so a batch can land short but never long.
    """
    point, why = _ui_row_click(g, idx)

    if point:
        write_tokens(inst, f"pclick:{point[0]},{point[1]}")
        after, how = _ui_settle_item(inst, before, g, idx)
        return {"at": list(point), "steps": 0, "confirm": how,
                "gui": after.get("gui")}

    # Off screen: click the nearest visible row to take the keyboard focus
    # (0x4A3AFB sets it unconditionally on a click inside the box), then walk.
    top = g.get("top") or 0
    pitch = g.get("rowpitch") or 0
    visible = max((g["rect"][3] - 2) // pitch, 1) if pitch else 1
    anchor_row = top if idx < top else top + visible - 1
    point, why = _ui_row_click(g, anchor_row)
    if point is None:
        die(why)

    write_tokens(inst, f"pclick:{point[0]},{point[1]}")
    time.sleep(0.3)

    deadline = time.time() + max(timeout, 15.0)
    steps = 0
    seen = None
    # A batch that lands nowhere is not a wall. A rapid batch is partly dropped by design (see
    # below) and a game busy elsewhere can swallow one whole, so a single round of no progress
    # says nothing; a row the selection cannot pass stops every round. Three in a row is the
    # wall. MEASURED 2026-09-27: Total Mayhem's 106-row map list stopped at #35 on one run and
    # #59 on another, both of them a dropped batch reported as a separator.
    stalls = 0

    while True:
        snap = _ui_snapshot(inst)
        hits = _ui_match(snap, g["name"])
        if len(hits) != 1:
            die(f'{g["name"]} vanished while scrolling to #{idx}')
        sel = hits[0].get("selected")

        if sel == idx:
            return {"at": list(point), "steps": steps, "gui": snap.get("gui"),
                    "confirm": f"selection {g.get('selected')} -> {idx}"
                               + (f" in {steps} arrow presses" if steps else "")}

        if sel == seen:
            stalls += 1
            if stalls >= 3:
                nxt = sel + (1 if idx > sel else -1)
                seps = hits[0].get("separator") or []
                why = (f'#{nxt} is a "&G" separator row, which the arrow keys never stop on'
                       if 0 <= nxt < len(seps) and seps[nxt] else
                       'the game stopped taking the arrow keys')
                die(f'{g["name"]} stopped moving at #{sel} on the way to #{idx}, over three '
                    f'rounds — {why}')
        else:
            stalls = 0
        seen = sel

        if time.time() >= deadline:
            die(f'{g["name"]} reached #{sel} of #{idx} before the {timeout:g}s '
                "timeout — raise --timeout for a very long list")

        # Batched: a press can move one row or none, never more, so a batch
        # cannot overshoot. Re-reading between batches keeps it self-correcting —
        # which it needs to be, because a rapid batch does get partly dropped
        # (96 rows cost 171 presses live), so `steps` counts presses sent.
        n = min(abs(idx - sel), 8)
        write_tokens(inst, " ".join(["down" if idx > sel else "up"] * n))
        steps += n
        time.sleep(0.25)


def _ui_settle_item(inst: Inst, before: dict, g: dict, idx: int,
                    timeout: float = UI_SETTLE):
    """Wait for a listbox selection to land on `idx`, or for the screen to move on."""
    deadline = time.time() + timeout
    while True:
        snap = _ui_snapshot(inst)
        if snap.get("gui") != before.get("gui"):
            return snap, f"screen {before.get('gui')} -> {snap.get('gui')}"
        now = _ui_match(snap, g["name"])
        if len(now) == 1 and now[0].get("selected") == idx:
            was = g.get("selected")
            return snap, (f"selection {was} -> {idx}" if was != idx
                          else f"selection holds at {idx}")
        if time.time() >= deadline:
            return snap, None
        time.sleep(0.1)


def _ui_label_diff(before: dict, after: dict):
    """Label text present after an action and not before it — what a hover reveals."""
    def labels(snap):
        return [g["text"].strip() for g in snap.get("gadgets") or []
                if g["type"] == "label" and (g.get("text") or "").strip()]

    was = set(labels(before))
    return [t for t in dict.fromkeys(labels(after)) if t not in was]


def device_point(snap: dict, g: dict):
    """Where gadget g's click point is DRAWN, in client-area pixels: what the DLL says when the HUD
    floats over the battlefield (the gadget's `device`), otherwise the snapshot's viewport
    offset plus the point scaled by viewport/surface. TADR draws 1:1, so this is the identity
    wherever the viewport is the whole screen; it is computed from the snapshot rather than
    assumed, so a device click aims where the gadget is drawn and the DLL works back on its own."""
    if g.get("device"):
        return tuple(g["device"])
    gx, gy = g["click"]
    vx, vy, vw, vh = snap.get("viewport") or (0, 0, 0, 0)
    sw, sh = snap.get("surface") or (0, 0)
    if not (vw and vh and sw and sh):
        return None
    return (vx + int((gx + 0.5) * vw / sw), vy + int((gy + 0.5) * vh / sh))


def _ui_click_gadget(inst: Inst, g: dict, before: dict, settle: bool = True, device: bool = False):
    """Click a gadget. With `device` (`ui --device`) the click is aimed in CLIENT-AREA pixels, where
    the snapshot's viewport says the gadget is drawn, and the DLL works back to a game pixel.
    Every click of one `ui` call takes the same path, because a walk that mixes the two proves
    nothing about the pointer path."""
    x, y = g["click"]
    tok = f"pclick:{x},{y}"
    if device:
        d = device_point(before, g)
        if d is None:
            die("ui click --device: the snapshot carries no viewport "
                "(no frame yet) — cannot aim a device-space click")
        tok = f"dclick:{d[0]},{d[1]}"
    write_tokens(inst, tok)
    if not settle:
        return before, None
    return _ui_settle(inst, before, g)


def _ui_page_to(inst: Inst, snap: dict, page: int, device: bool = False):
    """Page a build menu to `page` by clicking its pager, then return the new snapshot.

    Page n+1's gadgets live in a .GUI file that is not loaded, so they cannot be
    seen from here — only walked to. The pager gadget is found by name; if the
    screen has no obvious one we say what we did see rather than clicking blind.
    """
    for _ in range(16):
        _, at = _ui_page(snap)
        if at == page:
            return snap
        if at is None:
            die(f'screen {snap["gui"]} is not a paged menu (no trailing page number)')
        want = "NEXT" if page > at else "PREV"
        pagers = [g for g in snap["gadgets"]
                  if want in g["name"].upper() and not _ui_blocked(g)]
        if not pagers:
            names = ", ".join(g["name"] for g in snap["gadgets"]
                              if g["type"] in UI_ACTIONABLE) or "(none)"
            die(f'no {want} pager on {snap["gui"]} (at page {at}, want {page}). '
                f"gadgets: {names}")
        snap, _ = _ui_click_gadget(inst, pagers[0], snap, device=device)
    die(f"gave up paging to {page}")


def cmd_ui(args):
    """Snapshot and drive the on-screen gadgets — menus, options, in-game panel."""
    inst = Inst(args.name)
    plat.require_running(inst)

    verb = (args.verb or "snapshot").lower()
    rest = list(args.rest)
    tmo = args.timeout

    device = args.device

    if verb in ("snapshot", "snap"):
        if rest:
            die(f"snapshot takes no arguments (did you mean: ui {args.name} show {rest[0]})")
        snap = _ui_snapshot(inst, tmo)
        out(snap, args.json, human=_ui_render(snap, args.all))
        return

    if verb == "show":
        if len(rest) != 1:
            die("usage: ui <name> show <selector>")
        snap, g = _ui_resolve(inst, rest[0], tmo, wait=args.wait, actionable=False)
        human = "\n".join(
            f"{k:<12} " + ("\n".join(f"{'':<12} #{i} {t}" for i, t in enumerate(v)).strip()
                            if k == "items" and v else str(v))
            for k, v in g.items())
        out({"gui": snap["gui"], "gadget": g}, args.json,
            human=f"gui {snap['gui']}\n{human}")
        return

    if verb == "wait":
        deadline = time.time() + tmo
        if args.gui:
            while True:
                snap = _ui_snapshot(inst)
                if _ui_screen(snap).lower() == _ui_screen({"gui": args.gui}).lower():
                    out(snap, args.json, human=f"gui {snap['gui']} is on top")
                    return
                if time.time() >= deadline:
                    die(f'timed out after {tmo:g}s waiting for gui "{args.gui}" '
                        f'(on top: {snap.get("gui")})')
                time.sleep(0.1)
        if len(rest) != 1:
            die("usage: ui <name> wait <selector> | ui <name> wait --gui <SCREEN>")
        snap, g = _ui_resolve(inst, rest[0], tmo, wait=True)
        out({"gui": snap["gui"], "gadget": g}, args.json,
            human=f"{g['name']} is actionable on {snap['gui']}")
        return

    if verb == "click":
        if len(rest) != 1:
            die("usage: ui <name> click <selector>")
        if args.page is not None:
            _ui_page_to(inst, _ui_snapshot(inst), args.page, device)
        before, g = _ui_resolve(inst, rest[0], tmo, wait=args.wait)
        after, how = _ui_click_gadget(inst, g, before, device=device)
        msg = f"clicked {_ui_label(g)} at {g['click'][0]},{g['click'][1]}"
        msg += f" — {how}" if how else " — delivered (no GUI-visible change)"
        out({"clicked": _ui_label(g), "at": g["click"], "confirm": how,
             "gui": after.get("gui")}, args.json, human=msg)
        return

    if verb in ("set", "check", "uncheck"):
        if verb == "set":
            if len(rest) != 2:
                die("usage: ui <name> set <selector> <stage|value>")
            selector, target = rest[0], int(rest[1])
        else:
            if len(rest) != 1:
                die(f"usage: ui <name> {verb} <selector>")
            selector, target = rest[0], 1 if verb == "check" else 0

        snap, g = _ui_resolve(inst, selector, tmo, wait=args.wait)

        if g["type"] == "slider":
            if verb != "set":
                die(f'{g["name"]} is a slider — use set <value>, not {verb}')
            data, human = _ui_set_slider(inst, snap, g, target)
            out(data, args.json, human=human)
            return

        g = _ui_set_stage(inst, snap, g, target, device)
        out({"name": g["name"], "stage": g.get("stage")}, args.json,
            human=f"{g['name']} = stage {g.get('stage')}")
        return

    if verb in ("fill", "type"):
        if len(rest) != 2:
            die(f"usage: ui <name> {verb} <selector> <text>")
        selector, text = rest[0], rest[1]
        tokens = _ui_text_tokens(text)
        snap, g = _ui_resolve(inst, selector, tmo, wait=args.wait)
        if g["type"] != "field":
            die(f'{g["name"]} is a {_ui_kind(g)}, not a text field')

        # The field's own limit is knowable before we type, so refuse rather than
        # deliver a silently truncated string and call it a fill.
        cap = g.get("maxchars") or 0
        if cap and len(text) > cap:
            die(f'{g["name"]} holds {cap} characters and {text!r} is {len(text)}')

        # Clicking an active editor resets its character ring. The snapshot's
        # edit index lets us keep that editor, or acknowledge a focus change
        # before sending text.
        if snap.get("edit_index") != g["i"]:
            _ui_click_gadget(inst, g, snap, settle=False, device=device)
            old = g.get("text") or ""
            got = _ui_wait_field_text(inst, snap, g, old, tmo,
                                      editing="edit_index" in snap)
            if got != old:
                die(f'{g["name"]} did not acknowledge focus: reads {got!r}')
        # End queues the editor's 0xF1 code; backspace produces WM_CHAR(8).
        # A click can position the caret inside the text. Each exact shortened
        # prefix acknowledges the edit at its end, before another batch is sent.
        remaining = g.get("text") or ""
        step = 4
        first = True
        while remaining:
            count = min(step, len(remaining))
            batch = " ".join(["backspace"] * count)
            write_tokens(inst, ("end " if first else "") + batch)
            first = False
            remaining = remaining[:-count]
            got = _ui_wait_field_text(inst, snap, g, remaining, tmo)
            if got != remaining:
                die(f'{g["name"]} did not acknowledge clearing: '
                    f'reads {got!r}, wanted {remaining!r}')
        # TA's character ring holds at most 29 queued entries. Its snapshot can
        # also run before posted WM_CHAR messages are edited. Four characters
        # followed by exact field acknowledgement bound the queue and establish
        # completion without treating a sleep as proof.
        got = _ui_wait_field_text(inst, snap, g, "", tmo) if not tokens else ""
        for offset in range(0, len(tokens), step):
            write_tokens(inst, " ".join(tokens[offset:offset + step]))
            wanted = text[:offset + step]
            got = _ui_wait_field_text(inst, snap, g, wanted, tmo)
            if got != wanted:
                break
        note = "" if got == text else (
            f" (field reads {got!r}; it did not acknowledge {text!r} "
            f"within {tmo:g}s — check focus and the field's character rules)")
        out({"name": g["name"], "text": got, "wanted": text}, args.json,
            human=f"filled {g['name']}{note}")
        return

    if verb == "select":
        if len(rest) != 2:
            die("usage: ui <name> select <listbox> <item|#index>")
        before, g = _ui_resolve(inst, rest[0], tmo, wait=args.wait)
        if g["type"] != "listbox":
            die(f'{g["name"]} is a {_ui_kind(g)}, not a list')
        if g.get("items") is None:
            die(f'{g["name"]} is a picture list (attribs {g.get("attribs")}): its '
                "entries carry no text, so there is nothing to select by name")

        idx = _ui_item_index(g, rest[1])
        blocked = _ui_item_selectable(g, idx)
        if blocked:
            die(f'#{idx} "{g["items"][idx]}" in {g["name"]} is {blocked}')

        text = g["items"][idx]
        data = _ui_select_row(inst, before, g, idx, tmo)
        msg = f'selected #{idx} "{text}" in {g["name"]}'
        msg += f" — {data['confirm']}" if data["confirm"] else \
               " — delivered (selection did not move)"
        out(dict(data, list=g["name"], index=idx, item=text), args.json, human=msg)
        return

    if verb == "hover":
        if len(rest) != 1:
            die("usage: ui <name> hover <selector>")
        before, g = _ui_resolve(inst, rest[0], tmo, wait=args.wait, actionable=False)
        x, y = g["click"]
        write_tokens(inst, f"pmove:{x},{y}")
        time.sleep(0.4)
        after = _ui_snapshot(inst)
        revealed = _ui_label_diff(before, after)
        msg = f"hovering {g['name']} at {x},{y}"
        msg += ("\nrevealed: " + " / ".join(revealed)) if revealed else \
               " — no label text changed"
        out({"hover": g["name"], "at": [x, y], "revealed": revealed}, args.json,
            human=msg)
        return

    if verb == "press":
        if len(rest) != 1:
            die("usage: ui <name> press <selector>")
        before, g = _ui_resolve(inst, rest[0], tmo, wait=args.wait)
        key = _ui_keyname(g.get("quickkey") or 0)
        if not key:
            die(f'{g["name"]} has no quickkey (quickkey={g.get("quickkey")}) — use click')
        write_tokens(inst, key)
        after, how = _ui_settle(inst, before, g)
        msg = f"pressed {key} for {g['name']}"
        msg += f" — {how}" if how else " — delivered (no GUI-visible change)"
        out({"pressed": key, "gadget": g["name"], "confirm": how,
             "gui": after.get("gui")}, args.json, human=msg)
        return

    die(f"unknown ui verb {verb!r} (snapshot show click set check uncheck "
        "select hover fill press wait)")


def _ui_text_tokens(text: str):
    """Text -> `tadr-cli keys` tokens, refusing what the input layer cannot type.

    Printable characters use `char:`, the WM_CHAR token. Space uses its key
    token because whitespace delimits the tokens. WM_CHAR carries no
    modifier state, so the text is typed exactly whatever keys are down.

    Which characters a field then keeps is TA's business, not ours: the
    save-name field accepts letters, digits, space and underscore and silently
    drops the rest, so `fill` reports what the field ended up holding.
    """
    tokens = []
    for ch in text:
        if ch == " ":
            tokens.append("space")
        elif ch.isascii() and ch.isprintable():
            tokens.append(f"char:{ch}")
        else:
            die(f"cannot type {ch!r}: the input layer carries printable ASCII only")
    return tokens


# The map list is not a memory table: it is a listbox on the skirmish map-select
# screen, so `maps` reads it through `ui` and puts the screen back where it found
# it. MAPNAMES is the gadget; SELMAP is the screen.
MAPS_GADGET = "MAPNAMES"
MAPS_ROUTE = ("SINGLE", "Skirmish", "SelectMap")


def _maps_listbox(snap: dict):
    for g in snap.get("gadgets", []):
        if g.get("name", "").upper() == MAPS_GADGET and g.get("items"):
            return g
    return None


def _maps_wait(inst: Inst, snap: dict, timeout: float):
    """Re-snapshot until the list is there.

    The screen push and the list's own fill are separate frames: a click that
    reports `-> SELMAP.GUI` can still be a frame ahead of the 99 names, and one
    snapshot taken right after it reads an empty screen.
    """
    deadline = time.time() + timeout
    while True:
        box = _maps_listbox(snap)
        if box or time.time() >= deadline:
            return snap, box
        time.sleep(0.1)
        snap = _ui_snapshot(inst)


def cmd_maps(args):
    """The map names this install offers, read off SELMAP's own list.

    Reads whatever screen is up first: if the list is already there, nothing is
    clicked at all. Otherwise it walks SINGLE -> Skirmish -> SelectMap and backs
    out the way it came, because a catalogue read must not leave an agent on a
    screen it did not ask for.
    """
    inst = Inst(args.name)
    plat.require_running(inst)
    snap = _ui_snapshot(inst)
    walked = []
    box = _maps_listbox(snap)
    if box is None and not args.no_walk:
        for step in MAPS_ROUTE:
            hits = _ui_match(snap, step)
            if not hits:
                die(f"maps: no {step!r} on {snap.get('gui')} — the map list is a "
                    f"listbox on the shell's map-select screen, so it can only be read "
                    f"from the menus (a fresh launch, before Start). Walk there "
                    f"yourself and pass --no-walk if you are somewhere else.")
            _ui_click_gadget(inst, hits[0], snap)
            walked.append(step)
            snap = _ui_snapshot(inst)
        snap, box = _maps_wait(inst, snap, args.timeout)
    if box is None:
        die(f"maps: no {MAPS_GADGET} list on {snap.get('gui')}")
    names = [i for i in box["items"] if i]
    found_on = snap.get("gui")
    for _ in walked:            # back out the way we came in
        esc = snap.get("esc")
        hits = _ui_match(snap, esc) if esc else []
        if not hits:
            break
        _ui_click_gadget(inst, hits[0], snap)
        snap = _ui_snapshot(inst)
    cat_merge(inst, "maps", names)
    out({"name": args.name, "maps": names, "count": len(names),
         "screen": found_on, "walked": walked,
         "cache": str(cat_path(inst))}, args.json,
        human="\n".join(names) or "no maps in the list")
