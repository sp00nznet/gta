"""Read files from an Xbox disc image (XDVDFS), such as the user's own GTA III
Xbox disc. Written from the public description of the format (xboxdevwiki
"XDVDFS"); no game data is held here.

Layout, all little-endian, sectors of 2048 bytes:

  sector 32 (offset 0x10000): the volume descriptor
    +0x000  char[20]  "MICROSOFT*XBOX*MEDIA"
    +0x014  u32       root directory's first sector
    +0x018  u32       root directory's size in bytes
    +0x01C  u64       creation time (FILETIME)
    +0x7EC  char[20]  "MICROSOFT*XBOX*MEDIA" again

  a directory is a binary search tree of entries, each 4-byte aligned and
  never crossing a sector (the rest of a sector is padded with 0xFF):
    +0   u16  left child's offset in the directory, in 4-byte units (0 none)
    +2   u16  right child's offset, likewise
    +4   u32  start sector of the file or subdirectory
    +8   u32  size in bytes
    +12  u8   attributes (0x10 a directory)
    +13  u8   name length
    +14  name (that many bytes)
  The root of the tree is at offset 0. An empty directory has size 0 or a
  first entry whose left offset is 0xFFFF.

Only an image holding the game partition itself is read (as from
extract-xiso or a game-partition dump), not a full redump image with the
video partition in front.
"""

import os
import struct

__all__ = ["Disc"]

SECTOR = 2048
MAGIC = b"MICROSOFT*XBOX*MEDIA"
ATTR_DIR = 0x10


class Disc:
    """An XDVDFS image opened for reading. Paths use '/' (or '\\'), any case."""

    def __init__(self, path):
        self.path = str(path)
        self._f = open(self.path, "rb")
        try:
            self._size = os.fstat(self._f.fileno()).st_size
            vd = self._pread(32 * SECTOR, SECTOR) if self._size >= 33 * SECTOR else b""
            if len(vd) < SECTOR or vd[:20] != MAGIC or vd[0x7EC:0x800] != MAGIC:
                raise ValueError("not an Xbox XDVDFS image: %s" % self.path)
            root_sector, root_size = struct.unpack_from("<II", vd, 0x14)
            self._files = {}  # lower-case path -> (path, sector, size)
            self._dirs = {""}
            self._dir_sectors = {}  # sector -> path of every directory walked
            self._walk(root_sector, root_size, "", 0)
        except BaseException:
            self._f.close()
            raise

    # -- the image --------------------------------------------------------

    def close(self):
        self._f.close()

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        self.close()

    def _pread(self, offset, length):
        if offset < 0 or length < 0 or offset + length > self._size:
            raise ValueError("%s: read of %d bytes at offset %d is past the image's end (%d bytes)"
                             % (self.path, length, offset, self._size))
        self._f.seek(offset)
        data = self._f.read(length)
        if len(data) != length:
            raise ValueError("%s: short read of %d bytes at offset %d" % (self.path, length, offset))
        return data

    def _walk(self, sector, size, prefix, depth):
        if size == 0:
            return
        if depth > 64:
            raise ValueError("%s: directories nested too deep at %r" % (self.path, prefix))
        # A directory reached twice (a subdirectory pointing back at an
        # ancestor or a sibling) would make the walk branch without end.
        if sector in self._dir_sectors:
            raise ValueError("%s: directory %r at sector %d is already directory %r"
                             % (self.path, prefix or "/", sector, self._dir_sectors[sector] or "/"))
        self._dir_sectors[sector] = prefix
        d = self._pread(sector * SECTOR, size)
        seen = set()
        stack = [0]
        while stack:
            off = stack.pop()
            at = off * 4
            if at in seen:
                raise ValueError("%s: directory %r loops at entry offset %d" % (self.path, prefix or "/", at))
            seen.add(at)
            if at + 14 > len(d):
                raise ValueError("%s: directory %r entry at offset %d is past its end (%d bytes)"
                                 % (self.path, prefix or "/", at, len(d)))
            left, right, start, length, attr, nlen = struct.unpack_from("<HHIIBB", d, at)
            if left == 0xFFFF and at == 0:
                return  # an empty directory
            if at + 14 + nlen > len(d) or nlen == 0:
                raise ValueError("%s: directory %r entry at offset %d has a bad name"
                                 % (self.path, prefix or "/", at))
            name = d[at + 14:at + 14 + nlen].decode("latin-1")
            full = prefix + name
            if attr & ATTR_DIR:
                self._dirs.add(full.lower())
                self._walk(start, length, full + "/", depth + 1)
            else:
                self._files[full.lower()] = (full, start, length)
            if left:
                stack.append(left)
            if right:
                stack.append(right)

    # -- the files --------------------------------------------------------

    def list(self):
        """Every file as (path, size), sorted by path, ignoring case."""
        return sorted(((p, n) for p, _, n in self._files.values()), key=lambda e: e[0].lower())

    def _entry(self, path_in_disc):
        key = str(path_in_disc).replace("\\", "/").strip("/").lower()
        e = self._files.get(key)
        if e is None:
            if key in self._dirs:
                raise IsADirectoryError("%s: %s is a directory" % (self.path, path_in_disc))
            raise FileNotFoundError("%s: no file %s on the disc" % (self.path, path_in_disc))
        return e

    def size(self, path_in_disc):
        return self._entry(path_in_disc)[2]

    def read(self, path_in_disc):
        """The whole file's bytes."""
        _, sector, size = self._entry(path_in_disc)
        return self._pread(sector * SECTOR, size)

    def reader(self, path_in_disc):
        """A function (offset, length) -> bytes reading part of one file, for
        files too large to hold, such as models/gta3.img."""
        full, sector, size = self._entry(path_in_disc)
        base = sector * SECTOR

        def read_at(offset, length):
            if offset < 0 or length < 0 or offset + length > size:
                raise ValueError("%s: read of %d bytes at offset %d is past the end of %s (%d bytes)"
                                 % (self.path, length, offset, full, size))
            return self._pread(base + offset, length)

        return read_at
