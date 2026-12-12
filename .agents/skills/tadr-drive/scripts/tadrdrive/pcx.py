"""Reads the 8-bit PCX TADR writes for a screenshot (PCX.CPP, PCX::Save): a 128-byte header, each
row run-length coded over `bytes_per_line` bytes, then 0x0C and a 256-colour RGB palette."""
import struct
from pathlib import Path

HEADER = 128
PALETTE = 769


def read_pcx(path: Path) -> "tuple[int, int, bytes]":
    """(width, height, RGB bytes) of an 8-bit, one-plane, run-length coded PCX."""
    data = Path(path).read_bytes()
    if len(data) < HEADER + PALETTE or data[0] != 10 or data[2] != 1 or data[3] != 8 or data[65] != 1:
        raise ValueError(f"{path}: not an 8-bit run-length PCX")
    xmin, ymin, xmax, ymax = struct.unpack_from("<4h", data, 4)
    pitch = struct.unpack_from("<h", data, 66)[0]
    w, h = xmax - xmin + 1, ymax - ymin + 1
    if w <= 0 or h <= 0 or pitch < w or data[-PALETTE] != 0x0C:
        raise ValueError(f"{path}: a PCX header or palette this reader does not know")
    palette = data[-PALETTE + 1:]
    need, rows, i, end = pitch * h, bytearray(), HEADER, len(data) - PALETTE
    while len(rows) < need and i < end:
        b = data[i]
        i += 1
        if b >= 0xC0:
            if i >= end:
                break
            rows += bytes([data[i]]) * (b & 0x3F)
            i += 1
        else:
            rows.append(b)
    if len(rows) < need:
        raise ValueError(f"{path}: the picture ends after {len(rows)} of {need} bytes")
    pixels = bytes(rows[:need]) if pitch == w else b"".join(rows[y * pitch: y * pitch + w] for y in range(h))
    rgb = bytearray(w * h * 3)
    for ch in range(3):
        rgb[ch::3] = pixels.translate(bytes(palette[ch::3]))
    return w, h, bytes(rgb)
