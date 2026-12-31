#!/usr/bin/env python3
"""Convert the time cycle, the 2dfx lights and the rain of the user's own GTA III
Xbox disc image into the cache folder GTA2's 3D view draws its sky, weather
and night from (format v1: tools/gta3_xbox/cache.py, the g3sky part).

    python3 tools/gta3_xbox_sky.py convert <iso> <outdir>
    python3 tools/gta3_xbox_sky.py fixture <outdir>

For the user's own copy of the game only: the disc image is read, never
changed, and the output goes to a local folder outside the repository
(build-macos/bin/gta3-sky/ is git-ignored). Standard library only.

What is read from the disc:
  data/timecyc.dat     4 weathers x 24 hours x 40 columns (tools/gta3_xbox/timecyc.py)
  data/gta3.dat        the IDE files it loads, and data/default.ide: every 2dfx
                       type 0 entry (a light), with the model it belongs to
  data/particle.cfg    the five rain particles: size and life, and the frames
                       that name their textures
  models/particle.txd  the sky, light and rain textures, by name

A texture the disc lacks is left out and listed in the summary.
"""
import argparse
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gta3_xbox import cache, ide, timecyc, xdvdfs  # noqa: E402
from gta3_xbox_cars import Textures, read_dict, sha256_file  # noqa: E402

PROG = "gta3_xbox_sky"
CACHE_FILE = re.compile(r"^(index\.txt|textures\.bin|timecyc\.bin|lights\.bin|rain\.txt)$")

# Always stored when the disc has them; then the rain's frames, then the
# textures the lights name, in the order the lights are stored.
SKY_TEXTURES = ("corona", "coronastar", "coronamoon", "cloud1", "cloud2", "cloud3", "cloudhilit", "cloudmasked",
                "headlight", "shad_exp", "lamp_shad_64", "pointlight")

# particle.cfg's header names the columns of a row after the particle's name:
#   A name, B C D colour, CV, B2 C2 D2, FT, E radius, F expansion, G H I, GA HA IA,
#   GZA HZA IZA, GZR HZR IZR, J animation speed, K first frame, L last frame,
#   M N O, P life ms, Q R S T U V, CR, Z flags.
# Counting the numbers after the name from 0: E is 8, J K L are 22 to 24, P is 28; a row has 37.
COL_SIZE, COL_FIRST, COL_LAST, COL_LIFE, COLS = 8, 23, 24, 28, 37
# The cfg names no texture. The frames K to L of a particle are the textures
# of particle.txd named after its sprite and the frame number from 1:
# raindrop1 to raindrop4, splash1 to splash5, splash_up1 and splash_up2; the
# small drop has the one texture, "rainsmall".
RAIN_SPRITES = {"RAINDROP": "raindrop", "RAINDROP_SMALL": "rainsmall", "RAIN_SPLASH": "splash",
                "RAIN_SPLASH_BIGGROW": "splash", "RAIN_SPLASHUP": "splash_up"}


def parse_rain(text, name="particle.cfg"):
    """[(NAME, size, life ms, [texture names])] for the five rain particles."""
    rows = {}
    for n, raw in enumerate(text.replace("\r", "").splitlines(), 1):
        f = raw.strip().split()
        if f and f[0] in cache.SKY_RAIN_NAMES and f[0] not in rows:      # a ';' line starts with ';': skipped
            try:
                if len(f) != COLS + 1:
                    raise ValueError("%d numbers, %d wanted" % (len(f) - 1, COLS))
                v = [float(x) for x in f[1:]]
                first, last = int(v[COL_FIRST]), int(v[COL_LAST])
            except ValueError as e:
                raise ValueError("%s line %d: %r: %s" % (name, n, raw.strip(), e)) from None
            base = RAIN_SPRITES[f[0]]
            tex = [base] if base == "rainsmall" else ["%s%d" % (base, k + 1) for k in range(first, last + 1)]
            rows[f[0]] = (f[0], v[COL_SIZE], int(v[COL_LIFE]), tex)
    for n in cache.SKY_RAIN_NAMES:
        if n not in rows:
            raise ValueError("%s has no %s line" % (name, n))
    return [rows[n] for n in cache.SKY_RAIN_NAMES]


def sky_lights(objs, lights):
    """[SkyLight] of the IDE's lights, sorted by model name, in IDE order within a model."""
    out = []
    for oid, group in lights.items():
        if oid not in objs:
            raise ValueError("2dfx lights of object %d, which no IDE file defines" % oid)
        for li in group:
            out.append(cache.SkyLight(objs[oid].model, li.pos, li.rgba, li.corona_tex, li.shadow_tex, li.corona_far,
                                      li.range, li.corona_size, li.shadow_size, li.shadow_intensity, li.flash,
                                      li.flags))
    out.sort(key=lambda li: li.model.lower())           # stable: IDE order within a model
    return out


def convert_into(iso, folder):
    """Writes the cache into the empty folder; returns the summary lines."""
    with xdvdfs.Disc(iso) as disc:
        sha = sha256_file(iso)
        on_disc = {p.lower(): p for p, _ in disc.list()}
        for need in ("data/timecyc.dat", "data/particle.cfg", "data/gta3.dat"):
            if need not in on_disc:
                raise ValueError("the disc has no %s" % need)
        tc = timecyc.parse(disc.read(on_disc["data/timecyc.dat"]).decode("latin-1"), "timecyc.dat")
        rain = parse_rain(disc.read(on_disc["data/particle.cfg"]).decode("latin-1"))
        dat = disc.read(on_disc["data/gta3.dat"]).decode("latin-1")
        files = ["data/default.ide"] + [l.split()[1].replace("\\", "/") for l in dat.splitlines()
                                        if l.strip().upper().startswith("IDE ")]
        objs, lights = {}, {}
        for f in files:
            if f.lower() not in on_disc:
                raise ValueError("gta3.dat names %s, which is not on the disc" % f)
            o, l = ide.parse_ide(disc.read(on_disc[f.lower()]).decode("latin-1"), f)
            objs.update(o)
            for k, v in l.items():
                lights.setdefault(k, []).extend(v)
        sky = sky_lights(objs, lights)
        particle = {}
        if "models/particle.txd" in on_disc:
            particle = read_dict(disc.read(on_disc["models/particle.txd"]), "particle.txd")
        wanted = []
        for n in list(SKY_TEXTURES) + [t for r in rain for t in r[3]] + [t for li in sky for t in (li.corona, li.shadow)]:
            if n and n.lower() not in (w.lower() for w in wanted):
                wanted.append(n)
        writer = cache.TextureWriter(os.path.join(folder, "textures.bin"))
        try:
            textures = Textures(writer)
            missing = []
            for n in wanted:
                if n.lower() in particle:
                    textures.index(n, (particle,), "particle.txd")
                else:
                    missing.append(n)
        finally:
            writer.close()
        cache.write_timecyc(os.path.join(folder, "timecyc.bin"), tc)
        cache.write_lights(os.path.join(folder, "lights.bin"), sky)
        cache.write_rain(os.path.join(folder, "rain.txt"), rain)
        cache.write_sky_index(os.path.join(folder, "index.txt"), sha)
    return ["converted timecyc 4x24, %d lights of %d models, %d rain rows, %d textures; not in particle.txd: %s"
            % (len(sky), len({li.model.lower() for li in sky}), len(rain), writer.count, ", ".join(missing) or "none")]


def write_atomically(outdir, fill):
    """cache.write_atomically for this tool's cache folder."""
    return cache.write_atomically(outdir, fill, CACHE_FILE, "sky")


def main(argv=None):
    ap = argparse.ArgumentParser(prog="gta3_xbox_sky.py",
                                 description="Convert the sky, lights and rain of your own GTA III Xbox disc image for GTA2's 3D view.")
    sub = ap.add_subparsers(dest="cmd", required=True)
    c = sub.add_parser("convert", help="convert the disc image's time cycle, lights and rain into a cache folder")
    c.add_argument("iso")
    c.add_argument("outdir")
    f = sub.add_parser("fixture", help="write a tiny synthetic cache (no disc needed), for tests")
    f.add_argument("outdir")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "convert":
            lines = write_atomically(args.outdir, lambda folder: convert_into(args.iso, folder))
        else:
            write_atomically(args.outdir, lambda folder: cache.sky_write(folder, cache.sky_fixture()))
            lines = ["wrote the synthetic fixture cache to %s" % args.outdir]
    except (ValueError, OSError) as e:
        print("%s: %s" % (PROG, str(e).replace("\n", " ")), file=sys.stderr)
        return 2
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    sys.exit(main())
