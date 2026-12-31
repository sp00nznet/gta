"""GTA III's IMG archive (models/gta3.dir + models/gta3.img) and the Xbox
release's compressed entries.

The archive (GTAMods / grandtheftwiki "IMG archive", version 1): the .dir
file is a list of 32-byte entries, little-endian,
    +0   u32       offset in the .img, in 2048-byte sectors
    +4   u32       size, in 2048-byte sectors
    +8   char[24]  name, NUL-padded
and the .img holds the entries' bytes.

The Xbox container. On the Xbox disc every DFF and TXD entry (and the one
RWS) is wrapped as below. The public docs (grandtheftwiki "IMG archive")
only say the Xbox files are lzo1x-999 compressed in blocks with a small
header; the layout here was established from the user's own disc (GTA III,
Xbox, Australia), checked on all 4052 entries of its models/gta3.img
(5019 blocks): every entry starts with the magic, the CRC at +4 matches
everywhere, every block's +0 is 4 and its two sizes are equal, and every
block but an entry's last decompresses to exactly 0x20000 bytes. All
little-endian:

  entry header, 12 bytes
    +0   u32  magic 0x67A3A1CE (bytes ce a1 a3 67)
    +4   u32  CRC-32 (zlib's, as for PNG) of the bytes +12 .. +12+N
    +8   u32  N, the length of the block stream that follows
  then blocks, back to back, until N bytes are used:
    +0   u32  4 (always; its meaning is not known)
    +4   u32  C, the compressed size of this block
    +8   u32  C again
    +12  C bytes: one LZO1X stream (with its end marker), which
         decompresses to 0x20000 bytes, or fewer in the entry's last block
  then padding to the sector's end (not zero on the disc; ignored).

The blocks' outputs joined are the RenderWare stream: its first chunk's
size + 12 is the whole length (e.g. banshee.dff: 2 blocks, 74403 and
45098 bytes, to 131072 + 79902 = 210974 bytes, a clump of 210962).
"""

import struct
import zlib

from .lzo import lzo1x_decompress

__all__ = ["Archive", "unpack_xbox", "XBOX_MAGIC", "XBOX_BLOCK"]

SECTOR = 2048
XBOX_MAGIC = 0x67A3A1CE
XBOX_BLOCK = 0x20000


class Archive:
    """dir_bytes: the whole .dir file. img_reader: a function
    (offset, length) -> bytes reading the .img, e.g. Disc.reader(...)."""

    def __init__(self, dir_bytes, img_reader):
        if len(dir_bytes) % 32:
            raise ValueError("IMG directory of %d bytes is not a whole number of 32-byte entries"
                             % len(dir_bytes))
        self._read_img = img_reader
        self._names = []
        self._entries = {}  # lower-case name -> (offset, size) in sectors
        for at in range(0, len(dir_bytes), 32):
            offset, size = struct.unpack_from("<II", dir_bytes, at)
            name = dir_bytes[at + 8:at + 32].split(b"\0", 1)[0].decode("latin-1")
            self._names.append(name)
            self._entries.setdefault(name.lower(), (offset, size))

    def names(self):
        """The entries' names in the directory's order."""
        return list(self._names)

    def read(self, name):
        """The entry's raw bytes, whole sectors as stored (maybe compressed)."""
        e = self._entries.get(name.lower())
        if e is None:
            raise FileNotFoundError("no entry %s in the IMG archive" % name)
        return self._read_img(e[0] * SECTOR, e[1] * SECTOR)


def unpack_xbox(entry, name="entry"):
    """The RenderWare stream inside an Xbox IMG entry (layout above). An
    entry not starting with the magic is returned as is. A damaged one
    raises ValueError naming `name` and the offset in the entry."""
    entry = bytes(entry)
    if len(entry) < 4 or struct.unpack_from("<I", entry)[0] != XBOX_MAGIC:
        return entry
    if len(entry) < 12:
        raise ValueError("%s: Xbox container header truncated (%d bytes)" % (name, len(entry)))
    crc, total = struct.unpack_from("<II", entry, 4)
    end = 12 + total
    if end > len(entry):
        raise ValueError("%s: Xbox container says %d bytes of blocks at offset 12, only %d there"
                         % (name, total, len(entry) - 12))
    if zlib.crc32(entry[12:end]) & 0xFFFFFFFF != crc:
        raise ValueError("%s: Xbox container CRC mismatch over offsets 12..%d (stored 0x%08X, computed 0x%08X)"
                         % (name, end, crc, zlib.crc32(entry[12:end]) & 0xFFFFFFFF))
    out = []
    at = 12
    while at < end:
        if at + 12 > end:
            raise ValueError("%s: Xbox block header at offset %d truncated" % (name, at))
        kind, csize, csize2 = struct.unpack_from("<III", entry, at)
        if kind != 4 or csize != csize2 or csize == 0:
            raise ValueError("%s: unknown Xbox block header at offset %d (%d, %d, %d)"
                             % (name, at, kind, csize, csize2))
        data_at = at + 12
        if data_at + csize > end:
            raise ValueError("%s: Xbox block at offset %d needs %d bytes, %d left"
                             % (name, at, csize, end - data_at))
        if out and len(out[-1]) != XBOX_BLOCK:
            raise ValueError("%s: Xbox block before offset %d gave %d bytes, not 0x%X"
                             % (name, at, len(out[-1]), XBOX_BLOCK))
        try:
            out.append(lzo1x_decompress(entry[data_at:data_at + csize], XBOX_BLOCK))
        except ValueError as e:
            raise ValueError("%s: Xbox block at offset %d (data at %d): %s" % (name, at, data_at, e)) from None
        at = data_at + csize
    return b"".join(out)
