#!/usr/bin/env python3
"""Fuzz the handling of network messages in a running game. Run by hand; not part of CI.

Two instances play one game (tadr-cli mp). The joiner's tdraw.dll, a build with TADR_DEBUG_PIPE and
TADR_NET_FUZZ, queues altered copies of the messages it receives (NetFuzz.cpp); nothing altered is sent.

    net_fuzz.py --game <folder you play from>      the first time: it makes the two instances
    net_fuzz.py --codes 0A,0D,2C --seed 7
    net_fuzz.py ... --guards 0       the control: the same seed on the engine without the guards

How to make that build: docs/testing.md, "Building for the game tests".

With --lobby the battle room's messages are altered. An altered room may refuse to start; the run then
passes once the room has handled its --count messages.

A run passes when all --count messages were handled, or a commander's death ended the match, no heap is
damaged, and the game still answers.
It fails on a crash, a freeze or a damaged heap, and prints the last messages and the crash's place.
Exit code: 0 passed, 1 failed, 2 could not run.
"""
import argparse, pathlib, re, sys, time

from game_instances import GUARD_ACTED, HEADLESS, CannotRun, Games, add_arguments, names

HERE = pathlib.Path(__file__).resolve().parent
UNITS = "09,0A,0B,0C,0D,0F,10,11,12,13,14"


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    add_arguments(p)
    p.add_argument("--codes", default=UNITS + ",2C", help="messages altered in play, hex; 102 and 103 are DirectPlay's own, "
                   "533 a shot of weapon 4 or later (only a build with EXTRA_WEAPONS_ENABLE 1 reads it)")
    p.add_argument("--lobby", default="", help="messages altered in the battle room")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--guards", type=int, choices=(0, 1), default=1)
    p.add_argument("--count", type=int, default=5000)
    p.add_argument("--burst", type=int, default=2, help="altered messages for each real one")
    p.add_argument("--bad", type=int, default=60, help="percent of messages with a value past its limit")
    p.add_argument("--timeout", type=int, default=90, help="seconds of play")
    p.add_argument("--keep", action="store_true", help="leave the games open when the run fails, for a debugger")
    a = p.parse_args()
    host, join = names(2, fuzz=True)
    games = Games(a.cli, a.game, fuzz=True)
    cli = games.cli
    try:
        games.ready((host, join))
    except CannotRun as e:
        print(f"could not run: {e}")
        return 2
    game = games.folder(join)
    log = game / "netfuzz.log"
    go = game / "netfuzz.go"
    for f in (log, go):             # launch removes the last run's ErrorLog.txt
        f.unlink(missing_ok=True)
    (game / "netfuzz.txt").write_text(
        f"seed={a.seed}\nguards={a.guards}\nburst={a.burst}\ncount={a.count}\nbad={a.bad}\ncodes={a.codes}\nlobby={a.lobby}\n")

    def lines():
        return log.read_text(errors="replace").splitlines() if log.exists() else []

    verdict, why = "FAILED", ""
    try:
        try:
            cli("mp", "start", host, join, "--map", "Two Continents", *HEADLESS)
            for name in (host, join):
                cli("scenario", "apply", name, HERE / "net_fuzz.json")
            go.touch()
        except RuntimeError as e:
            if len(lines()) < 2:
                print(f"could not run: {e}")
                return 2
            # An altered room may well refuse to start: with --lobby it is the room that is tested.
            if a.lobby and any(t.startswith("DONE") for t in lines()) and not any(t.startswith(("HEAP", "FROZEN")) for t in lines()) \
                    and not games.crashed(join):
                verdict, why = "passed", "all messages handled in the battle room, which then would not start"
            else:
                why = f"the game ended before play: {e}"
        end, last, still = time.time() + a.timeout, -1, time.time()
        while not why:
            text = lines()
            if any(t.startswith("HEAP") for t in text):
                why = next(t for t in text if t.startswith("HEAP"))
            elif ended := next((t for t in text if t.startswith("ENDED")), None):
                # An altered shot can kill a commander, as an honest one can, and that ends the match
                time.sleep(3)
                alive = "OK" in cli("pipe", join, "get_game_time", check=False) and not games.crashed(join)
                verdict = "passed" if alive and "dead" in ended else "FAILED"
                why = "the match " + ended.lower() + ("" if alive else "; the game stopped answering")
            elif any(t.startswith("FROZEN") for t in text):
                time.sleep(3)
                why = "the game is frozen; the host is " + ("running" if '"running": true' in cli("status", host, check=False) else "GONE")
            elif '"running": true' not in cli("status", join, check=False):
                why = "the game ended"
            elif any(t.startswith("DONE") for t in text):
                time.sleep(3)
                alive = "OK" in cli("pipe", join, "get_game_time", check=False)
                verdict, why = ("passed", "all messages handled") if alive else ("FAILED", "the game stopped answering")
            elif len(text) != last:
                last, still = len(text), time.time()
            elif time.time() - still > 20:
                alive = "OK" in cli("pipe", join, "get_game_time", check=False)
                why = "no more messages" if alive else "the game stopped answering"
            if not why and time.time() > end:
                verdict, why = "passed", f"time is up after {len(text) - 1} messages"
            time.sleep(1)
    finally:
        if not (a.keep and verdict == "FAILED"):
            games.stop((join, host))
        (game / "netfuzz.txt").unlink(missing_ok=True)
        go.unlink(missing_ok=True)

    print(f"{verdict}: seed {a.seed}, guards {'on' if a.guards else 'OFF'}, codes {a.codes}, {max(len(lines()) - 1, 0)} messages: {why}")
    if verdict == "FAILED":
        print("last messages:", *[t for t in lines() if not t.startswith("FROZEN")][-4:], sep="\n  ")
        for t in lines():
            if t.startswith("FROZEN"):
                print(t)
    found = re.findall(r"=====\s*(CRASH.*?)\s*=====|(Faulting (?:read|write).*)", games.errors(join))
    if found:
        print("crash report:", *dict.fromkeys(x or y for x, y in found[:6]), sep="\n  ")
    acted = [t for t in games.log(join) if GUARD_ACTED.search(t) or "first-chance AV #" in t]
    print(f"guards' log ({len(acted)}):", *acted[:14], sep="\n  ")
    return 0 if verdict == "passed" else 1


if __name__ == "__main__":
    sys.exit(main())
