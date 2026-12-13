"""tadr-cli -- launch and drive TADR games through TADR's debug pipe (SKILL.md is the manual).

    tadr-cli create NAME --game <folder you play TADR from> [--mod M] [--tadr CHECKOUT] [--dll PATH]
    tadr-cli build --config prota                    # the TADR_DEBUG_PIPE build of tdraw.dll
    tadr-cli launch NAME [--headless] [--map M] [--player N:ctl[:side...]]... [--res WxH]
    tadr-cli skirmish NAME [--mapping mapped] [--los permanent] ...
    tadr-cli scenario play NAME SCENARIO             # a scenario from the start (TADR's map spawn)
    tadr-cli scenario apply NAME SCENARIO            # a situation applied to the game running
    tadr-cli keys|click|wheel|ui|units|features|maps|roster|peek|eye|shield|switches|order NAME ...
    tadr-cli mp start HOST JOIN... [--map M] | mp check HOST   # a network game, and whether its peers agree
    tadr-cli shot NAME -o out.png | wait NAME REGEX | log NAME | crash NAME | pipe NAME COMMAND...
    tadr-cli status NAME | ls | quit NAME | stop NAME | rm NAME
"""
import argparse
import functools
import sys

from .core import CONFIGS, MODS, WINDOWS
from .scenario import SCN_MAX_LIMIT
from . import instance as ins
from . import netgame, verbs


def _game_opts(p, sound=True):
    """The options every way of starting a game takes: launch, scenario play and mp start."""
    p.add_argument("--headless", action="store_true", help="on a private Xvfb display (Linux)")
    p.add_argument("--speed", type=int, choices=range(-10, 11), metavar="-10..10",
                   help="game speed, as the game shows it (registry gamespeed = speed + 10)")
    if sound:
        p.add_argument("--sound", action="store_true",
                       help="sound through the speakers (Linux; off by default, a null device)")


def _unit_limit(p, help_text):
    p.add_argument("--unit-limit", type=int, choices=range(20, SCN_MAX_LIMIT + 1),
                   metavar=f"20..{SCN_MAX_LIMIT}", help=help_text)


@functools.cache
def build_parser():
    p = argparse.ArgumentParser(prog="tadr-cli", description=__doc__,
                                formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="verb", required=True, metavar="VERB")

    c = sub.add_parser("create", help="a game folder of the instance's own, with the pipe build of TADR in it")
    c.add_argument("name")
    c.add_argument("--game", help="the folder you play TADR (or the mod) from "
                                  "(default: local.json's \"games\" entry for --mod)")
    c.add_argument("--mod", choices=sorted(MODS), help="the game the folder holds (default: from its files)")
    c.add_argument("--tadr", help="a TADR checkout (default: the one holding this skill)")
    c.add_argument("--config", help="the config the DLL is built with (default: the mod's)")
    c.add_argument("--dll", help="tdraw.dll to run (default: the checkout's <config>-tadr_debug_pipe build)")
    c.add_argument("--recorder", help="the recorder DLL (default: the checkout's src/Recorder/dist/<config>/)")
    if not WINDOWS:
        c.add_argument("--relay", help="tadrpipe.exe (default: the checkout's Release/tadrpipe build)")
    c.add_argument("--res", type=ins.res_type, metavar="WxH",
                   help="the game's resolution, written at each launch (Linux default 1024x768; "
                        "Windows default: leave the registry's)")
    c.add_argument("--force", action="store_true", help="make the folder again (a Wine prefix is kept)")
    c.add_argument("--json", action="store_true")
    c.set_defaults(func=ins.cmd_create, relay=None)

    b = sub.add_parser("build", help="build the TADR_DEBUG_PIPE tdraw.dll (and, on Linux, the relay)")
    b.add_argument("--config", required=True, choices=CONFIGS + ["all"])
    b.add_argument("--tadr", help="a TADR checkout (default: the one holding this skill)")
    b.set_defaults(func=ins.cmd_build)

    l = sub.add_parser("launch", help="start the game and its pipe broker")
    l.add_argument("name")
    _game_opts(l)
    l.add_argument("--dll", help="run this tdraw.dll from now on")
    l.add_argument("--map", help="the skirmish map (registry SkirmishMap)")
    l.add_argument("--player", action="append", metavar="N:ctl[:side[:color[:metal[:energy[:ally]]]]]",
                   help="a skirmish seat (controller 0 off, 1 human, 2 AI; ally 5 = none); repeatable")
    l.add_argument("--res", type=ins.res_type, metavar="WxH", help="the game's resolution, kept by the instance")
    _unit_limit(l, "[Preferences] UnitLimit in the mod's options file, kept by the instance")
    l.add_argument("--intro", action="store_true", help="play the intro movie (off by default)")
    l.add_argument("--arg", action="append", default=[], metavar="SWITCH",
                   help="a TotalA.exe command-line switch, passed through (repeatable: --arg=-t --arg=120)")
    l.add_argument("--timeout", type=float, default=120, help="seconds for the pipe to come up")
    l.add_argument("--shield", action=argparse.BooleanOptionalAction, default=True,
                   help="ignore the real keyboard and mouse: only the pipe drives the game (default on)")
    l.add_argument("--json", action="store_true")
    l.set_defaults(func=ins.cmd_launch)

    k = sub.add_parser("_broker")
    k.add_argument("name")
    k.set_defaults(func=ins.cmd_broker)

    s = sub.add_parser("skirmish", help="from the main menu into the skirmish, its toggles set and read back")
    s.add_argument("name")
    s.add_argument("--timeout", type=float, default=120)
    for key, (label, stages) in ins.TOGGLES.items():
        s.add_argument(f"--{key}", choices=stages, help=f"the SKIRMISH screen's {label} toggle")
    s.set_defaults(func=ins.cmd_skirmish)

    groups = verbs.add_parsers(sub)

    n = groups["scenario"].add_parser("play", help="a scenario from the start: its units through TADR's map spawn")
    n.add_argument("name")
    n.add_argument("scenario", help="a scenario file, or a name in the skill's scenarios/")
    n.add_argument("--map-archive", help="an archive holding the scenario's map, put in the game folder first")
    _game_opts(n)
    n.add_argument("--timeout", type=float, default=900, help="seconds from launch to in game")
    n.set_defaults(func=ins.cmd_scenario_play)

    mp = sub.add_parser("mp", help="network games: instances in one game, and whether they agree")
    mpv = mp.add_subparsers(dest="mp_verb", required=True)
    ms = mpv.add_parser("start", help="launch the peers and walk them through the lobby into one game")
    ms.add_argument("host")
    ms.add_argument("join", nargs="+", help="the joiners, in the order they join (one to nine)")
    ms.add_argument("--map", help="the map, chosen in the battle room (default: the room's)")
    ms.add_argument("--allies", action="store_true", help="every player allied to every other")
    _game_opts(ms, sound=False)
    _unit_limit(ms, "[Preferences] UnitLimit, on every peer")
    ms.add_argument("--timeout", type=float, default=120, help="seconds from START to units on every peer")
    ms.add_argument("--json", action="store_true")
    ms.set_defaults(func=netgame.cmd_mp_start)
    mc = mpv.add_parser("check", help="pause, read every peer's units, judge whether they agree (exit 1 if not)")
    mc.add_argument("host")
    mc.add_argument("join", nargs="*", help="the joiners (default: the game tadr-cli mp start made)")
    mc.add_argument("--tol", type=float, default=256.0,
                    help="world units a copy may stand from its owner's (default 256)")
    mc.add_argument("--deaths", type=int, default=32,
                    help="units gone on their owner and alive elsewhere that are allowed (default 32)")
    mc.add_argument("--json", action="store_true")
    mc.set_defaults(func=netgame.cmd_mp_check)

    q = sub.add_parser("pipe", help="send one debug-pipe command, print its reply")
    q.add_argument("name")
    q.add_argument("command", nargs="+")
    q.set_defaults(func=ins.cmd_pipe)

    t = sub.add_parser("status", help="running, pipe up, TAProgress (3 is in game)")
    t.add_argument("name")
    t.set_defaults(func=ins.cmd_status)

    x = sub.add_parser("ls", help="the instances")
    x.add_argument("--json", action="store_true")
    x.set_defaults(func=ins.cmd_ls)

    x = sub.add_parser("quit", help="end the game cleanly (exit_game), so every module's Shutdown() logs")
    x.add_argument("name")
    x.add_argument("--timeout", type=float, default=30)
    x.set_defaults(func=ins.cmd_quit)

    x = sub.add_parser("stop", help="kill the game, its broker and its display")
    x.add_argument("name")
    x.set_defaults(func=ins.cmd_stop)

    x = sub.add_parser("firewall", help="Windows: a firewall rule per instance, so a network game does not "
                                        "make Windows ask (needs administrator rights)")
    x.add_argument("names", nargs="+", metavar="name")
    x.add_argument("--remove", action="store_true", help="remove the instances' rules instead")
    x.set_defaults(func=ins.cmd_firewall)

    x = sub.add_parser("rm", help="remove the instance")
    x.add_argument("name")
    x.add_argument("--force", action="store_true", help="stop it first if it runs")
    x.set_defaults(func=ins.cmd_rm)
    return p


def run_verb(*argv, **extra):
    """One verb run in this process, from the words a person would type after `tadr-cli`; `extra`
    sets what no command line can carry (launch's `hold_fds`)."""
    a = build_parser().parse_args([str(x) for x in argv])
    vars(a).update(extra)
    return a.func(a)


def main(argv=None):
    a = build_parser().parse_args(argv)
    return a.func(a) or 0


if __name__ == "__main__":
    sys.exit(main())
