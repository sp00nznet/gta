#!/usr/bin/env python3
"""Compile the Miles regression with build-codex's existing HLE objects.

    python3 tools/test_gta_mss_stream.py

No CMake edits, no game data, no audio device, no build-macos access.
"""
import argparse
import json
from pathlib import Path
import shlex
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def run(build, output):
    output.mkdir(parents=True, exist_ok=True)
    link = shlex.split((build / "CMakeFiles/gta2_gamma_hle_test.dir/link.txt").read_text())
    # Keep the actual HLE objects/libs, replace only the test/gamma objects.
    link = [word for word in link if not any(part in word for part in
            ("/tests/gta2_gamma_hle_test.c.o", "/src/macos/gta2_gamma.c.o", "/src/macos/gta2_gamma_hle.c.o"))]
    compiler = link[0]
    make_flags = (build / "CMakeFiles/gta2_gamma_hle_test.dir/flags.make").read_text().splitlines()
    includes = shlex.split(next(line.split("=", 1)[1] for line in make_flags if line.startswith("C_INCLUDES =")))
    hle = Path(next(word[2:] for word in includes if word.startswith("-I") and word.endswith("/runtime/win32hle")))
    flags = ["-std=gnu17", "-fno-strict-aliasing", "-fwrapv", "-I" + str(hle), "-I" + str(hle.parent / "recomp32"),
             "-I" + str(ROOT / "src/macos")]
    flags += shlex.split(subprocess.check_output(["pkg-config", "--cflags", "sdl2"], text=True))
    objects, commands = [], []
    for source in ("tests/gta_mss_stream_test.c", "src/macos/gta_mss.c", "src/macos/gta_mixer.c"):
        obj = output / (Path(source).stem + ".o")
        command = [compiler, *flags, "-c", str(ROOT / source), "-o", str(obj)]
        commands.append(command)
        subprocess.run(command, check=True)
        objects.append(str(obj))
    executable = output / "gta_mss_stream_test"
    link[link.index("-o") + 1] = str(executable)
    link += objects
    commands.append(link)
    subprocess.run(link, cwd=build, check=True)
    # PCM stereo 16-bit plus malformed/unsupported inputs, all original fixtures.
    def wav(tag):
        fmt = struct.pack("<HHIIHH", tag, 2, 22050, 88200, 4, 16)
        body = b"fmt " + struct.pack("<I", 16) + fmt + b"data" + struct.pack("<I", 8) + bytes(8)
        return b"RIFF" + struct.pack("<I", len(body) + 4) + b"WAVE" + body
    (output / "valid.wav").write_bytes(wav(1))
    (output / "unsupported.wav").write_bytes(wav(0x1234))
    (output / "invalid.wav").write_bytes(b"not a WAV")
    (output / "commands.json").write_text(json.dumps(commands, indent=2) + "\n")
    result = subprocess.run([str(executable), str(output)], capture_output=True, text=True)
    (output / "test.log").write_text(result.stdout + result.stderr)
    print(result.stdout, end="")
    if result.returncode:
        print(result.stderr, file=sys.stderr)
    return result.returncode


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build-codex")
    parser.add_argument("--output", type=Path, default=ROOT / "work/codex-mss-stream")
    args = parser.parse_args()
    sys.exit(run(args.build.resolve(), args.output.resolve()))
