"""The driving verbs' command lines: `add_parsers(sub)` registers each on an argparse subparsers
object, its handler set as `func`, taking the parsed arguments (`args.name` is the instance).

Every verb takes `--json` after its own name.
"""

from . import catalog, observe, scenario, tokens, ui


def _verb(sub, name, fn, help_text, **kw):
    sp = sub.add_parser(name, help=help_text, **kw)
    sp.add_argument("--json", action="store_true", help="machine-readable output")
    sp.set_defaults(func=fn)
    return sp


def add_parsers(sub):
    """Register every driving verb on `sub`. Returns the subparser groups by verb,
    {"scenario": ...}, for verbs added beside apply, validate and expand."""
    k = _verb(sub, "keys", tokens.cmd_keys, "send key tokens (space, return, esc, ctrl+a, char:x ...)")
    k.add_argument("name")
    k.add_argument("tokens", nargs="+")

    cl = _verb(sub, "click", tokens.cmd_click, "click at game coordinates")
    cl.add_argument("name")
    cl.add_argument("x", type=int)
    cl.add_argument("y", type=int)
    cl.add_argument("--right", action="store_true", help="right click (orders)")
    cl.add_argument("--device", action="store_true",
                    help="x,y are CLIENT-AREA pixels: the DLL converts them as a hardware click's "
                         "(the game's own, except with the Minimalistic Left Sidebar)")

    wh = _verb(sub, "wheel", tokens.cmd_wheel, "turn the mouse wheel (scroll a list)")
    wh.add_argument("name")
    wh.add_argument("notches", type=int, help="+N scrolls a list up, -N down (3 rows a notch)")
    wh.add_argument("--at", type=int, nargs=2, metavar=("X", "Y"),
                    help="point here first: the wheel scrolls only over a list")

    od = _verb(sub, "order", scenario.cmd_order, "give units an order (no mouse, world coords)")
    od.add_argument("name")
    od.add_argument("cmd", help="move attack defend|guard repair patrol reclaim "
                               "capture load unload blast stop mobilebuild teleport "
                               "buildweapon")
    od.add_argument("target", nargs="*", metavar="TARGET",
                    help="pos <x> <y> (world units) | unit <engine_index> | "
                         "count <n>, for buildweapon | nothing, for stop")
    od.add_argument("--sel", action="store_true",
                    help="order every unit the player currently has selected")
    od.add_argument("--unit", type=int, metavar="IDX",
                    help="order one unit by its roster engine_index")
    od.add_argument("--expect", metavar="TYPE",
                    help="the unit type --unit should be, e.g. ARMCOM; the DLL "
                         "refuses the order if the index was recycled")
    od.add_argument("--expect-target", metavar="TYPE", dest="expect_target",
                    default="", help="the same guard for a `unit` target")

    e = _verb(sub, "eye", observe.cmd_eye, "hold the camera at a world position")
    e.add_argument("name")
    e.add_argument("x", type=int, nargs="?", default=0)
    e.add_argument("y", type=int, nargs="?", default=0)
    e.add_argument("--release", action="store_true")

    sd = _verb(sub, "shield", observe.cmd_shield, "input firewall: block the hardware keyboard/mouse")
    sd.add_argument("name")
    sd.add_argument("state", nargs="?", choices=["on", "off"],
                    help="omit to report the current state")

    pk = _verb(sub, "peek", observe.cmd_peek, "read game memory (e.g. '*0x511DE8+0x2C74:2')")
    pk.add_argument("name")
    pk.add_argument("specs", nargs="+", help="['*']<hex>['+'<hex>...][':'1|2|4|s<N>|x<N>]")

    sh = _verb(sub, "shot", observe.cmd_shot, "the engine's screen, from TADR's own Ctrl+F9 screenshot (PNG)")
    sh.add_argument("name")
    sh.add_argument("-o", "--output")

    cr = _verb(sub, "crash", observe.cmd_crash, "the last crash TA recorded")
    cr.add_argument("name")

    lg = _verb(sub, "log", observe.cmd_log, "tail tdrawlog.txt")
    lg.add_argument("name")
    lg.add_argument("-n", "--tail", type=int, default=40, help="lines (0 = all)")
    lg.add_argument("-g", "--grep")

    r = _verb(sub, "roster", observe.cmd_roster, "the live units + camera eye")
    r.add_argument("name")

    w = _verb(sub, "wait", observe.cmd_wait, "wait for a regex in a new line of tdrawlog.txt")
    w.add_argument("name")
    w.add_argument("pattern")
    w.add_argument("--timeout", type=float, default=120)

    u = _verb(sub, "ui", ui.cmd_ui, "snapshot and drive on-screen gadgets (menus, build panel)")
    u.add_argument("name")
    u.add_argument("verb", nargs="?", default="snapshot",
                   help="snapshot (default) | show | click | set | check | uncheck "
                        "| select | hover | fill | press | wait")
    u.add_argument("rest", nargs="*",
                   help="a gadget selector (NAME, type:NAME or #index), then a value "
                        "for set/fill or an item for select (text or #index)")
    u.add_argument("--all", action="store_true",
                   help="snapshot: include decorative gadgets (labels, pictures, surfaces)")
    u.add_argument("--gui", help="wait: wait for this screen to reach the top of the stack")
    u.add_argument("--page", type=int, help="click: walk a paged build menu to this page first")
    u.add_argument("--device", action="store_true",
                   help="click: aim in CLIENT-AREA pixels (where the gadget is DRAWN) and let "
                        "the DLL work back to a game pixel")
    u.add_argument("--timeout", type=float, default=ui.UI_TIMEOUT,
                   help=f"seconds to auto-wait for a gadget, and to scroll a long list "
                        f"to an off-screen row (default {ui.UI_TIMEOUT:g})")
    u.add_argument("--no-wait", dest="wait", action="store_false", default=True,
                   help="fail immediately instead of waiting for the gadget")

    for verb, fn, help_text in (
            ("units", catalog.cmd_units, "live unit catalogue (cached per instance)"),
            ("features", catalog.cmd_features, "live feature catalogue — where wreck names are")):
        cs = _verb(sub, verb, fn, help_text)
        cs.add_argument("name")
        cs.add_argument("--limit", type=int, default=40, help="rows to print (0 = all)")

    mp = _verb(sub, "maps", ui.cmd_maps, "map names, read off the skirmish map list")
    mp.add_argument("name")
    mp.add_argument("--no-walk", action="store_true",
                    help="read the current screen only; do not navigate to SELMAP")
    mp.add_argument("--timeout", type=float, default=ui.UI_TIMEOUT,
                    help="how long to wait for the list to fill after the walk")

    sw = _verb(sub, "switches", observe.cmd_switches,
               "read/set the engine switches (shootall, noshake, cheats ...)")
    sw.add_argument("name")
    sw.add_argument("flags", nargs="*",
                    help="name=on|off, repeatable; none = just report the current bits")

    sc = sub.add_parser("scenario", help="compile and apply JSON situation files")
    scv = sc.add_subparsers(dest="scenario_verb", required=True)
    for verb, fn, help_text in (
            ("validate", scenario.cmd_scenario_validate, "schema + catalogue checks, no game"),
            ("expand", scenario.cmd_scenario_expand, "the flat entity list, no game")):
        sp = _verb(scv, verb, fn, help_text)
        sp.add_argument("scenario", help="a name in the skill's scenarios/, or a path to a .json")
        sp.add_argument("--catalogue", help="a unit/feature/map list file to check names against")
        sp.add_argument("--instance", help="check names against this instance's cached "
                                           "catalogue (tadr-cli units/features/maps)")
        if verb == "expand":
            sp.add_argument("--wire", action="store_true",
                            help="print the compiled wire file the DLL will read")
    sca = _verb(scv, "apply", scenario.cmd_scenario_apply,
                "apply a situation to a game that is already running")
    sca.add_argument("name", help="the instance to mutate")
    sca.add_argument("scenario", help="a name in the skill's scenarios/, or a path to a .json")
    sca.add_argument("--catalogue", help="a unit/feature/map list file to check names against")
    sca.add_argument("--instance", help="check names against this instance's cached "
                                        "catalogue (default: the target's own)")
    return {"scenario": scv}
