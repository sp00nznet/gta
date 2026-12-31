"""GTA III's ANPK animation packages (anim/ped.ifp): plain, uncompressed,
little-endian, the same on the Xbox as on the PC.

Written from the public description (GTAMods wiki "IFP" for GTA III/VC) and
checked on the user's own disc (GTA III, Xbox, Australia), where
ped.ifp's 236 animations parse with every chunk size adding up. No game data
is held here.

    'ANPK' u32 size, then 'INFO' u32 8: u32 animations, char[4] pack name
    per animation:
      'NAME' u32 size, the name (NUL terminated; the data is padded to 4
             bytes, the size is the unpadded length)
      'DGAN' u32 size
        'INFO' u32 8: u32 bones, u32 unknown
        per bone 'CPAN' u32 size:
          'ANIM' u32 size 0x30 or 0x2C: char[28] bone name, u32 keys, u32 0,
                 u32 last key, i32 first child, [i32 next sibling; absent
                 from the 0x2C variant]
          then 'KR00' (20 bytes a key: f32 q xyzw, time), 'KRT0' (32: q,
          f32 x y z, time) or 'KRTS' (44: q, xyz, f32 scale xyz, time), or
          no chunk at all.
Times are seconds. Rotations are unit quaternions.
"""

import struct
from dataclasses import dataclass

__all__ = ["read_anpk", "to_view_convention", "Anim", "Track"]

KEY_SIZES = {b"KR00": 20, b"KRT0": 32, b"KRTS": 44}


@dataclass
class Track:
    bone: str
    keys: list                      # [(time, (x, y, z, w), (x, y, z) or None)]


@dataclass
class Anim:
    name: str
    duration: float                 # the last key's time of any track, 0 with no keys
    tracks: list


def to_view_convention(q):
    """The conjugate of a key's quaternion (the imaginary part negated): the
    files hold the RenderWare keyframe convention, the inverse of the bone's
    local rotation in the frame matrices. The converter applies it once."""
    x, y, z, w = q
    return (-x, -y, -z, w)


class _Cursor:
    def __init__(self, data):
        self.data = data

    def fail(self, at, msg):
        raise ValueError("ANPK: %s at %d" % (msg, at))

    def chunk(self, at, end, tag):
        """(body start, body end) of the chunk with this tag at offset at."""
        if at + 8 > end:
            self.fail(at, "chunk %s truncated" % tag.decode())
        got, size = struct.unpack_from("<4sI", self.data, at)
        if got != tag:
            self.fail(at, "expected %s, found %r" % (tag.decode(), got))
        if at + 8 + size > end:
            self.fail(at, "chunk %s of %d bytes overruns" % (tag.decode(), size))
        return at + 8, at + 8 + size


def _cstr(b):
    return b.split(b"\0", 1)[0].decode("latin-1")


def read_anpk(data):
    """The animations of an ANPK package."""
    c = _Cursor(bytes(data))
    d = c.data
    s, e = c.chunk(0, len(d), b"ANPK")
    at, info_end = c.chunk(s, e, b"INFO")
    if info_end - at < 8:
        c.fail(s, "INFO too short")
    n_anims = struct.unpack_from("<I", d, at)[0]
    at = info_end
    anims = []
    for _ in range(n_anims):
        ns, ne = c.chunk(at, e, b"NAME")
        name = _cstr(d[ns:ne])
        at = ne + (-(ne - ns) % 4)
        ds, de = c.chunk(at, e, b"DGAN")
        at = de
        q, ie = c.chunk(ds, de, b"INFO")
        if ie - q < 4:
            c.fail(ds, "INFO too short")
        n_bones = struct.unpack_from("<I", d, q)[0]
        q = ie
        tracks = []
        for _ in range(n_bones):
            ps, pe = c.chunk(q, de, b"CPAN")
            q = pe
            tracks.append(_track(c, ps, pe))
        if q != de:
            c.fail(q, "animation %s has stray bytes" % name)
        times = [k[0] for t in tracks for k in t.keys]
        anims.append(Anim(name, max(times, default=0.0), tracks))
    return anims


def _track(c, start, end):
    d = c.data
    a, ae = c.chunk(start, end, b"ANIM")
    if ae - a not in (0x2C, 0x30):
        c.fail(start, "ANIM of %d bytes" % (ae - a))
    bone = _cstr(d[a:a + 28])
    n_keys = struct.unpack_from("<I", d, a + 28)[0]
    keys = []                       # a bone with no key chunk is kept with none
    if ae < end:
        tag = d[ae:ae + 4]
        ks, ke = c.chunk(ae, end, tag if tag in KEY_SIZES else b"KR00")
        size = KEY_SIZES[tag]
        if ke - ks != size * n_keys or ke != end:
            c.fail(ae, "%s of %d bytes for %d keys" % (tag.decode(), ke - ks, n_keys))
        for i in range(n_keys):
            f = struct.unpack_from("<%df" % (size // 4), d, ks + i * size)
            trans = tuple(f[4:7]) if tag != b"KR00" else None
            keys.append((f[-1], tuple(f[0:4]), trans))
    return Track(bone, keys)
