"""tools/android/smoke_check.py against evidence folders built here: a run
that passes, and one broken thing at a time (no game, a black screenshot,
silent audio, a crash, the wrong resolution). The PNGs are written with zlib
and struct, their rows using every filter type 0-4. Run on the Mac by
tools/android/host_tests.sh:
    python3 -I tests/android/smoke_check_test.py
"""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import zlib

ROOT = Path(__file__).resolve().parents[2]
CHECK = ROOT / "tools/android/smoke_check.py"
SMOKE = ROOT / "tools/android/smoke.sh"
sys.path.insert(0, str(ROOT / "tools/android"))

UID = 10321
PID = 24634
INI = """[present]
scale=integer
fullscreen=1
picture=Classic
aa=off
scaler=off
[game]
res=1752x1095
widescreen=1
fps=60
mode3d=off
[sound]
mute=0
"""
LOG = [
    "[android] GTA2 stage 0, files at /data/data/io.github.gta2recomp/files",
    "[android] guest memory at 0x2000000000 (RECOMP_MEM_BASE), 4 GB reserved",
    "[android] checked reads: a mapped page reads, a reserved page does not",
    "[android] pad file /data/data/io.github.gta2recomp/files/pad.txt: virtual pad attached",
    "[widescreen] Hor+ on: wider than 4:3 shows more world at the sides",
    "[host] GTA2 at 1752x1095 (--res, or F10's Resolution for the next start)",
    "[fps] 60 frames a second, the logic at 30: extra frames blended between ticks",
    "[pad] GTA2 pad file connected: stick/dpad steer, A/cross the vehicle",
    "MIXER: SDL audio 22050 Hz 16-bit stereo, 512-frame buffers",
    "[screen] 60.1 frames shown/s (310 of them flips), longest gap 40 ms; flips held 1 of 60 Hz, 0 late",  # line 10
    "[screen] 59.8 frames shown/s (290 of them flips), longest gap 41 ms; flips held 1 of 60 Hz, 0 late",  # 11: walk
    "[screen] 60.0 frames shown/s (300 of them flips), longest gap 39 ms; flips held 1 of 60 Hz, 0 late",  # 12: walk
    "[screen] 60.0 frames shown/s (100 of them flips), longest gap 39 ms; flips held 1 of 60 Hz, 0 late",  # 13
]
# The renderer's lines, after the walk's so that the line numbers above stay: stage 2's default, Direct3D
# drawn by Vulkan, frames down to memory and shown by SDL's GLES renderer.
SCREEN_GLES = ("[screen] Android, renderer opengles2, scaling integer (F12), fullscreen F11, mouse held in the picture "
               "(Ctrl+Super lets go)")
VK_SHADERS = "[vk] shaders ready: pack, unpack and keycopy kernels; clear, blit and draw pipelines"
VK_LINES = [VK_SHADERS, "[vk] drawing on Adreno (TM) 825 (Vulkan 1.3.284)", "[present] frames through memory"]
SOFTWARE_LINES = ["[present] frames through memory"]
LOG_MEMORY = LOG + [SCREEN_GLES] + VK_LINES
LOG_SOFTWARE = LOG + [SCREEN_GLES] + SOFTWARE_LINES
LOG_FALLBACK = LOG + ["[vk] device failed (no device with a graphics and compute queue): software rendering",
                      SCREEN_GLES] + SOFTWARE_LINES
WALK_STATES = "4 9\n"           # 4 state entries before the walk, 9 after: the game entries
ALIVE = "%d %d\n" % (PID, PID)
WALK_LINES = "10 12\n"          # the log had 10 lines when the walk began, 12 when it ended: lines 11 and 12


def state(frontend, game_state=None, position=None, held=None, quit_prompt=None, t=0):
    return {"kind": "state", "time_ms": t, "frontend": frontend, "game_state": game_state,
            "ped_position_q14": position, "held_actions": held, "quit_prompt": quit_prompt,
            "vehicle": 0, "world_tick_u16": t // 33}


STATES = [{"kind": "metadata", "schema": 1}] + [state(1, t=1000 * i) for i in range(4)] + [
    state(0, 1, [2613248, 2285568, 32768], 0, 0, 5000),
    state(0, 1, [2613248, 2277376, 32768], 1, 0, 6000),
    state(0, 1, [2612736, 2247680, 32768], 1, 0, 7000),
    state(0, 1, [2608640, 2247680, 32768], 1, 0, 8000),
    state(0, 1, [2608640, 2247680, 32768], 0, 1, 9000),
]


def gradient(width, height):
    """RGBA rows with many colours: red across, green down, blue mixed."""
    return [bytes(v for x in range(width) for v in (x * 255 // (width - 1), y * 255 // (height - 1),
                                                    (x * 7 + y * 13) & 255, 255)) for y in range(height)]


def uniform(width, height, rgba=(0, 0, 0, 255)):
    return [bytes(rgba) * width for _ in range(height)]


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    return a if pa <= pb and pa <= pc else b if pb <= pc else c


def write_png(path, rows, bpp=4):
    """An 8-bit RGBA PNG; row y uses filter type y % 5, so the reader meets all five."""
    width, height = len(rows[0]) // bpp, len(rows)
    out, prev = bytearray(), bytes(len(rows[0]))
    for y, row in enumerate(rows):
        kind = y % 5
        out.append(kind)
        for i, x in enumerate(row):
            a = row[i - bpp] if i >= bpp else 0
            b = prev[i]
            c = prev[i - bpp] if i >= bpp else 0
            pred = (0, a, b, (a + b) // 2, paeth(a, b, c))[kind]
            out.append((x - pred) & 255)
        prev = row

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(out)))
                           + chunk(b"IEND", b""))


def fixture(folder, log=None, states=None, logcat=None, ini=None, shots=None, alive=None, expect="memory"):
    folder = Path(folder)
    (folder / "gta2.log").write_text("\n".join(LOG_MEMORY if log is None else log) + "\n")
    if expect is not None:
        (folder / "expect.txt").write_text(expect + "\n")
    (folder / "state.jsonl").write_text("".join(json.dumps(e) + "\n" for e in (STATES if states is None else states)))
    (folder / "logcat.txt").write_text(logcat if logcat is not None else
                                       "12-12 23:17:33.295  %d  %d I SDL     : SDL_Main started\n" % (PID, PID))
    (folder / "audio.txt").write_text(
        "  players:\n"
        "  AudioPlaybackConfiguration piid:63 deviceIds:[2] u/pid:1000/2513 state:idle attr:AudioAttributes:\n"
        "  AudioPlaybackConfiguration piid:71 deviceIds:[2] u/pid:%d/%d state:started attr:AudioAttributes:"
        " usage=USAGE_MEDIA content=CONTENT_TYPE_UNKNOWN\n" % (UID, PID))
    (folder / "uid.txt").write_text("package:io.github.gta2recomp uid:%d\n" % UID)
    (folder / "ini.txt").write_text(INI if ini is None else ini)
    (folder / "walk_lines.txt").write_text(WALK_LINES)
    (folder / "walk_states.txt").write_text(WALK_STATES)
    (folder / "alive.txt").write_text(ALIVE if alive is None else alive)
    shots = shots or {}
    for name in ("frontend", "game", "walk", "quit"):
        write_png(folder / (name + ".png"), shots.get(name) or gradient(96, 72))
    return folder


def run(*args):
    proc = subprocess.run([sys.executable, "-I", str(CHECK), *map(str, args)], capture_output=True, text=True)
    return proc.returncode, proc.stdout.splitlines(), proc.stderr


class SmokeCheckTest(unittest.TestCase):
    def verdict(self, **kw):
        with tempfile.TemporaryDirectory() as tmp:
            return run("verdict", fixture(tmp, **kw))

    def assert_fails(self, name, **kw):
        code, lines, err = self.verdict(**kw)
        self.assertEqual(code, 1, err)
        self.assertTrue(lines[-1].startswith("SMOKE FAIL: "), lines)
        self.assertIn(name, lines[-1][len("SMOKE FAIL: "):].split(", "), lines)
        self.assertTrue(any(line.startswith("check %s: FAIL (" % name) for line in lines), lines)
        return lines

    def test_pass(self):
        code, lines, err = self.verdict()
        self.assertEqual(code, 0, "\n".join(lines) + err)
        names = ["boot", "reads", "renderer", "settings", "frontend", "in_game", "pad", "walk", "keyboard", "audio", "screens",
                 "no_crash", "alive"]
        self.assertEqual(lines[:len(names)], ["check %s: ok" % n for n in names])
        # The two [screen] lines inside the walk (11 and 12): (290 + 300) / 2 / 5.
        self.assertEqual(lines[len(names)], "fps: 59.0 drawn a second while walking (target 60)")
        self.assertEqual(lines[-1], "SMOKE PASS")
        self.assertEqual(len(lines), len(names) + 2)
        # The reader gives back the pixels written, through every filter type.
        import smoke_check
        with tempfile.TemporaryDirectory() as tmp:
            rows = gradient(37, 23)
            write_png(Path(tmp) / "g.png", rows)
            width, height, pixels = smoke_check.read_png(Path(tmp) / "g.png")
            self.assertEqual((width, height), (37, 23))
            self.assertEqual(pixels, rows)

    def test_no_game(self):
        self.assert_fails("in_game", states=[e for e in STATES if e.get("frontend") != 0])

    def test_black_screen(self):
        lines = self.assert_fails("screens", shots={"walk": uniform(96, 72)})
        self.assertTrue(any("walk.png" in line for line in lines if line.startswith("check screens:")), lines)

    def test_silent(self):
        log = [line for line in LOG_MEMORY if not line.startswith("MIXER:")]
        self.assert_fails("audio", log=log + ["MIXER: SDL audio init failed: x -- running silent"])

    def test_crash(self):
        self.assert_fails("no_crash", logcat="12-12 23:18:01.000  %d  %d F libc    : Fatal signal 11 (SIGSEGV), "
                                             "code 1 (SEGV_MAPERR)\n" % (PID, PID))

    def test_wrong_res(self):
        self.assert_fails("settings", ini=INI.replace("res=1752x1095", "res=1168x730"))

    def test_walk_needs_held_positions(self):
        # Spawn drift (three positions, nothing held) plus one unrelated held press elsewhere.
        drift = [{"kind": "metadata", "schema": 1}] + [state(1, t=1000 * i) for i in range(4)] + [
            state(0, 1, [2613248, 2285568, 32768], 0, 0, 5000),
            state(0, 1, [2613248, 2277376, 32768], 0, 0, 6000),
            state(0, 1, [2612736, 2247680, 32768], 0, 0, 7000),
            state(0, 1, [2608640, 2247680, 32768], 1, 0, 8000),
            state(0, 1, [2608640, 2247680, 32768], 0, 1, 9000),
        ]
        lines = self.assert_fails("walk", states=drift)
        self.assertTrue(any("1 distinct positions" in line for line in lines), lines)

    def test_walk_outside_window(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = fixture(tmp)
            (folder / "walk_states.txt").write_text("8 9\n")   # the walk window holds one entry only
            code, lines, _err = run("verdict", folder)
            self.assertEqual(code, 1, lines)
            self.assertIn("walk", lines[-1])

    def test_app_gone(self):
        lines = self.assert_fails("alive", alive="%d \n" % PID)
        self.assertTrue(any("gone before its stop" in line for line in lines), lines)

    def test_app_restarted(self):
        self.assert_fails("alive", alive="%d %d\n" % (PID, PID + 1))

    def test_count_cli(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "s.jsonl"
            path.write_text("".join(json.dumps(e) + "\n" for e in STATES) + "{torn")
            self.assertEqual(run("count", path)[1], ["9"])

    def test_state_cli(self):
        with tempfile.TemporaryDirectory() as tmp:
            playing = Path(tmp) / "playing.jsonl"
            playing.write_text("".join(json.dumps(e) + "\n" for e in STATES))
            frontend_only = Path(tmp) / "frontend.jsonl"
            frontend_only.write_text("".join(json.dumps(e) + "\n" for e in STATES if e.get("frontend") != 0))
            self.assertEqual(run("state", playing, "game")[0], 0)
            self.assertEqual(run("state", frontend_only, "game")[0], 1)
            self.assertEqual(run("state", frontend_only, "frontend")[0], 0)
            self.assertEqual(run("state", playing, "quit")[0], 0)
            self.assertEqual(run("state", frontend_only, "quit")[0], 1)

    def test_renderer_memory(self):
        log = LOG + [SCREEN_GLES, VK_SHADERS, "[vk] drawing on Adreno (TM) 825", "[present] frames through memory"]
        code, lines, err = self.verdict(log=log, expect="memory")
        self.assertEqual(code, 0, "\n".join(lines) + err)
        self.assertIn("check renderer: ok", lines)

    def test_renderer_mismatch(self):
        log = LOG + [SCREEN_GLES, VK_SHADERS, "[vk] drawing on Adreno (TM) 825", "[present] frames through memory"]
        lines = self.assert_fails("renderer", log=log, expect="software")
        self.assertTrue(any("[vk] drawing on" in line for line in lines if line.startswith("check renderer:")), lines)

    def test_renderer_software(self):
        code, lines, err = self.verdict(log=LOG_SOFTWARE, expect="software")
        self.assertEqual(code, 0, "\n".join(lines) + err)
        self.assertIn("check renderer: ok", lines)
        self.assert_fails("renderer", log=LOG_SOFTWARE, expect="memory")
        self.assert_fails("renderer", log=LOG_MEMORY + ["[present] frames stay on the GPU"], expect="vulkan")

    def test_renderer_vulkan(self):
        log = LOG + [SCREEN_GLES, VK_SHADERS, VK_LINES[1], "[present] frames stay on the GPU: Vulkan swapchain"]
        code, lines, err = self.verdict(log=log, expect="vulkan")
        self.assertEqual(code, 0, "\n".join(lines) + err)
        self.assertIn("check renderer: ok", lines)

    def test_renderer_fallback(self):
        code, lines, err = self.verdict(log=LOG_FALLBACK, expect="fallback")
        self.assertEqual(code, 0, "\n".join(lines) + err)
        self.assertIn("check renderer: ok", lines)
        # No failure line, or Vulkan drew after all: not the fallback.
        self.assert_fails("renderer", log=LOG_SOFTWARE, expect="fallback")
        self.assert_fails("renderer", log=LOG_FALLBACK + [VK_LINES[1]], expect="fallback")

    def test_renderer_needs_the_draw_pipeline_at_enable(self):
        # Vulkan drawing without the enable's shaders line, or with it only after (the main shader first
        # compiled lazily, at the first batch), is not stage 2's enable.
        lines = self.assert_fails("renderer", log=LOG + [SCREEN_GLES] + VK_LINES[1:], expect="memory")
        self.assertTrue(any("shaders ready" in line for line in lines if line.startswith("check renderer:")), lines)
        self.assert_fails("renderer", log=LOG + [SCREEN_GLES, VK_LINES[1], VK_SHADERS, VK_LINES[2]], expect="memory")

    def test_renderer_expect_missing_or_unknown(self):
        lines = self.assert_fails("renderer", expect=None)
        self.assertTrue(any("expect.txt" in line for line in lines if line.startswith("check renderer:")), lines)
        self.assert_fails("renderer", expect="metal")

    def test_smoke_modes(self):
        # smoke.sh takes --env FILE and --expect MODE, writes expect.txt, and asks for Vulkan's stats.
        text = SMOKE.read_text()
        for word in ("--env", "--expect", "expect.txt", "HLE_VKSTATS=1", "software|memory|vulkan|fallback"):
            self.assertIn(word, text)

    def test_locked_device_line(self):
        # The preflight, and its exit-2 lines, moved to env.sh's tablet_preflight (stage 2), which smoke.sh calls.
        self.assertIn("tablet_preflight", SMOKE.read_text())
        text = (SMOKE.parent / "env.sh").read_text()
        self.assertIn('"SMOKE FAIL: device locked (unlock the tablet)"', text)


MOVIE_LOG = [
    "[android] GTA2 stage 1, files at /data/data/io.github.gta2recomp/files",
    "[android] Bink movies: win32hle's bink.c on ffmpeg 9.1 (LGPL 2.1+), GTA2's Bink 1.x layout",
    "[android] audio: SDL's AAudio driver (two devices play at once during a movie)",
    "MIXER: SDL audio 22050 Hz 16-bit stereo, 512-frame buffers",
    "[dsound] AAudio, 44100 Hz",
    "[bink] 640x480, 1661 frames at 1873/125 fps, with sound",
    "[bink] sound: 44100 Hz, 2 channels, the first second pushed to the mixer, peak 21562 of 32767",
]


def page_state(page, t):
    e = state(1, t=t)
    e["frontend_page"] = page
    return e


# The intro on page 8 for 111 s, then the menu on page 0.
MOVIE_STATES = [{"kind": "metadata", "schema": 1}] + [page_state(8, 45000000 + 1000 * i) for i in range(111)] + [
    page_state(0, 45000000 + 111000 + 1000 * i) for i in range(5)]


def player(piid, uid=UID):
    return ("  AudioPlaybackConfiguration piid:%d deviceIds:[2] u/pid:%d/%d state:started attr:AudioAttributes:"
            " usage=USAGE_MEDIA\n" % (piid, uid, PID))


def noisy(width, height, seed):
    """A busy RGBA picture that differs from another seed's at nearly every sample."""
    return [bytes(v for x in range(width) for v in (((x * 31 + y * 17) * seed) & 255, ((x * 13 + y * 29) * seed + 90) & 255,
                                                   ((x * 7 + y * 3) * seed + 40) & 255, 255)) for y in range(height)]


def movie_fixture(folder, log=None, states=None, intro=None, menu=None, shots=None, logcat=None):
    folder = Path(folder)
    (folder / "gta2.log").write_text("\n".join(MOVIE_LOG if log is None else log) + "\n")
    (folder / "state.jsonl").write_text("".join(json.dumps(e) + "\n" for e in (MOVIE_STATES if states is None else states)))
    (folder / "logcat.txt").write_text(logcat if logcat is not None else "12-13 10:00:00.000  %d  %d I SDL     : x\n" % (PID, PID))
    (folder / "uid.txt").write_text("package:io.github.gta2recomp uid:%d\n" % UID)
    idle = "  AudioPlaybackConfiguration piid:63 deviceIds:[2] u/pid:1000/2513 state:idle attr:AudioAttributes:\n"
    (folder / "audio-intro.txt").write_text(idle + player(71) + player(72) if intro is None else intro)
    (folder / "audio-menu.txt").write_text(idle + player(73) if menu is None else menu)
    shots = shots or {}
    write_png(folder / "movie-20.png", shots.get("movie-20") or noisy(96, 72, 3))
    write_png(folder / "movie-60.png", shots.get("movie-60") or noisy(96, 72, 5))
    return folder


class MovieCheckTest(unittest.TestCase):
    def movie(self, **kw):
        with tempfile.TemporaryDirectory() as tmp:
            return run("movie", movie_fixture(tmp, **kw))

    def assert_fails(self, name, **kw):
        code, lines, err = self.movie(**kw)
        self.assertEqual(code, 1, "\n".join(lines) + err)
        self.assertEqual(lines[-1], "MOVIE FAIL: " + name, lines)
        self.assertTrue(any(line.startswith("check %s: FAIL (" % name) for line in lines), lines)
        return lines

    def test_state_page(self):
        with tempfile.TemporaryDirectory() as tmp:
            f = Path(tmp) / "s.jsonl"
            f.write_text("".join(json.dumps(e) + "\n" for e in MOVIE_STATES[:3]))
            self.assertEqual(run("state", f, "page=8")[0], 0)
            self.assertEqual(run("state", f, "page=0")[0], 1)
            f.write_text("".join(json.dumps(e) + "\n" for e in MOVIE_STATES))
            self.assertEqual(run("state", f, "page=0")[0], 0)
            self.assertEqual(run("state", f, "page=x")[0], 2)
            # In game, a stale frontend_page of 0 is not the menu.
            ingame = state(0, 1, [1, 2, 3], 0, 0, 5000)
            ingame["frontend_page"] = 0
            f.write_text(json.dumps(ingame) + "\n")
            self.assertEqual(run("state", f, "page=0")[0], 1)

    def test_movie_pass(self):
        code, lines, err = self.movie()
        self.assertEqual(code, 0, "\n".join(lines) + err)
        names = ["decoder", "aaudio", "sound", "picture", "self_end", "music_after", "no_crash"]
        self.assertEqual(lines, ["check %s: ok" % n for n in names] + ["MOVIE PASS"])

    def test_movie_never_ends(self):
        lines = self.assert_fails("self_end", states=[e for e in MOVIE_STATES if e.get("frontend_page") != 0])
        self.assertTrue(any("did not end by itself" in line for line in lines), lines)

    def test_movie_ends_at_once(self):
        # A press ending the intro after 20 s is not the movie running its length.
        early = [{"kind": "metadata", "schema": 1}] + [page_state(8, 1000 * i) for i in range(20)] + [page_state(0, 20000)]
        self.assert_fails("self_end", states=early)

    def test_movie_pad_press(self):
        self.assert_fails("self_end", log=MOVIE_LOG + ["[android] pad file: seq 17 buttons 0001 stick 0 0 for 250 ms"])

    def test_movie_black(self):
        lines = self.assert_fails("picture", shots={"movie-20": uniform(96, 72)})
        self.assertTrue(any("movie-20.png" in line for line in lines if line.startswith("check picture:")), lines)

    def test_movie_frozen(self):
        lines = self.assert_fails("picture", shots={"movie-20": noisy(96, 72, 3), "movie-60": noisy(96, 72, 3)})
        self.assertTrue(any("frozen" in line for line in lines), lines)

    def test_movie_silent(self):
        self.assert_fails("sound", log=[l.replace("peak 21562", "peak 0") for l in MOVIE_LOG])

    def test_movie_one_player(self):
        self.assert_fails("sound", intro="  AudioPlaybackConfiguration piid:63 u/pid:1000/2513 state:idle\n" + player(71))

    def test_movie_other_uid_player(self):
        self.assert_fails("sound", intro=player(71) + player(72, uid=UID + 1))

    def test_movie_opensl(self):
        self.assert_fails("aaudio", log=[l.replace("[dsound] AAudio, 44100 Hz", "[dsound] openslES, 44100 Hz") for l in MOVIE_LOG])

    def test_movie_no_decoder(self):
        self.assert_fails("decoder", log=MOVIE_LOG + ["[bink] no movie decoder: this build has no ffmpeg"])

    def test_movie_no_music(self):
        self.assert_fails("music_after", menu="  AudioPlaybackConfiguration piid:63 u/pid:1000/2513 state:started\n")

    def test_movie_crash(self):
        self.assert_fails("no_crash", logcat="12-13 10:00:00.000  1  1 F libc    : Fatal signal 11 (SIGSEGV)\n")


F10_LOG = ["[screen] menu at 4x for 360 dpi (16 px at 96 dpi, its size on a Windows desktop)"]
F10_STATES = [{"kind": "metadata", "schema": 1}, page_state(0, 1000), state(0, 1, [1, 2, 3], 0, 0, 9000),
              state(0, 1, [1, 2, 3], 0, 1, 12000)]


def f10_fixture(folder, log=None, states=None, shots=None, alive=None, logcat=None):
    folder = Path(folder)
    (folder / "gta2.log").write_text("\n".join(F10_LOG if log is None else log) + "\n")
    (folder / "state.jsonl").write_text("".join(json.dumps(e) + "\n" for e in (F10_STATES if states is None else states)))
    (folder / "logcat.txt").write_text(logcat if logcat is not None else "12-13 10:00:00.000  %d  %d I SDL     : x\n" % (PID, PID))
    (folder / "alive.txt").write_text(ALIVE if alive is None else alive)
    base, menu = noisy(96, 72, 3), noisy(96, 72, 5)
    shots = {"menu0": base, "f10": menu, "closed": base, "quit": menu, **(shots or {})}
    for name, rows in shots.items():
        write_png(folder / (name + ".png"), rows)
    return folder


class F10CheckTest(unittest.TestCase):
    def f10(self, **kw):
        with tempfile.TemporaryDirectory() as tmp:
            return run("f10", f10_fixture(tmp, **kw))

    def assert_fails(self, name, **kw):
        code, lines, err = self.f10(**kw)
        self.assertEqual(code, 1, "\n".join(lines) + err)
        self.assertEqual(lines[-1], "F10 FAIL: " + name, lines)
        self.assertTrue(any(line.startswith("check %s: FAIL (" % name) for line in lines), lines)

    def test_f10_pass(self):
        code, lines, err = self.f10()
        self.assertEqual(code, 0, "\n".join(lines) + err)
        names = ["scale", "opened", "back_menu", "back_quit", "alive", "no_crash"]
        self.assertEqual(lines, ["check %s: ok" % n for n in names] + ["F10 PASS"])

    def test_f10_small(self):
        self.assert_fails("scale", log=["[screen] menu at 1x for 360 dpi (16 px at 96 dpi, its size on a Windows desktop)"])

    def test_f10_wrong_scale(self):
        # 3x is not clamp(lroundf(360 / 96), 1, 8) = 4.
        self.assert_fails("scale", log=["[screen] menu at 3x for 360 dpi (16 px at 96 dpi, its size on a Windows desktop)"])

    def test_f10_no_line(self):
        self.assert_fails("scale", log=["[screen] 60.1 frames shown/s (310 of them flips)"])

    def test_f10_scale_rounds_and_clamps(self):
        for dpi, scale in (("144", 2), ("143", 1), ("1000", 8)):
            code, lines, _ = self.f10(log=["[screen] menu at %dx for %s dpi (x)" % (scale, dpi)])
            self.assertEqual(lines[0] == "check scale: ok", scale >= 2, (dpi, lines))

    def test_f10_not_opened(self):
        self.assert_fails("opened", shots={"f10": noisy(96, 72, 3)})

    def test_f10_not_closed(self):
        self.assert_fails("back_menu", shots={"closed": noisy(96, 72, 5)})

    def test_f10_back_no_quit(self):
        self.assert_fails("back_quit", states=F10_STATES[:3])

    def test_f10_app_left(self):
        self.assert_fails("alive", alive="%d \n" % PID)

    def test_f10_crash(self):
        self.assert_fails("no_crash", logcat="12-13 10:00:00.000  1  1 F libc    : Fatal signal 11 (SIGSEGV)\n")

    def test_f10_missing_shot(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder = f10_fixture(tmp)
            (folder / "closed.png").unlink()
            code, lines, _ = run("f10", folder)
        self.assertEqual(code, 1, lines)
        self.assertTrue(any("no closed.png" in line for line in lines), lines)


# The touch overlay at the tablet's 3504x2190 (TouchLayout's table).
LAYOUT = ("[touch] layout 3504x2190 at 0,0: stick=482,1664,372 a=3022,1927,164 b=3285,1664,164 x=2759,1664,164 "
          "y=3022,1402,164 lb=2759,1095,131 rb=3285,1095,131 start=1949,153,110 f10=1555,153,110")
TOUCH_PAD = "[pad] GTA2 touch connected: stick/dpad steer, A/cross the vehicle"
TEST_PAD = "[pad] GTA2 test gamepad connected: stick/dpad steer, A/cross the vehicle"
TOUCH_LOG = [
    "[android] GTA2 stage 1, files at /data/data/io.github.gta2recomp/files",
    "[android] guest memory at 0x2000000000 (RECOMP_MEM_BASE), 4 GB reserved",
    "[touch] shown: no gamepad connected",
    LAYOUT,
    "[touch] virtual pad attached (GTA2 touch)",
    TOUCH_PAD,
    "[touch] F10",
    "[screen] menu at 4x for 360 dpi (16 px at 96 dpi, its size on a Windows desktop)",
]


def game_state(t, position, held=0, keys=0, quit_prompt=0):
    e = state(0, 1, position, held, quit_prompt, t)
    e["host_key_mask"] = keys
    return e


def touch_states(bits=(16, 32, 64, 128, 256, 512)):
    """The intro skipped after 10 s, the menu, the game: a walk with the stick (bit 1), each button's key, Esc and back."""
    out = [{"kind": "metadata", "schema": 1}, page_state(8, 1000), page_state(8, 11000), page_state(0, 12000)]
    t = 20000
    for i, y in enumerate((2285568, 2277376, 2269184, 2260992)):
        out.append(game_state(t, [2613248, y, 32768], 1, 1))
        t += 1000
    for b in bits:
        out.append(game_state(t, [2613248, 2260992, 32768], 0, b))
        t += 1000
    out.append(game_state(t, [2613248, 2260992, 32768], 0, 0, 1))
    out.append(game_state(t + 1000, [2613248, 2260992, 32768], 0, 0, 0))
    return out


def touch_fixture(folder, log=None, states=None, shots=None, logcat=None):
    folder = Path(folder)
    (folder / "gta2.log").write_text("\n".join(TOUCH_LOG if log is None else log) + "\n")
    (folder / "state.jsonl").write_text("".join(json.dumps(e) + "\n" for e in (touch_states() if states is None else states)))
    (folder / "logcat.txt").write_text(logcat if logcat is not None else "12-13 10:00:00.000  %d  %d I SDL     : x\n" % (PID, PID))
    base, menu = noisy(96, 72, 3), noisy(96, 72, 5)
    shots = {"overlay": base, "f10": menu, "closed": base, "game": noisy(96, 72, 7), "walk": noisy(96, 72, 9),
             "quit": menu, **(shots or {})}
    for name, rows in shots.items():
        write_png(folder / (name + ".png"), rows)
    return folder


class TouchCheckTest(unittest.TestCase):
    def touch(self, **kw):
        with tempfile.TemporaryDirectory() as tmp:
            return run("touch", touch_fixture(tmp, **kw))

    def assert_fails(self, name, **kw):
        code, lines, err = self.touch(**kw)
        self.assertEqual(code, 1, "\n".join(lines) + err)
        self.assertEqual(lines[-1], "TOUCH FAIL: " + name, lines)
        self.assertTrue(any(line.startswith("check %s: FAIL (" % name) for line in lines), lines)
        return lines

    def test_touch_pass(self):
        code, lines, err = self.touch()
        self.assertEqual(code, 0, "\n".join(lines) + err)
        names = ["layout", "pad", "intro_skip", "f10", "menu_tap", "in_game", "walk", "buttons", "esc", "screens",
                 "no_crash"]
        self.assertEqual(lines, ["check %s: ok" % n for n in names] + ["TOUCH PASS"])

    def test_touch_missing_bit(self):
        lines = self.assert_fails("buttons", states=touch_states(bits=(16, 32, 64, 128, 512)))
        self.assertTrue(any("rb" in line for line in lines if line.startswith("check buttons:")), lines)

    def test_touch_small_layout(self):
        self.assert_fails("layout", log=[l.replace("start=1949,153,110", "start=1949,153,40") for l in TOUCH_LOG])

    def test_touch_layout_missing_name(self):
        self.assert_fails("layout", log=[l.replace(" f10=1555,153,110", "") for l in TOUCH_LOG])

    def test_touch_file_pad(self):
        log = [l for l in TOUCH_LOG if l != TOUCH_PAD] + [
            "[android] pad file /data/data/io.github.gta2recomp/files/pad.txt: virtual pad attached",
            "[pad] GTA2 pad file connected: stick/dpad steer, A/cross the vehicle"]
        self.assert_fails("pad", log=log)

    def test_touch_intro_not_skipped(self):
        # The intro ending by itself after 111 s is not the A tap.
        states = [e for e in touch_states() if e.get("frontend_page") != 0] + [page_state(0, 112000)]
        self.assert_fails("intro_skip", states=states)

    def test_touch_menu_before_f10(self):
        # A menu line before the overlay's F10 is not its answer.
        self.assert_fails("f10", log=TOUCH_LOG[:-2] + [TOUCH_LOG[-1], TOUCH_LOG[-2]])

    def test_touch_menu_not_closed(self):
        self.assert_fails("menu_tap", shots={"closed": noisy(96, 72, 5)})

    def test_touch_no_walk(self):
        states = [e for e in touch_states() if not e.get("host_key_mask") == 1]
        self.assert_fails("walk", states=states)

    def test_touch_esc_not_closed(self):
        self.assert_fails("esc", states=touch_states()[:-1])


PADS_LOG = [
    "[android] GTA2 stage 1, files at /data/data/io.github.gta2recomp/files",
    "[touch] hidden: a gamepad is connected (GTA2 test gamepad)",
    LAYOUT,
    "[touch] waiting: the overlay is hidden or not made yet",
    TEST_PAD,
    "[touch] shown: no gamepad connected",
    "[touch] virtual pad attached (GTA2 touch)",
    "[pad] disconnected",
    TOUCH_PAD,
    "[touch] hidden: a gamepad is connected (GTA2 test gamepad)",
    "[touch] virtual pad detached (GTA2 touch)",
    "[pad] disconnected",
    TEST_PAD,
    "[touch] shown: no gamepad connected",
    "[touch] virtual pad attached (GTA2 touch)",
    "[pad] disconnected",
    TOUCH_PAD,
]
PADS_STATES = [{"kind": "metadata", "schema": 1}, page_state(8, 1000), page_state(8, 5000), page_state(0, 7000),
               page_state(0, 30000), state(0, 1, [1, 2, 3], 0, 0, 60000)]


def pads_fixture(folder, log=None, states=None, shots=None, logcat=None, alive=None):
    folder = Path(folder)
    (folder / "alive.txt").write_text(ALIVE if alive is None else alive)
    (folder / "gta2.log").write_text("\n".join(PADS_LOG if log is None else log) + "\n")
    (folder / "state.jsonl").write_text("".join(json.dumps(e) + "\n" for e in (PADS_STATES if states is None else states)))
    (folder / "logcat.txt").write_text(logcat if logcat is not None else "12-13 10:00:00.000  %d  %d I SDL     : x\n" % (PID, PID))
    shots = {"hidden": noisy(96, 72, 3), "shown": noisy(96, 72, 5), **(shots or {})}
    for name, rows in shots.items():
        write_png(folder / (name + ".png"), rows)
    return folder


class PadsCheckTest(unittest.TestCase):
    def pads(self, **kw):
        with tempfile.TemporaryDirectory() as tmp:
            return run("pads", pads_fixture(tmp, **kw))

    def assert_fails(self, name, **kw):
        code, lines, err = self.pads(**kw)
        self.assertEqual(code, 1, "\n".join(lines) + err)
        self.assertIn(name, lines[-1][len("PADS FAIL: "):].split(", "), lines)
        self.assertTrue(lines[-1].startswith("PADS FAIL: "), lines)
        self.assertTrue(any(line.startswith("check %s: FAIL (" % name) for line in lines), lines)
        return lines

    def test_pads_pass(self):
        code, lines, err = self.pads()
        self.assertEqual(code, 0, "\n".join(lines) + err)
        names = ["hidden_at_start", "drive", "shown", "again", "screens", "no_crash", "alive"]
        self.assertEqual(lines, ["check %s: ok" % n for n in names] + ["PADS PASS"])

    def test_pads_sdl_name(self):
        # SDL's database names the test pad (vid 0x045e, pid 0x02ea) "Xbox One S Controller": still the test pad.
        code, lines, err = self.pads(log=[l.replace("GTA2 test gamepad connected", "Xbox One S Controller connected")
                                          for l in PADS_LOG])
        self.assertEqual((code, lines[-1]), (0, "PADS PASS"), "\n".join(lines) + err)

    def test_pads_touch_is_not_test_pad(self):
        # The touch pad opened while the overlay said it hid is not the test pad.
        log = [l if l != TEST_PAD else TOUCH_PAD for l in PADS_LOG]
        self.assert_fails("hidden_at_start", log=log)

    def test_pads_not_hidden(self):
        # The overlay attached first: gta_pad.c opened the touch pad before the real one.
        log = PADS_LOG[:1] + ["[touch] shown: no gamepad connected", "[touch] virtual pad attached (GTA2 touch)",
                              TOUCH_PAD] + PADS_LOG[1:]
        self.assert_fails("hidden_at_start", log=log)

    def test_pads_not_back(self):
        # The pad went, but the touch pad was never opened again.
        self.assert_fails("shown", log=[l for l in PADS_LOG if l != TOUCH_PAD])

    def test_pads_no_second_cycle(self):
        self.assert_fails("again", log=PADS_LOG[:9])

    def test_pads_touch_not_driving(self):
        # The touch pad came back but never took the game in.
        self.assert_fails("shown", states=[e for e in PADS_STATES if e.get("frontend") != 0])

    def test_pads_app_exited(self):
        # The game ended before the stop (GTA2's attract replay on an idle menu did, on the tablet).
        self.assert_fails("alive", alive="%d \n" % PID)

    def test_pads_not_driven(self):
        states = [e for e in PADS_STATES if e.get("frontend_page") != 0] + [page_state(0, 112000)]
        self.assert_fails("drive", states=states)

    def test_pads_other_input(self):
        self.assert_fails("drive", log=PADS_LOG + ["[touch] F10"])


class SmokePadTest(unittest.TestCase):
    def test_smoke_touch_pad_not_file(self):
        # The smoke's pad is the file pad, by name: a touch pad alone is not it.
        log = [l if not l.startswith("[pad] ") else TOUCH_PAD for l in LOG]
        with tempfile.TemporaryDirectory() as tmp:
            code, lines, _ = run("verdict", fixture(tmp, log=log))
        self.assertEqual(code, 1, lines)
        self.assertIn("pad", lines[-1][len("SMOKE FAIL: "):].split(", "), lines)
        self.assertTrue(any(line.startswith("check pad: FAIL (") for line in lines), lines)


if __name__ == "__main__":
    unittest.main()
