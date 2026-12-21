"""The input verbs, `keys`, `click` and `wheel`, and the token writer the other verbs drive with.

Every token goes to the pipe's `input` (core.send_input), which returns once the engine has
consumed every event the tokens make: a click's orders are issued and a key's handler has run, so
an effect written while the event is handled can be read straight after. A plain token's point is
the game's own, as the gadget tree and the roster give it; a device token's (`dclick:`, `dmove:`,
`dwheel:`, ...) is a pixel of the display. They differ only in a game with the Minimalistic Left Sidebar; the
DLL takes both and converts (PipeDriving.cpp, ParseToken and InputJob::Step).
"""
from .core import Inst, Pipe, out, send_input

# The DLL refuses a `wheel:` token of more than 64 notches (ParseToken), so a bigger turn is split
# rather than refused.
WHEEL_MAX = 64


def write_tokens(inst: Inst, tokens: str) -> int:
    """Send space-separated tokens and return once the engine has consumed them: the events sent,
    every one of them taken by the engine."""
    words = tokens.split()
    return send_input(Pipe(inst), words) if words else 0


def cmd_keys(args):
    events = write_tokens(Inst(args.name), " ".join(args.tokens))
    out({"name": args.name, "tokens": args.tokens, "events": events}, args.json,
        human=f"done: {' '.join(args.tokens)}")


def cmd_click(args):
    if args.device:
        verb = "drclick" if args.right else "dclick"
    else:
        verb = "prclick" if args.right else "pclick"
    token = f"{verb}:{args.x},{args.y}"
    events = write_tokens(Inst(args.name), token)
    out({"name": args.name, "token": token, "events": events}, args.json, human=f"done: {token}")


def cmd_wheel(args):
    """Turn the mouse wheel where the injected pointer is, or at --at.

    Over a list, its scrollbar or its arrows -- SELMAP's maps, any menu list -- each notch scrolls
    that list by the system's lines per notch (3), a positive count up, and the selection stays
    where it is. So a position is almost always what you want: without `--at` the notches land
    wherever the injected pointer happens to be.
    """
    tokens = []
    if args.at is not None:
        tokens.append(f"pmove:{args.at[0]},{args.at[1]}")
    n, step = abs(args.notches), (1 if args.notches >= 0 else -1)
    while n > 0:
        chunk = min(n, WHEEL_MAX)
        tokens.append(f"wheel:{step * chunk:+d}")
        n -= chunk
    events = write_tokens(Inst(args.name), " ".join(tokens))
    out({"name": args.name, "notches": args.notches, "at": args.at, "events": events}, args.json,
        human=f"done: {' '.join(tokens)}")
