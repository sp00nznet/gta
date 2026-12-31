#!/usr/bin/env python3
"""Run one bounded native GTA2 smoke test; never asserts visual/gameplay parity.

Run Metal and software sequentially, with no build or other game in progress:
    rtk proxy python3 tools/audit_gta2_macos.py --renderer metal
    rtk proxy python3 tools/audit_gta2_macos.py --renderer software

Logs and JSON stay under ignored work/. Requires the user's local game files.
"""
import argparse
import collections
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]


WINDOW_LINE = re.compile(r"\[window\] ([a-z-]+): (fullscreen|windowed), (\d+)x(\d+) points, (\d+)x(\d+) pixels, "
                         r"display (\d+) (\d+)x(\d+) at (\d+) Hz, (direct|memory) presentation; usable (\d+)x(\d+), top inset (\d+)")


def window_observations(log_text, keys, shown):
    """What the window tests (host-fullscreen, host-windowed, host-size=WxH in
    the key script) observed: each change reported in the expected state, the
    presentation still on the GPU, and frames still shown at the end."""
    lines = [dict(zip(("why", "mode", "w", "h", "pw", "ph", "display", "dw", "dh", "hz", "present", "uw", "uh", "inset"),
                      (m[0], m[1], *map(int, m[2:10]), m[10], *map(int, m[11:14])))) for m in WINDOW_LINE.findall(log_text)]
    sizes = [tuple(map(int, m)) for m in re.findall(r"host-size=(\d+)x(\d+)", keys or "")]
    full = [l for l in lines if l["why"] == "host-fullscreen"]
    back = [l for l in lines if l["why"] == "host-windowed"]
    sized = [l for l in lines if l["why"] == "host-size"]
    return {
        # the whole display, less a notched MacBook's top safe-area inset (a
        # fraction of a point that the log truncates: up to 2 points short)
        "window_fullscreen": bool(full) and all(l["mode"] == "fullscreen" and l["w"] == l["dw"] and
                                                0 <= l["dh"] - l["inset"] - l["h"] <= 2 for l in full),
        "window_restored": bool(back) and all(l["mode"] == "windowed" for l in back),
        "window_resized": bool(sized) and len(sized) == len(sizes) and all(
            l["mode"] == "windowed" and (l["w"], l["h"]) == want for l, want in zip(sized, sizes)),
        "window_direct_throughout": bool(lines) and all(l["present"] == "direct" for l in lines),
        "window_frames_after": len(shown) >= 2 and all(w["shown_per_s"] >= 25 for w in shown[-2:]),
        "window_states": lines,
    }


def observations(states, before, after):
    playing = [entry for entry in states if entry.get("frontend") == 0
               and entry.get("game_state") == 1 and entry.get("ped_position_q14") is not None]
    episodes = 0
    was_playing = False
    for entry in states:
        if entry.get("frontend") == 1:
            was_playing = False
            continue
        active = entry.get("frontend") == 0 and entry.get("game_state") in (1, 2)
        if active and not was_playing:
            episodes += 1
        if active:
            was_playing = True
    paused = [entry for entry in states if entry.get("game_state") == 2]
    resumed = bool(paused) and any(entry.get("game_state") == 1 and entry["time_ms"] > paused[-1]["time_ms"]
                                   for entry in states)
    pause_froze = any(a.get("world_tick_u16") is not None and a["world_tick_u16"] == b.get("world_tick_u16")
                     and a.get("ped_position_q14") == b.get("ped_position_q14") for a, b in zip(paused, paused[1:]))
    positions = {tuple(entry["ped_position_q14"]) for entry in playing}
    sequence = [500000, 450000, 950000]
    for entry in playing:
        if sequence and entry.get("cash") == sequence[0]:
            sequence.pop(0)
    driven_until = None
    for a, b in zip(playing, playing[1:]):
        if (a.get("vehicle") and a["vehicle"] == b.get("vehicle")
                and a.get("vehicle_position_q14") is not None
                and b.get("vehicle_position_q14") is not None
                # At least a quarter block horizontally, not vertical motion
                # or a few fixed-point units of collision jitter.
                and sum((b["vehicle_position_q14"][axis] - a["vehicle_position_q14"][axis]) ** 2
                        for axis in (0, 1)) >= 4096 ** 2
                and 0 < b["time_ms"] - a["time_ms"] <= 2000
                and ((a.get("held_actions") or 0) | (b.get("held_actions") or 0)) & 1):
            driven_until = b["time_ms"]
    existing_saves = {name: digest for name, digest in before.items()
                      if name.lower().endswith(".svg") and digest != hashlib.sha256(b"").hexdigest()}
    checks = {
        "movement": len(positions) > 1 and any((entry.get("held_actions") or 0) & 3 for entry in playing),
        "attack_input": any((entry.get("held_actions") or 0) & 16 for entry in playing),
        "pause_resume": pause_froze and resumed,
        "two_gameplay_episodes": episodes >= 2,
        "quit_prompt": any(entry.get("quit_prompt") == 1 for entry in states),
        "new_status_save": any(name.lower().endswith(".svg") and name not in before
                               and digest != hashlib.sha256(b"").hexdigest() for name, digest in after.items()),
        "cash_save_load_sequence": not sequence,
        "vehicle_motion": driven_until is not None,
        "vehicle_exit_after_driving": driven_until is not None and any(
            entry["time_ms"] > driven_until and entry.get("vehicle") == 0 for entry in playing),
        "loaded_status_fixture": bool(existing_saves)
            and all(after.get(name) == digest for name, digest in existing_saves.items())
            and bool(playing) and playing[0].get("cash") == 950000,
    }
    return playing, episodes, checks


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", choices=("metal", "software"), required=True)
    parser.add_argument("--binary", type=Path, default=ROOT / "build-macos/bin/gta2")
    parser.add_argument("--game", type=Path, default=ROOT / "gta2-game/extracted")
    parser.add_argument("--output", type=Path, default=ROOT / "work/gta2-audit")
    scenarios = json.loads((ROOT / "config/gta2-audit-scenarios.json").read_text())
    parser.add_argument("--scenario", choices=tuple(scenarios))
    parser.add_argument("--res")
    parser.add_argument("--seconds", type=int)
    parser.add_argument("--keys")
    parser.add_argument("--sample", action="store_true", help="collect a 3-second CPU sample after 25 seconds")
    parser.add_argument("--gamma", type=float, help="game display gamma, 0.5..3.0, rounded to tenths")
    parser.add_argument("--capture", action="store_true", help="sample the image after gamma (adds CPU cost)")
    parser.add_argument("--live-input", action="store_true", help="allow physical input alongside the key script")
    parser.add_argument("--present", choices=("direct", "readback"), default="direct",
                        help="Metal frames drawn from the GPU (default) or packed through memory, for comparison")
    parser.add_argument("--tick-keys", help="key script by world tick (GTA2_TICK_KEYS), e.g. 40:up*60,110:right*8")
    parser.add_argument("--tick-shots", help="capture the frame at these world ticks, e.g. 30,100 (implies capture)")
    parser.add_argument("--fps", type=int, choices=(30, 60, 120), default=30,
                        help="frames a second; above 30, extra frames blended between the 30 Hz ticks")
    parser.add_argument("--hd-pack", type=Path, help="a compiled HD pack (tools/gta2_hd_pack.py compile)")
    parser.add_argument("--hd-budget", type=int, help="MB of pack images kept in memory (0: no limit)")
    parser.add_argument("--hd-preload", action="store_true", help="read every pack image at start (memory diagnostic)")
    parser.add_argument("--preset", choices=("classic", "enhanced", "remastered"), help="picture preset")
    parser.add_argument("--aa", choices=("fxaa", "smaa", "off"), help="anti-aliasing on the Metal presentation")
    parser.add_argument("--lut", type=Path, help="a .cube colour LUT")
    parser.add_argument("--bloom", help="bloom strength 0..2, or strength:threshold")
    parser.add_argument("--lighting", choices=("vertex", "pixel"), help="d3ddll's lights at polygon corners or per pixel")
    parser.add_argument("--ui-scale", help="the HUD's size, 0.5 .. 1.5 of the original's")
    parser.add_argument("--view", help="the camera further back, 1.0 (original) .. 1.5")
    parser.add_argument("--ao", help="ambient occlusion strength 0..1, or strength:radius in blocks")
    parser.add_argument("--aniso", help="anisotropic filtering, 0 (off) or 2..16 taps")
    parser.add_argument("--shadows", choices=("soft", "original"), help="sprites' shadows: a soft edge or the original")
    parser.add_argument("--scaler", choices=("off", "lanczos", "metalfx"),
                        help="the frame resampled on the GPU to the size shown (Lanczos, or MetalFX when enlarging)")
    parser.add_argument("--light-check", action="store_true", help="check the per-pixel formula against d3ddll's corners")
    parser.add_argument("--widescreen", action="store_true",
                        help="Hor+ on screens wider than 4:3 (changes the view the game's logic tests)")
    parser.add_argument("--cars3d", choices=("gta3", "boxes"),
                        help="the 3D view's cars: the GTA III models or boxes (an ini beside the session's binary). "
                             "Without it the session still gets a gta2-macos.ini with [game] cars3d=gta3 and cars3d_dir "
                             "when gta3-cars/ is beside --binary")
    parser.add_argument("--cars3d-dir", type=Path,
                        help="the GTA III models' folder (default: gta3-cars beside --binary, if it is there; "
                             "given or found, it goes into the session's gta2-macos.ini)")
    parser.add_argument("--fx3d", choices=("gta3", "sprites"),
                        help="the 3D view's smoke, fire and explosions: GTA III's textures or the game's sprites "
                             "(into the session's gta2-macos.ini, with the cars' lines)")
    parser.add_argument("--water3d", choices=("gta3", "tiles"),
                        help="the 3D view's water: GTA III's water_old (from the cars' folder) or the map's animated tile "
                             "(into the session's gta2-macos.ini, with the cars' lines)")
    parser.add_argument("--peds3d", choices=("gta3", "sprites"),
                        help="the 3D view's people: the GTA III models or the game's sprites (into the session's "
                             "gta2-macos.ini, with the cars' lines)")
    parser.add_argument("--peds3d-dir", type=Path,
                        help="the GTA III people's folder (default: gta3-peds beside --binary, if it is there; "
                             "given or found, it goes into the session's gta2-macos.ini)")
    parser.add_argument("--props3d", choices=("gta3", "tiles"),
                        help="the 3D view's street props: the GTA III models or the map's tiles (into the session's "
                             "gta2-macos.ini, with the cars' lines)")
    parser.add_argument("--props3d-dir", type=Path,
                        help="the GTA III props' folder (default: gta3-props beside --binary, if it is there; "
                             "given or found, it goes into the session's gta2-macos.ini)")
    parser.add_argument("--marks3d", choices=("gta3", "simple"),
                        help="the 3D view's mission arrows: GTA III's arrow model or the simple arrow (into the session's "
                             "gta2-macos.ini, with the markers' folder)")
    parser.add_argument("--marks3d-dir", type=Path,
                        help="the GTA III markers' folder (default: gta3-marks beside --binary, if it is there; "
                             "given or found, it goes into the session's gta2-macos.ini)")
    parser.add_argument("--radar", choices=("gta3", "off"),
                        help="the 3D view's radar in the bottom-left corner: GTA III's, with GTA2's city from above as its "
                             "map, or none (into the session's gta2-macos.ini)")
    parser.add_argument("--sky3d", choices=("gta3", "classic"),
                        help="the 3D view's sky, fog and light: GTA III's timecyc or the classic sky (into the session's "
                             "gta2-macos.ini, with the sky's folder)")
    parser.add_argument("--sky3d-dir", type=Path,
                        help="the GTA III sky's folder (default: gta3-sky beside --binary, if it is there; "
                             "given or found, it goes into the session's gta2-macos.ini)")
    parser.add_argument("--sky3d-time", choices=("level", "clock3d", "mac", "fixed"),
                        help="the GTA III sky's hour: GTA2's light, the 3D clock, the Mac's clock or the fixed hour "
                             "(into the session's gta2-macos.ini)")
    parser.add_argument("--sky3d-hour", type=int, choices=range(24), metavar="0..23",
                        help="the GTA III sky's fixed hour, and where the 3D clock starts (into the session's gta2-macos.ini)")
    parser.add_argument("--sky3d-weather", choices=("sunny", "cloudy", "rain", "fog"),
                        help="the GTA III sky's weather (into the session's gta2-macos.ini)")
    parser.add_argument("--controls3d", choices=("gta3", "gta2"),
                        help="the 3D view's controls: GTA III's camera (mouse, right stick) or GTA2's own "
                             "(the binary's --controls3d; without it the session's ini says, GTA III by default)")
    parser.add_argument("--eager-locks", action="store_true",
                        help="read GPU pixels back at every DirectDraw lock (the earlier behaviour), for comparison")
    args = parser.parse_args()
    scenario = scenarios.get(args.scenario, {})
    if args.scenario and args.keys is not None:
        parser.error("use --scenario or a custom --keys script, not both")
    args.res = args.res or scenario.get("res", "1920x1080")
    args.seconds = args.seconds if args.seconds is not None else scenario.get("seconds", 45)
    args.keys = args.keys if args.keys is not None else scenario.get("keys", "4:enter,9:enter,14:enter,28:up*2")
    args.tick_keys = args.tick_keys if args.tick_keys is not None else scenario.get("tick_keys")
    args.tick_shots = args.tick_shots if args.tick_shots is not None else scenario.get("tick_shots")
    if args.tick_shots:
        args.capture = True
    if platform.system() != "Darwin" or platform.machine() != "arm64":
        parser.error("this audit requires native macOS ARM64")
    match = re.fullmatch(r"([0-9]+)x([0-9]+)", args.res)
    if not match or int(match[1]) < 640 or int(match[2]) < 480:
        parser.error("--res must be WxH, at least 640x480")
    if not 35 <= args.seconds <= 1800:          # up to half an hour: long sessions (memory, pacing)
        parser.error("--seconds must be between 35 and 1800")
    if args.gamma is not None and not 0.5 <= args.gamma <= 3.0:
        parser.error("--gamma must be between 0.5 and 3.0")
    binary, game = args.binary.resolve(), args.game.resolve()
    if not binary.is_file() or not game.is_dir():
        parser.error("build the host and supply a local installed game first")
    args.output = args.output.resolve()
    if args.output == game or game in args.output.parents:
        parser.error("--output must be outside the source game directory")
    arch = subprocess.run(["/usr/bin/lipo", "-archs", str(binary)],
                          capture_output=True, text=True, check=False)
    if arch.returncode or "arm64" not in arch.stdout.split():
        parser.error("the host binary must contain native arm64 code")
    args.output.mkdir(parents=True, exist_ok=True)
    # Never overwrite evidence from a preceding run.
    output = args.output / (time.strftime("%Y%m%d-%H%M%S") + "-" + args.renderer)
    output.mkdir()
    # Real copy-on-write files, not symlinks: DeleteFile/MoveFile in the
    # runtime do not implement overlay whiteouts. A private install also
    # keeps gameplay/profile tests away from the player's actual saves.
    for directory, dirs, files in os.walk(game):
        if any((Path(directory) / name).is_symlink() for name in dirs + files):
            parser.error("isolated audit requires an installed game without internal symlinks")
    session_game = (output / "game").resolve()
    clone = subprocess.run(["/bin/cp", "-cR", str(game), str(session_game)], capture_output=True, text=True)
    if clone.returncode:
        # Filesystems without clone support still get an independent copy.
        shutil.copytree(game, session_game, dirs_exist_ok=True)
    session_host = (output / "host").resolve()
    session_host.mkdir()
    session_binary = session_host / binary.name
    shutil.copy2(binary, session_binary)
    # The 3D view's GTA III cars (src/macos/gta2_view3d_cars.h): the table beside the binary, and an ini naming
    # the models' folder (the user's own converted disc, never copied) and the option, when asked or present.
    # The people likewise (src/macos/gta2_view3d_peds.h): their table and animation groups beside the binary.
    # The street props likewise (src/macos/gta2_view3d_props.h): their table beside the binary.
    # The markers (src/macos/gta2_view3d_marks.h): the option and the folder, no table.
    # The sky (src/macos/gta2_view3d_sky.h): the option, the folder, the hour's source, the hour and the weather.
    for name in ("gta2-gta3-cars.txt", "gta2-gta3-peds.txt", "gta3-ped-animgroups.txt", "gta2-gta3-props.txt"):
        if (binary.parent / name).is_file():
            shutil.copy2(binary.parent / name, session_host / name)
    cars_dir = args.cars3d_dir.resolve() if args.cars3d_dir else binary.parent / "gta3-cars"
    peds_dir = args.peds3d_dir.resolve() if args.peds3d_dir else binary.parent / "gta3-peds"
    props_dir = args.props3d_dir.resolve() if args.props3d_dir else binary.parent / "gta3-props"
    marks_dir = args.marks3d_dir.resolve() if args.marks3d_dir else binary.parent / "gta3-marks"
    sky_dir = args.sky3d_dir.resolve() if args.sky3d_dir else binary.parent / "gta3-sky"
    ini = ""
    if args.cars3d or args.cars3d_dir or args.fx3d or args.water3d or cars_dir.is_dir():
        ini += "cars3d=%s\ncars3d_dir=%s\n%s%s" % (args.cars3d or "gta3", cars_dir, "fx3d=%s\n" % args.fx3d if args.fx3d else "",
                                                 "water3d=%s\n" % args.water3d if args.water3d else "")
    if args.peds3d or args.peds3d_dir or peds_dir.is_dir():
        ini += "peds3d=%s\npeds3d_dir=%s\n" % (args.peds3d or "gta3", peds_dir)
    if args.props3d or args.props3d_dir or props_dir.is_dir():
        ini += "props3d=%s\nprops3d_dir=%s\n" % (args.props3d or "gta3", props_dir)
    if args.marks3d or args.marks3d_dir or marks_dir.is_dir():
        ini += "marks3d=%s\nmarks3d_dir=%s\n" % (args.marks3d or "gta3", marks_dir)
    if args.radar:
        ini += "radar=%s\n" % args.radar
    if args.sky3d or args.sky3d_dir or sky_dir.is_dir():
        ini += "sky3d=%s\nsky3d_dir=%s\n" % (args.sky3d or "gta3", sky_dir)
    if args.sky3d_time:
        ini += "sky3d_time=%s\n" % args.sky3d_time
    if args.sky3d_hour is not None:
        ini += "sky3d_hour=%d\n" % args.sky3d_hour
    if args.sky3d_weather:
        ini += "sky3d_weather=%s\n" % args.sky3d_weather
    if ini:
        (session_host / "gta2-macos.ini").write_text("[game]\n" + ini)
    binary_hash = hashlib.sha256(session_binary.read_bytes()).hexdigest()
    def player_hashes(root):
        return {str(path.relative_to(root)): hashlib.sha256(path.read_bytes()).hexdigest()
                for path in sorted((root / "player").glob("*")) if path.is_file()}
    source_player_before = player_hashes(game)
    removed = []
    if scenario.get("reset_private_status_saves"):
        for path in (session_game / "player").glob("*"):
            if path.is_file() and path.suffix.lower() == ".svg":
                removed.append(str(path.relative_to(session_game)))
                path.unlink()
    session_player_before = player_hashes(session_game)
    if scenario.get("requires_status_save") and not any(
            name.lower().endswith(".svg") and digest != hashlib.sha256(b"").hexdigest()
            for name, digest in session_player_before.items()):
        parser.error("this scenario needs --game pointing to a previous temple-save-load session's game directory")
    env = os.environ.copy()
    for key in ("GTA2_SOFTWARE_D3D", "GTA_SHOTS", "GTA2_CAPTURE_PRESENTED", "GTA2_SCRIPTED_INPUT_ONLY", "GTA_TRACE",
                "HLE_METALTRACE", "HLE_PRESENTTRACE", "HLE_METALSTATS", "GTA2_PRESENT_READBACK", "GTA2_EAGER_LOCKS", "GTA2_WIDESCREEN",
                "GTA2_TICK_KEYS", "GTA2_TICK_SHOTS", "GTA2_TICK_LOG", "GTA2_FPS", "HLE_MAX_FPS", "GTA2_HD_PACK", "GTA2_PRESET", "GTA2_LUT",
                "GTA2_BLOOM", "GTA2_HD_BUDGET_MB", "GTA2_HD_PRELOAD", "GTA2_LIGHTING", "GTA2_LIGHT_CHECK", "GTA2_SCALER", "GTA2_SHADOWS", "GTA2_AO", "GTA2_VIEW", "GTA2_UI_SCALE", "GTA2_ANISO"):
        env.pop(key, None)
    if args.hd_budget is not None:
        env["GTA2_HD_BUDGET_MB"] = str(args.hd_budget)
    if args.hd_preload:
        env["GTA2_HD_PRELOAD"] = "1"
    if args.light_check:
        env["GTA2_LIGHT_CHECK"] = "1"
    env.update(GTA_AUDIO_MUTE="1",   # an audit session plays no sound on the machine running it
               HLE_D3DFPS="1", HLE_PRESENTTRACE="1", HLE_METALSTATS="1", GTA_KEYS=args.keys,
               GTA2_STATE_LOG=str((output / "state.jsonl").resolve()))
    env["GTA2_TICK_LOG"] = str((output / "ticks.log").resolve())   # every tick's player, cash and rand state
    if args.tick_keys:
        env["GTA2_TICK_KEYS"] = args.tick_keys
    if args.tick_shots:
        env["GTA2_TICK_SHOTS"] = args.tick_shots
    if args.eager_locks:
        env["GTA2_EAGER_LOCKS"] = "1"
    if args.present == "readback":
        env["GTA2_PRESENT_READBACK"] = "1"
    if not args.live_input:
        env["GTA2_SCRIPTED_INPUT_ONLY"] = "1"
    if args.renderer == "software":
        env["GTA2_SOFTWARE_D3D"] = "1"
    command = [str(session_binary), "--run", "--game", str(session_game), "--res", args.res,
               "--watchdog", str(args.seconds)]
    if args.widescreen:
        command += ["--widescreen"]
    if args.controls3d:
        command += ["--controls3d", args.controls3d]
    if args.fps != 30:
        command += ["--fps", str(args.fps)]
    if args.hd_pack:
        command += ["--hd-pack", str(args.hd_pack.resolve())]
    if args.preset:
        command += ["--preset", args.preset]
    if args.aa:
        command += ["--aa", args.aa]
    if args.lut:
        command += ["--lut", str(args.lut.resolve())]
    if args.bloom:
        command += ["--bloom", args.bloom]
    if args.lighting:
        command += ["--lighting", args.lighting]
    if args.scaler:
        command += ["--scaler", args.scaler]
    if args.shadows:
        command += ["--shadows", args.shadows]
    if args.aniso:
        command += ["--aniso", args.aniso]
    if args.ao:
        command += ["--ao", args.ao]
    if args.view:
        command += ["--view", args.view]
    if args.ui_scale:
        command += ["--ui-scale", args.ui_scale]
    if args.gamma is not None:
        command += ["--gamma", str(args.gamma)]
        env["GTA2_GAMMA_TRACE"] = "1"
    if args.capture:
        shots = (output / "presented").resolve()
        shots.mkdir()
        env.update(GTA_SHOTS=str(shots), GTA2_CAPTURE_PRESENTED="1")
    timed_out = False
    start = time.monotonic()
    with (output / "run.log").open("w") as log:
        process = subprocess.Popen(command, cwd=ROOT, env=env, stdout=log, stderr=subprocess.STDOUT)
        try:
            if args.sample:
                try:
                    process.wait(timeout=25)
                except subprocess.TimeoutExpired:
                    with (output / "sample-status.log").open("w") as status:
                        subprocess.run(["/usr/bin/sample", str(process.pid), "3", "-file",
                                        str((output / "cpu.sample.txt").resolve())],
                                       stdout=status, stderr=subprocess.STDOUT, timeout=10, check=False)
            process.wait(timeout=max(1, args.seconds + 15 - (time.monotonic() - start)))
        except (subprocess.TimeoutExpired, KeyboardInterrupt):
            timed_out = True
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
    log_text = (output / "run.log").read_text(errors="replace")
    misses = collections.Counter(re.findall(r"(?:ICALL|ITAIL): unresolved VA (0x[0-9A-Fa-f]+)", log_text))
    devices = re.findall(r"\[d3d\] CreateDevice (\d+x\d+)", log_text)
    backend = "metal" if "[metal] drawing on " in log_text else "software"
    presentation = "direct" if "[present] frames stay on the GPU" in log_text else "readback"
    fell_back = "[present] frames come down to memory again" in log_text
    metal_stats = [dict(zip(("flips", "direct", "packed", "in_memory", "uploads", "downloads", "sync_downloads",
                             "texture_loads", "mb_per_s", "gpu_waits", "guarded_locks", "guarded_touches", "gpu_fills"), map(float, m)))
                   for m in re.findall(r"\[metal\] ([0-9.]+) flips/s: ([0-9.]+) on the GPU, ([0-9.]+) packed to memory, "
                                       r"([0-9.]+) already in memory; ([0-9.]+) uploads/s, ([0-9.]+) downloads/s "
                                       r"\(([0-9.]+) synchronous\), ([0-9.]+) texture loads/s, ([0-9.]+) MB/s through memory; "
                                       r"([0-9]+) waits for the GPU; ([0-9.]+) locks/s guarded, ([0-9]+) touched; ([0-9.]+) fills/s", log_text)]
    frame_times = [dict(zip(("p50_ms", "p95_ms", "p99_ms", "max_ms", "frames", "gpu_ms_per_flip", "footprint_mb",
                             "present_wait_ms", "shown_late"), map(float, m)))
                   for m in re.findall(r"\[metal\] frame ms p50 ([0-9.]+) p95 ([0-9.]+) p99 ([0-9.]+) max ([0-9.]+) "
                                       r"over ([0-9]+); GPU ([0-9.]+) ms a flip; footprint ([0-9]+) MB; "
                                       r"presenter waited ([0-9.]+) ms a frame \([0-9]+ waits, ([0-9]+) frames shown one late", log_text)]
    shown = [dict(zip(("shown_per_s", "flips", "longest_gap_ms", "late"), map(float, (m[0], m[1], m[2], m[3]))))
             for m in re.findall(r"\[screen\] ([0-9.]+) frames shown/s \(([0-9]+) of them flips\), longest gap ([0-9]+) ms;"
                                 r" flips held [0-9]+ of [0-9]+ Hz, ([0-9]+) late", log_text)]
    gamma_ramps = re.findall(r"\[gamma\] SetGammaRamp \((identity|active)\)", log_text)
    source_player_after = player_hashes(game)
    session_player_after = player_hashes(session_game)
    state_path = output / "state.jsonl"
    states = []
    if state_path.exists():
        states = [entry for line in state_path.read_text().splitlines()
                  if (entry := json.loads(line)).get("kind") == "state"]
    playing, episodes, checks = observations(states, session_player_before, session_player_after)
    issues = []
    if timed_out or process.returncode != 4 or "[watchdog]" not in log_text:
        issues.append("run did not reach its watchdog normally (watchdog exit 4 is expected)")
    if backend != args.renderer:
        issues.append("requested rasterizer was not selected")
    if args.renderer == "metal" and presentation != args.present:
        issues.append(f"requested {args.present} presentation was not selected")
    if args.eager_locks and "[host] locks read the GPU's pixels back at once" not in log_text:
        issues.append("eager locks were requested but not selected")
    if args.preset and f"[present] picture {args.preset}" not in log_text:
        issues.append("the requested picture preset was not applied")
    if args.hd_pack and "[hd] pack " not in log_text:
        issues.append("the HD pack was not loaded")
    if args.fps != 30 and f"[fps] {args.fps} frames a second" not in log_text:
        issues.append("the requested frame rate was not selected")
    if args.widescreen and "[widescreen] Hor+ on" not in log_text:
        issues.append("widescreen was requested but not enabled")
    if fell_back:
        issues.append("direct presentation fell back to memory during the run")
    if args.res not in devices:
        issues.append("requested city render device size was not observed")
    if not playing:
        issues.append("no active gameplay state was observed (a menu alone is not a city test)")
    if misses:
        issues.append("unresolved guest calls occurred")
    if source_player_before != source_player_after:
        issues.append("source player files changed during the isolated test")
    if args.gamma is not None and not gamma_ramps:
        issues.append("the game did not set its requested gamma ramp")
    window = window_observations(log_text, args.keys, shown)
    checks.update({k: v for k, v in window.items() if k != "window_states"})
    for required in scenario.get("required", []):
        if not checks[required]:
            issues.append(f"scenario observation not confirmed: {required}")
    if re.search(r"\[load\].* [1-9][0-9]* imports not implemented|\[pe\].* [1-9][0-9]* unresolved", log_text):
        issues.append("unresolved imports occurred")
    if re.search(r"fault: signal|stack imbalance|\[screen\] SDL:|\[metal\].*(?:failed|the shaders:)|\[gamma\] cannot transform|\[present\] the (?:shader|pipeline)", log_text):
        issues.append("host or renderer error occurred")
    result = {
        "scope": "bounded smoke and CPU diagnostics; visual and gameplay parity remain unvalidated",
        "command": command,
        "key_script": args.keys,
        "scenario": args.scenario,
        "scenario_description": scenario.get("description"),
        "scenario_observations": checks,
        "private_status_saves_removed_for_fixture": removed,
        "scripted_input_only": not args.live_input,
        "source_game": str(game),
        "session_game": str(session_game),
        "source_player_unchanged": source_player_before == source_player_after,
        "player_files_before": session_player_before,
        "player_files_after": session_player_after,
        "state_samples": len(states),
        "playing_samples": len(playing),
        "gameplay_episodes": episodes,
        "vehicle_samples": sum(bool(entry.get("vehicle")) for entry in playing),
        "attack_held_samples": sum(bool((entry.get("held_actions") or 0) & 16) for entry in playing),
        "gamma": args.gamma,
        "observed_gamma_ramps": gamma_ramps,
        "capture_after_gamma": args.capture,
        "binary_sha256": binary_hash,
        "machine": platform.machine(),
        "binary_architectures": arch.stdout.split(),
        "macos": platform.mac_ver()[0],
        "requested_rasterizer": args.renderer,
        "requested_presentation": args.present if args.renderer == "metal" else "readback",
        "eager_locks": args.eager_locks,
        "widescreen": args.widescreen,
        "controls3d": args.controls3d,
        "hd_pack": str(args.hd_pack) if args.hd_pack else None,
        "preset": args.preset or "classic",
        "aa": args.aa or "off",
        "lut": str(args.lut) if args.lut else None,
        "bloom": args.bloom,
        "hd_budget_mb": args.hd_budget,
        "hd_preload": args.hd_preload,
        "lighting": args.lighting,
        "scaler": args.scaler,
        "shadows": args.shadows,
        "aniso": args.aniso,
        "ao": args.ao,
        "view": args.view,
        "ui_scale": args.ui_scale,
        "light_check": args.light_check,
        "hd_lines": re.findall(r"\[hd\] (.*)", log_text)[-3:],
        "fps_target": args.fps,
        "fps_windows": [dict(draws=int(m[0]), extra=int(m[1])) for m in
                        re.findall(r"\[fps\] target \d+: (\d+) draws, (\d+) of them extra", log_text)],
        "tick_keys": args.tick_keys,
        "tick_shots": args.tick_shots,
        "ticks_logged": sum(1 for _ in open(output / "ticks.log")) if (output / "ticks.log").exists() else 0,
        "tile_list_peak": max([int(v) for v in re.findall(r"block list peak (\d+) of 1500", log_text)] or [0]),
        "tile_list_refused": max([int(v) for v in re.findall(r"block list peak \d+ of 1500, (\d+) refused", log_text)] or [0]),
        "observed_presentation": presentation,
        "metal_transfers_per_5s_window": metal_stats,
        "presenter_per_5s_window": shown,
        "frame_times_per_5s_window": frame_times,
        "window_states": window["window_states"],
        "observed_rasterizer": backend,
        "device_sizes": devices,
        "elapsed_seconds": round(time.monotonic() - start, 3),
        "exit_code": process.returncode,
        "watchdog_expected_exit": 4,
        "unresolved_calls": dict(misses),
        "scene_rates": [float(v) for v in re.findall(r"\[d3d\] ([0-9.]+) scenes/s", log_text)],
        "rate_limit": "scene rate includes menus/loading; not presented FPS, tick rate or frame-time percentiles",
        "issues": issues,
        "smoke_passed": not issues,
    }
    (output / "result.json").write_text(json.dumps(result, indent=2) + "\n")
    print(output / "result.json")
    print("Smoke:", "FAIL" if issues else "PASS", "(visual/gameplay parity unvalidated)")
    for issue in issues:
        print(" -", issue)
    return int(bool(issues))


if __name__ == "__main__":
    sys.exit(main())
