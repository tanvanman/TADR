"""A PNG of 8-bit RGB rows, from the standard library alone (zlib)."""
import struct
import zlib
from pathlib import Path


def _chunk(kind: bytes, data: bytes) -> bytes:
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def write_png(path: Path, w: int, h: int, rgb: bytes):
    """`rgb`: h rows of w pixels, three bytes each, top row first."""
    stride = w * 3
    raw = b"".join(b"\0" + rgb[y * stride:(y + 1) * stride] for y in range(h))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n"
                           + _chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                           + _chunk(b"IDAT", zlib.compress(raw, 6))
                           + _chunk(b"IEND", b""))
