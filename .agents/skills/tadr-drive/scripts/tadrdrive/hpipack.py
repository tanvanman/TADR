"""Write a Total Annihilation HAPI archive (.hpi, .ufo, .ccx, .gp3) from files.

    tree = {}
    insert(tree, "maps\\My Map.ota", ota_bytes)
    insert(tree, "maps\\My Map.tnt", tnt_bytes)
    Path("mymap.ufo").write_bytes(build(tree))

Files are stored as the engine's own SQSH chunks (64 KiB, chunk-level encryption, byte-sum checksum) because every
archive Cavedog shipped uses them, and a raw (compression 0) entry is not something the engine was ever asked to read.
The header key is 0 like retail rev31.gp3; a non-zero key gives the whole-file XOR the other shipped archives carry.
The whole directory (directory records, entry arrays, names, file records) comes first, then the file payloads, so
the header's directory size is exactly the byte count a reader must load to walk the tree. archive.HpiArchive reads
the result.

    header    "HAPI" | version 0x00010000 | directory size | header key | root directory offset
    dir rec   entry count | entries offset
    entry     name offset | data offset | flag   (9 bytes; flag 1 = sub-directory)
    file rec  payload offset | size | compression
    payload   u32 chunk sizes, then per chunk: "SQSH" v2 method enc1 csize dsize sum | body
    trailer   "Copyright 1997 Cavedog Entertainment" as the last 36 bytes
"""

import struct
import zlib

from .archive import HPI_CHUNK, HPI_MARKER, TRAILER_HEAD, TRAILER_TAIL

HEADER = 20
# OpenHAPIFile 0x4BDD70 compares the file's last 36 bytes with this string (any four year bytes) and refuses the file
# otherwise (DISASSEMBLED). It is read raw, so it goes after the obfuscated body, never through the XOR.
TRAILER = TRAILER_HEAD + b"1997" + TRAILER_TAIL


def lz77_store(piece: bytes) -> bytes:
    """A method-1 (LZSS, 4 KiB window) stream of literals only: tag byte 0x00 then eight literals, and a set tag bit
    with offset 0 to end. No compression, but a stream every method-1 decoder accepts."""
    out = bytearray()
    for i in range(0, len(piece), 8):
        group = piece[i:i + 8]
        if len(group) == 8:
            out.append(0x00)
            out += group
        else:
            out.append(0xFF << len(group) & 0xFF)     # literals, then a set bit
            out += group
            out += b"\x00\x00"                         # offset 0: the end of the stream
            return bytes(out)
    out += b"\x01\x00\x00"                            # the tag's first bit set: the end
    return bytes(out)


def pack_file(data: bytes, method: int = 1) -> bytes:
    """SQSH chunks as the shipped archives store them: method 1 (LZ77, what every Cavedog .ufo and .hpi uses) or 2
    (zlib, what rev31.gp3 uses); the body stored as ((plain ^ i) + i); the checksum the sum of the stored body."""
    pieces = [data[i:i + HPI_CHUNK] for i in range(0, len(data), HPI_CHUNK)] or [b""]
    blobs = []
    for piece in pieces:
        comp = lz77_store(piece) if method == 1 else zlib.compress(piece, 9)
        body = bytes(((b ^ i) + i) & 0xFF for i, b in enumerate(comp))
        head = struct.pack("<IBBBIII", 0x48535153, 2, method, 1, len(body), len(piece), sum(body) & 0xFFFFFFFF)
        blobs.append(head + body)
    table = struct.pack(f"<{len(blobs)}I", *[len(b) for b in blobs])
    return table + b"".join(blobs)


def obfuscate(data: bytes, header_key: int) -> bytes:
    """Everything after the 20-byte header encoded as the reader decodes it: plain = (offset ^ key ^ ~byte) & 0xFF,
    offsets absolute from the file's start."""
    if not header_key:
        return data
    key = (~((header_key * 4) | (header_key >> 6))) & 0xFF
    out = bytearray(data)
    for i in range(HEADER, len(out)):
        out[i] = (~(out[i] ^ i ^ key)) & 0xFF
    return bytes(out)


def insert(tree: dict, rel: str, data: bytes):
    """Put `data` at `rel` ("dir\\name" or "dir/name") in `tree`, making the directories on the way."""
    parts = rel.replace("\\", "/").strip("/").split("/")
    d = tree
    for p in parts[:-1]:
        d = d.setdefault(p, {})
    d[parts[-1]] = data


def build(tree: dict, header_key: int = 0, method: int = 1) -> bytes:
    """The archive of `tree`: {name: bytes | dict}, directories as dicts, files as bytes."""
    directory = bytearray()          # absolute offset = HEADER + position
    payloads = []                    # (file record's position in `directory`, packed data)

    def dalloc(b: bytes) -> int:
        off = HEADER + len(directory)
        directory.extend(b)
        return off

    def write_dir(d: dict) -> int:
        names = sorted(d, key=str.lower)
        rec = dalloc(b"\0" * 8)
        entries = dalloc(b"\0" * (9 * len(names)))
        packed = bytearray()
        for name in names:
            name_off = dalloc(name.encode("latin-1") + b"\0")
            child = d[name]
            if isinstance(child, dict):
                packed += struct.pack("<IIB", name_off, write_dir(child), 1)
            else:
                data = bytes(child)
                frec = dalloc(struct.pack("<IIB", 0, len(data), method))
                payloads.append((frec - HEADER, pack_file(data, method)))
                packed += struct.pack("<IIB", name_off, frec, 0)
        struct.pack_into("<II", directory, rec - HEADER, len(names), entries)
        directory[entries - HEADER:entries - HEADER + len(packed)] = packed
        return rec

    root = write_dir(tree)
    dir_size = HEADER + len(directory)
    body = bytearray()
    for frec_pos, data in payloads:
        struct.pack_into("<I", directory, frec_pos, dir_size + len(body))
        body += data
    header = HPI_MARKER + struct.pack("<IIII", 0x00010000, dir_size, header_key, root)
    return obfuscate(header + bytes(directory) + bytes(body), header_key) + TRAILER
