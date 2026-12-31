#!/usr/bin/env python3
"""Convert the cars of the user's own GTA III Xbox disc image into the cache
folder GTA2's 3D view draws them from (format v3: tools/gta3_xbox/cache.py).

    python3 tools/gta3_xbox_cars.py convert <iso> <outdir> [--derived PATH]
    python3 tools/gta3_xbox_cars.py fixture <outdir>       (v1, for the C loader's tests)
    python3 tools/gta3_xbox_cars.py fixture-v2 <outdir>
    python3 tools/gta3_xbox_cars.py fixture-v3 <outdir>

For the user's own copy of the game only: the disc image is read, never
changed, and the output goes to a local folder outside the repository
(build-macos/bin/gta3-cars/ is git-ignored). Standard library only.

What is read from the disc:
  data/default.ide    the "cars" section (id, model, txd, type, handling,
                      name, class, frequency, level, comprules, wheel model
                      id, wheel scale; only type "car" is converted) and the
                      "objs" section, which names the wheel model ids.
  data/carcols.dat    the colour palette ("col") and each model's colour
                      pairs ("car"), as GTA III's LoadVehicleColours reads
                      them: at most 16 indices (8 pairs) a line, and a
                      later line for a model replaces an earlier one. Only
                      "col", "car" and "end" switch the section.
  models/gta3.img     <model>.dff and <txd>.txd of each car, wheels.txd.
  models/generic.txd  the shared textures (on this disc there is no
                      vehicle.txd).
  models/Generic/wheels.DFF  the wheel models: the atomic "<wheel>_l0" is
                      the wheel's model, as GTA III's model-file loader
                      names it, and it gets a fresh frame there, so its
                      frames' offsets are dropped (an identity transform).

What is kept of a car: an atomic whose frame name contains "_lo"
(removed by the game) or "_vlo" (the far LOD) is dropped; the rest ("*_hi*",
"*_ok*", "extraN") is kept, and so are the "_dam" parts (GTA III hides them
until the car is damaged; re3's CVehicleModelInfo::SetAtomicRendererCB and
HideDamagedAtomicCB). A part has a dam flag and its pair: the _ok part of a
_dam part and back, matched by the name without "_ok" or "_dam". The
bounding box is over the parts that are not _dam. Each part's transform is its frame chain up to, not including, the
clump's root frame (the game sets that to the vehicle's matrix). The
bounding box is over the parts kept (not _dam) after their transforms. The named
dummy points (the cache's "wheel points" block) are the frames named
wheel_*_dummy, in frame order, then GTA III's "headlights" and "taillights"
dummies when the car has them (a reader tells them apart by name: the
wheels start with "wheel_"); each is the frame's model-space position. The fx points "engine" and
"exhaust" are the model's dummies of those names when it has them, else from
the bounding box: the engine at (0, 0.75 max.y, 0.6 max.z), the exhaust at
(0.5 min.x, min.y, 0.2 max.z).

The people points (cache.PEOPLE_DUMMIES: ped_frontseat, ped_backseat and the
four door_*_dummy hinges) are the model's frames of those names, the first of
each, matched without regard to case, in model space as the wheel points are;
a car lacking one just has no such point.

The weapons: every "objs" entry of default.ide that has an atomic "<name>_l0"
in models/Generic/weapons.dff becomes a rigid one-part model "weapon_<name>"
at the identity (as the wheels are), textures from generic.txd, then models/misc.txd
(where the disc keeps the weapons' own, colt_all ...), listed in
the index's weapon lines. Without that file there are none. Each carries
one fx point, "muzzle", where GTA2's 3D view puts the GTA III muzzle flash:
data/weapon.dat's fire offset (columns L, M, N) of the line whose model id
(column V) is the weapon's objs id, when the disc has the file and that
offset is not (0, 0, 0) (re3 takes it in the right hand's frame, the frame
it attaches the weapon's atomic to: so it is a point of the weapon's model
space, and the 3D view takes it through the weapon's drawn matrix); else
the middle of the model box's face at the far end (from the origin, the
hand) of its longest side.

The derived models (tools/gta3_xbox/derived.txt, or --derived PATH; grammar
in gta3_xbox/derive.py): a list of "<name> <source> <op> ..." lines applied in
order after the cars. A source is a car or an earlier derived model; an IDE
entry of type "train" is built like a car (no wheel, wheel scale 1.0) only as
a source, when the list names it: it is not written or indexed, and its
textures go into textures.bin when it is built. Each derived model is written
as <name>.g3m with an index line "car <name> <name>.g3m"; one that cannot be
made (no source, no period ...) is not written and the summary says why. A
derived name equal to a GTA III car is an error.

The particle textures (the index's fx lines, FX_TEXTURES below) are taken
from models/particle.txd by name, 2 to 6 a role, in phase order.

The sub-mesh env map follows GTA III's vehicle rule (re3's
CVehicleModelInfo::SetEnvironmentMapCB): a material with specular > 0 is
env mapped, any other is not, MatFX or not. Paint: material colour 60,255,0
is the primary colour, 255,0,175 the secondary.

Textures are looked up by name, ignoring case: a car's own .txd, then
generic.txd; a wheel's in wheels.txd, then generic.txd. Only the textures
the kept parts use are stored, each once, and GTA III's vehicle env map:
"reflection01" of models/particle.txd (re3's CVehicleModelInfo takes it
from there), under its own name, when the disc has it (the summary says).

A bad image (not XDVDFS, a missing file, a damaged LZO block or RenderWare
chunk) stops the conversion with one line naming the problem and exit code
2. The output is written into <outdir>.tmp and renamed only when whole.
"""

import argparse
import collections
import hashlib
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gta3_xbox import cache, derive, img, rw, txd, xdvdfs  # noqa: E402

PROG = "gta3_xbox_cars"
IDENTITY = ((1.0, 0.0, 0.0, 0.0), (0.0, 1.0, 0.0, 0.0), (0.0, 0.0, 1.0, 0.0))
DROPPED_PARTS = ("_lo", "_vlo")
# GTA III's particle sprites of models/particle.txd, per role, in phase order.
FX_TEXTURES = (("smoke", ("smokeII_1", "smokeII_2", "smokeII_3", "smokeII_4")),
               ("fire", ("flame1", "flame5")),
               ("explosion", ("explo01", "explo04", "explo07", "explo10", "explo13")),
               ("flame", ("flame01", "flame05", "flame09", "flame13", "flame17", "flame21")))
# GTA III's blob shadows of models/particle.txd (re3's CShadows loads them by name): under cars, under people.
SHADOW_TEXTURES = ("shad_car", "shad_ped")
# GTA III's corona of models/particle.txd (re3's CCoronas loads it by name): the glow of lamps and lights.
CORONA_TEXTURES = ("corona",)
# GTA III's water texture of models/particle.txd: the 3D view of GTA2 draws its water tiles with it.
WATER_TEXTURES = ("water_old",)
# GTA III's shot textures of models/particle.txd, with the blend mode of their draw: the muzzle flashes, the
# tracer, the white of the sparks and the star of the corona add (BC1), the bullet's hit smoke blends (BC3).
# bloodsplat2 and bloodpool_64 are not here: blood is not drawn from GTA III's textures.
SHOT_TEXTURES = (("gunflash1", "add"), ("gunflash2", "add"), ("gunflash3", "add"), ("gunflash4", "add"),
                 ("streek", "add"), ("white", "add"), ("coronastar", "add"), ("bullethitsmoke", "blend"))
SHOT_FORMATS = {"add": "BC1", "blend": "BC3"}
# What env_map returns: the env map's summary, the index's fx lines, then what the summary says of the
# sprites, shadows, coronas, water and shots.
ParticlePass = collections.namedtuple("ParticlePass", "env fx fx_say shad_say corona_say water_say shots_say")
LIGHT_DUMMIES = ("headlights", "taillights")
PEOPLE_DUMMIES = cache.PEOPLE_DUMMIES
WEAPONS_DFF = "models/Generic/weapons.dff"
WEAPON_DAT = "data/weapon.dat"        # the weapons' data: the fire offset (L, M, N) and the model id (V) of each
WEAPON_DAT_FIELDS = 22                # A..W but O (the file's own header: no column O)
MISC_TXD = "models/misc.txd"          # holds the weapons' textures (colt_all, ak47_all ...) on the disc
ENV_MAP = "reflection01"            # the cars' env map, in particle.txd (lower case: the dicts' keys)
CARCOLS_SECTIONS = ("col", "car")
MAX_COLOUR_PAIRS = 8                # GTA III reads at most 16 indices a line
DERIVED_LIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "gta3_xbox", "derived.txt")
CACHE_FILE = re.compile(r"^(index\.txt|textures\.bin|[^/]+\.g3m)$")


class Skip(Exception):
    """A car that is not converted, with the reason."""


# -- the text files -----------------------------------------------------------

def parse_ide(text, name="default.ide"):
    """(cars, wheel names by id). cars: dicts with id, model, txd, type,
    wheel_id and wheel_scale (the last two None if absent)."""
    section, cars, objs = None, [], {}
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if "," not in line:
            section = None if line.lower() == "end" else line.lower()
            continue
        f = [x.strip() for x in line.split(",")]
        while f and not f[-1]:
            f.pop()
        try:
            if section == "objs":
                objs[int(f[0])] = f[1]
            elif section == "cars":
                if len(f) < 10:
                    raise ValueError("%d fields" % len(f))
                car = {"id": int(f[0]), "model": f[1], "txd": f[2], "type": f[3].lower(),
                       "wheel_id": None, "wheel_scale": None}
                if car["type"] == "car":
                    if len(f) < 12:
                        raise ValueError("a car without its wheel model id and scale")
                    car["wheel_id"], car["wheel_scale"] = int(f[10]), float(f[11])
                cars.append(car)
        except (ValueError, IndexError) as e:
            raise ValueError("%s line %d: %r: %s" % (name, n, raw.strip(), e)) from None
    return cars, objs


def parse_weapon_dat(text, name="weapon.dat"):
    """{model id: (x, y, z)}: each weapon line's fire offset (its fields 12-14,
    the header's L, M, N) by its model id (field 21, V), for the lines with a
    model (V not -1) and an offset that is not (0, 0, 0). '#' starts a
    comment; the line ENDWEAPONDATA ends the data."""
    out = {}
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if line.upper() == "ENDWEAPONDATA":
            break
        f = line.split()
        try:
            if len(f) < WEAPON_DAT_FIELDS:
                raise ValueError("%d fields, not %d" % (len(f), WEAPON_DAT_FIELDS))
            offset, model = tuple(float(x) for x in f[11:14]), int(f[20])
        except ValueError as e:
            raise ValueError("%s line %d: %r: %s" % (name, n, raw.strip(), e)) from None
        if model >= 0 and any(offset):
            out[model] = offset
    return out


def parse_carcols(text, name="carcols.dat"):
    """{model (lower case): [((r, g, b), (r, g, b))]}."""
    section, palette, pairs = None, [], {}
    for n, raw in enumerate(text.splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        words = [w for w in re.split(r"[\s,]+", line) if w]
        if len(words) == 1 and words[0].lower() in CARCOLS_SECTIONS + ("end",):
            section = None if words[0].lower() == "end" else words[0].lower()
            continue
        try:
            if section is None:
                raise ValueError("outside a col or car section")
            if section == "col":
                rgb = tuple(int(w) for w in words[:3])
                if len(rgb) != 3 or any(not 0 <= c <= 255 for c in rgb):
                    raise ValueError("not a colour")
                palette.append(rgb)
            elif section == "car":
                nums = [int(w) for w in words[1:2 * MAX_COLOUR_PAIRS + 1]]
                if len(nums) % 2:
                    raise ValueError("an odd number of colour indices")
                for c in nums:
                    if not 0 <= c < len(palette):
                        raise ValueError("colour %d of %d" % (c, len(palette)))
                pairs[words[0].lower()] = [(palette[a], palette[b]) for a, b in zip(nums[0::2], nums[1::2])]
        except ValueError as e:
            raise ValueError("%s line %d: %r: %s" % (name, n, raw.strip(), e)) from None
    return pairs


# -- geometry -----------------------------------------------------------------

def mat_mul(a, b):
    """a after b, both 3x4 (rows of right, up, at, pos columns)."""
    return tuple(tuple(sum(a[r][k] * b[k][c] for k in range(3)) + (a[r][3] if c == 3 else 0.0)
                       for c in range(4)) for r in range(3))


def apply(m, p):
    return tuple(m[r][0] * p[0] + m[r][1] * p[1] + m[r][2] * p[2] + m[r][3] for r in range(3))


def model_matrices(clump, name):
    """Each frame's transform into the clump's root frame (the root itself
    is the identity: the game puts the vehicle's matrix there)."""
    out = []
    for i, f in enumerate(clump.frames):
        if f.parent < 0:
            out.append(IDENTITY)
        else:
            out.append(mat_mul(out[f.parent], f.matrix))
    if not out:
        raise ValueError("%s: no frames" % name)
    return out


def vertex_normals(g):
    """Smooth normals from the triangles, for a geometry stored without them."""
    acc = [[0.0, 0.0, 0.0] for _ in g.positions]
    for a, b, c in g.triangles:
        pa, pb, pc = g.positions[a], g.positions[b], g.positions[c]
        u = [pb[k] - pa[k] for k in range(3)]
        v = [pc[k] - pa[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        for i in (a, b, c):
            for k in range(3):
                acc[i][k] += n[k]
    out = []
    for n in acc:
        length = math.sqrt(sum(x * x for x in n))
        out.append(tuple(x / length for x in n) if length > 0 else (0.0, 0.0, 1.0))
    return out


class Textures:
    """Resolves texture names to textures.bin indices, storing each once."""

    def __init__(self, writer):
        self.writer = writer
        self.missing = []           # (model, texture name)

    def index(self, name, dicts, model):
        key = name.lower()
        for d in dicts:
            t = d.get(key)
            if t is not None:
                if t.format not in cache.FORMATS:
                    raise ValueError("texture %r of %s: format %s has no cache format" % (t.name, model, t.format))
                return self.writer.add(cache.Texture(t.name, cache.FORMATS[t.format], t.w, t.h, t.mips,
                                                     t.has_alpha))
        if (model, name) not in self.missing:
            self.missing.append((model, name))
        return cache.NO_TEXTURE


def make_part(name, matrix, g, dicts, textures, model):
    normals = g.normals or vertex_normals(g)
    uvs = g.uvs or [(0.0, 0.0)] * len(g.positions)
    prelight = g.prelight or [(0, 0, 0, 255)] * len(g.positions)
    verts = [tuple(p) + tuple(n) + tuple(uv) + tuple(c) for p, n, uv, c in zip(g.positions, normals, uvs, prelight)]
    indices, subs = [], []
    for mi, mat in enumerate(g.materials):
        tris = [t for t, m in zip(g.triangles, g.tri_materials) if m == mi]
        if not tris:
            continue
        rgb = tuple(mat.rgba[:3])
        paint = 1 if rgb == cache.PAINT_PRIMARY else 2 if rgb == cache.PAINT_SECONDARY else 0
        tex = textures.index(mat.texture, dicts, model) if mat.texture else cache.NO_TEXTURE
        subs.append(cache.SubMesh(len(indices), 3 * len(tris), tex, paint, 1 if mat.specular > 0 else 0,
                                  tuple(mat.rgba)))
        for t in tris:
            indices += t
    flat = tuple(x for row in matrix for x in row)
    return cache.Part(name, flat, verts, indices, subs)


def bbox(parts_with_matrices, what):
    lo, hi = [math.inf] * 3, [-math.inf] * 3
    for matrix, g in parts_with_matrices:
        for p in g.positions:
            q = apply(matrix, p)
            for k in range(3):
                lo[k], hi[k] = min(lo[k], q[k]), max(hi[k], q[k])
    if lo[0] == math.inf:
        raise ValueError("%s: no vertices in the parts kept" % what)
    return tuple(lo), tuple(hi)


def car_model(clump, car, wheel_name, colpairs, dicts, textures):
    mats = model_matrices(clump, car["model"])
    kept = []
    for a in clump.atomics:
        fname = clump.frames[a.frame].name
        if any(s in fname for s in DROPPED_PARTS):
            continue
        kept.append((fname, mats[a.frame], a.geometry))
    if not kept:
        raise Skip("no parts kept")
    parts = [make_part(n, m, g, dicts, textures, car["model"]) for n, m, g in kept]
    for part, (dam, pair) in zip(parts, cache.pair_parts([p.name for p in parts])):
        part.dam, part.pair = dam, pair
    lo, hi = bbox([(m, g) for n, m, g in kept if "_dam" not in n], car["model"])
    def where(i):
        return tuple(mats[i][r][3] for r in range(3))
    points = [(f.name, where(i)) for i, f in enumerate(clump.frames)
              if f.name.startswith("wheel_") and f.name.endswith("_dummy")]
    for light in LIGHT_DUMMIES:
        points += [(f.name, where(i)) for i, f in enumerate(clump.frames) if f.name.lower() == light][:1]
    fx_points = []
    for name, guess in (("engine", (0.0, 0.75 * hi[1], 0.6 * hi[2])),
                        ("exhaust", (0.5 * lo[0], lo[1], 0.2 * hi[2]))):
        found = [where(i) for i, f in enumerate(clump.frames) if f.name.lower() == name]
        fx_points.append((name, found[0] if found else guess))
    people = []
    for name in PEOPLE_DUMMIES:
        found = [where(i) for i, f in enumerate(clump.frames) if f.name.lower() == name]
        if found:
            people.append((name, found[0]))
    return cache.Model(lo, hi, colpairs, wheel_name, car["wheel_scale"], points, parts, fx_points, people)


def wheel_model(clump, wheel, dicts, textures):
    want = (wheel + "_l0").lower()
    atoms = [a for a in clump.atomics if clump.frames[a.frame].name.lower() == want]
    if len(atoms) != 1:
        raise ValueError("wheels.DFF: %d atomics named %s_l0" % (len(atoms), wheel))
    name, g = clump.frames[atoms[0].frame].name, atoms[0].geometry
    part = make_part(name, IDENTITY, g, dicts, textures, wheel)
    lo, hi = bbox([(IDENTITY, g)], wheel)
    return cache.Model(lo, hi, [], "", 1.0, [], [part])


def muzzle_point(lo, hi, fire):
    """A weapon's muzzle (model space): its fire offset fire, unless that is
    None or (0, 0, 0); else the middle of the box lo..hi's face at the far end
    of its longest side (the first on a tie): the end farther from the origin
    (the hand), the positive one on a tie."""
    if fire is not None and any(fire):
        return tuple(fire)
    side = [hi[k] - lo[k] for k in range(3)]
    k = side.index(max(side))
    mid = [0.5 * (lo[j] + hi[j]) for j in range(3)]
    mid[k] = hi[k] if abs(hi[k]) >= abs(lo[k]) else lo[k]
    return tuple(mid)


def weapon_model(clump, name, dicts, textures, fire=None):
    """The model of the weapon "name": the atomic "<name>_l0" at the identity
    (as the wheels are: the game gives it a fresh frame), or None. Its one fx
    point is "muzzle" (muzzle_point of its box and fire, its fire offset)."""
    want = (name + "_l0").lower()
    atoms = [a for a in clump.atomics if clump.frames[a.frame].name.lower() == want]
    if not atoms:
        return None
    if len(atoms) != 1:
        raise ValueError("weapons.dff: %d atomics named %s_l0" % (len(atoms), name))
    part = make_part(clump.frames[atoms[0].frame].name, IDENTITY, atoms[0].geometry, dicts, textures, name)
    lo, hi = bbox([(IDENTITY, atoms[0].geometry)], name)
    return cache.Model(lo, hi, [], "", 1.0, [], [part], [("muzzle", muzzle_point(lo, hi, fire))])


# -- the conversion -----------------------------------------------------------

def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def read_dict(data, name):
    return {t.name.lower(): t for t in txd.read_txd(data, name)}


def env_map(disc, textures):
    """GTA III's vehicle env map, "reflection01" of models/particle.txd (re3's
    CVehicleModelInfo loads it from there by name for the cars' env-mapped
    materials), stored in textures.bin under its own name like any texture.
    Also stores the particle sprites (FX_TEXTURES) and the blob shadows
    (SHADOW_TEXTURES, by name, no index line: the 3D view finds them in
    textures.bin), GTA III's corona (CORONA_TEXTURES, the same way) and the
    water (WATER_TEXTURES, the same way) and the shots (SHOT_TEXTURES, the same
    way, those whose format fits their blend mode) of the same file.
    Returns a ParticlePass."""
    if not any(p.lower() == "models/particle.txd" for p, _ in disc.list()):
        none = "none (no models/particle.txd)"
        return ParticlePass(none, [], none, none + "; the 3D view keeps the dark rectangle", none,
                            none + "; the 3D view keeps the tiles", none)
    particle = read_dict(disc.read("models/particle.txd"), "particle.txd")
    fx, absent = [], []
    for role, names in FX_TEXTURES:
        for n in names:
            if n.lower() in particle:
                textures.index(n, (particle,), "particle")
                fx.append((role, particle[n.lower()].name))
            else:
                absent.append(n)
    counts = ", ".join("%s %d" % (role, sum(1 for r, _ in fx if r == role)) for role, _ in FX_TEXTURES)
    fx_say = counts + ("; not in particle.txd: " + ", ".join(absent) if absent else "")
    shad = [n for n in SHADOW_TEXTURES if n in particle]
    for n in shad:
        textures.index(n, (particle,), "particle")
    lost = [n for n in SHADOW_TEXTURES if n not in particle]
    shad_say = ", ".join(shad) + " from particle.txd" if shad else "none"
    if lost:
        shad_say += "; not in particle.txd: %s; the 3D view keeps the dark rectangle" % ", ".join(lost)
    glow = [n for n in CORONA_TEXTURES if n in particle]
    for n in glow:
        textures.index(n, (particle,), "particle")
    dark = [n for n in CORONA_TEXTURES if n not in particle]
    corona_say = ", ".join(glow) + " from particle.txd" if glow else "none"
    if dark:
        corona_say += "; not in particle.txd: " + ", ".join(dark)
    wet = [n for n in WATER_TEXTURES if n in particle]
    for n in wet:
        textures.index(n, (particle,), "particle")
    dry = [n for n in WATER_TEXTURES if n not in particle]
    water_say = ", ".join(wet) + " from particle.txd" if wet else "none"
    if dry:
        water_say += "; not in particle.txd: %s; the 3D view keeps the tiles" % ", ".join(dry)
    shots, gone, wrong = [], [], []
    for n, mode in SHOT_TEXTURES:
        t = particle.get(n)
        if t is None:
            gone.append(n)
        elif t.format != SHOT_FORMATS[mode]:
            wrong.append("%s (%s, wants %s)" % (n, t.format, SHOT_FORMATS[mode]))
        else:
            textures.index(n, (particle,), "particle")
            shots.append(n)
    shots_say = ", ".join(shots) + " from particle.txd" if shots else "none"
    if gone:
        shots_say += "; not in particle.txd: " + ", ".join(gone)
    if wrong:
        shots_say += "; wrong format (left out): " + ", ".join(wrong)
    rest = (fx, fx_say, shad_say, corona_say, water_say, shots_say)
    if ENV_MAP not in particle:
        return ParticlePass("none (no %s in particle.txd)" % ENV_MAP, *rest)
    textures.index(ENV_MAP, (particle,), "env map")
    return ParticlePass("%s from particle.txd" % particle[ENV_MAP].name, *rest)


def convert_into(iso, folder, derived_path=DERIVED_LIST):
    """Writes the cache into the empty folder; returns the summary lines."""
    with open(derived_path, encoding="utf-8") as f:
        derived = derive.parse_list(f.read(), os.path.basename(derived_path))
    named = {d.source.lower() for d in derived}
    with xdvdfs.Disc(iso) as disc:
        sha = sha256_file(iso)
        cars, objs = parse_ide(disc.read("data/default.ide").decode("latin-1"))
        colours = parse_carcols(disc.read("data/carcols.dat").decode("latin-1"))
        arc = img.Archive(disc.read("models/gta3.dir"), disc.reader("models/gta3.img"))
        in_arc = {n.lower() for n in arc.names()}

        def entry(name):
            return img.unpack_xbox(arc.read(name), name)

        generic = {}
        if any(p.lower() == "models/generic.txd" for p, _ in disc.list()):
            generic = read_dict(disc.read("models/generic.txd"), "generic.txd")
        writer = cache.TextureWriter(os.path.join(folder, "textures.bin"))
        try:
            textures = Textures(writer)
            done, skipped, wheels = [], [], []
            sources = {}                                     # the models the derived list names
            have = dict.fromkeys(PEOPLE_DUMMIES, 0)          # cars with each people point
            unpaired = []                                    # (car, its _ok/_dam parts with no other state)

            def build(car, wheel, colpairs):
                m = car["model"]
                for f in (m + ".dff", car["txd"] + ".txd"):
                    if f.lower() not in in_arc:
                        raise Skip("no %s in gta3.img" % f)
                own = read_dict(entry(car["txd"] + ".txd"), car["txd"] + ".txd")
                clump = rw.read_clump(entry(m + ".dff"), m + ".dff")
                return car_model(clump, car, wheel, colpairs, (own, generic), textures)

            for car in cars:
                m = car["model"]
                try:
                    if car["type"] == "train":              # a source for the derived list, never written
                        if m.lower() in named:
                            sources[m.lower()] = build(dict(car, wheel_scale=1.0), "", [])
                        continue
                    if car["type"] != "car":
                        raise Skip(car["type"])
                    wheel = objs.get(car["wheel_id"])
                    if wheel is None:
                        raise ValueError("default.ide: car %s's wheel model id %d is not in objs"
                                         % (m, car["wheel_id"]))
                    model = build(car, wheel, colours.get(m.lower(), []))
                except Skip as s:
                    skipped.append("%s (%s)" % (m, s))
                    continue
                if m.lower() in named:
                    sources[m.lower()] = model
                f = m.lower() + ".g3m"
                cache.write_model(os.path.join(folder, f), model, cache.VERSION_3)
                done.append((m, f))
                lost = [p.name for p in model.parts if p.pair < 0 and ("_ok" in p.name or "_dam" in p.name)]
                if lost:
                    unpaired.append((m, lost))
                for n, _ in model.people_points:
                    have[n] += 1
                if wheel not in wheels:
                    wheels.append(wheel)

            particle_pass = env_map(disc, textures)

            taken = {c["model"].lower() for c in cars}
            made, not_written = [], []
            for d in derived:
                if d.name.lower() in taken:
                    raise ValueError("%s: a derived model named like GTA III's car %s" % (derived_path, d.name))
                if d.source.lower() not in sources:
                    not_written.append("%s (no model %s)" % (d.name, d.source))
                    continue
                model, say = derive.derive(sources, d)
                if model is None:
                    not_written.append("%s (%s)" % (d.name, say.split(": ", 1)[-1]))
                    continue
                f = d.name.lower() + ".g3m"
                cache.write_model(os.path.join(folder, f), model, cache.VERSION_3)
                sources[d.name.lower()] = model
                made.append((d.name, f, say))

            wheel_files = []
            if wheels:
                wclump = rw.read_clump(disc.read("models/Generic/wheels.DFF"), "wheels.DFF")
                wdicts = (read_dict(entry("wheels.txd"), "wheels.txd") if "wheels.txd" in in_arc else {}, generic)
                for w in wheels:
                    f = w.lower() + ".g3m"
                    cache.write_model(os.path.join(folder, f), wheel_model(wclump, w, wdicts, textures),
                                      cache.VERSION_3)
                    wheel_files.append((w, f))
            weapon_files, muzzle_dat, muzzle_box = [], 0, []
            has_weapons_dff = any(p.lower() == WEAPONS_DFF.lower() for p, _ in disc.list())
            has_weapon_dat = any(p.lower() == WEAPON_DAT for p, _ in disc.list())
            if has_weapons_dff:
                kclump = rw.read_clump(disc.read(WEAPONS_DFF), "weapons.dff")
                misc = (read_dict(disc.read(MISC_TXD), "misc.txd")
                        if any(p.lower() == MISC_TXD for p, _ in disc.list()) else {})
                fire = {}                                    # an objs name -> its fire offset
                if has_weapon_dat:
                    for mid, off in parse_weapon_dat(disc.read(WEAPON_DAT).decode("latin-1")).items():
                        if mid in objs:
                            fire.setdefault(objs[mid].lower(), off)
                for w in dict.fromkeys(objs.values()):
                    model = weapon_model(kclump, w, (generic, misc), textures, fire.get(w.lower()))
                    if model is None:
                        continue
                    if w.lower() in fire:
                        muzzle_dat += 1
                    else:
                        muzzle_box.append(w)
                    f = "weapon_%s.g3m" % w.lower()
                    cache.write_model(os.path.join(folder, f), model, cache.VERSION_3)
                    weapon_files.append((w, f))
        finally:
            writer.close()
        listed = done + [(n, f) for n, f, _ in made]
        cache.write_index(os.path.join(folder, "index.txt"), sha, listed, wheel_files, particle_pass.fx, cache.VERSION_3, weapon_files)

    lines = ["converted %d cars, %d wheels, %d textures; skipped: %s"
             % (len(done), len(wheel_files), writer.count, ", ".join(skipped) or "none"),
             "env map: " + particle_pass.env,
             "fx textures: " + particle_pass.fx_say,
             "shadows: " + particle_pass.shad_say,
             "coronas: " + particle_pass.corona_say,
             "water: " + particle_pass.water_say,
             "shots: " + particle_pass.shots_say]
    lines.append("people points: frontseat %d, backseat %d, doors lf %d rf %d lr %d rr %d"
                 % (have["ped_frontseat"], have["ped_backseat"], have["door_lf_dummy"], have["door_rf_dummy"],
                    have["door_lr_dummy"], have["door_rr_dummy"]))
    if weapon_files:
        lines.append("weapons: %s from weapons.dff; muzzles: %d from weapon.dat's fire offsets%s, the box's far end for %s"
                     % (", ".join(n for n, _ in weapon_files), muzzle_dat,
                        "" if has_weapon_dat else " (no %s)" % WEAPON_DAT, ", ".join(muzzle_box) or "none"))
    elif has_weapons_dff:
        lines.append("weapons: none (no atomic <name>_l0 of an objs entry in weapons.dff)")
    else:
        lines.append("weapons: none (no models/Generic/weapons.dff)")
    lines.append("derived: %s; not written: %s" % (", ".join(say for _, _, say in made) or "none",
                                                   ", ".join(not_written) or "none"))
    if unpaired:
        lines.append("unpaired: " + "; ".join("%s %s" % (m, " ".join(ns)) for m, ns in unpaired))
    if textures.missing:
        by_model = {}
        for model, name in textures.missing:
            by_model.setdefault(model, []).append(name)
        lines.append("textures not found (drawn untextured): "
                     + "; ".join("%s: %s" % (k, ", ".join(v)) for k, v in by_model.items()))
    return lines


def write_atomically(outdir, fill):
    """cache.write_atomically for this tool's cache folder."""
    return cache.write_atomically(outdir, fill, CACHE_FILE, "cars")


def main(argv=None):
    ap = argparse.ArgumentParser(prog="gta3_xbox_cars.py",
                                 description="Convert the cars of your own GTA III Xbox disc image for GTA2's 3D view.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("convert", help="convert the disc image's cars into a cache folder")
    c.add_argument("iso")
    c.add_argument("outdir")
    c.add_argument("--derived", default=DERIVED_LIST, metavar="PATH",
                   help="the list of derived models (default: gta3_xbox/derived.txt beside this tool)")
    f = sub.add_parser("fixture", help="write a tiny synthetic cache (no disc needed), for tests")
    f.add_argument("outdir")
    f2 = sub.add_parser("fixture-v2", help="write a tiny synthetic v2 cache (dents, engine, fire), for tests")
    f2.add_argument("outdir")
    f3 = sub.add_parser("fixture-v3", help="write a tiny synthetic v3 cache (seats, doors, a weapon), for tests")
    f3.add_argument("outdir")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "convert":
            lines = write_atomically(args.outdir, lambda folder: convert_into(args.iso, folder, args.derived))
        else:
            make = {"fixture": cache.fixture, "fixture-v2": cache.fixture_v2, "fixture-v3": cache.fixture_v3}[args.cmd]
            write_atomically(args.outdir, lambda folder: cache.write(folder, make()))
            lines = ["wrote the synthetic fixture cache to %s" % args.outdir]
    except (ValueError, OSError) as e:
        msg = str(e).replace("\n", " ")
        print("%s: %s" % (PROG, msg), file=sys.stderr)
        return 2
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
