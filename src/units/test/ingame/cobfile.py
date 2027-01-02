"""A COB file: read one for its piece and script names, write one from compiled code."""
import struct

HEADER = 44                 # eleven words: tamem.h, CobHeader


def parse(blob: bytes) -> dict:
    version, scripts, pieces, words, statics, _sounds, index, names, piece_names, code, _ = struct.unpack_from("<11I", blob, 0)

    def text(at):
        return blob[at:blob.index(b"\0", at)].decode("latin-1")

    return {
        "version": version,
        "statics": statics,
        "names": [text(o) for o in struct.unpack_from(f"<{scripts}I", blob, names)],
        "pieces": [text(o) for o in struct.unpack_from(f"<{pieces}I", blob, piece_names)],
        "starts": list(struct.unpack_from(f"<{scripts}I", blob, index)),
        "code": list(struct.unpack_from(f"<{words}I", blob, code)),
    }


def pack(scripts: list, pieces: list, statics: int) -> bytes:
    """scripts: (name, words) in the file's order, each script's jumps already counted from the
    code's first word. The layout is Scriptor's: header, code, entry points, script names, piece
    names, then the strings."""
    code, starts = [], []
    for _, words in scripts:
        starts.append(len(code))
        code += words
    index = HEADER + 4 * len(code)
    names = index + 4 * len(scripts)
    piece_names = names + 4 * len(scripts)
    strings = piece_names + 4 * len(pieces)
    offsets, pool = [], b""
    for word in [name for name, _ in scripts] + list(pieces):
        offsets.append(strings + len(pool))
        pool += word.encode("latin-1") + b"\0"
    out = struct.pack("<11I", 4, len(scripts), len(pieces), len(code), statics, 0, index, names, piece_names, HEADER, strings)
    out += struct.pack(f"<{len(code)}I", *[w & 0xFFFFFFFF for w in code])
    out += struct.pack(f"<{len(starts)}I", *starts)
    out += struct.pack(f"<{len(offsets)}I", *offsets)
    return out + pool
