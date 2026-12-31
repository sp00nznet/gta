"""RenderWare clumps (DFF models) of GTA III's Xbox release: frames,
atomics, geometry, materials and the env map flag.

Written from the public descriptions of the RenderWare binary stream
(GTAMods wiki "RenderWare binary stream file", "RpClump", "RwFrameList",
"RpGeometry", "RpMaterial", "Bin Mesh PLG", "Material Effects PLG",
"Native Data PLG"; librw's documentation of the same, MIT). The Xbox
native geometry layout below was established from the user's own disc
(GTA III, Xbox, Australia) and checked on every one of its 4649 native
geometries. No game data is held here.

A stream is a tree of chunks, each a 12-byte header, little-endian,
    +0  u32 type   +4  u32 size of the body   +8  u32 library version
followed by its body. The chunk types read here:
    0x01 Struct          0x02 String          0x03 Extension
    0x06 Texture         0x07 Material        0x08 Material list
    0x0E Frame list      0x0F Geometry        0x10 Clump
    0x14 Atomic          0x1A Geometry list   0x120 Material effects (MatFX)
    0x116 Skin PLG and 0x11E HAnim PLG: kept as raw bodies (see skin.py)
    0x50E Bin mesh       0x510 Native data    0x511 Xbox vertex format
    0x253F2FE Frame (node) name
Any other chunk is skipped by its size. A chunk whose size runs past its
parent raises ValueError("<file>: chunk 0x<type> at <offset> overruns").

Frame list (0x0E): Struct { u32 n; n x { f32 right[3], up[3], at[3],
pos[3]; i32 parent (-1 the root); u32 flags } }, then n Extensions, the
frame's name in a 0x253F2FE chunk (the name's bytes, no terminator).

Geometry (0x0F): Struct { u32 flags (bits below; the number of UV sets in
bits 16..23, 0 meaning 1 if TEXTURED, 2 if TEXTURED2); u32 triangles;
u32 vertices; u32 morph targets; [f32 ambient, specular, diffuse if the
version is before 3.4]; unless NATIVE: [vertices x u8 RGBA if PRELIT],
sets x vertices x f32 u, v, triangles x u16 v1, v0, material, v2; then per
morph target { f32 sphere[4]; u32 has positions; u32 has normals;
[vertices x f32 xyz]; [vertices x f32 xyz] } }, a Material list, an
Extension (Bin mesh, Native data, ...).

Material list (0x08): Struct { u32 n; n x i32 (-1 a new material, else the
index of an earlier one to share) }, then a Material per -1. Material
(0x07): Struct { u32 flags; u8 RGBA; u32 unused; u32 textured; [f32
ambient, specular, diffuse from 3.4.0.1] }, a Texture (Struct, String name,
String mask, Extension) if textured, an Extension (MatFX, ...).

MatFX on a material (0x120): u32 effects (1 bump, 2 env, 3 bump+env, 4
dual, 5 uv transform, 6 dual+uv), then two effect slots: u32 type and its
data (env map: f32 coefficient, u32 frame-buffer alpha, u32 has texture,
[Texture]; bump: f32 coefficient, u32 has bump texture, [Texture], u32 has
texture, [Texture]; dual: u32 src blend, u32 dst blend, u32 has texture,
[Texture]; uv transform and none: nothing).

The env map flag. The disc's car models carry no MatFX: GTA III sets the
vehicles' env map up at load time from each material's specular surface
property (> 0 gives an env map with that coefficient; see re3's
CVehicleModelInfo::SetEnvironmentMapCB). So Material.envmap is true for a
MatFX env map, or for specular > 0; Material.matfx_envmap tells which.

Xbox native geometry (NATIVE flag set, 0x01000000). The geometry carries no
plain arrays; its Extension holds:
  Bin mesh (0x50E): u32 flags (1 strips, 0 lists), u32 meshes, u32 total
    indices, then per mesh u32 indices, u32 material; the indices
    themselves are absent (as for every native geometry).
  Xbox vertex format (0x511): u32 fmt, 4-bit fields: bits 0..3 the
    position (5 = 3 floats), 4..7 the normal (0 none, 4 NORMPACKED3: one
    u32, x and y signed 11 bits over 1023, z signed 10 bits over 511),
    8..11 and 12..15 the UV sets (0 none, 5 = 2 floats), bit 24 a D3DCOLOR
    (u8 B, G, R, A). In a vertex they come position, normal, color, UVs.
  Native data (0x510): a Struct holding
    +0   u32 platform, 5 (Xbox)
    +4   u32 S, the size of the block from here (S counts itself)
    +8   the header, 32 bytes: u16 serial; u16 meshes; u32 primitive (5
         triangle list, 6 triangle strip); u32 vertices; u32 stride; u32
         (a pointer); u32 vertex alpha; u32, u32 (pointers)
    +40  per mesh, 24 bytes: u32 first vertex; u32 vertex count; u32
         indices; u32 offset of its u16 indices; u32, u32 (pointers)
    the index lists, each at the offset counted from 28 bytes before the
    header (the in-memory block's start: the first list begins at the
    first 16-byte boundary so counted after the mesh table, the gap filled
    with 0xCD), every index absolute and inside its mesh's vertex range;
    +4+S  the vertices, vertices x stride bytes, to the Struct's end.
  The meshes are the Bin mesh's, in order: mesh i draws with its material.
Strips become triangles (odd ones with their first two swapped), the
degenerate ones (a repeated vertex) dropped.
"""

import struct
from dataclasses import dataclass, field

__all__ = ["read_clump", "strip_to_triangles", "Clump", "Frame", "Atomic", "Geometry", "Material"]

STRUCT = 0x01
STRING = 0x02
EXTENSION = 0x03
TEXTURE = 0x06
MATERIAL = 0x07
MATERIAL_LIST = 0x08
FRAME_LIST = 0x0E
GEOMETRY = 0x0F
CLUMP = 0x10
ATOMIC = 0x14
TEXTURE_NATIVE = 0x15
TEX_DICTIONARY = 0x16
GEOMETRY_LIST = 0x1A
SKIN_PLG = 0x116
HANIM_PLG = 0x11E
MATFX = 0x120
BIN_MESH = 0x50E
NATIVE_DATA = 0x510
XBOX_VERTEX_FORMAT = 0x511
FRAME_NAME = 0x253F2FE

GEO_TRISTRIP = 0x01
GEO_POSITIONS = 0x02
GEO_TEXTURED = 0x04
GEO_PRELIT = 0x08
GEO_NORMALS = 0x10
GEO_LIGHT = 0x20
GEO_MODULATE = 0x40
GEO_TEXTURED2 = 0x80
GEO_NATIVE = 0x01000000

XBOX_PLATFORM = 5
XBOX_FMT_POS_FLOAT3 = 0x5
XBOX_FMT_NORMPACKED3 = 0x40
XBOX_FMT_UV_FLOAT2 = 0x500          # the first set; << 4 for the second
XBOX_FMT_COLOR = 0x1000000
XBOX_TRIANGLE_LIST = 5
XBOX_TRIANGLE_STRIP = 6
XBOX_INDEX_BASE = 28                # index offsets count from 28 bytes before the header

MATFX_ENVMAP_EFFECTS = (2, 3)       # env, bump + env


@dataclass
class Frame:
    name: str
    parent: int                     # -1 for a root
    matrix: tuple                   # 3 rows x 4: (right, up, at, pos) as columns; parent <- local
    hanim: bytes = None             # the raw body of its HAnim PLG (0x11E), for skin.read_hanim

    @property
    def position(self):
        return tuple(row[3] for row in self.matrix)


@dataclass
class Material:
    rgba: tuple
    texture: str                    # None when untextured
    mask: str
    specular: float
    envmap: bool                    # MatFX env map, or GTA III's specular > 0
    envmap_coeff: float             # 0.0 without an env map
    matfx_envmap: bool


@dataclass
class Geometry:
    flags: int
    native: bool
    positions: list
    normals: list                   # [] without normals
    uv_sets: list                   # a list of [(u, v)] per set
    prelight: list                  # [(r, g, b, a)], [] without
    triangles: list                 # [(a, b, c)]
    tri_materials: list             # an index into materials per triangle
    materials: list
    skin: bytes = None              # the raw Struct body of its Skin PLG (0x116), for skin.read_skin

    @property
    def uvs(self):
        return self.uv_sets[0] if self.uv_sets else []


@dataclass
class Atomic:
    frame: int
    geometry: Geometry


@dataclass
class Clump:
    frames: list = field(default_factory=list)
    atomics: list = field(default_factory=list)


def libver(ver):
    """The library version of a chunk header's version field, e.g. 0x35000."""
    if ver & 0xFFFF0000:
        return (ver >> 14 & 0x3FF00) + 0x30000 | ver >> 16 & 0x3F
    return ver << 8


class _Chunk:
    __slots__ = ("type", "ver", "at", "start", "end")

    def __init__(self, kind, ver, at, start, end):
        self.type, self.ver, self.at, self.start, self.end = kind, ver, at, start, end


class _Stream:
    def __init__(self, data, name):
        self.data = bytes(data)
        self.name = name

    def fail(self, msg):
        raise ValueError("%s: %s" % (self.name, msg))

    def header(self, at, end):
        if at + 12 > end:
            self.fail("chunk header at %d truncated (%d bytes left)" % (at, end - at))
        kind, size, ver = struct.unpack_from("<III", self.data, at)
        if at + 12 + size > end:
            self.fail("chunk 0x%X at %d overruns" % (kind, at))
        return _Chunk(kind, ver, at, at + 12, at + 12 + size)

    def children(self, parent):
        at = parent.start
        while at < parent.end:
            c = self.header(at, parent.end)
            yield c
            at = c.end

    def child(self, parent, kind, what):
        for c in self.children(parent):
            if c.type == kind:
                return c
        self.fail("no %s (chunk 0x%X) in chunk 0x%X at %d" % (what, kind, parent.type, parent.at))

    def struct(self, parent):
        """The parent's Struct, which must come first."""
        it = self.children(parent)
        c = next(it, None)
        if c is None or c.type != STRUCT:
            self.fail("chunk 0x%X at %d does not start with a Struct" % (parent.type, parent.at))
        return _Reader(self, c)

    def string(self, c):
        return self.data[c.start:c.end].split(b"\0", 1)[0].decode("latin-1")


class _Reader:
    """Reads a Struct's body in order; reading past its end fails."""

    def __init__(self, stream, c):
        self.s, self.c, self.at = stream, c, c.start

    def take(self, fmt):
        n = struct.calcsize(fmt)
        if self.at + n > self.c.end:
            self.s.fail("Struct at %d too short: needs %d bytes at %d, ends at %d"
                        % (self.c.at, n, self.at, self.c.end))
        v = struct.unpack_from(fmt, self.s.data, self.at)
        self.at += n
        return v

    def u32(self):
        return self.take("<I")[0]


def read_clump(data, name="clump"):
    """The first chunk of data must be a Clump (0x10)."""
    s = _Stream(data, name)
    top = s.header(0, len(s.data))
    if top.type != CLUMP:
        s.fail("not a clump (first chunk 0x%X)" % top.type)
    r = s.struct(top)
    n_atomics = r.u32()
    clump = Clump()
    geometries = []
    for c in s.children(top):
        if c.type == FRAME_LIST:
            clump.frames = _frames(s, c)
        elif c.type == GEOMETRY_LIST:
            gr = s.struct(c)
            n = gr.u32()
            geometries = [_geometry(s, g) for g in s.children(c) if g.type == GEOMETRY]
            if len(geometries) != n:
                s.fail("geometry list at %d says %d geometries, holds %d" % (c.at, n, len(geometries)))
        elif c.type == ATOMIC:
            clump.atomics.append(_atomic(s, c, geometries, len(clump.frames)))
    if len(clump.atomics) != n_atomics:
        s.fail("clump says %d atomics, holds %d" % (n_atomics, len(clump.atomics)))
    return clump


def _frames(s, c):
    r = s.struct(c)
    n = r.u32()
    frames = []
    for i in range(n):
        m = r.take("<12f")
        parent = r.take("<iI")[0]
        if parent >= i or parent < -1:
            s.fail("frame %d's parent %d is not an earlier frame" % (i, parent))
        matrix = tuple((m[k], m[3 + k], m[6 + k], m[9 + k]) for k in range(3))
        frames.append(Frame("", parent, matrix))
    exts = [e for e in s.children(c) if e.type == EXTENSION]
    for f, e in zip(frames, exts):
        for x in s.children(e):
            if x.type == FRAME_NAME:
                f.name = s.data[x.start:x.end].decode("latin-1")
            elif x.type == HANIM_PLG:
                f.hanim = s.data[x.start:x.end]
    return frames


def _atomic(s, c, geometries, n_frames):
    r = s.struct(c)
    frame, geo = r.take("<II")
    if frame >= n_frames:
        s.fail("atomic at %d: frame %d of %d" % (c.at, frame, n_frames))
    inline = [g for g in s.children(c) if g.type == GEOMETRY]
    if inline:                      # no geometry list: the atomic holds its own
        return Atomic(frame, _geometry(s, inline[0]))
    if geo >= len(geometries):
        s.fail("atomic at %d: geometry %d of %d" % (c.at, geo, len(geometries)))
    return Atomic(frame, geometries[geo])


def _geometry(s, c):
    r = s.struct(c)
    flags, n_tris, n_verts, n_morphs = r.take("<IIII")
    if libver(r.c.ver) < 0x34000:
        r.take("<fff")
    native = bool(flags & GEO_NATIVE)
    n_sets = flags >> 16 & 0xFF or (2 if flags & GEO_TEXTURED2 else 1 if flags & GEO_TEXTURED else 0)
    g = Geometry(flags, native, [], [], [], [], [], [], [])
    if not native:
        if flags & GEO_PRELIT:
            raw = r.take("<%dB" % (4 * n_verts))
            g.prelight = [tuple(raw[i:i + 4]) for i in range(0, len(raw), 4)]
        for _ in range(n_sets):
            uv = r.take("<%df" % (2 * n_verts))
            g.uv_sets.append(list(zip(uv[0::2], uv[1::2])))
        tris = r.take("<%dH" % (4 * n_tris))
        for i in range(0, len(tris), 4):
            g.triangles.append((tris[i + 1], tris[i], tris[i + 3]))
            g.tri_materials.append(tris[i + 2])
    if n_morphs < 1:
        s.fail("geometry at %d has no morph target" % c.at)
    for m in range(n_morphs):
        has_pos, has_normals = r.take("<4fII")[4:]
        if has_pos:
            p = r.take("<%df" % (3 * n_verts))
            if m == 0:
                g.positions = list(zip(p[0::3], p[1::3], p[2::3]))
        if has_normals:
            p = r.take("<%df" % (3 * n_verts))
            if m == 0:
                g.normals = list(zip(p[0::3], p[1::3], p[2::3]))
    g.materials = _materials(s, s.child(c, MATERIAL_LIST, "material list"))
    ext = {e.type: e for x in s.children(c) if x.type == EXTENSION for e in s.children(x)}
    if SKIN_PLG in ext:
        sk = s.struct(ext[SKIN_PLG]).c
        g.skin = s.data[sk.start:sk.end]
    if native:
        _native(s, c, g, ext, n_verts)
    elif g.triangles and len(g.positions) != n_verts:
        s.fail("geometry at %d has triangles but no positions" % c.at)
    for t in g.triangles:
        for i in t:
            if i >= len(g.positions):
                s.fail("geometry at %d: vertex index %d of %d" % (c.at, i, len(g.positions)))
    for m in g.tri_materials:
        if m >= len(g.materials):
            s.fail("geometry at %d: material %d of %d" % (c.at, m, len(g.materials)))
    return g


def _materials(s, c):
    r = s.struct(c)
    n = r.u32()
    refs = r.take("<%di" % n)
    own = [_material(s, m) for m in s.children(c) if m.type == MATERIAL]
    if sum(1 for x in refs if x < 0) != len(own):
        s.fail("material list at %d: %d new materials named, %d there" % (c.at, sum(x < 0 for x in refs), len(own)))
    out, it = [], iter(own)
    for i, x in enumerate(refs):
        if x < 0:
            out.append(next(it))
        elif x < i:
            out.append(out[x])
        else:
            s.fail("material list at %d: material %d refers to %d" % (c.at, i, x))
    return out


def _material(s, c):
    r = s.struct(c)
    _, cr, cg, cb, ca, _, textured = r.take("<I4BII")
    specular = r.take("<fff")[1] if libver(r.c.ver) > 0x30400 else 0.0
    tex = mask = None
    if textured:
        t = s.child(c, TEXTURE, "texture")
        names = [s.string(x) for x in s.children(t) if x.type == STRING]
        if not names:
            s.fail("texture at %d has no name" % t.at)
        tex, mask = names[0], (names[1] if len(names) > 1 else "")
    fx_env, fx_coeff = False, 0.0
    for e in s.children(c):
        if e.type == EXTENSION:
            for x in s.children(e):
                if x.type == MATFX:
                    fx_env, fx_coeff = _matfx_env(s, x)
    if fx_env:
        envmap, coeff = True, fx_coeff
    else:
        envmap, coeff = specular > 0, (specular if specular > 0 else 0.0)
    return Material((cr, cg, cb, ca), tex, mask, specular, envmap, coeff, fx_env)


def _matfx_env(s, c):
    """(has an env map, its coefficient) of a material's MatFX chunk."""
    r = _Reader(s, c)
    effects = r.u32()
    for _ in range(2):
        if r.at >= c.end:
            break
        kind = r.u32()
        if kind == 2:               # env map
            coeff = r.take("<fII")[0]
            return True, coeff
        if kind == 1:               # bump map: skip, an env map may follow
            r.take("<f")
            for _ in range(2):
                if r.u32():
                    t = s.header(r.at, c.end)
                    r.at = t.end
        elif kind == 4:             # dual
            r.take("<II")
            if r.u32():
                r.at = s.header(r.at, c.end).end
        elif kind not in (0, 5):
            s.fail("MatFX at %d: unknown effect %d" % (c.at, kind))
    if effects in MATFX_ENVMAP_EFFECTS:
        s.fail("MatFX at %d says env map, holds none" % c.at)
    return False, 0.0


def strip_to_triangles(strip):
    """A triangle strip as a list of triangles: odd ones swap their first
    two to keep the winding; the degenerate ones are dropped."""
    out = []
    for i in range(len(strip) - 2):
        a, b, c = strip[i], strip[i + 1], strip[i + 2]
        if a == b or b == c or a == c:
            continue
        out.append((b, a, c) if i & 1 else (a, b, c))
    return out


def _unpack_normal(v):
    x, y, z = v & 0x7FF, v >> 11 & 0x7FF, v >> 22 & 0x3FF
    return ((x - 0x800 if x & 0x400 else x) / 1023,
            (y - 0x800 if y & 0x400 else y) / 1023,
            (z - 0x400 if z & 0x200 else z) / 511)


def _native(s, geo_chunk, g, ext, n_verts):
    where = "geometry at %d" % geo_chunk.at
    for kind, what in ((NATIVE_DATA, "native data"), (BIN_MESH, "bin mesh"), (XBOX_VERTEX_FORMAT, "vertex format")):
        if kind not in ext:
            s.fail("%s is native but has no %s (chunk 0x%X)" % (where, what, kind))
    st = s.struct(ext[NATIVE_DATA])
    platform, size = st.take("<II")
    if platform != XBOX_PLATFORM:
        s.fail("%s: native data for platform %d, not the Xbox" % (where, platform))
    base = st.at - 4                             # S counts from its own field
    head = st.at
    if base + size > st.c.end or size < 4 + 32:
        s.fail("%s: native block of %d bytes in a Struct of %d" % (where, size, st.c.end - st.c.start))
    _, n_meshes, prim, nv, stride = st.take("<HHIII")
    st.take("<IIII")
    meshes = [st.take("<6I")[:4] for _ in range(n_meshes)]
    vb = base + size
    if nv != n_verts:
        s.fail("%s: native data has %d vertices, the geometry %d" % (where, nv, n_verts))
    if vb + nv * stride != st.c.end:
        s.fail("%s: %d vertices of %d bytes do not end the native data" % (where, nv, stride))
    if prim not in (XBOX_TRIANGLE_LIST, XBOX_TRIANGLE_STRIP):
        s.fail("%s: native primitive type %d" % (where, prim))

    bm = _Reader(s, ext[BIN_MESH])
    bm_flags, bm_n, _ = bm.take("<III")
    bm_meshes = [bm.take("<II") for _ in range(bm_n)]
    if bm_n != n_meshes or (bm_flags & 1) != (prim == XBOX_TRIANGLE_STRIP):
        s.fail("%s: bin mesh (%d meshes, flags %d) does not match the native data (%d, primitive %d)"
               % (where, bm_n, bm_flags, n_meshes, prim))
    for i, (first, count, n_idx, off) in enumerate(meshes):
        if bm_meshes[i][0] != n_idx:
            s.fail("%s: mesh %d has %d indices, the bin mesh says %d" % (where, i, n_idx, bm_meshes[i][0]))
        at = head - XBOX_INDEX_BASE + off
        if at < head + 32 + 24 * n_meshes or at + 2 * n_idx > vb:
            s.fail("%s: mesh %d's indices at %d run outside the index block" % (where, i, at))
        idx = struct.unpack_from("<%dH" % n_idx, s.data, at)
        for k in idx:
            if not first <= k < first + count:
                s.fail("%s: mesh %d index %d outside its vertices %d..%d" % (where, i, k, first, first + count - 1))
        if prim == XBOX_TRIANGLE_STRIP:
            tris = strip_to_triangles(idx)
        else:
            if n_idx % 3:
                s.fail("%s: mesh %d's list of %d indices is not whole triangles" % (where, i, n_idx))
            tris = [t for t in zip(idx[0::3], idx[1::3], idx[2::3]) if len(set(t)) == 3]
        g.triangles += tris
        g.tri_materials += [bm_meshes[i][1]] * len(tris)

    fmt = _Reader(s, ext[XBOX_VERTEX_FORMAT]).u32()
    if fmt & 0xF != 5 or fmt & ~0x100FFFF:
        s.fail("%s: Xbox vertex format 0x%X not understood" % (where, fmt))
    normal = fmt >> 4 & 0xF
    sets = [fmt >> 8 & 0xF, fmt >> 12 & 0xF]
    if normal not in (0, 4) or any(t not in (0, 5) for t in sets) or (sets[1] and not sets[0]):
        s.fail("%s: Xbox vertex format 0x%X not understood" % (where, fmt))
    n_sets = sum(1 for t in sets if t)
    want = 12 + (4 if normal else 0) + (4 if fmt & XBOX_FMT_COLOR else 0) + 8 * n_sets
    if want != stride:
        s.fail("%s: Xbox vertex format 0x%X makes %d-byte vertices, the stride is %d" % (where, fmt, want, stride))
    d = s.data
    g.uv_sets = [[] for _ in range(n_sets)]
    for v in range(nv):
        at = vb + v * stride
        g.positions.append(struct.unpack_from("<3f", d, at))
        at += 12
        if normal:
            g.normals.append(_unpack_normal(struct.unpack_from("<I", d, at)[0]))
            at += 4
        if fmt & XBOX_FMT_COLOR:
            b, gr, r, a = d[at:at + 4]
            g.prelight.append((r, gr, b, a))
            at += 4
        for k in range(n_sets):
            g.uv_sets[k].append(struct.unpack_from("<2f", d, at))
            at += 8
