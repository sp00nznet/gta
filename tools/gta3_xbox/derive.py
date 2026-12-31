"""Models derived from GTA III's own: a box erased, a slice closed, a
period found (see config/gta3-derived.txt's grammar in parse_list).

Every operation works in model space: each vertex goes through its part's
matrix, is cut there, and comes back through the inverse; normals through
the 3x3. Triangles are cut by planes (split), fan-triangulated, kept in
their sub-mesh, and the vertices of a part are de-duplicated by exact
tuple. No game data is held here."""
import math
from dataclasses import dataclass

from . import cache

MAX_VERTICES = 65535
MIN_AREA = 1e-9
ORTHO_TOL = 1e-4


@dataclass
class Derived:
    name: str
    source: str
    ops: list                       # (kind, args): "erase" 6 numbers, "close" 2, "periods" 5


# -- the list ---------------------------------------------------------------------

_ARITY = {"erase": 6, "close": 2, "periods": 5}


def _number(s, line, op):
    try:
        v = float(s)
    except ValueError:
        raise ValueError("derived.txt line %d: %r in %s is not a number" % (line, s, op)) from None
    if math.isnan(v):
        raise ValueError("derived.txt line %d: nan in %s" % (line, op))
    return v


def parse_list(text, name="derived.txt"):
    rows = []
    for n, raw in enumerate(text.splitlines(), 1):
        toks = raw.split("#", 1)[0].split()
        if toks:
            rows.append((n, toks))
    later = {}
    for n, toks in rows:
        later.setdefault(toks[0], n)
    out, seen = [], set()
    for n, toks in rows:
        def bad(why):
            return ValueError("%s line %d: %s" % (name, n, why))
        if len(toks) < 3:
            raise bad("want '<name> <source> <op> [<op> ...]'")
        dname, source = toks[0], toks[1]
        if dname in seen:
            raise bad("%s is defined twice" % dname)
        if source == dname or (source in later and source not in seen):
            raise bad("source %s is defined on a later line (or is this line's own name)" % source)
        ops = []
        for tok in toks[2:]:
            kind, _, rest = tok.partition(":")
            if kind not in _ARITY:
                raise bad("unknown op %r (erase:, close:, periods:)" % tok)
            nums = rest.split(",") if rest else []
            if len(nums) != _ARITY[kind]:
                raise bad("%s wants %d numbers, %r has %d" % (kind, _ARITY[kind], tok, len(nums)))
            v = tuple(_number(s, n, tok) for s in nums)
            if kind == "erase" and not all(v[i] < v[i + 1] for i in (0, 2, 4)):
                raise bad("%r: each box range wants low < high" % tok)
            if kind == "close" and not v[0] < v[1]:
                raise bad("%r wants y0 < y1" % tok)
            if kind == "close" and not (math.isfinite(v[0]) and math.isfinite(v[1])):
                raise bad("%r wants finite numbers" % tok)
            if kind == "periods":
                if not (math.isfinite(v[0]) and math.isfinite(v[1]) and v[0] < v[1]):
                    raise bad("%r wants finite ylo < yhi" % tok)
                if not v[3] <= v[4]:
                    raise bad("%r wants min <= max" % tok)
            ops.append((kind, v))
        seen.add(dname)
        out.append(Derived(dname, source, ops))
    return out


# -- cutting ------------------------------------------------------------------------

def split(poly, axis, value):
    """A convex polygon cut by the plane coordinate[axis] == value into
    (below, above). A vertex on the plane goes to both; a piece with fewer
    than 3 vertices is []."""
    below, above = [], []
    n = len(poly)
    for i in range(n):
        a, b = poly[i], poly[(i + 1) % n]
        da, db = a[axis] - value, b[axis] - value
        if da <= 0:
            below.append(a)
        if da >= 0:
            above.append(a)
        if (da < 0 < db) or (db < 0 < da):
            t = da / (da - db)
            v = _lerp(a, b, t)
            below.append(v)
            above.append(v)
    return (below if len(below) >= 3 else []), (above if len(above) >= 3 else [])


def _lerp(a, b, t):
    f = [a[k] + (b[k] - a[k]) * t for k in range(12)]
    n = math.sqrt(f[3] * f[3] + f[4] * f[4] + f[5] * f[5])
    if n > 0:
        f[3], f[4], f[5] = f[3] / n, f[4] / n, f[5] / n
    for k in range(8, 12):
        f[k] = int(round(f[k]))
    return tuple(f)


def _area(a, b, c):
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    cx, cy, cz = uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx
    return 0.5 * math.sqrt(cx * cx + cy * cy + cz * cz)


def _fan(poly):
    return [(poly[0], poly[i], poly[i + 1]) for i in range(1, len(poly) - 1)
            if _area(poly[0], poly[i], poly[i + 1]) >= MIN_AREA]


# -- model space ------------------------------------------------------------------------

def _rotation(part, what):
    mx = part.matrix
    r = [mx[0:3], mx[4:7], mx[8:11]]
    for i in range(3):
        for j in range(3):
            d = sum(r[i][k] * r[j][k] for k in range(3)) - (1.0 if i == j else 0.0)
            if abs(d) > ORTHO_TOL:
                raise ValueError("%s: part %s's matrix is not orthonormal" % (what, part.name))
    return r, (mx[3], mx[7], mx[11])


def _to_model(v, r, t):
    x, y, z = v[0], v[1], v[2]
    nx, ny, nz = v[3], v[4], v[5]
    return (r[0][0] * x + r[0][1] * y + r[0][2] * z + t[0],
            r[1][0] * x + r[1][1] * y + r[1][2] * z + t[1],
            r[2][0] * x + r[2][1] * y + r[2][2] * z + t[2],
            r[0][0] * nx + r[0][1] * ny + r[0][2] * nz,
            r[1][0] * nx + r[1][1] * ny + r[1][2] * nz,
            r[2][0] * nx + r[2][1] * ny + r[2][2] * nz) + tuple(v[6:])


def _from_model(v, r, t):
    x, y, z = v[0] - t[0], v[1] - t[1], v[2] - t[2]
    nx, ny, nz = v[3], v[4], v[5]
    return (r[0][0] * x + r[1][0] * y + r[2][0] * z,
            r[0][1] * x + r[1][1] * y + r[2][1] * z,
            r[0][2] * x + r[1][2] * y + r[2][2] * z,
            r[0][0] * nx + r[1][0] * ny + r[2][0] * nz,
            r[0][1] * nx + r[1][1] * ny + r[2][1] * nz,
            r[0][2] * nx + r[1][2] * ny + r[2][2] * nz) + tuple(v[6:])


def _rebuild(m, what, cut, points):
    """A new Model: cut(tri of model-space vertices) -> list of triangles;
    points(list) -> the points kept (moved)."""
    parts = []
    for p in m.parts:
        r, t = _rotation(p, what)
        original = {}
        verts, index, subs = [], {}, []
        indices = []
        for s in p.subs:
            first = len(indices)
            for k in range(s.first, s.first + s.count, 3):
                tri = []
                for i in p.indices[k:k + 3]:
                    mv = _to_model(p.vertices[i], r, t)
                    original.setdefault(mv, p.vertices[i])
                    tri.append(mv)
                for a, b, c in cut(tuple(tri)):
                    for v in (a, b, c):
                        if v not in index:
                            index[v] = len(verts)
                            verts.append(original[v] if v in original else _from_model(v, r, t))
                        indices.append(index[v])
            if len(indices) > first:
                subs.append(cache.SubMesh(first, len(indices) - first, s.tex, s.paint, s.envmap, s.rgba))
        if not indices:
            continue
        if len(verts) > MAX_VERTICES:
            raise ValueError("%s: part %s has %d vertices, at most %d" % (what, p.name, len(verts), MAX_VERTICES))
        parts.append(cache.Part(p.name, p.matrix, verts, indices, subs))
    for q, (dam, pair) in zip(parts, cache.pair_parts([q.name for q in parts])):
        q.dam, q.pair = dam, pair
    lo, hi = _bounds(parts, what)
    return cache.Model(lo, hi, list(m.colpairs), m.wheel_name, m.wheel_scale, points(m.wheel_points), parts,
                       points(m.fx_points), points(m.people_points))


def _bounds(parts, what):
    lo, hi = [math.inf] * 3, [-math.inf] * 3
    for p in parts:
        if "_dam" in p.name:
            continue
        r, t = _rotation(p, what)
        for v in p.vertices:
            q = _to_model(v, r, t)
            for k in range(3):
                lo[k], hi[k] = min(lo[k], q[k]), max(hi[k], q[k])
    if lo[0] == math.inf:
        raise ValueError("%s: no vertices left in the parts kept" % what)
    return tuple(lo), tuple(hi)


def erase_box(m, lo, hi, what="model"):
    planes = []
    for axis in range(3):
        if math.isfinite(lo[axis]):
            planes.append((axis, lo[axis], True))       # outside = below
        if math.isfinite(hi[axis]):
            planes.append((axis, hi[axis], False))      # outside = above
    for axis in range(3):
        if not lo[axis] < hi[axis]:
            raise ValueError("%s: erase box wants low < high on axis %d" % (what, axis))

    def cut(tri):
        out, rest = [], list(tri)
        for axis, value, outside_below in planes:
            below, above = split(rest, axis, value)
            outside, rest = (below, above) if outside_below else (above, below)
            if outside:
                out += _fan(outside)
            if not rest:
                break
        # what is left in rest lies inside the box: dropped
        return out

    def points(pts):
        return [(n, p) for n, p in pts if not all(lo[k] <= p[k] <= hi[k] for k in range(3))]

    return _rebuild(m, what, cut, points)


def close_slice(m, y0, y1, what="model"):
    if not y0 < y1:
        raise ValueError("%s: close wants y0 < y1" % what)
    w = y1 - y0

    def shifted(poly):
        return [v[:1] + (v[1] + w,) + v[2:] for v in poly]

    def cut(tri):
        behind, rest = split(list(tri), 1, y0)
        _, front = split(rest, 1, y1) if rest else ([], [])
        out = []
        if behind:
            out += _fan(shifted(behind))
        if front:
            out += _fan(front)
        return out

    def points(pts):
        out = []
        for n, p in pts:
            if p[1] <= y0:
                out.append((n, (p[0], p[1] + w, p[2])))
            elif p[1] >= y1:
                out.append((n, p))
        return out

    return _rebuild(m, what, cut, points)


# -- periods ------------------------------------------------------------------------------

def find_period(m, ylo, yhi, tol=1e-3, what="model"):
    """The smallest p > tol such that every vertex (UV included) of the
    non-_dam parts with ylo <= y <= yhi - p has a twin p further on in y,
    and yhi - ylo >= 2p; None if there is none."""
    pts = []
    for p in m.parts:
        if "_dam" in p.name:
            continue
        r, t = _rotation(p, what)
        for v in p.vertices:
            q = _to_model(v, r, t)
            pts.append((q[0], q[1], q[2], q[6], q[7]))
    region = [v for v in pts if ylo <= v[1] <= yhi]
    if not region:
        return None
    low = min(region, key=lambda v: (v[1], v[0], v[2], v[3], v[4]))
    cands = sorted(v[1] - low[1] for v in region
                   if v[1] - low[1] > tol and abs(v[0] - low[0]) <= tol and abs(v[2] - low[2]) <= tol
                   and abs(v[3] - low[3]) <= tol and abs(v[4] - low[4]) <= tol)
    grid = {}
    for v in pts:
        grid.setdefault((math.floor(v[0] / tol), math.floor(v[1] / tol), math.floor(v[2] / tol)), []).append(v)

    def twin(v, p):
        cx, cy, cz = math.floor(v[0] / tol), math.floor((v[1] + p) / tol), math.floor(v[2] / tol)
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                for dz in (-1, 0, 1):
                    for w in grid.get((cx + dx, cy + dy, cz + dz), ()):
                        if (abs(w[0] - v[0]) <= tol and abs(w[1] - v[1] - p) <= tol and abs(w[2] - v[2]) <= tol
                                and abs(w[3] - v[3]) <= tol and abs(w[4] - v[4]) <= tol):
                            return True
        return False

    last = None
    for p in cands:
        if last is not None and p - last <= tol:
            continue
        last = p
        if yhi - ylo < 2 * p - 1e-9:
            break
        if all(twin(v, p) for v in region if v[1] <= yhi - p + 1e-9):
            return p
    return None


def _periods(m, ylo, yhi, target, lo_len, hi_len, what):
    p = find_period(m, ylo, yhi, what=what)
    if p is None:
        return None, "no period between %g and %g" % (ylo, yhi)
    length = m.bbox_max[1] - m.bbox_min[1]
    n = int(math.floor((yhi - ylo) / p + 1e-9))
    ok = [k for k in range(1, n + 1) if lo_len <= length - k * p <= hi_len]
    if not ok:
        return None, ("no whole number of periods gives a length in [%g, %g] (period %g, length %g, "
                      "1 to %d periods)" % (lo_len, hi_len, p, length, n))
    k = min(ok, key=lambda k: abs(length - k * p - target))
    return (close_slice(m, ylo, ylo + k * p, what), "closed %d x %g" % (k, p)), ""


# -- the list's lines ---------------------------------------------------------------------------

def _g(x):
    return "inf" if x == math.inf else "-inf" if x == -math.inf else "%g" % x


def derive(sources, d):
    m = sources.get(d.source)
    if m is None:
        return None, "%s: source %s not found" % (d.name, d.source)
    words = []
    for kind, a in d.ops:
        if kind == "erase":
            m = erase_box(m, (a[0], a[2], a[4]), (a[1], a[3], a[5]), d.name)
            words.append("erased x %s..%s y %s..%s z %s..%s" % tuple(_g(x) for x in a))
        elif kind == "close":
            m = close_slice(m, a[0], a[1], d.name)
            words.append("closed y %s..%s" % (_g(a[0]), _g(a[1])))
        else:
            res, why = _periods(m, *a, d.name)
            if res is None:
                return None, "%s: %s" % (d.name, why)
            m = res[0]
            words.append("%s between y %s and %s" % (res[1], _g(a[0]), _g(a[1])))
    ln, wd, ht = (m.bbox_max[k] - m.bbox_min[k] for k in (1, 0, 2))
    nv = sum(len(p.vertices) for p in m.parts)
    nt = sum(len(p.indices) // 3 for p in m.parts)
    return m, ("%s (%s, %s: %.2f x %.2f x %.2f, w/l %.2f, %d vertices, %d triangles)"
               % (d.name, d.source, ", ".join(words), ln, wd, ht, wd / ln if ln else 0.0, nv, nt))
