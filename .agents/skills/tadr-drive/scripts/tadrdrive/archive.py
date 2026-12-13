"""The game's files as the running engine finds them: a loose file first, then the first archive in mount order.

    with Vfs(game_folder) as vfs:                # or Vfs(game_folder, archive="ProTA.gp3") for a Patch Loader mod
        blob, where = vfs.open("maps\\Crossing Two Rivers.ota")    # None when nothing holds it

The archives are mapped until the Vfs closes, and Windows refuses to replace or delete a mapped file.

The rules are the engine's, DISASSEMBLED from retail TotalA.exe 3.1:

- **The mount list.** InitTAHPIAry 0x41D4C0 mounts four bare relative patterns from the game's folder, in this order:
  the executable's main-archive pattern (`"rev%s.GP3"` at 0x5028CC, formatted with `"31"` at 0x5028D8 on retail; a
  mod's executable renames it: `TAE%s.GP3`, `may%s.GP3`, `ProTA.gp3`, ...), then `*.CCX` (0x5028C4), `*.UFO`
  (0x5028BC) and `*.HPI` (0x5028B4). The pattern is read out of the executable at those addresses, so a mod's own
  archive mounts first here as it does in the game. Within one pattern the files mount in name order without case
  [INFERRED: the order FindFirstFile lists on NTFS]. The mounter 0x4BE0B0 skips a path already mounted, and
  OpenHAPIFile 0x4BDD70 refuses, silently, a file whose last 36 bytes are not `Copyright <year> Cavedog
  Entertainment` for any four year bytes: it copies "0000" (0x50390C) over the file's year before comparing with the
  template at 0x4FDBF0, which reads "Copyright 0000 ..." (0x4BDE72..0x4BDED4; the retail archives carry 1997 to 2000).
  The drive roots' `%c:\\*.hpi` are not mounted here: they are the CD's.
- **A Patch Loader mod** (its loader is the folder's DPLAYX.dll) writes its own pattern into the image from the
  loader's DllMain, before the engine runs, so the executable's file on disk still spells retail's. `archive=` names
  the pattern that image holds, in place of the one the file spells.
- **A path** opens loose first, relative to the game's folder as the engine's `fopen` (0x4E4990) takes it relative to
  the process's current directory, then from the first archive in mount order that holds it as a file (0x4BB2E0 walks
  the list from index 0 and stops at the first file entry, 0x4BB378). Names compare without case [INFERRED for
  0x4F8A70], and the path splits at `\\` only (0x4BB4EA); `/` is accepted here as a convenience.

The archive is the HAPI container shared by .hpi, .ccx, .ufo and .gp3: an optional whole-file XOR, a directory tree of
offsets, and per-file 64 KiB SQSH chunks that are LZ77 (LZSS, 4 KiB window) or zlib.
"""

import fnmatch
import mmap
import struct
import zlib
from pathlib import Path

EXE_NAME = "TotalA.exe"
VA_STR_ARCHIVE = 0x5028CC       # "rev%s.GP3" on retail: the first pattern InitTAHPIAry mounts (pushed at 0x41D4EC)
VA_STR_ARCHIVE_ARG = 0x5028D8   # "31", the argument it is formatted with (pushed at 0x41D4E0)
VA_STR_PATTERNS = (0x5028C4, 0x5028BC, 0x5028B4)    # "*.CCX", "*.UFO", "*.HPI": the second to fourth patterns
TRAILER_HEAD, TRAILER_TAIL = b"Copyright ", b" Cavedog Entertainment"   # a four-byte year between them
TRAILER_LEN = len(TRAILER_HEAD) + 4 + len(TRAILER_TAIL)

HPI_MARKER = b"HAPI"
HPI_CHUNK = 65536


class VfsError(Exception):
    pass


class HpiError(Exception):
    pass


# --------------------------------------------------------------------------- the executable's patterns

def _pe(blob: bytes):
    """(image base, [(vsize, vaddr, rsize, raddr)]) of a PE file."""
    if blob[:2] != b"MZ" or len(blob) < 0x40:
        raise VfsError("not a PE executable")
    pe = struct.unpack_from("<I", blob, 0x3C)[0]
    if pe + 24 > len(blob) or blob[pe:pe + 4] != b"PE\0\0":
        raise VfsError("no PE header")
    nsec, opt_size = struct.unpack_from("<H12xH", blob, pe + 6)
    opt = pe + 24
    if opt + opt_size > len(blob) or opt_size < 32:
        raise VfsError("PE optional header past the file")
    secs = []
    for i in range(nsec):
        sec = opt + opt_size + i * 40
        if sec + 40 > len(blob):
            break
        secs.append(struct.unpack_from("<IIII", blob, sec + 8))
    return struct.unpack_from("<I", blob, opt + 28)[0], secs


def exe_bytes(blob: bytes, va: int, n: int) -> bytes:
    """Up to `n` bytes of a PE image's file from virtual address `va`, through its section table: fewer where the
    section's raw data ends first. VfsError when no file byte holds `va`."""
    base, secs = _pe(blob)
    rva = va - base
    for vsize, vaddr, rsize, raddr in secs:
        if vaddr <= rva < vaddr + max(vsize, rsize):
            off = raddr + rva - vaddr
            end = min(len(blob), raddr + rsize)
            if raddr <= off < end:
                return blob[off:min(off + n, end)]
            break
    raise VfsError(f"0x{va:X} is in no section of the executable")


def exe_cstr(blob: bytes, va: int, limit: int = 64) -> str:
    """The NUL-terminated string at virtual address `va` of a PE image."""
    raw = exe_bytes(blob, va, limit)
    end = raw.find(b"\0")
    if end < 0:
        raise VfsError(f"no string end within {limit} bytes at 0x{va:X}")
    return raw[:end].decode("latin-1")


def first_pattern(fmt: str, arg: str) -> str:
    """InitTAHPIAry's first pattern as its sprintf 0x4E42B0 formats it, for the one format modelled: at most one `%s`,
    which becomes `arg`, and `%%`. Any other `%` is a VfsError."""
    out, i, used = [], 0, False
    while i < len(fmt):
        c = fmt[i]
        if c != "%":
            out.append(c)
            i += 1
            continue
        nxt = fmt[i + 1:i + 2]
        if nxt == "%":
            out.append("%")
        elif nxt == "s" and not used:
            out.append(arg)
            used = True
        else:
            raise VfsError(f"the first mount pattern {fmt!r} holds a format other than one %s")
        i += 2
    return "".join(out)


def mount_patterns(exe: bytes, first: str = None):
    """InitTAHPIAry's four patterns as the image spells them, the first formatted with its argument unless `first`
    names it."""
    if first is None:
        first = first_pattern(exe_cstr(exe, VA_STR_ARCHIVE), exe_cstr(exe, VA_STR_ARCHIVE_ARG))
    return [first] + [exe_cstr(exe, va) for va in VA_STR_PATTERNS]


# --------------------------------------------------------------------------- the HAPI reader

class HpiArchive:
    """One HAPI archive. `files` maps each lowercase "dir/name" to (offset, size, compression)."""

    def __init__(self, path: Path):
        self.path = Path(path)
        with open(self.path, "rb") as f:   # mapped, not read: a mod's archives run to hundreds of MB
            self.raw = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        try:
            if self.raw[:4] != HPI_MARKER:
                raise HpiError(f"{self.path.name}: not a HAPI archive")
            version, dir_size, header_key, start = struct.unpack_from("<4xIIII", self.raw, 0)
            if version == 0x4B4E4142:       # "BANK": a saved game, not an asset archive
                raise HpiError(f"{self.path.name}: saved-game bank, not assets")
            self.key = (~((header_key * 4) | (header_key >> 6)) & 0xFF) if header_key else 0
            self.files = {}
            self._read_dir(start, "")
        except BaseException:
            self.raw.close()                # a file refused is not left mapped
            raise

    def close(self):
        self.raw.close()

    def _bytes(self, offset: int, length: int) -> bytes:
        """The plain bytes at `offset`: with a header key every byte after the header is stored as
        ~(plain ^ offset ^ key), offsets absolute from the file's start."""
        chunk = self.raw[offset:offset + length]
        if not self.key:
            return chunk
        key = self.key
        return bytes(((offset + i) ^ key ^ (~b & 0xFF)) & 0xFF for i, b in enumerate(chunk))

    def _u32(self, offset: int) -> int:
        return struct.unpack("<I", self._bytes(offset, 4))[0]

    def _cstr(self, offset: int) -> str:
        end = offset
        while True:
            block = self._bytes(end, 64)
            if not block:
                break
            stop = block.find(b"\0")
            if stop >= 0:
                end += stop
                break
            end += len(block)
        return self._bytes(offset, end - offset).decode("latin-1")

    def _read_dir(self, offset: int, prefix: str):
        """A directory record is (entry count, entries offset); an entry is (name offset, data offset, flag), 9 bytes,
        flag 1 a sub-directory; a file record is (payload offset, size, compression)."""
        count = self._u32(offset)
        entries = self._u32(offset + 4)
        for i in range(count):
            base = entries + i * 9
            name_off, data_off = struct.unpack("<II", self._bytes(base, 8))
            flag = self._bytes(base + 8, 1)[0]
            path = f"{prefix}{self._cstr(name_off)}"
            if flag == 1:
                self._read_dir(data_off, path + "/")
            else:
                d_off, d_size, comp = struct.unpack("<IIB", self._bytes(data_off, 9))
                self.files[path.lower().replace("\\", "/")] = (d_off, d_size, comp)

    def read(self, name: str) -> bytes:
        entry = self.files.get(name.lower().replace("\\", "/"))
        if entry is None:
            raise HpiError(f"{self.path.name}: no such file {name!r}")
        offset, size, comp = entry
        if comp == 0:
            return self._bytes(offset, size)
        chunks = (size + HPI_CHUNK - 1) // HPI_CHUNK
        table = struct.unpack_from(f"<{chunks}I", self._bytes(offset, chunks * 4))
        pos = offset + chunks * 4
        parts = []
        for length in table:
            parts.append(_chunk(self._bytes(pos, length)))
            pos += length
        data = b"".join(parts)
        if len(data) != size:
            raise HpiError(f"{self.path.name}: {name} unpacked to {len(data)}, want {size}")
        return data


def _chunk(blob: bytes) -> bytes:
    """One SQSH chunk: "SQSH", version, method (1 LZ77, 2 zlib), encrypted, compressed size, plain size, checksum,
    then the body, stored as ((plain ^ i) + i) when encrypted."""
    marker, _version, method, encrypt, comp_size, dec_size, _sum = struct.unpack_from("<IBBBIII", blob, 0)
    if marker != 0x48535153:
        raise HpiError("bad SQSH chunk marker")
    body = blob[19:19 + comp_size]
    if encrypt:
        body = bytes(((b - i) ^ i) & 0xFF for i, b in enumerate(body))
    if method == 1:
        return lz77_decompress(body, dec_size)
    if method == 2:
        return zlib.decompress(body)
    raise HpiError(f"unknown chunk compression {method}")


def lz77_decompress(src: bytes, want: int) -> bytes:
    """LZSS with a 4 KiB window. Tag byte, LSB first: a clear bit is a literal byte, a set bit a two-byte
    back-reference (`offset = val >> 4`, `count = (val & 15) + 2`), and `offset == 0` ends the stream. The polarity is
    the archives': retail ARMPW.3DO decodes to its `01 00 00 00` version signature only this way."""
    window = bytearray(4096)
    wpos = 1
    out = bytearray()
    n = len(src)
    i = 0
    while i < n and len(out) < want:
        tag = src[i]
        i += 1
        for bit in range(8):
            if not tag & (1 << bit):
                if i >= n:
                    return bytes(out)
                byte = src[i]
                i += 1
                out.append(byte)
                window[wpos] = byte
                wpos = (wpos + 1) & 0xFFF
            else:
                if i + 1 >= n:
                    return bytes(out)
                val = src[i] | (src[i + 1] << 8)
                i += 2
                pos = val >> 4
                if pos == 0:
                    return bytes(out)
                for _ in range((val & 0x0F) + 2):
                    byte = window[pos]
                    out.append(byte)
                    window[wpos] = byte
                    pos = (pos + 1) & 0xFFF
                    wpos = (wpos + 1) & 0xFFF
            if len(out) >= want:
                return bytes(out)
    return bytes(out)


# --------------------------------------------------------------------------- the engine's lookup

def _key(path: str) -> str:
    return path.replace("\\", "/").lower().strip("/")


def _has_trailer(path: Path) -> bool:
    """OpenHAPIFile 0x4BDD70's test: the last 36 bytes are `Copyright <any four bytes> Cavedog Entertainment`."""
    try:
        with open(path, "rb") as f:
            f.seek(0, 2)
            if f.tell() < TRAILER_LEN:
                return False
            f.seek(-TRAILER_LEN, 2)
            tail = f.read()
            return tail.startswith(TRAILER_HEAD) and tail.endswith(TRAILER_TAIL)
    except OSError:
        return False


def loose_path(root: Path, path: str):
    """The file at `path` under `root`, each component matched without case as Windows matches it, or None."""
    cur = Path(root)
    parts = [p for p in _key(path).split("/") if p]
    for i, part in enumerate(parts):
        try:
            hit = next((c for c in cur.iterdir() if c.name.lower() == part), None)
        except OSError:
            return None
        if hit is None:
            return None
        if i < len(parts) - 1 and not hit.is_dir():
            return None
        cur = hit
    return cur if parts and cur.is_file() else None


class Vfs:
    """The archives of one game folder in the engine's mount order, and its loose files."""

    def __init__(self, root: Path, archive: str = None, exe: Path = None):
        """The patterns come from `exe`, else the folder's TotalA.exe; `archive` replaces the first one (a Patch
        Loader mod's archive, which its loader writes into the running image)."""
        self.root = Path(root)
        if not self.root.is_dir():
            raise VfsError(f"no game folder at {self.root}")
        exe = Path(exe) if exe else loose_path(self.root, EXE_NAME)
        if not exe or not exe.is_file():
            raise VfsError(f"no {EXE_NAME} in {self.root} to read the archive patterns from")
        self.patterns = mount_patterns(exe.read_bytes(), archive)
        self.archives = []                      # (file name, HpiArchive), in mount order
        try:
            self._mount()
        except BaseException:
            self.close()                        # what was mapped before the failure
            raise

    def _mount(self):
        mounted = set()
        names = sorted((p for p in self.root.iterdir() if p.is_file()), key=lambda p: p.name.lower())
        for pattern in self.patterns:
            for path in names:
                if not fnmatch.fnmatch(path.name.lower(), pattern.lower()):
                    continue
                full = str(path.resolve()).lower()
                if full in mounted or not _has_trailer(path):
                    continue
                try:
                    arc = HpiArchive(path)
                except (HpiError, struct.error, IndexError):
                    continue
                mounted.add(full)
                self.archives.append((path.name, arc))

    def close(self):
        """Unmap every archive: Windows refuses to replace or delete a file while it is mapped."""
        for _, arc in self.archives:
            arc.close()
        self.archives = []

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def names(self, folder: str) -> set:
        """The files directly in `folder`, loose or in any archive, as lower-case paths `open` takes."""
        top = _key(folder)
        d = loose_path(self.root, folder)
        found = {f"{top}/{p.name.lower()}" for p in (d.iterdir() if d and d.is_dir() else ()) if p.is_file()}
        for _, arc in self.archives:
            found.update(k for k in arc.files if k.rpartition("/")[0] == top)
        return found

    def open(self, path: str):
        """(bytes, where) for `path` by the engine's precedence, `where` being "loose" or the archive's file name; None
        when nothing holds it."""
        loose = loose_path(self.root, path)
        if loose:
            return loose.read_bytes(), "loose"
        key = _key(path)
        for name, arc in self.archives:
            if key in arc.files:
                return arc.read(key), name
        return None
