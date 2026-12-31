"""tools/gta3_xbox's disc reader: LZO1X on hand-built streams, XDVDFS and the
Xbox IMG container on synthetic images, and (only when GTA3_XBOX_ISO names
the user's own GTA III Xbox disc image) the real disc. No game data is held
here or written anywhere."""
import os
import random
import struct
import sys
import tempfile
import time
import unittest
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
from gta3_xbox import img, lzo, xdvdfs  # noqa: E402

END = b"\x11\x00\x00"  # LZO1X end of stream: a 0001HLLL match at distance 16384


def copy_back(out, dist, length):
    """The reference meaning of a match: byte by byte, so overlaps repeat."""
    for _ in range(length):
        out.append(out[-dist])


def long_literals(data):
    """A state-0 long literal run (0000LLLL with L = 0 and an extension)."""
    n = len(data) - 18
    assert n > 0
    zeros, rest = divmod(n, 255)
    if rest == 0:
        zeros, rest = zeros - 1, 255
    return b"\x00" + b"\x00" * zeros + bytes([rest]) + data


class Lzo(unittest.TestCase):
    def test_lzo_literal_only(self):
        # First byte 17 + 5: five literals, then the end.
        self.assertEqual(lzo.lzo1x_decompress(bytes([22]) + b"hello" + END, 5), b"hello")
        # A long run with a zero extension byte: 3 + 15 + 255 + 5 = 278.
        data = bytes(range(256)) + b"0123456789abcdefghijkl"
        self.assertEqual(len(data), 278)
        src = b"\x00\x00\x05" + data + END
        self.assertEqual(src, long_literals(data) + END)
        self.assertEqual(lzo.lzo1x_decompress(src, 278), data)
        # out_len is a ceiling, not the exact size.
        self.assertEqual(lzo.lzo1x_decompress(src, 1000), data)

    def test_lzo_match_copy(self):
        src = bytes([20]) + b"abc"           # 3 literals, state 3
        src += bytes([0x68, 0x00])           # 01LDDDSS: length 4, distance 3, S 0
        src += bytes([0x32, 0x0A, 0x00])     # 001LLLLL: length 20, distance 3, S 2
        src += b"XY"                         # the two trailing literals, state 2
        src += bytes([0x00, 0x00])           # state 1..3: 2 bytes at distance 1
        src += bytes([0xE5, 0x02])           # 1LLDDDSS: length 8, distance 2*8+1+1=18, S 1
        src += b"Z"
        src += END
        want = bytearray(b"abc")
        copy_back(want, 3, 4)
        copy_back(want, 3, 20)
        want += b"XY"
        copy_back(want, 1, 2)
        copy_back(want, 18, 8)
        want += b"Z"
        self.assertEqual(lzo.lzo1x_decompress(src, len(want)), bytes(want))

    def test_lzo_far_matches(self):
        rnd = random.Random(3)
        data = bytes(rnd.randrange(256) for _ in range(16400))
        src = long_literals(data)            # state 4 after a long run
        src += bytes([0x08, 0x01])           # state 4: 3 bytes at (1<<2)+2+2049 = 2055
        src += bytes([0x13, 0x28, 0x00])     # 0001HLLL: 5 bytes at 16384 + 10
        src += END
        want = bytearray(data)
        copy_back(want, 2055, 3)
        copy_back(want, 16394, 5)
        self.assertEqual(lzo.lzo1x_decompress(src, len(want)), bytes(want))

    def test_lzo_truncated_raises(self):
        good = bytes([22]) + b"hello" + END
        for cut in (1, 3, 6, 7, 8):
            with self.assertRaisesRegex(ValueError, "truncated at offset"):
                lzo.lzo1x_decompress(good[:cut], 100)
        with self.assertRaisesRegex(ValueError, "truncated at offset"):
            lzo.lzo1x_decompress(b"", 100)

    def test_lzo_overrun_raises(self):
        with self.assertRaisesRegex(ValueError, "output overrun at input offset 0"):
            lzo.lzo1x_decompress(bytes([22]) + b"hello" + END, 4)
        with self.assertRaisesRegex(ValueError, "output overrun at input offset 4"):
            lzo.lzo1x_decompress(bytes([20]) + b"abc" + bytes([0x68, 0x00]) + END, 6)
        with self.assertRaisesRegex(ValueError, "before the output's start at input offset 4"):
            lzo.lzo1x_decompress(bytes([20]) + b"abc" + bytes([0x6C, 0x00]) + END, 100)


# -- a synthetic XDVDFS image -------------------------------------------------

def dirent(left, right, sector, size, attr, name):
    e = struct.pack("<HHIIBB", left, right, sector, size, attr, len(name)) + name
    return e + b"\xff" * (-len(e) % 4)


def directory(entries):
    """entries sorted as a chain: each one's right child is the next."""
    blobs = []
    offsets = []
    at = 0
    for e in entries:
        offsets.append(at)
        at += len(dirent(0, 0, 0, 0, 0, e[3]))
    for i, (sector, size, attr, name) in enumerate(entries):
        right = offsets[i + 1] // 4 if i + 1 < len(entries) else 0
        blobs.append(dirent(0, right, sector, size, attr, name))
    d = b"".join(blobs)
    return d + b"\xff" * (-len(d) % xdvdfs.SECTOR)


def synthetic_image(path, files):
    """Root (sector 33): Models/ (sector 34) and readme.txt; Models holds
    every name in `files` at sectors from 40 up."""
    sec = xdvdfs.SECTOR
    image = bytearray(40 * sec)
    model_entries, nxt = [], 40
    for name, data in files:
        model_entries.append((nxt, len(data), 0x20, name))
        need = -(-len(data) // sec) * sec or sec
        image += data + b"\0" * (need - len(data))
        nxt += need // sec
    readme_sector = nxt
    image += b"read me".ljust(sec, b"\0")
    mdir = directory(model_entries)
    root = directory([(34, len(mdir.rstrip(b"\xff")), 0x10, b"Models"),
                      (readme_sector, 7, 0x20, b"readme.txt")])
    image[33 * sec:34 * sec] = root
    image[34 * sec:35 * sec] = mdir
    vd = bytearray(sec)
    vd[0:20] = xdvdfs.MAGIC
    struct.pack_into("<II", vd, 0x14, 33, len(root.rstrip(b"\xff")))
    vd[0x7EC:0x800] = xdvdfs.MAGIC
    image[32 * sec:33 * sec] = vd
    Path(path).write_bytes(bytes(image))


def xbox_entry(rw, block=img.XBOX_BLOCK):
    """Wrap rw in the Xbox container, each block an LZO1X literal run."""
    blocks = b""
    for at in range(0, len(rw), block):
        part = rw[at:at + block]
        stream = (bytes([17 + len(part)]) + part if len(part) <= 238 else long_literals(part)) + END
        blocks += struct.pack("<III", 4, len(stream), len(stream)) + stream
    head = struct.pack("<III", img.XBOX_MAGIC, zlib.crc32(blocks) & 0xFFFFFFFF, len(blocks))
    e = head + blocks
    return e + b"\xa5" * (-len(e) % xdvdfs.SECTOR)  # the disc's padding is not zero


class Disc(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def test_xdvdfs_rejects_non_xbox(self):
        p = self.dir / "zero.iso"
        p.write_bytes(bytes(70 * 1024))
        with self.assertRaisesRegex(ValueError, "not an Xbox XDVDFS image: .*zero.iso"):
            xdvdfs.Disc(p)
        small = self.dir / "small.iso"
        small.write_bytes(b"MICROSOFT*XBOX*MEDIA")
        with self.assertRaisesRegex(ValueError, "not an Xbox XDVDFS image"):
            xdvdfs.Disc(small)

    def test_xdvdfs_synthetic(self):
        p = self.dir / "s.iso"
        rw = struct.pack("<III", 0x10, 300, 0x1400FFFF) + bytes(range(256)) + bytes(44)
        dir_bytes = struct.pack("<II", 0, 1) + b"Car.dff".ljust(24, b"\0")
        dir_bytes += struct.pack("<II", 1, 1) + b"plain.txd".ljust(24, b"\0")
        imgdata = xbox_entry(rw) + b"\x16\0\0\0".ljust(xdvdfs.SECTOR, b"\0")
        synthetic_image(p, [(b"gta3.dir", dir_bytes), (b"gta3.img", imgdata)])
        with xdvdfs.Disc(p) as disc:
            self.assertEqual(disc.list(), [("Models/gta3.dir", 64), ("Models/gta3.img", len(imgdata)),
                                           ("readme.txt", 7)])
            self.assertEqual(disc.read("README.TXT"), b"read me")
            self.assertEqual(disc.read("/models\\GTA3.DIR"), dir_bytes)
            with self.assertRaises(FileNotFoundError):
                disc.read("models/gta3.ide")
            with self.assertRaises(IsADirectoryError):
                disc.read("models")
            arc = img.Archive(disc.read("models/gta3.dir"), disc.reader("models/gta3.img"))
            self.assertEqual(arc.names(), ["Car.dff", "plain.txd"])
            self.assertEqual(img.unpack_xbox(arc.read("car.DFF")), rw)
            self.assertEqual(arc.read("plain.txd")[:4], b"\x16\0\0\0")
            self.assertEqual(img.unpack_xbox(arc.read("plain.txd")), arc.read("plain.txd"))
            with self.assertRaises(FileNotFoundError):
                arc.read("nothere.dff")

    def test_xdvdfs_directory_loop_raises(self):
        # Root (sector 33) holds two subdirectories, both pointing back at
        # the root: without a guard the walk branches 2^64 ways.
        sec = xdvdfs.SECTOR
        root = directory([(33, sec, 0x10, b"a"), (33, sec, 0x10, b"b")])
        image = bytearray(34 * sec)
        image[33 * sec:34 * sec] = root
        vd = bytearray(sec)
        vd[0:20] = xdvdfs.MAGIC
        struct.pack_into("<II", vd, 0x14, 33, sec)
        vd[0x7EC:0x800] = xdvdfs.MAGIC
        image[32 * sec:33 * sec] = vd
        p = self.dir / "loop.iso"
        p.write_bytes(bytes(image))
        t0 = time.monotonic()
        with self.assertRaisesRegex(ValueError, r"loop.iso: directory 'a/' at sector 33 is already directory '/'"):
            xdvdfs.Disc(p)
        self.assertLess(time.monotonic() - t0, 1.0)

    def test_xbox_container_blocks_and_damage(self):
        rnd = random.Random(5)
        rw = bytes(rnd.randrange(256) for _ in range(2 * 700 + 33))
        e = xbox_entry(rw, block=700)
        # Blocks must be 0x20000 but the last; 700 is refused...
        with self.assertRaisesRegex(ValueError, "not 0x20000"):
            img.unpack_xbox(e, "x.dff")
        # ...and one real-size block plus a tail passes.
        big = bytes(rnd.randrange(256) for _ in range(img.XBOX_BLOCK + 99))
        self.assertEqual(img.unpack_xbox(xbox_entry(big)), big)
        e = bytearray(xbox_entry(rw[:500]))
        e[40] ^= 1
        with self.assertRaisesRegex(ValueError, "x.dff: Xbox container CRC mismatch over offsets 12"):
            img.unpack_xbox(bytes(e), "x.dff")
        # A broken LZO stream under a good CRC names the block's offset.
        blocks = struct.pack("<III", 4, 3, 3) + b"\x16ab"
        e = struct.pack("<III", img.XBOX_MAGIC, zlib.crc32(blocks), len(blocks)) + blocks
        with self.assertRaisesRegex(ValueError, "y.txd: Xbox block at offset 12 .*truncated at offset"):
            img.unpack_xbox(e, "y.txd")
        blocks = struct.pack("<III", 5, 3, 3) + b"\x16ab"
        e = struct.pack("<III", img.XBOX_MAGIC, zlib.crc32(blocks), len(blocks)) + blocks
        with self.assertRaisesRegex(ValueError, "unknown Xbox block header at offset 12"):
            img.unpack_xbox(e, "y.txd")


@unittest.skipUnless(os.environ.get("GTA3_XBOX_ISO"), "GTA3_XBOX_ISO not set (the user's own GTA III Xbox disc image)")
class RealDisc(unittest.TestCase):
    def test_real_disc(self):
        with xdvdfs.Disc(os.environ["GTA3_XBOX_ISO"]) as disc:
            dir_bytes = disc.read("models/gta3.dir")
            self.assertEqual(len(dir_bytes) % 32, 0)
            arc = img.Archive(dir_bytes, disc.reader("models/gta3.img"))
            names = [n.lower() for n in arc.names()]
            self.assertIn("banshee.dff", names)
            self.assertIn("banshee.txd", names)
            dff = img.unpack_xbox(arc.read("banshee.dff"), "banshee.dff")
            txd = img.unpack_xbox(arc.read("banshee.txd"), "banshee.txd")
            self.assertEqual(dff[:4], b"\x10\x00\x00\x00")
            self.assertEqual(txd[:4], b"\x16\x00\x00\x00")
            # The blocks joined are exactly the top chunk.
            self.assertEqual(len(dff), struct.unpack_from("<I", dff, 4)[0] + 12)
            self.assertEqual(len(txd), struct.unpack_from("<I", txd, 4)[0] + 12)


if __name__ == "__main__":
    unittest.main()
