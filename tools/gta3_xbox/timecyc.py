"""GTA III's data/timecyc.dat: the time cycle, 4 weathers of 24 hourly rows.

Weathers, in file order: SUNNY, CLOUDY, RAINY, FOGGY. Hours 0 to 23, midnight
first. A row is 40 numbers; `//` starts a comment (the file labels each block
and hour that way). The header comment names only 18 of the columns, each
group in turn; counting them against a real row gives 40:

     0  3  Amb RGB               ambient light
     3  3  Dir RGB               directional light
     6  3  SkyTop RGB
     9  3  SkyBot RGB
    12  3  SunCore RGB
    15  3  SunCorona RGB
    18  1  SunSz
    19  1  SprSz                 the lamp corona size
    20  1  SprBght               the lamp corona brightness
    21  1  Shdw                  shadow strength
    22  1  LightShd              light on shadows (the night-time lamp pools)
    23  1  TreeShd
    24  1  FarClp                far clip, metres
    25  1  FogSt                 fog start
    26  1  LightOnGround
    27  3  LowCloudsRGB
    30  3  TopCloudRGB
    33  3  BottomCloudRGB
    36  4  Blur RGBA             the motion blur's colour (re3's CTimeCycle; e.g. 152 086 005 80; kept raw, unused)

RGB columns run 0 to 255; the rest are floats. Nothing is interpreted here.
"""

WEATHERS = 4
HOURS = 24
COLS = 40


def parse(text, name="timecyc.dat"):
    """[weather][hour][col] floats. A row that is not 40 numbers, or a file
    that is not 96 rows, raises ValueError("<name> line N: ...")."""
    rows, last = [], 0
    for n, raw in enumerate(text.replace("\r", "").splitlines(), 1):
        line = raw.split("//", 1)[0].strip()
        if not line:
            continue
        last = n
        try:
            row = [float(x) for x in line.split()]
        except ValueError as e:
            raise ValueError("%s line %d: %r: %s" % (name, n, raw.strip(), e)) from None
        if len(row) != COLS:
            raise ValueError("%s line %d: %r: %d numbers, %d wanted" % (name, n, raw.strip(), len(row), COLS))
        rows.append(row)
    if len(rows) != WEATHERS * HOURS:
        raise ValueError("%s line %d: %d rows, %d wanted" % (name, last, len(rows), WEATHERS * HOURS))
    return [[rows[w * HOURS + h] for h in range(HOURS)] for w in range(WEATHERS)]
