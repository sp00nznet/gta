"""GTA III item definition files (IDE): the objs/tobj lines and the 2dfx
lights, from the public GTAMods wiki description. object.dat is not read.

    objs/tobj: id, model, txd, meshCount, dist[meshCount], flags
    2dfx type 0 (a light): id, x, y, z, r, g, b, a, 0, "corona", "shadow",
        coronaFarClip, pointLightRange, coronaSize, shadowSize,
        shadowIntensity, flashType, wetReflection, lensFlareType, flags
"""
from dataclasses import dataclass


@dataclass
class Obj:
    id: int
    model: str
    txd: str
    dists: list                     # one draw distance per atomic
    flags: int


@dataclass
class Light:
    pos: tuple
    rgba: tuple
    corona_size: float
    range: float
    flash: int
    # The rest is read by the sky converter only (keyword-defaulted: the props
    # converter keeps just the five fields above).
    corona_tex: str = ""
    shadow_tex: str = ""
    corona_far: float = 0.0
    shadow_size: float = 0.0
    shadow_intensity: int = 0
    flags: int = 0                  # wet, lens flare and the last column, one byte each, in file order


def parse_ide(text, name="ide"):
    """(objs {id: Obj}, lights {id: [Light]}), the lights in file order."""
    objs, lights, section = {}, {}, None
    for n, raw in enumerate(text.replace("\r", "").splitlines(), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        if "," not in line:
            section = None if line.lower() == "end" else line.lower()
            continue
        f = [x.strip() for x in line.split(",")]
        try:
            if section in ("objs", "tobj"):
                k = int(f[3])
                objs[int(f[0])] = Obj(int(f[0]), f[1], f[2], [float(x) for x in f[4:4 + k]], int(f[4 + k]))
            elif section == "2dfx" and int(f[8]) == 0:       # field 8 is the entry's type: 0 is a light
                if len(f) < 20:
                    raise ValueError("%d fields" % len(f))
                lights.setdefault(int(f[0]), []).append(Light(
                    tuple(float(x) for x in f[1:4]), tuple(int(x) for x in f[4:8]),
                    float(f[13]), float(f[12]), int(f[16]),
                    corona_tex=f[9].strip('"'), shadow_tex=f[10].strip('"'), corona_far=float(f[11]),
                    shadow_size=float(f[14]), shadow_intensity=int(f[15]),
                    flags=sum((int(x) & 0xFF) << (8 * k) for k, x in enumerate(f[17:20]))))
        except (ValueError, IndexError) as e:
            raise ValueError("%s line %d: %r: %s" % (name, n, raw.strip(), e)) from None
    return objs, lights


def atomic_roles(dists):
    """[(atomic index, role)] kept from a model's IDE distances; role 0 whole,
    1 damaged. The damaged atomic is the first whose distance is not greater
    than the one before it; a far LOD between the two is dropped."""
    out = [(0, 0)]
    for i in range(1, len(dists)):
        if dists[i] <= dists[i - 1]:
            out.append((i, 1))
            break
    return out
