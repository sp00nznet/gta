"""The GTA III cars cache, formats v1, v2 and v3: the folder tools/gta3_xbox_cars.py
writes from the user's own GTA III Xbox disc and GTA2's 3D view reads. The
writer streams (one model and one texture at a time); the reader checks
every count and size and is used by the tests. No game data is held here.

All files are little-endian.

index.txt (text, LF line ends):
    g3cars 1 <sha256-hex of the disc image>
    car <gta3name> <file>          one per car, in default.ide's order
    wheel <modelname> <file>       one per wheel model

textures.bin:
    'G3TX', u32 version = 1, u32 count, then count x
      char[32] name (NUL-padded, at most 31 bytes)
      u32 format (0 BGRA8, 1 BC1, 2 BC2, 3 BC3)
      u16 w, u16 h, u16 mips, u16 flags (bit 0: has alpha)
      u32 bytes, then the data: every mip, largest first, each
          w x h x 4 bytes (BGRA8) or max(1, w/4) x max(1, h/4) blocks of
          8 (BC1) or 16 (BC2, BC3) bytes, halving w and h (at least 1)
    Two entries may share a name when two dictionaries hold different
    textures under it; models refer to textures by index only.

<name>.g3m (one car or one wheel model):
    'G3MD', u32 version = 1
    f32 bbox_min[3], bbox_max[3]: model space, over the parts kept, after
        their transforms (+Y forward, +Z up, GTA III's units)
    u32 nparts, u32 ncolpairs
    ncolpairs x (u8 r, g, b primary; u8 r, g, b secondary), carcols.dat's,
        at most 8 (as GTA III reads them)
    char[24] wheel model name (empty for none), f32 wheel_scale,
    u32 nwheelpts, nwheelpts x (char[24] dummy name, f32 pos[3]): named
        model-space points, the wheel_*_dummy frames, then "headlights"
        and "taillights" when the car has them (tell them apart by name;
        the wheels' start with "wheel_")
    per part:
      char[24] name
      f32 m[12]: the part-to-model transform, 3 rows of 4, row-major:
          model = (m[0] x + m[1] y + m[2] z + m[3],
                   m[4] x + m[5] y + m[6] z + m[7],
                   m[8] x + m[9] y + m[10] z + m[11])
      u32 nverts, u32 nidx, u32 nsub
      nverts x (f32 pos[3], f32 nrm[3], f32 uv[2], u8 r, g, b, a prelight),
          36 bytes, in the part's own space. Without prelight in the
          model the prelight is 0, 0, 0, 255 (RenderWare adds the prelight
          to the lights: none adds nothing).
      nidx x u16, a triangle list
      nsub x 20 bytes: u32 first, u32 count (in indices, whole triangles),
          u32 tex (an index into textures.bin, 0xFFFFFFFF none), u8 paint
          (0 fixed, 1 primary: material 60,255,0, 2 secondary: 255,0,175),
          u8 envmap (0/1), u16 pad (0), u8 r, g, b, a material colour
Names are NUL-padded; a name fills at most its field's size - 1 bytes.

Format v2 is v1 with these changes only (the writer takes version=2; the
reader takes both):
    index.txt: the first line is "g3cars 2 <sha256>"; new lines
        fx <role> <texname>
      with role in smoke, fire, explosion, flame; the texture is in
      textures.bin by name; several lines per role, in phase order.
    <name>.g3m: version 2. After each part's name: u8 dam (1 when the
      name contains "_dam"), u8 pad[3], i32 pair (a _dam part: the index
      of its _ok part; an _ok part with one: the index of its _dam part;
      else -1; matched by the name with "_ok" or "_dam" removed). After
      the wheel block: u32 nfx, then nfx x (char[24] name, f32 pos[3]):
      the points "engine" and "exhaust".
    textures.bin is unchanged.

Format v3 is v2 with these changes only (the writer takes version=3; the
reader takes all three):
    index.txt: the first line is "g3cars 3 <sha256>"; new lines
        weapon <gta3name> <file>
      one per weapon model, the file "weapon_<name>.g3m"; a weapon line in a
      v1 or v2 index is an error. A weapon is a rigid model drawn the cars'
      way: 1 part at the identity, no wheel or people points, and one fx
      point, "muzzle" (where the 3D view puts its flash; a cache written
      before it has none).
    <name>.g3m: version 3. After the fx block: u32 npeople, then npeople x
      (char[24] name, f32 pos[3]): the people points, each one of
      ped_frontseat, ped_backseat, door_lf_dummy, door_rf_dummy,
      door_lr_dummy, door_rr_dummy the model has (the first of each, matched
      without regard to case), in model space through the whole frame chain,
      as the wheel points are.
"""

import hashlib
import os
import shutil
import struct
from dataclasses import dataclass, field

__all__ = ["Texture", "SubMesh", "Part", "Model", "Cache", "TextureWriter", "write_model", "read_model",
           "read_textures", "write_index", "read_index", "read", "mip_sizes", "fixture", "fixture_v2", "fixture_v3", "write",
           "pair_parts", "FORMATS", "NO_TEXTURE", "INDEX_MAGIC", "VERSION", "VERSION_2", "VERSION_3", "FX_ROLES", "PEOPLE_DUMMIES"]

VERSION = 1
VERSION_2 = 2
VERSION_3 = 3
PEOPLE_DUMMIES = ("ped_frontseat", "ped_backseat", "door_lf_dummy", "door_rf_dummy", "door_lr_dummy",
                  "door_rr_dummy")
FX_ROLES = ("smoke", "fire", "explosion", "flame")
INDEX_MAGIC = "g3cars"
MODEL_MAGIC = b"G3MD"
TEXTURES_MAGIC = b"G3TX"
NO_TEXTURE = 0xFFFFFFFF
FORMATS = {"BGRA8": 0, "BC1": 1, "BC2": 2, "BC3": 3}
PAINT_PRIMARY = (60, 255, 0)
PAINT_SECONDARY = (255, 0, 175)
MAX_COLOUR_PAIRS = 8

_TEX_HEAD = struct.Struct("<32sIHHHHI")          # 48 bytes
_MODEL_HEAD = struct.Struct("<4sI6fII")          # 40 bytes
_WHEEL_HEAD = struct.Struct("<24sfI")            # 32 bytes
_WHEEL_POINT = struct.Struct("<24s3f")           # 36 bytes
_PART_HEAD = struct.Struct("<24s12fIII")         # 84 bytes
_PART_DAM = struct.Struct("<B3xi")               # v2: dam, pad, pair (8 bytes)
_NFX = struct.Struct("<I")
_VERTEX = struct.Struct("<3f3f2f4B")             # 36 bytes
_SUB = struct.Struct("<IIIBBH4B")                # 20 bytes


@dataclass
class Texture:
    name: str
    format: int                     # FORMATS' values
    w: int
    h: int
    mips: list                      # bytes per level, largest first
    has_alpha: bool


@dataclass
class SubMesh:
    first: int
    count: int
    tex: int                        # NO_TEXTURE for none
    paint: int
    envmap: int
    rgba: tuple


@dataclass
class Part:
    name: str
    matrix: tuple                   # 12 floats, 3 rows of 4
    vertices: list                  # (x, y, z, nx, ny, nz, u, v, r, g, b, a)
    indices: list
    subs: list
    dam: int = 0                    # v2: 1 for a "_dam" part
    pair: int = -1                  # v2: the index of the _ok or _dam part it goes with, or -1


@dataclass
class Model:
    bbox_min: tuple
    bbox_max: tuple
    colpairs: list                  # ((r, g, b), (r, g, b))
    wheel_name: str
    wheel_scale: float
    wheel_points: list              # (dummy name, (x, y, z)): wheel_*_dummy, then headlights, taillights
    parts: list
    fx_points: list = field(default_factory=list)   # v2: (name, (x, y, z)): engine, exhaust; a weapon's muzzle
    people_points: list = field(default_factory=list)   # v3: (name, (x, y, z)): PEOPLE_DUMMIES the model has


@dataclass
class Cache:
    sha256: str
    cars: list                      # (gta3name, file)
    wheels: list                    # (modelname, file)
    models: dict = field(default_factory=dict)      # file -> Model
    textures: list = field(default_factory=list)
    fx: list = field(default_factory=list)          # v2: (role, texture name), in phase order
    weapons: list = field(default_factory=list)     # v3: (gta3name, file)
    version: int = VERSION          # 1, 2 or 3: what write() writes and read() found


def _name(s, size, what):
    b = s.encode("latin-1")
    if len(b) >= size or b"\0" in b:
        raise ValueError("%s %r does not fit char[%d]" % (what, s, size))
    return b


def mip_sizes(fmt, w, h, mips):
    """The byte size of each level of a texture, largest first."""
    out = []
    for _ in range(mips):
        if fmt == FORMATS["BGRA8"]:
            out.append(w * h * 4)
        elif fmt in (FORMATS["BC1"], FORMATS["BC2"], FORMATS["BC3"]):
            out.append(max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * (8 if fmt == FORMATS["BC1"] else 16))
        else:
            raise ValueError("texture format %d is not 0..3" % fmt)
        w, h = max(1, w // 2), max(1, h // 2)
    return out


# -- textures.bin -------------------------------------------------------------

class TextureWriter:
    """Appends textures to textures.bin as they come; close() writes the
    count into the header. Equal textures (same name, format, size, alpha
    and bytes) are stored once; add() returns the entry's index."""

    def __init__(self, path):
        self.path = str(path)
        self._f = open(self.path, "wb")
        self._f.write(struct.pack("<4sII", TEXTURES_MAGIC, VERSION, 0))
        self._seen = {}
        self.count = 0

    def add(self, t):
        sizes = mip_sizes(t.format, t.w, t.h, len(t.mips))
        if [len(m) for m in t.mips] != sizes or not t.mips:
            raise ValueError("texture %r: levels of %s bytes, %dx%d wants %s"
                             % (t.name, [len(m) for m in t.mips], t.w, t.h, sizes))
        if not (0 < t.w < 65536 and 0 < t.h < 65536 and len(t.mips) < 65536):
            raise ValueError("texture %r: %dx%d with %d levels does not fit" % (t.name, t.w, t.h, len(t.mips)))
        h = hashlib.sha256()
        for m in t.mips:
            h.update(m)
        key = (t.name.lower(), t.format, t.w, t.h, len(t.mips), bool(t.has_alpha), h.digest())
        if key in self._seen:
            return self._seen[key]
        self._f.write(_TEX_HEAD.pack(_name(t.name, 32, "texture name"), t.format, t.w, t.h, len(t.mips),
                                     1 if t.has_alpha else 0, sum(sizes)))
        for m in t.mips:
            self._f.write(m)
        self._seen[key] = self.count
        self.count += 1
        return self.count - 1

    def close(self):
        if self._f.closed:
            return
        self._f.seek(8)
        self._f.write(struct.pack("<I", self.count))
        self._f.close()

    def abort(self):
        self._f.close()


class _Bytes:
    """Reads a file's bytes in order; reading past the end fails."""

    def __init__(self, data, name):
        self.d, self.name, self.at = data, name, 0

    def take(self, st):
        if self.at + st.size > len(self.d):
            raise ValueError("%s: truncated: %d bytes wanted at offset %d, %d there"
                             % (self.name, st.size, self.at, len(self.d) - self.at))
        v = st.unpack_from(self.d, self.at)
        self.at += st.size
        return v

    def raw(self, n):
        if self.at + n > len(self.d):
            raise ValueError("%s: truncated: %d bytes wanted at offset %d, %d there"
                             % (self.name, n, self.at, len(self.d) - self.at))
        b = self.d[self.at:self.at + n]
        self.at += n
        return b

    def string(self, b):
        if b"\0" not in b:
            raise ValueError("%s: a name before offset %d is not NUL-terminated" % (self.name, self.at))
        return b.split(b"\0", 1)[0].decode("latin-1")

    def end(self):
        if self.at != len(self.d):
            raise ValueError("%s: %d bytes past the end of the data at offset %d"
                             % (self.name, len(self.d) - self.at, self.at))


def read_textures(path):
    name = os.path.basename(str(path))
    with open(path, "rb") as f:
        r = _Bytes(f.read(), name)
    magic, version, count = r.take(struct.Struct("<4sII"))
    if magic != TEXTURES_MAGIC or version != VERSION:
        raise ValueError("%s: not a v%d texture file (%r, version %d)" % (name, VERSION, magic, version))
    out = []
    for _ in range(count):
        at = r.at
        tname, fmt, w, h, mips, flags, total = r.take(_TEX_HEAD)
        tname = r.string(tname)
        if not w or not h or not mips:
            raise ValueError("%s: texture %r at %d is %dx%d with %d levels" % (name, tname, at, w, h, mips))
        sizes = mip_sizes(fmt, w, h, mips)
        if sum(sizes) != total:
            raise ValueError("%s: texture %r at %d has %d bytes, its levels want %d"
                             % (name, tname, at, total, sum(sizes)))
        out.append(Texture(tname, fmt, w, h, [r.raw(n) for n in sizes], bool(flags & 1)))
    r.end()
    return out


# -- <name>.g3m ---------------------------------------------------------------

def pair_parts(names):
    """v2's (dam, pair) of each part, from the names: "_ok" or "_dam" is
    removed to match a part with its other state (the first of each). The
    names that pair no other way then go through a tolerant second pass, for
    GTA III's few dented parts that are spelled differently from their intact
    ones ("boot_hi_dam01" and "boot_hi_ok", "door_lf_hi_dama" and
    "door_lf_hi_oka"): trailing digits and whitespace stripped, one "_ok" or
    "_dam" removed, then "_hi" removed."""
    def stem(n):
        return n.replace("_dam", "", 1) if "_dam" in n else n.replace("_ok", "", 1) if "_ok" in n else None

    def loose(n):
        k = stem(n.rstrip(" \t\r\n0123456789"))
        return None if k is None else k.replace("_hi", "", 1)

    def match(key, left):
        ok, dam = {}, {}
        for i in left:
            k = key(names[i])
            if k is not None:
                (dam if "_dam" in names[i] else ok).setdefault(k, i)
        out = {}
        for i in left:
            k = key(names[i])
            other = (ok if "_dam" in names[i] else dam).get(k) if k is not None else None
            if other is not None:
                out[i] = other
        return out

    pair = match(stem, range(len(names)))
    pair.update(match(loose, [i for i in range(len(names)) if i not in pair]))
    return [(1 if "_dam" in n else 0, pair.get(i, -1)) for i, n in enumerate(names)]


def write_model(path, m, version=VERSION):
    if version not in (VERSION, VERSION_2, VERSION_3):
        raise ValueError("model version %d is not 1, 2 or 3" % version)
    if m.people_points and version != VERSION_3:
        raise ValueError("%d people points in a v%d model" % (len(m.people_points), version))
    if len(m.colpairs) > MAX_COLOUR_PAIRS:
        raise ValueError("%d colour pairs, at most %d" % (len(m.colpairs), MAX_COLOUR_PAIRS))
    with open(path, "wb") as f:
        f.write(_MODEL_HEAD.pack(MODEL_MAGIC, version, *m.bbox_min, *m.bbox_max, len(m.parts), len(m.colpairs)))
        for a, b in m.colpairs:
            f.write(bytes(a) + bytes(b))
        f.write(_WHEEL_HEAD.pack(_name(m.wheel_name, 24, "wheel model name"), m.wheel_scale, len(m.wheel_points)))
        for n, pos in m.wheel_points:
            f.write(_WHEEL_POINT.pack(_name(n, 24, "wheel dummy name"), *pos))
        if version >= VERSION_2:
            f.write(_NFX.pack(len(m.fx_points)))
            for n, pos in m.fx_points:
                f.write(_WHEEL_POINT.pack(_name(n, 24, "fx point name"), *pos))
        if version == VERSION_3:
            f.write(_NFX.pack(len(m.people_points)))
            for n, pos in m.people_points:
                f.write(_WHEEL_POINT.pack(_name(n, 24, "people point name"), *pos))
        for p in m.parts:
            if len(p.vertices) > 0x10000:
                raise ValueError("part %r has %d vertices, more than u16 indices reach" % (p.name, len(p.vertices)))
            if len(p.matrix) != 12:
                raise ValueError("part %r: a transform of %d floats" % (p.name, len(p.matrix)))
            f.write(_PART_HEAD.pack(_name(p.name, 24, "part name"), *p.matrix,
                                    len(p.vertices), len(p.indices), len(p.subs)))
            if version >= VERSION_2:
                if not -1 <= p.pair < len(m.parts):
                    raise ValueError("part %r: pair %d of %d parts" % (p.name, p.pair, len(m.parts)))
                f.write(_PART_DAM.pack(p.dam, p.pair))
            f.write(b"".join(_VERTEX.pack(*v) for v in p.vertices))
            f.write(struct.pack("<%dH" % len(p.indices), *p.indices))
            for s in p.subs:
                f.write(_SUB.pack(s.first, s.count, s.tex, s.paint, s.envmap, 0, *s.rgba))


def read_model(path, n_textures=None):
    """A .g3m file; with n_textures, texture indices are checked too."""
    name = os.path.basename(str(path))
    with open(path, "rb") as f:
        r = _Bytes(f.read(), name)
    magic, version, *box, nparts, ncol = r.take(_MODEL_HEAD)
    if magic != MODEL_MAGIC or version not in (VERSION, VERSION_2, VERSION_3):
        raise ValueError("%s: not a v1, v2 or v3 model (%r, version %d)" % (name, magic, version))
    if ncol > MAX_COLOUR_PAIRS:
        raise ValueError("%s: %d colour pairs, at most %d" % (name, ncol, MAX_COLOUR_PAIRS))
    col = struct.Struct("<6B")
    colpairs = []
    for _ in range(ncol):
        c = r.take(col)
        colpairs.append((c[:3], c[3:]))
    wname, wscale, npts = r.take(_WHEEL_HEAD)
    points = []
    for _ in range(npts):
        pname, *pos = r.take(_WHEEL_POINT)
        points.append((r.string(pname), tuple(pos)))
    m = Model(tuple(box[:3]), tuple(box[3:]), colpairs, r.string(wname), wscale, points, [])
    if version >= VERSION_2:
        (nfx,) = r.take(_NFX)
        for _ in range(nfx):
            pname, *pos = r.take(_WHEEL_POINT)
            m.fx_points.append((r.string(pname), tuple(pos)))
    if version == VERSION_3:
        (npeople,) = r.take(_NFX)
        for _ in range(npeople):
            pname, *pos = r.take(_WHEEL_POINT)
            m.people_points.append((r.string(pname), tuple(pos)))
    for _ in range(nparts):
        at = r.at
        pname, *rest = r.take(_PART_HEAD)
        pname = r.string(pname)
        matrix, (nv, ni, ns) = tuple(rest[:12]), rest[12:]
        dam, pair = 0, -1
        if version >= VERSION_2:
            dam, pair = r.take(_PART_DAM)
            if dam > 1 or not -1 <= pair < nparts:
                raise ValueError("%s: part %r at %d: dam %d, pair %d of %d parts" % (name, pname, at, dam, pair, nparts))
        vb = r.raw(_VERTEX.size * nv)
        verts = [_VERTEX.unpack_from(vb, k * _VERTEX.size) for k in range(nv)]
        idx = list(struct.unpack("<%dH" % ni, r.raw(2 * ni)))
        subs = []
        for _ in range(ns):
            first, count, tex, paint, env, _, *rgba = r.take(_SUB)
            subs.append(SubMesh(first, count, tex, paint, env, tuple(rgba)))
        where = "%s: part %r at %d" % (name, pname, at)
        if ni % 3:
            raise ValueError("%s: %d indices are not whole triangles" % (where, ni))
        if any(i >= nv for i in idx):
            raise ValueError("%s: an index past its %d vertices" % (where, nv))
        for s in subs:
            if s.first % 3 or s.count % 3 or s.first + s.count > ni:
                raise ValueError("%s: sub-mesh %d+%d outside its %d indices" % (where, s.first, s.count, ni))
            if s.paint > 2 or s.envmap > 1:
                raise ValueError("%s: sub-mesh paint %d, envmap %d" % (where, s.paint, s.envmap))
            if s.tex != NO_TEXTURE and n_textures is not None and s.tex >= n_textures:
                raise ValueError("%s: texture %d of %d" % (where, s.tex, n_textures))
        m.parts.append(Part(pname, matrix, verts, idx, subs, dam, pair))
    r.end()
    return m


# -- index.txt and the folder -------------------------------------------------

def write_index(path, sha256, cars, wheels, fx=None, version=VERSION, weapons=None):
    fx, weapons = fx or [], weapons or []
    if version not in (VERSION, VERSION_2, VERSION_3) or (fx and version < VERSION_2) \
            or (weapons and version != VERSION_3):
        raise ValueError("index.txt: version %d with %d fx lines and %d weapon lines"
                         % (version, len(fx), len(weapons)))
    for role, _ in fx:
        if role not in FX_ROLES:
            raise ValueError("index.txt: fx role %r is not one of %s" % (role, ", ".join(FX_ROLES)))
    for name in [sha256] + [x for pair in cars + wheels + fx + weapons for x in pair]:
        if not name or not name.isprintable() or any(c.isspace() for c in name) or "/" in name:
            raise ValueError("index.txt: name %r is empty, holds a space, a '/' or an unprintable byte" % name)
    lines = ["%s %d %s" % (INDEX_MAGIC, version, sha256)]
    lines += ["car %s %s" % c for c in cars]
    lines += ["wheel %s %s" % w for w in wheels]
    lines += ["fx %s %s" % x for x in fx]
    lines += ["weapon %s %s" % x for x in weapons]
    with open(path, "w", encoding="latin-1", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def _parse_index(path):
    """(version, sha256, cars, wheels, fx, weapons)."""
    with open(path, encoding="latin-1", newline="") as f:
        lines = f.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    head = lines[0].split(" ") if lines else []
    if (len(head) != 3 or head[0] != INDEX_MAGIC or head[1] not in (str(VERSION), str(VERSION_2), str(VERSION_3))
            or len(head[2]) != 64):
        raise ValueError("index.txt: first line %r is not 'g3cars 1, 2 or 3 <sha256>'"
                         % (lines[0] if lines else ""))
    version = int(head[1])
    cars, wheels, fx, weapons = [], [], [], []
    for k, line in enumerate(lines[1:], 2):
        f = line.split(" ")
        kinds = ("car", "wheel") + (("fx",) if version >= VERSION_2 else ()) + (("weapon",) if version == VERSION_3 else ())
        if len(f) != 3 or f[0] not in kinds or not f[1] or not f[2] or "/" in f[2]:
            raise ValueError("index.txt line %d: %r" % (k, line))
        if f[0] == "fx":
            if f[1] not in FX_ROLES:
                raise ValueError("index.txt line %d: %r: fx role %r" % (k, line, f[1]))
            fx.append((f[1], f[2]))
        elif f[0] == "weapon":
            weapons.append((f[1], f[2]))
        else:
            (cars if f[0] == "car" else wheels).append((f[1], f[2]))
    return version, head[2], cars, wheels, fx, weapons


def read_index(path):
    """(sha256, cars, wheels); the fx lines of a v2 index are in read()."""
    _, sha, cars, wheels, _, _ = _parse_index(path)
    return sha, cars, wheels


def read(folder):
    """The whole cache folder, checked."""
    version, sha, cars, wheels, fx, weapons = _parse_index(os.path.join(folder, "index.txt"))
    c = Cache(sha, cars, wheels, fx=fx, weapons=weapons, version=version)
    c.textures = read_textures(os.path.join(folder, "textures.bin"))
    for role, tname in fx:
        if tname not in [t.name for t in c.textures]:
            raise ValueError("index.txt: fx %s texture %r is not in textures.bin" % (role, tname))
    for _, f in cars + wheels + weapons:
        if f not in c.models:
            c.models[f] = read_model(os.path.join(folder, f), len(c.textures))
    return c


def write(folder, c):
    """A whole Cache into an existing, empty folder."""
    tw = TextureWriter(os.path.join(folder, "textures.bin"))
    try:
        for t in c.textures:
            tw.add(t)
    finally:
        tw.close()
    for f, m in c.models.items():
        write_model(os.path.join(folder, f), m, c.version)
    write_index(os.path.join(folder, "index.txt"), c.sha256, c.cars, c.wheels, c.fx, c.version, c.weapons)


# -- the synthetic fixture (no disc) ------------------------------------------

def fixture():
    """A tiny synthetic cache for the C loader's tests: car "testcar" (2
    parts, 6 named points: 4 wheel_*_dummy, headlights and taillights; 2
    colour pairs) and wheel "testwheel", over one
    2x2 BGRA8 texture with 2 levels. Every float is exact in f32."""
    tex = Texture("testtex", FORMATS["BGRA8"], 2, 2,
                  [bytes([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 128]),
                   bytes([64, 64, 64, 255])], True)
    up = (0.0, 0.0, 1.0)
    quad = [(-1.0, -2.0, 0.0) + up + (0.0, 0.0) + (0, 0, 0, 255),
            (1.0, -2.0, 0.0) + up + (1.0, 0.0) + (0, 0, 0, 255),
            (1.0, 2.0, 0.0) + up + (1.0, 1.0) + (0, 0, 0, 255),
            (-1.0, 2.0, 0.0) + up + (0.0, 1.0) + (0, 0, 0, 255)]
    chassis = Part("chassis_hi", (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.5), quad,
                   [0, 1, 2, 0, 2, 3],
                   [SubMesh(0, 3, 0, 1, 1, (60, 255, 0, 255)),
                    SubMesh(3, 3, NO_TEXTURE, 2, 0, (255, 0, 175, 255))])
    tri = [(0.0, 0.0, 0.0) + up + (0.0, 0.0) + (10, 20, 30, 255),
           (0.5, 0.0, 0.0) + up + (1.0, 0.0) + (10, 20, 30, 255),
           (0.0, 0.5, 0.0) + up + (0.0, 1.0) + (10, 20, 30, 255)]
    # The bonnet: turned 90 degrees about z (x -> y), moved to (0, 1, 1).
    bonnet = Part("bonnet_hi_ok", (0.0, -1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 0.0, 0.0, 1.0, 1.0), tri,
                  [0, 1, 2], [SubMesh(0, 3, 0, 0, 0, (128, 128, 128, 255))])
    car = Model((-1.0, -2.0, 0.5), (1.0, 2.0, 1.0), [((60, 255, 0), (255, 0, 175)), ((0, 0, 0), (255, 255, 255))],
                "testwheel", 0.75,
                [("wheel_lf_dummy", (-1.0, 1.5, 0.25)), ("wheel_rf_dummy", (1.0, 1.5, 0.25)),
                 ("wheel_lb_dummy", (-1.0, -1.5, 0.25)), ("wheel_rb_dummy", (1.0, -1.5, 0.25)),
                 ("headlights", (0.75, 2.0, 0.5)), ("taillights", (0.75, -2.0, 0.5))],
                [chassis, bonnet])
    disc = [(0.0, -0.5, -0.5, -1.0, 0.0, 0.0, 0.0, 0.0, 0, 0, 0, 255),
            (0.0, 0.5, -0.5, -1.0, 0.0, 0.0, 1.0, 0.0, 0, 0, 0, 255),
            (0.0, 0.0, 0.5, -1.0, 0.0, 0.0, 0.5, 1.0, 0, 0, 0, 255)]
    wheel = Model((0.0, -0.5, -0.5), (0.0, 0.5, 0.5), [], "", 1.0, [],
                  [Part("testwheel_l0", (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0), disc,
                        [0, 1, 2], [SubMesh(0, 3, 0, 0, 1, (255, 255, 255, 255))])])
    sha = hashlib.sha256(b"g3cars fixture").hexdigest()
    return Cache(sha, [("testcar", "testcar.g3m")], [("testwheel", "testwheel.g3m")],
                 {"testcar.g3m": car, "testwheel.g3m": wheel}, [tex])


def fixture_v2():
    """The v1 fixture as v2: "testcar" gains bonnet_hi_dam (paired with
    bonnet_hi_ok), the points engine and exhaust, and the cache one `fx fire`
    texture ("testfire", 2x2 BGRA8). Every float is exact in f32."""
    c = fixture()
    car = c.models["testcar.g3m"]
    ok = car.parts[1]
    dam_tri = [(0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 90, 80, 70, 255),
               (0.25, 0.0, 0.0, 0.0, 0.0, 1.0, 1.0, 0.0, 90, 80, 70, 255),
               (0.0, 0.25, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 90, 80, 70, 255)]
    dam = Part("bonnet_hi_dam", ok.matrix, dam_tri, [0, 1, 2], [SubMesh(0, 3, 0, 0, 0, (64, 64, 64, 255))], 1, 1)
    ok.pair = 2
    car.parts.append(dam)
    car.fx_points = [("engine", (0.0, 1.5, 0.75)), ("exhaust", (-0.5, -2.0, 0.25))]
    c.textures.append(Texture("testfire", FORMATS["BGRA8"], 2, 2,
                              [bytes([0, 128, 255, 255, 0, 160, 255, 255, 0, 192, 255, 255, 0, 224, 255, 255]),
                               bytes([0, 176, 255, 255])], True))
    c.fx = [("fire", "testfire")]
    c.version = VERSION_2
    return c


def fixture_v3():
    """The v2 fixture as v3: "testcar" gains ped_frontseat, ped_backseat,
    door_lf_dummy and door_rf_dummy; no other model has people points; and
    the cache one weapon, "testgun" (1 part, 3 vertices, textured, its
    muzzle at its box's far end). Every float is as stored in f32."""
    c = fixture_v2()
    f32 = lambda *v: tuple(struct.unpack("<f", struct.pack("<f", x))[0] for x in v)
    c.models["testcar.g3m"].people_points = [("ped_frontseat", f32(0.40, 0.07, -0.26)),
                                             ("ped_backseat", f32(0.40, -0.90, -0.26)),
                                             ("door_lf_dummy", f32(-1.00, 1.02, -0.29)),
                                             ("door_rf_dummy", f32(1.00, 1.02, -0.29))]
    up = (0.0, 0.0, 1.0)
    tri = [(0.0, 0.0, 0.0) + up + (0.0, 0.0) + (255, 255, 255, 255),
           (0.0, 0.5, 0.0) + up + (1.0, 0.0) + (255, 255, 255, 255),
           (0.0, 0.0, 0.25) + up + (0.0, 1.0) + (255, 255, 255, 255)]
    gun = Model((0.0, 0.0, 0.0), (0.0, 0.5, 0.25), [], "", 1.0, [],
                [Part("testgun_l0", (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0), tri,
                      [0, 1, 2], [SubMesh(0, 3, 0, 0, 0, (255, 255, 255, 255))])],
                [("muzzle", (0.0, 0.5, 0.125))])
    c.models["weapon_testgun.g3m"] = gun
    c.weapons = [("testgun", "weapon_testgun.g3m")]
    c.version = VERSION_3
    return c


# =============================================================================
# The GTA III peds cache, format v1 (tools/gta3_xbox_peds.py writes it).
#
# index.txt:
#     g3peds 1 <sha256-hex of the disc image>
#     ped <gta3name> <file> <animgroup>      one per ped
#     anims anims.bin                        the last line
# textures.bin: the same G3TX v1 as above.
#
# <name>.g3p (one ped), little-endian:
#     'G3PD', u32 version = 1, f32 bbox_min[3], bbox_max[3] (bind pose, model
#         space, +Z up, GTA III's units)
#     u32 nbones (at most 16), then per bone:
#         char[24] name, i32 parent (-1 for the root, else an earlier bone),
#         f32 local[12] (the bind-pose local 3x4, row-major, as above),
#         f32 inv[12] (the Skin PLG's inverse bind, relative to the atomic's frame)
#     u32 nparts, then per part:
#         char[24] name, i32 bone (-1 for the skinned body, else the bone a
#         rigid head or hand follows), f32 m[12] (part to bone; the identity
#         for the body), u32 nverts, nidx, nsub
#         nverts x 44 bytes: f32 pos[3], nrm[3], uv[2], u8 rgba prelight,
#             u8 w[4] (sum 255), u8 bone[4] (skeleton indices, 0..nbones-1)
#         nidx x u16 (a triangle list)
#         nsub x the 20-byte sub-mesh above (paint 0, envmap 0)
#
# anims.bin: 'G3AN', u32 version = 1, u32 nanims, then per anim:
#     char[24] name, f32 duration, u32 ntracks, then per track:
#         char[24] bone name, u32 nkeys, u32 has_trans, then nkeys x
#         (f32 time, f32 q[4] xyzw, and f32 t[3] if has_trans)
#     The quaternions are stored in the convention the player applies directly.
# =============================================================================

PEDS_INDEX_MAGIC = "g3peds"
PED_MAGIC = b"G3PD"
ANIMS_MAGIC = b"G3AN"
MAX_BONES = 16

_PED_HEAD = struct.Struct("<4sI6fI")             # 36 bytes, then the bones
_BONE = struct.Struct("<24si24f")                # 124 bytes
_PED_PART_HEAD = struct.Struct("<24si12fIII")    # 88 bytes
_PED_VERTEX = struct.Struct("<3f3f2f4B4B4B")     # 44 bytes
_ANIMS_HEAD = struct.Struct("<4sII")
_ANIM_HEAD = struct.Struct("<24sfI")             # 32 bytes
_TRACK_HEAD = struct.Struct("<24sII")            # 32 bytes


@dataclass
class Bone:
    name: str
    parent: int
    local: tuple                    # 12 floats
    inv: tuple                      # 12 floats


@dataclass
class PedPart:
    name: str
    bone: int                       # -1 for the skinned body
    matrix: tuple                   # 12 floats
    vertices: list                  # (x, y, z, nx, ny, nz, u, v, r, g, b, a, w0..w3, b0..b3)
    indices: list
    subs: list


@dataclass
class PedModel:
    bbox_min: tuple
    bbox_max: tuple
    bones: list
    parts: list


@dataclass
class PedTrack:
    bone: str
    has_trans: bool
    keys: list                      # (time, (x, y, z, w), (x, y, z)); the last is None without translation


@dataclass
class PedAnim:
    name: str
    duration: float
    tracks: list


@dataclass
class PedCache:
    sha256: str
    peds: list                      # (gta3name, file, animgroup)
    models: dict = field(default_factory=dict)      # file -> PedModel
    anims: list = field(default_factory=list)
    textures: list = field(default_factory=list)


def write_ped(path, m):
    if not 0 < len(m.bones) <= MAX_BONES:
        raise ValueError("%d bones, 1..%d wanted" % (len(m.bones), MAX_BONES))
    with open(path, "wb") as f:
        f.write(_PED_HEAD.pack(PED_MAGIC, VERSION, *m.bbox_min, *m.bbox_max, len(m.bones)))
        for i, b in enumerate(m.bones):
            if not -1 <= b.parent < i or len(b.local) != 12 or len(b.inv) != 12:
                raise ValueError("bone %r: parent %d at %d, %d + %d floats" % (b.name, b.parent, i, len(b.local), len(b.inv)))
            f.write(_BONE.pack(_name(b.name, 24, "bone name"), b.parent, *b.local, *b.inv))
        f.write(struct.pack("<I", len(m.parts)))
        for p in m.parts:
            if len(p.vertices) > 0x10000:
                raise ValueError("part %r has %d vertices, more than u16 indices reach" % (p.name, len(p.vertices)))
            if len(p.matrix) != 12 or not -1 <= p.bone < len(m.bones):
                raise ValueError("part %r: bone %d, %d transform floats" % (p.name, p.bone, len(p.matrix)))
            f.write(_PED_PART_HEAD.pack(_name(p.name, 24, "part name"), p.bone, *p.matrix,
                                        len(p.vertices), len(p.indices), len(p.subs)))
            f.write(b"".join(_PED_VERTEX.pack(*v) for v in p.vertices))
            f.write(struct.pack("<%dH" % len(p.indices), *p.indices))
            for s in p.subs:
                f.write(_SUB.pack(s.first, s.count, s.tex, 0, 0, 0, *s.rgba))


def read_ped(path, n_textures=None):
    name = os.path.basename(str(path))
    with open(path, "rb") as f:
        r = _Bytes(f.read(), name)
    magic, version, *box, nbones = r.take(_PED_HEAD)
    if magic != PED_MAGIC or version != VERSION:
        raise ValueError("%s: not a v%d ped model (%r, version %d)" % (name, VERSION, magic, version))
    if not 0 < nbones <= MAX_BONES:
        raise ValueError("%s: %d bones, 1..%d wanted" % (name, nbones, MAX_BONES))
    bones = []
    for i in range(nbones):
        bname, parent, *mats = r.take(_BONE)
        if not -1 <= parent < i:
            raise ValueError("%s: bone %d has parent %d" % (name, i, parent))
        bones.append(Bone(r.string(bname), parent, tuple(mats[:12]), tuple(mats[12:])))
    m = PedModel(tuple(box[:3]), tuple(box[3:]), bones, [])
    (nparts,) = r.take(struct.Struct("<I"))
    for _ in range(nparts):
        at = r.at
        pname, bone, *rest = r.take(_PED_PART_HEAD)
        pname = r.string(pname)
        matrix, (nv, ni, ns) = tuple(rest[:12]), rest[12:]
        where = "%s: part %r at %d" % (name, pname, at)
        if not -1 <= bone < nbones:
            raise ValueError("%s: bone %d of %d" % (where, bone, nbones))
        vb = r.raw(_PED_VERTEX.size * nv)
        verts = [_PED_VERTEX.unpack_from(vb, k * _PED_VERTEX.size) for k in range(nv)]
        idx = list(struct.unpack("<%dH" % ni, r.raw(2 * ni)))
        subs = []
        for _ in range(ns):
            first, count, tex, paint, env, _, *rgba = r.take(_SUB)
            if paint or env:
                raise ValueError("%s: sub-mesh paint %d, envmap %d" % (where, paint, env))
            subs.append(SubMesh(first, count, tex, 0, 0, tuple(rgba)))
        if ni % 3:
            raise ValueError("%s: %d indices are not whole triangles" % (where, ni))
        if any(i >= nv for i in idx):
            raise ValueError("%s: an index past its %d vertices" % (where, nv))
        for v in verts:
            if sum(v[12:16]) != 255 or any(b >= nbones for b in v[16:20]):
                raise ValueError("%s: a vertex with weights %s, bones %s" % (where, v[12:16], v[16:20]))
        for s in subs:
            if s.first % 3 or s.count % 3 or s.first + s.count > ni:
                raise ValueError("%s: sub-mesh %d+%d outside its %d indices" % (where, s.first, s.count, ni))
            if s.tex != NO_TEXTURE and n_textures is not None and s.tex >= n_textures:
                raise ValueError("%s: texture %d of %d" % (where, s.tex, n_textures))
        m.parts.append(PedPart(pname, bone, matrix, verts, idx, subs))
    r.end()
    return m


def write_anims(path, anims):
    with open(path, "wb") as f:
        f.write(_ANIMS_HEAD.pack(ANIMS_MAGIC, VERSION, len(anims)))
        for a in anims:
            f.write(_ANIM_HEAD.pack(_name(a.name, 24, "animation name"), a.duration, len(a.tracks)))
            for t in a.tracks:
                f.write(_TRACK_HEAD.pack(_name(t.bone, 24, "bone name"), len(t.keys), 1 if t.has_trans else 0))
                for time, q, tr in t.keys:
                    f.write(struct.pack("<5f", time, *q))
                    if t.has_trans:
                        f.write(struct.pack("<3f", *tr))


def read_anims(path):
    name = os.path.basename(str(path))
    with open(path, "rb") as f:
        r = _Bytes(f.read(), name)
    magic, version, count = r.take(_ANIMS_HEAD)
    if magic != ANIMS_MAGIC or version != VERSION:
        raise ValueError("%s: not a v%d animation file (%r, version %d)" % (name, VERSION, magic, version))
    key5, key8 = struct.Struct("<5f"), struct.Struct("<8f")
    out = []
    for _ in range(count):
        aname, duration, ntracks = r.take(_ANIM_HEAD)
        a = PedAnim(r.string(aname), duration, [])
        for _ in range(ntracks):
            bone, nkeys, trans = r.take(_TRACK_HEAD)
            if trans > 1:
                raise ValueError("%s: animation %r: has_trans %d" % (name, a.name, trans))
            keys = []
            for _ in range(nkeys):
                k = r.take(key8 if trans else key5)
                keys.append((k[0], tuple(k[1:5]), tuple(k[5:8]) if trans else None))
            a.tracks.append(PedTrack(r.string(bone), bool(trans), keys))
        out.append(a)
    r.end()
    return out


def write_peds_index(path, sha256, peds):
    for name in [sha256] + [x for t in peds for x in t]:
        if not name or not name.isprintable() or any(c.isspace() for c in name) or "/" in name:
            raise ValueError("index.txt: name %r is empty, holds a space, a '/' or an unprintable byte" % name)
    lines = ["%s %d %s" % (PEDS_INDEX_MAGIC, VERSION, sha256)]
    lines += ["ped %s %s %s" % p for p in peds]
    lines.append("anims anims.bin")
    with open(path, "w", encoding="latin-1", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def read_peds_index(path):
    """(sha256, [(gta3name, file, animgroup)])."""
    with open(path, encoding="latin-1", newline="") as f:
        lines = f.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    head = lines[0].split(" ") if lines else []
    if len(head) != 3 or head[0] != PEDS_INDEX_MAGIC or head[1] != str(VERSION) or len(head[2]) != 64:
        raise ValueError("index.txt: first line %r is not 'g3peds 1 <sha256>'" % (lines[0] if lines else ""))
    if lines[-1] != "anims anims.bin":
        raise ValueError("index.txt: the last line is %r, not 'anims anims.bin'" % lines[-1])
    out = []
    for k, line in enumerate(lines[1:-1], 2):
        f = line.split(" ")
        if len(f) != 4 or f[0] != "ped" or not all(f[1:]) or "/" in f[2]:
            raise ValueError("index.txt line %d: %r" % (k, line))
        out.append(tuple(f[1:]))
    return head[2], out


def peds_read(folder):
    """The whole peds cache folder, checked."""
    sha, peds = read_peds_index(os.path.join(folder, "index.txt"))
    c = PedCache(sha, peds)
    c.textures = read_textures(os.path.join(folder, "textures.bin"))
    c.anims = read_anims(os.path.join(folder, "anims.bin"))
    for _, f, _ in peds:
        if f not in c.models:
            c.models[f] = read_ped(os.path.join(folder, f), len(c.textures))
    return c


def peds_write(folder, c):
    """A whole PedCache into an existing, empty folder."""
    tw = TextureWriter(os.path.join(folder, "textures.bin"))
    try:
        for t in c.textures:
            tw.add(t)
    finally:
        tw.close()
    for f, m in c.models.items():
        write_ped(os.path.join(folder, f), m)
    write_anims(os.path.join(folder, "anims.bin"), c.anims)
    write_peds_index(os.path.join(folder, "index.txt"), c.sha256, c.peds)


def peds_fixture():
    """A tiny synthetic peds cache: ped "testped" (3 bones in a chain, a
    4-vertex skinned body, one rigid part on bone 2), one 2x2 BGRA8 texture,
    and anims test_walk (1.0 s, the root moves +Y 1.0) and test_idle (2.0 s,
    no translation). Every float is exact in f32."""
    tex = Texture("testtex", FORMATS["BGRA8"], 2, 2,
                  [bytes([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 128]),
                   bytes([64, 64, 64, 255])], True)
    ident = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0)

    def up(z):
        return (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, z)

    def down(z):
        return (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, -z)

    bones = [Bone("root", -1, up(1.0), down(1.0)),
             Bone("child", 0, up(0.5), down(1.5)),
             Bone("grandchild", 1, up(0.5), down(2.0))]
    n = (0.0, -1.0, 0.0)
    body_verts = [(-0.25, 0.0, 0.0) + n + (0.0, 0.0) + (255, 255, 255, 255) + (255, 0, 0, 0) + (0, 0, 0, 0),
                  (0.25, 0.0, 0.0) + n + (1.0, 0.0) + (255, 255, 255, 255) + (127, 128, 0, 0) + (0, 1, 0, 0),
                  (0.25, 0.0, 1.0) + n + (1.0, 1.0) + (255, 255, 255, 255) + (0, 255, 0, 0) + (0, 1, 0, 0),
                  (-0.25, 0.0, 1.0) + n + (0.0, 1.0) + (255, 255, 255, 255) + (63, 192, 0, 0) + (1, 2, 0, 0)]
    body = PedPart("body", -1, ident, body_verts, [0, 1, 2, 0, 2, 3],
                   [SubMesh(0, 6, 0, 0, 0, (255, 255, 255, 255))])
    head_verts = [(0.0, 0.0, 0.0) + (0.0, 0.0, 1.0) + (0.0, 0.0) + (0, 0, 0, 255) + (255, 0, 0, 0) + (2, 0, 0, 0),
                  (0.125, 0.0, 0.0) + (0.0, 0.0, 1.0) + (1.0, 0.0) + (0, 0, 0, 255) + (255, 0, 0, 0) + (2, 0, 0, 0),
                  (0.0, 0.125, 0.0) + (0.0, 0.0, 1.0) + (0.0, 1.0) + (0, 0, 0, 255) + (255, 0, 0, 0) + (2, 0, 0, 0)]
    head = PedPart("head", 2, up(0.25), head_verts, [0, 1, 2],
                   [SubMesh(0, 3, NO_TEXTURE, 0, 0, (200, 150, 100, 255))])
    model = PedModel((-0.25, 0.0, 0.0), (0.25, 0.125, 2.0), bones, [body, head])
    q0 = (0.0, 0.0, 0.0, 1.0)
    walk = PedAnim("test_walk", 1.0, [
        PedTrack("root", True, [(0.0, q0, (0.0, 0.0, 0.0)), (1.0, q0, (0.0, 1.0, 0.0))]),
        PedTrack("child", False, [(0.0, q0, None), (1.0, (0.0, 0.0, 0.5, 0.5), None)]),
        PedTrack("grandchild", False, [])])
    idle = PedAnim("test_idle", 2.0, [
        PedTrack("root", False, [(0.0, q0, None), (2.0, q0, None)]),
        PedTrack("child", False, [(0.0, q0, None), (2.0, (0.5, 0.0, 0.0, 0.5), None)])])
    sha = hashlib.sha256(b"g3peds fixture").hexdigest()
    return PedCache(sha, [("testped", "testped.g3p", "man")], {"testped.g3p": model}, [walk, idle], [tex])


__all__ += ["Bone", "PedPart", "PedModel", "PedTrack", "PedAnim", "PedCache", "write_ped", "read_ped",
            "write_anims", "read_anims", "write_peds_index", "read_peds_index", "peds_read", "peds_write",
            "peds_fixture", "MAX_BONES"]


# -- the props cache (g3props 1) ----------------------------------------------
#
# A third kind beside the cars and the peds, in its own folder:
#   index.txt     "g3props 1 <sha256 of the disc image>", then one line per
#                 prop: "prop <gta3name> <file>"
#   textures.bin  the G3TX v1 above
#   <name>.g3o    'G3OB', u32 version = 1, f32 bbox_min[3], bbox_max[3]: the
#                 whole atomic's box, model space, +Z up, GTA III's units
#                 u32 nlights, per light: f32 pos[3], u8 rgba[4], f32 corona
#                 size, f32 range, u32 flash (the IDE 2dfx entry, raw)
#                 u32 natomics (1 or 2), per atomic: u32 role (0 whole,
#                 1 damaged), u32 nverts, nidx, nsub, nverts x (f32 pos[3],
#                 f32 uv[2], u8 prelight rgba[4]) = 24 bytes, nidx x u16, and
#                 nsub x the 20-byte sub-mesh above (paint 0, envmap 0).
# Each atomic is in its own geometry space; the frame chain is ignored.

PROPS_INDEX_MAGIC = "g3props"
PROP_MAGIC = b"G3OB"
_PROP_HEAD = struct.Struct("<4sI6f")             # 32 bytes
_PROP_LIGHT = struct.Struct("<3f4B2fI")          # 28 bytes
_PROP_ATOMIC = struct.Struct("<4I")              # role, nverts, nidx, nsub
_PROP_VERTEX = struct.Struct("<3f2f4B")          # 24 bytes
_U32 = struct.Struct("<I")


@dataclass
class PropLight:
    pos: tuple
    rgba: tuple
    corona_size: float
    range: float
    flash: int


@dataclass
class PropAtomic:
    role: int                       # 0 whole, 1 damaged
    vertices: list                  # (x, y, z, u, v, r, g, b, a)
    indices: list
    subs: list


@dataclass
class PropModel:
    bbox_min: tuple
    bbox_max: tuple
    lights: list
    atomics: list


@dataclass
class PropsCache:
    sha256: str
    props: list                     # (gta3name, file)
    models: dict = field(default_factory=dict)      # file -> PropModel
    textures: list = field(default_factory=list)


def write_prop(path, m):
    if not 1 <= len(m.atomics) <= 2:
        raise ValueError("%d atomics, 1 or 2 wanted" % len(m.atomics))
    if not any(a.role == 0 for a in m.atomics):     # gta2_props3d.c refuses it ("no whole atomic"), and the cache with it
        raise ValueError("no whole atomic (role 0)")
    with open(path, "wb") as f:
        f.write(_PROP_HEAD.pack(PROP_MAGIC, VERSION, *m.bbox_min, *m.bbox_max))
        f.write(_U32.pack(len(m.lights)))
        for li in m.lights:
            f.write(_PROP_LIGHT.pack(*li.pos, *li.rgba, li.corona_size, li.range, li.flash))
        f.write(_U32.pack(len(m.atomics)))
        for a in m.atomics:
            if a.role not in (0, 1):
                raise ValueError("atomic role %d is not 0 or 1" % a.role)
            if len(a.vertices) > 0x10000:
                raise ValueError("an atomic has %d vertices, more than u16 indices reach" % len(a.vertices))
            f.write(_PROP_ATOMIC.pack(a.role, len(a.vertices), len(a.indices), len(a.subs)))
            f.write(b"".join(_PROP_VERTEX.pack(*v) for v in a.vertices))
            f.write(struct.pack("<%dH" % len(a.indices), *a.indices))
            for s in a.subs:
                f.write(_SUB.pack(s.first, s.count, s.tex, 0, 0, 0, *s.rgba))


def read_prop(path, n_textures=None):
    name = os.path.basename(str(path))
    with open(path, "rb") as f:
        r = _Bytes(f.read(), name)
    magic, version, *box = r.take(_PROP_HEAD)
    if magic != PROP_MAGIC or version != VERSION:
        raise ValueError("%s: not a v%d prop model (%r, version %d)" % (name, VERSION, magic, version))
    (nl,) = r.take(_U32)
    lights = []
    for _ in range(nl):
        v = r.take(_PROP_LIGHT)
        lights.append(PropLight(tuple(v[:3]), tuple(v[3:7]), v[7], v[8], v[9]))
    (na,) = r.take(_U32)
    if not 1 <= na <= 2:
        raise ValueError("%s: %d atomics, 1 or 2 wanted" % (name, na))
    atomics = []
    for k in range(na):
        role, nv, ni, ns = r.take(_PROP_ATOMIC)
        where = "%s: atomic %d" % (name, k)
        if role not in (0, 1):
            raise ValueError("%s: role %d" % (where, role))
        vb = r.raw(_PROP_VERTEX.size * nv)
        verts = [_PROP_VERTEX.unpack_from(vb, j * _PROP_VERTEX.size) for j in range(nv)]
        idx = list(struct.unpack("<%dH" % ni, r.raw(2 * ni)))
        subs = []
        for _ in range(ns):
            first, count, tex, paint, env, _, *rgba = r.take(_SUB)
            if paint or env:
                raise ValueError("%s: sub-mesh paint %d, envmap %d" % (where, paint, env))
            subs.append(SubMesh(first, count, tex, 0, 0, tuple(rgba)))
        if ni % 3:
            raise ValueError("%s: %d indices are not whole triangles" % (where, ni))
        if any(i >= nv for i in idx):
            raise ValueError("%s: an index past its %d vertices" % (where, nv))
        for s in subs:
            if s.first % 3 or s.count % 3 or s.first + s.count > ni:
                raise ValueError("%s: sub-mesh %d+%d outside its %d indices" % (where, s.first, s.count, ni))
            if s.tex != NO_TEXTURE and n_textures is not None and s.tex >= n_textures:
                raise ValueError("%s: texture %d of %d" % (where, s.tex, n_textures))
        atomics.append(PropAtomic(role, verts, idx, subs))
    r.end()
    return PropModel(tuple(box[:3]), tuple(box[3:]), lights, atomics)


def write_props_index(path, sha256, props):
    for name in [sha256] + [x for t in props for x in t]:
        if not name or not name.isprintable() or any(c.isspace() for c in name) or "/" in name:
            raise ValueError("index.txt: name %r is empty, holds a space, a '/' or an unprintable byte" % name)
    lines = ["%s %d %s" % (PROPS_INDEX_MAGIC, VERSION, sha256)]
    lines += ["prop %s %s" % p for p in props]
    with open(path, "w", encoding="latin-1", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def read_props_index(path):
    """(sha256, [(gta3name, file)])."""
    with open(path, encoding="latin-1", newline="") as f:
        lines = f.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    head = lines[0].split(" ") if lines else []
    if len(head) != 3 or head[0] != PROPS_INDEX_MAGIC or head[1] != str(VERSION) or len(head[2]) != 64:
        raise ValueError("index.txt: first line %r is not 'g3props 1 <sha256>'" % (lines[0] if lines else ""))
    out = []
    for k, line in enumerate(lines[1:], 2):
        f = line.split(" ")
        if len(f) != 3 or f[0] != "prop" or not all(f[1:]) or "/" in f[2]:
            raise ValueError("index.txt line %d: %r" % (k, line))
        out.append(tuple(f[1:]))
    return head[2], out


def props_read_cache(folder):
    """The whole props cache folder, checked."""
    sha, props = read_props_index(os.path.join(folder, "index.txt"))
    c = PropsCache(sha, props)
    c.textures = read_textures(os.path.join(folder, "textures.bin"))
    for _, f in props:
        if f not in c.models:
            c.models[f] = read_prop(os.path.join(folder, f), len(c.textures))
    return c


def read_props(folder):
    """{gta3 name: PropModel} of a props cache folder."""
    c = props_read_cache(folder)
    return {n: c.models[f] for n, f in c.props}


def props_write(folder, c):
    """A whole PropsCache into an existing, empty folder."""
    tw = TextureWriter(os.path.join(folder, "textures.bin"))
    try:
        for t in c.textures:
            tw.add(t)
    finally:
        tw.close()
    for f, m in c.models.items():
        write_prop(os.path.join(folder, f), m)
    write_props_index(os.path.join(folder, "index.txt"), c.sha256, c.props)


def props_fixture():
    """A tiny synthetic props cache: testlamp (1 atomic, a light at
    (2, 0, 5), a box with z from -3 to 3), testcone (a whole and a damaged
    atomic), testtree (1 atomic) and one 2x2 BGRA8 texture. Every float is
    exact in f32."""
    tex = Texture("testtex", FORMATS["BGRA8"], 2, 2,
                  [bytes([255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 128]),
                   bytes([64, 64, 64, 255])], True)

    def quad(x0, x1, z0, z1, shade):
        c = (shade, shade, shade, 255)
        return PropAtomic(0, [(x0, 0.0, z0, 0.0, 0.0) + c, (x1, 0.0, z0, 1.0, 0.0) + c,
                              (x1, 0.0, z1, 1.0, 1.0) + c, (x0, 0.0, z1, 0.0, 1.0) + c],
                          [0, 1, 2, 0, 2, 3], [SubMesh(0, 6, 0, 0, 0, (255, 255, 255, 255))])

    lamp = PropModel((-0.5, -0.25, -3.0), (2.5, 0.25, 3.0),
                     [PropLight((2.0, 0.0, 5.0), (249, 145, 34, 200), 2.5, 18.0, 1)],
                     [quad(-0.5, 2.5, -3.0, 3.0, 110)])
    whole = quad(-0.25, 0.25, 0.0, 0.5, 65)
    bent = quad(-0.25, 0.25, 0.0, 0.25, 65)
    bent.role = 1
    bent.subs = [SubMesh(0, 6, NO_TEXTURE, 0, 0, (200, 150, 100, 255))]
    cone = PropModel((-0.25, 0.0, 0.0), (0.25, 0.0, 0.5), [], [whole, bent])
    tree = PropModel((-1.0, 0.0, 0.0), (1.0, 0.0, 4.0), [], [quad(-1.0, 1.0, 0.0, 4.0, 255)])
    sha = hashlib.sha256(b"g3props fixture").hexdigest()
    return PropsCache(sha, [("testlamp", "testlamp.g3o"), ("testcone", "testcone.g3o"), ("testtree", "testtree.g3o")],
                      {"testlamp.g3o": lamp, "testcone.g3o": cone, "testtree.g3o": tree}, [tex])


__all__ += ["PropLight", "PropAtomic", "PropModel", "PropsCache", "write_prop", "read_prop", "write_props_index",
            "read_props_index", "props_read_cache", "read_props", "props_write", "props_fixture"]


# -- the atomic folder write the three converters share -----------------------

def is_cache_dir(path, file_re):
    """True for a folder holding only files file_re matches (or an empty one)."""
    return all(file_re.match(n) and os.path.isfile(os.path.join(path, n)) for n in os.listdir(path))


def write_atomically(outdir, fill, file_re, kind):
    """fill(folder) writes into <outdir>.tmp, renamed to outdir when it
    returns. On any failure nothing is left: no <outdir>.tmp, and an earlier
    cache at outdir is kept. A path that is not a folder of this kind's files
    (file_re) is not replaced; kind names the cache in the message."""
    outdir = os.path.abspath(outdir)
    tmp, old = outdir + ".tmp", outdir + ".old"
    # A run stopped between its two renames left the earlier cache as .old.
    if not os.path.lexists(outdir) and os.path.isdir(old) and not os.path.islink(old) and is_cache_dir(old, file_re):
        os.rename(old, outdir)
    for p in (outdir, tmp, old):
        if os.path.lexists(p) and not (os.path.isdir(p) and not os.path.islink(p) and is_cache_dir(p, file_re)):
            raise ValueError("%s exists and is not a GTA III %s cache folder; not replacing it" % (p, kind))
    for p in (tmp, old):
        if os.path.exists(p):
            shutil.rmtree(p)
    os.makedirs(tmp)
    try:
        result = fill(tmp)
        if os.path.exists(outdir):
            os.rename(outdir, old)
        os.rename(tmp, outdir)
    except BaseException:
        shutil.rmtree(tmp, ignore_errors=True)
        if os.path.exists(old) and not os.path.exists(outdir):
            os.rename(old, outdir)
        raise
    if os.path.exists(old):
        shutil.rmtree(old)
    return result


__all__ += ["is_cache_dir", "write_atomically"]


# -- the marks cache (g3marks 1) ----------------------------------------------
#
# GTA III's mission arrow and zone cylinder, and the radar's textures, for
# GTA2's 3D view (tools/gta3_xbox_marks.py writes it):
#   index.txt     "g3marks 1 <sha256 of the disc image>", then one line per
#                 model: "model <name> <file>" (arrow, zonecylb)
#   textures.bin  the cars' G3TX v1: zonewhite64, radardisc, radar_centre and
#                 radar_north, found by name (no index lines)
#   <name>.g3m    the cars' G3MD v1: one part named after the model

MARKS_INDEX_MAGIC = "g3marks"


def write_marks_index(path, sha256, models):
    """models: [(name, file)]."""
    for name in [sha256] + [x for m in models for x in m]:
        if not name or not name.isprintable() or any(c.isspace() for c in name) or "/" in name:
            raise ValueError("index.txt: name %r is empty, holds a space, a '/' or an unprintable byte" % name)
    lines = ["%s %d %s" % (MARKS_INDEX_MAGIC, VERSION, sha256)]
    lines += ["model %s %s" % m for m in models]
    with open(path, "w", encoding="latin-1", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def read_marks_index(path):
    """(sha256, [(name, file)])."""
    with open(path, encoding="latin-1", newline="") as f:
        lines = f.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    head = lines[0].split(" ") if lines else []
    if len(head) != 3 or head[0] != MARKS_INDEX_MAGIC or head[1] != str(VERSION) or len(head[2]) != 64:
        raise ValueError("index.txt: first line %r is not 'g3marks 1 <sha256>'" % (lines[0] if lines else ""))
    out = []
    for k, line in enumerate(lines[1:], 2):
        f = line.split(" ")
        if len(f) != 3 or f[0] != "model" or not all(f[1:]) or "/" in f[2]:
            raise ValueError("index.txt line %d: %r" % (k, line))
        out.append(tuple(f[1:]))
    return head[2], out


def read_marks(folder):
    """The marks cache folder, checked: {"sha256", "models": {name: Model},
    "textures": [Texture]}."""
    sha, models = read_marks_index(os.path.join(folder, "index.txt"))
    textures = read_textures(os.path.join(folder, "textures.bin"))
    return {"sha256": sha, "textures": textures,
            "models": {n: read_model(os.path.join(folder, f), len(textures)) for n, f in models}}


def marks_write(folder, c):
    """A whole marks cache (as read_marks returns it) into an existing, empty folder."""
    tw = TextureWriter(os.path.join(folder, "textures.bin"))
    try:
        for t in c["textures"]:
            tw.add(t)
    finally:
        tw.close()
    for n, m in c["models"].items():
        write_model(os.path.join(folder, n + ".g3m"), m, VERSION)
    write_marks_index(os.path.join(folder, "index.txt"), c["sha256"], [(n, n + ".g3m") for n in c["models"]])


def marks_fixture():
    """A tiny synthetic marks cache: "arrow" (2 triangles, its tip at z = -1),
    "zonecylb" (a 4-triangle box over "zonewhite64") and four 4x4 BGRA8
    textures: zonewhite64, radardisc, radar_centre, radar_north. Every float
    is exact in f32."""
    def tex(name, shade):
        return Texture(name, FORMATS["BGRA8"], 4, 4, [bytes([shade, shade, shade, 255]) * 16], True)

    def vert(p, n, uv=(0.0, 0.0)):
        return tuple(p) + tuple(n) + tuple(uv) + (0, 0, 0, 255)

    ident = (1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0)
    up = (0.0, 0.0, 1.0)
    arrow = Part("arrow", ident,
                 [vert(p, up) for p in ((0.0, 0.0, -1.0), (0.5, 0.0, 1.0), (0.0, 0.5, 1.0),
                                        (0.0, 0.0, -1.0), (0.0, 0.5, 1.0), (-0.5, 0.0, 1.0))],
                 [0, 1, 2, 3, 4, 5], [SubMesh(0, 6, NO_TEXTURE, 0, 0, (255, 255, 255, 255))])
    box = [vert((x, y, z), n, uv)
           for (x, y, z, uv, n) in (
               (-0.5, -0.5, 0.0, (0.0, 0.0), (0.0, -1.0, 0.0)), (0.5, -0.5, 0.0, (1.0, 0.0), (0.0, -1.0, 0.0)),
               (0.5, -0.5, 1.0, (1.0, 1.0), (0.0, -1.0, 0.0)), (-0.5, -0.5, 1.0, (0.0, 1.0), (0.0, -1.0, 0.0)),
               (-0.5, 0.5, 0.0, (0.0, 0.0), (0.0, 1.0, 0.0)), (0.5, 0.5, 0.0, (1.0, 0.0), (0.0, 1.0, 0.0)),
               (0.5, 0.5, 1.0, (1.0, 1.0), (0.0, 1.0, 0.0)), (-0.5, 0.5, 1.0, (0.0, 1.0), (0.0, 1.0, 0.0)))]
    cyl = Part("zonecylb", ident, box, [0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6],
               [SubMesh(0, 12, 0, 0, 0, (255, 255, 255, 76))])
    sha = hashlib.sha256(b"g3marks fixture").hexdigest()
    return {"sha256": sha,
            "textures": [tex("zonewhite64", 255), tex("radardisc", 128), tex("radar_centre", 192),
                         tex("radar_north", 64)],
            "models": {"arrow": Model((-0.5, 0.0, -1.0), (0.5, 0.5, 1.0), [], "", 1.0, [], [arrow]),
                       "zonecylb": Model((-0.5, -0.5, 0.0), (0.5, 0.5, 1.0), [], "", 1.0, [], [cyl])}}


__all__ += ["write_marks_index", "read_marks_index", "read_marks", "marks_write", "marks_fixture"]


# -- the sky cache (g3sky 1) --------------------------------------------------
#
# GTA III's time cycle, its 2dfx lights and its rain, for GTA2's 3D view
# (tools/gta3_xbox_sky.py writes it). All files are little-endian:
#   index.txt     "g3sky 1 <sha256 of the disc image>", then the lines
#                 "timecyc timecyc.bin", "lights lights.bin", "rain rain.txt"
#   timecyc.bin   'G3TC', u32 version = 1, u32 weathers = 4, u32 hours = 24,
#                 u32 cols = 40, then 3840 f32: weather by weather (SUNNY,
#                 CLOUDY, RAINY, FOGGY), hour by hour (0 to 23), column by
#                 column, raw as in timecyc.dat (the columns: tools/gta3_xbox/
#                 timecyc.py; the four unnamed ones are kept)
#   lights.bin    'G3LT', u32 version = 1, u32 count, then count x 116 bytes:
#                 char[24] model, f32 pos[3], u8 rgba[4], char[24] corona,
#                 char[24] shadow, f32 corona_far, range, corona_size,
#                 shadow_size, u32 shadow_intensity, u32 flash, u32 flags
#                 (flags is reserved: the 2dfx wet, lens flare and last
#                 integer columns, one byte each, the first in the low byte).
#                 Every 2dfx type 0 entry of the IDE files the props converter
#                 reads; sorted by model name, in IDE order within a model
#   rain.txt      one line for each of RAINDROP, RAINDROP_SMALL, RAIN_SPLASH,
#                 RAIN_SPLASH_BIGGROW and RAIN_SPLASHUP:
#                 "particle <NAME> size <float> life <ms> tex <name>[,<name>...]"
#   textures.bin  the cars' G3TX v1, found by name (no index lines): the
#                 coronas, clouds, headlight and shadow pools, rain drops and
#                 splashes of models/particle.txd that exist

SKY_INDEX_MAGIC = "g3sky"
SKY_FILES = (("timecyc", "timecyc.bin"), ("lights", "lights.bin"), ("rain", "rain.txt"))
SKY_RAIN_NAMES = ("RAINDROP", "RAINDROP_SMALL", "RAIN_SPLASH", "RAIN_SPLASH_BIGGROW", "RAIN_SPLASHUP")
_TC_HEAD = struct.Struct("<4s4I")
_LT_HEAD = struct.Struct("<4sII")
_SKY_LIGHT = struct.Struct("<24s3f4B24s24s4f3I")        # 116 bytes


@dataclass
class SkyLight:
    model: str
    pos: tuple
    rgba: tuple
    corona: str                     # corona texture name
    shadow: str                     # shadow texture name
    corona_far: float
    range: float
    corona_size: float
    shadow_size: float
    shadow_intensity: int
    flash: int
    flags: int


def write_sky_index(path, sha256):
    if not sha256 or not sha256.isprintable() or any(c.isspace() for c in sha256):
        raise ValueError("index.txt: name %r is empty, holds a space or an unprintable byte" % sha256)
    lines = ["%s %d %s" % (SKY_INDEX_MAGIC, VERSION, sha256)] + ["%s %s" % f for f in SKY_FILES]
    with open(path, "w", encoding="latin-1", newline="\n") as f:
        f.write("\n".join(lines) + "\n")


def read_sky_index(path):
    """The sha256; the three file lines must be exactly as written."""
    with open(path, encoding="latin-1", newline="") as f:
        lines = f.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    head = lines[0].split(" ") if lines else []
    if len(head) != 3 or head[0] != SKY_INDEX_MAGIC or head[1] != str(VERSION) or len(head[2]) != 64:
        raise ValueError("index.txt: first line %r is not 'g3sky 1 <sha256>'" % (lines[0] if lines else ""))
    if lines[1:] != ["%s %s" % f for f in SKY_FILES]:
        raise ValueError("index.txt: lines %r are not the timecyc, lights and rain files" % (lines[1:],))
    return head[2]


def write_timecyc(path, rows):
    """rows: [4][24][40] numbers, as timecyc.parse returns."""
    if len(rows) != 4 or any(len(w) != 24 for w in rows) or any(len(r) != 40 for w in rows for r in w):
        raise ValueError("timecyc: not 4 weathers of 24 rows of 40 numbers")
    with open(path, "wb") as f:
        f.write(_TC_HEAD.pack(b"G3TC", VERSION, 4, 24, 40))
        f.write(struct.pack("<3840f", *[x for w in rows for r in w for x in r]))


def read_timecyc(path):
    name = os.path.basename(str(path))
    with open(path, "rb") as f:
        r = _Bytes(f.read(), name)
    magic, version, weathers, hours, cols = r.take(_TC_HEAD)
    if magic != b"G3TC" or version != VERSION or (weathers, hours, cols) != (4, 24, 40):
        raise ValueError("%s: not a v1 4x24x40 time cycle (%r, version %d, %dx%dx%d)"
                         % (name, magic, version, weathers, hours, cols))
    flat = r.take(struct.Struct("<3840f"))
    r.end()
    return [[list(flat[(w * 24 + h) * 40:(w * 24 + h + 1) * 40]) for h in range(24)] for w in range(4)]


def write_lights(path, lights):
    with open(path, "wb") as f:
        f.write(_LT_HEAD.pack(b"G3LT", VERSION, len(lights)))
        for li in lights:
            f.write(_SKY_LIGHT.pack(_name(li.model, 24, "light model"), *li.pos, *li.rgba,
                                    _name(li.corona, 24, "corona texture"), _name(li.shadow, 24, "shadow texture"),
                                    li.corona_far, li.range, li.corona_size, li.shadow_size,
                                    li.shadow_intensity, li.flash, li.flags))


def read_lights(path):
    name = os.path.basename(str(path))
    with open(path, "rb") as f:
        r = _Bytes(f.read(), name)
    magic, version, count = r.take(_LT_HEAD)
    if magic != b"G3LT" or version != VERSION:
        raise ValueError("%s: not a v1 light file (%r, version %d)" % (name, magic, version))
    out = []
    for _ in range(count):
        v = r.take(_SKY_LIGHT)
        out.append(SkyLight(r.string(v[0]), tuple(v[1:4]), tuple(v[4:8]), r.string(v[8]), r.string(v[9]),
                            *v[10:14], *v[14:17]))
    r.end()
    return out


def write_rain(path, rows):
    """rows: [(NAME, size, life ms, [texture names])]."""
    with open(path, "w", encoding="latin-1", newline="\n") as f:
        for n, size, life, tex in rows:
            f.write("particle %s size %r life %d tex %s\n" % (n, float(size), life, ",".join(tex)))


def read_rain(path):
    with open(path, encoding="latin-1", newline="") as f:
        lines = f.read().split("\n")
    if lines and lines[-1] == "":
        lines.pop()
    out = []
    for k, line in enumerate(lines, 1):
        f = line.split(" ")
        if len(f) != 8 or (f[0], f[2], f[4], f[6]) != ("particle", "size", "life", "tex"):
            raise ValueError("rain.txt line %d: %r" % (k, line))
        try:
            out.append((f[1], float(f[3]), int(f[5]), f[7].split(",") if f[7] else []))
        except ValueError:
            raise ValueError("rain.txt line %d: %r" % (k, line)) from None
    if [r[0] for r in out] != list(SKY_RAIN_NAMES):
        raise ValueError("rain.txt: the particles %r are not %r" % ([r[0] for r in out], list(SKY_RAIN_NAMES)))
    return out


def read_sky(folder):
    """The sky cache folder, checked: {"sha256", "timecyc" [4][24][40],
    "lights" [SkyLight], "rain" [(NAME, size, life, [tex])], "textures"}."""
    sha = read_sky_index(os.path.join(folder, "index.txt"))
    return {"sha256": sha,
            "timecyc": read_timecyc(os.path.join(folder, "timecyc.bin")),
            "lights": read_lights(os.path.join(folder, "lights.bin")),
            "rain": read_rain(os.path.join(folder, "rain.txt")),
            "textures": read_textures(os.path.join(folder, "textures.bin"))}


def sky_write(folder, c):
    """A whole sky cache (as read_sky returns it) into an existing, empty folder."""
    tw = TextureWriter(os.path.join(folder, "textures.bin"))
    try:
        for t in c["textures"]:
            tw.add(t)
    finally:
        tw.close()
    write_timecyc(os.path.join(folder, "timecyc.bin"), c["timecyc"])
    write_lights(os.path.join(folder, "lights.bin"), c["lights"])
    write_rain(os.path.join(folder, "rain.txt"), c["rain"])
    write_sky_index(os.path.join(folder, "index.txt"), c["sha256"])


def sky_fixture():
    """A small synthetic sky cache for the C tests. Every hour of every
    weather is the sunny midnight row, except hours 12 to 18 of SUNNY (the
    sunny midday row) and the FOGGY rows (FarClp 200, FogSt -30). One light
    model "testlamp" with two lights, of flash 0 and 1; one 4x4 BGRA8 texture
    "corona". SprBght 0.3 is stored as the nearest f32."""
    def row(amb, dirc, top, bot, core, corona, sun, spr, bright, shdw, lshd, far, fog, ground, clouds):
        return ([float(x) for x in amb + dirc + top + bot + core + corona]
                + [sun, spr, bright, shdw, lshd, 0.0, far, fog, ground]
                + [float(x) for x in clouds])

    night = row((74, 74, 46), (100, 100, 105), (0, 0, 5), (5, 5, 5), (255, 255, 0), (5, 0, 0),
                1.0, 1.0, 1.0, 200.0, 100.0, 2000.0, 100.0, 1.0,
                (30, 20, 0, 23, 32, 33, 3, 3, 3, 152, 86, 5, 80))
    day = row((85, 85, 85), (255, 255, 255), (90, 200, 255), (255, 255, 255), (255, 255, 255), (255, 255, 255),
              1.0, 1.0, 0.3, 150.0, 0.0, 2000.0, 10.0, 1.0,
              (210, 210, 210, 200, 200, 200, 180, 180, 180, 32, 86, 205, 80))
    foggy = list(night)
    foggy[24], foggy[25] = 200.0, -30.0
    weathers = [[list(day) if (w == 0 and 12 <= h <= 18) else list(night) for h in range(24)] for w in range(3)]
    weathers.append([list(foggy) for _ in range(24)])
    tex = Texture("corona", FORMATS["BGRA8"], 4, 4, [bytes([255, 255, 255, 255]) * 16], True)
    lights = [SkyLight("testlamp", (0.0, 0.0, 4.0), (255, 200, 100, 255), "corona", "", 100.0, 20.0, 1.0, 0.0, 0, 0, 0),
              SkyLight("testlamp", (1.0, 0.0, 4.0), (255, 0, 0, 255), "corona", "", 100.0, 20.0, 1.0, 0.0, 0, 1, 0)]
    rain = [("RAINDROP", 0.5, 1000, ["corona"]), ("RAINDROP_SMALL", 0.25, 1000, ["corona"]),
            ("RAIN_SPLASH", 0.125, 250, ["corona"]), ("RAIN_SPLASH_BIGGROW", 0.5, 5500, ["corona"]),
            ("RAIN_SPLASHUP", 0.125, 25, ["corona"])]
    return {"sha256": hashlib.sha256(b"g3sky fixture").hexdigest(), "textures": [tex],
            "timecyc": weathers, "lights": lights, "rain": rain}


__all__ += ["SkyLight", "write_sky_index", "read_sky_index", "write_timecyc", "read_timecyc", "write_lights",
            "read_lights", "write_rain", "read_rain", "read_sky", "sky_write", "sky_fixture"]
