#!/usr/bin/env python3
"""GTA2 on Android (docs/android.md): the Android build takes every C file of
the Mac gta2 target.

Reads the source list of add_executable(gta2 ...) in CMakeLists.txt and the
GTA2_ANDROID_HOST_SOURCES list in cmake/Gta2Android.cmake. Every Mac .c must
be in the Android list, in the Mac's order, and the Android list holds
nothing else; the Mac's .m files (Metal) are left out, their symbols given by
src/android/gta2_android_nogpu.c. A Mac file added to gta2 and not to Android
fails here, by name, before the NDK build. Exit 0 with a summary line, 1 with
the reason. Run from the repository root, with python3 -I.
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]


def block(text, opener, where):
    """The whitespace-separated words between `opener` and the next ')'."""
    m = re.search(re.escape(opener) + r"\s", text)
    if not m:
        sys.exit(f"android sources: no '{opener}' in {where}")
    end = text.find(")", m.end())
    if end < 0:
        sys.exit(f"android sources: '{opener}' in {where} is not closed")
    words = []
    for line in text[m.end():end].splitlines():
        line = line.split("#", 1)[0]
        words.extend(line.split())
    return words


def main():
    mac = block((ROOT / "CMakeLists.txt").read_text(), "add_executable(gta2", "CMakeLists.txt")
    cmake = ROOT / "cmake" / "Gta2Android.cmake"
    android = []                                     # no Android build yet: every Mac file is missing
    if cmake.exists():
        android = block(cmake.read_text(), "set(GTA2_ANDROID_HOST_SOURCES", "cmake/Gta2Android.cmake")
    mac_c = [w for w in mac if w.endswith(".c")]
    mac_m = [w for w in mac if w.endswith(".m")]
    android_c = [w for w in android if w.endswith(".c")]
    for f in mac_c:
        if f not in android_c:
            print(f"android sources: {f} is in the Mac gta2 target and not in GTA2_ANDROID_HOST_SOURCES")
            return 1
    for f in android:
        if f not in mac_c:
            print(f"android sources: {f} is in GTA2_ANDROID_HOST_SOURCES and not a C file of the Mac gta2 target")
            return 1
    if android_c != mac_c:
        for i, (a, b) in enumerate(zip(mac_c, android_c)):
            if a != b:
                print(f"android sources: entry {i + 1} is {b}, the Mac's order has {a}")
                return 1
        print("android sources: an entry is listed twice in GTA2_ANDROID_HOST_SOURCES")
        return 1
    print(f"android sources: {len(android_c)} C files as the Mac gta2 target, {len(mac_m)} .m left out")
    return 0


if __name__ == "__main__":
    sys.exit(main())
