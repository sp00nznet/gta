#!/bin/zsh
# GTA2 on Android (docs/android.md): libmain.so (and SDL's libSDL2.so beside
# it) with the NDK, from cmake/Gta2Android.cmake. Run through the machine slot:
#   zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh \
#       "android NDK build (recomp-new-worl): ~25 min" zsh tools/android/build.sh
# After the link, tools/android/check_gpu_symbols.py: the 51 Mac GPU symbols
# defined once each (exit 1 otherwise).
# Exit 2: refused (under 6 GB free, or a live build holds the lock).
# The whole output goes to $GTA2_ANDROID_BUILD/build-last.log too.
set -eu
setopt pipefail
source "${0:A:h}/env.sh"

MIN_FREE_GB=6
LOCK=$GTA2_ANDROID_BUILD.lock

free_gb=$(( $(df -k "$REPO" | awk 'NR==2 {print $4}') / 1024 / 1024 ))
if (( free_gb < MIN_FREE_GB )); then
    print -u2 "build: $free_gb GB free on the disk, under $MIN_FREE_GB: refused"
    exit 2
fi
# The lock holds its build's PID: a lock left by a build that died (its PID gone) is taken over.
if ! mkdir "$LOCK" 2>/dev/null; then
    held=$(cat "$LOCK/pid" 2>/dev/null || true)
    if [[ $held == <-> ]] && kill -0 $held 2>/dev/null; then
        print -u2 "build: another build (PID $held) holds $LOCK: refused"
        exit 2
    fi
    print -u2 "build: $LOCK was left by a build that is gone (PID ${held:-none}): taken over"
    rm -rf "$LOCK"
    mkdir "$LOCK" 2>/dev/null || { print -u2 "build: another build took $LOCK first: refused"; exit 2 }
fi
print $$ > "$LOCK/pid"
trap 'rm -rf "$LOCK"' EXIT INT TERM

mkdir -p "$GTA2_ANDROID_BUILD"
LOG=$GTA2_ANDROID_BUILD/build-last.log
{
    print "build: $(date), $free_gb GB free"
    (cd "$REPO" && python3 -I tools/android/check_sources.py)
    # Stage 1: ffmpeg for the Bink movies, built once (cmake/Gta2Android.cmake needs its libavformat.so).
    if [[ ! -f $GTA2_ANDROID_BUILD/ffmpeg-install/lib/libavformat.so ]]; then
        zsh "$REPO/tools/android/build_ffmpeg.sh"
    fi
    if [[ ! -f $GTA2_ANDROID_BUILD/build.ninja ]]; then
        cmake -S "$REPO" -B "$GTA2_ANDROID_BUILD" -G Ninja \
            -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
            -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-31 -DANDROID_STL=c++_shared \
            -DCMAKE_BUILD_TYPE=Release \
            -DPCRECOMP_HOME="$PCRECOMP" -DGTA2_ANDROID_SRC="$GTA2_ANDROID_SRC"
    fi
    ninja -C "$GTA2_ANDROID_BUILD" -j8 gta2_android
    lib=$GTA2_ANDROID_BUILD/libmain.so
    [[ -f $lib && -f $GTA2_ANDROID_BUILD/libSDL2.so ]] || { print -u2 "build: no libmain.so or libSDL2.so in $GTA2_ANDROID_BUILD"; exit 1 }
    print "build: $lib and $GTA2_ANDROID_BUILD/libSDL2.so"
    # The 51 Mac GPU symbols, each defined once across gta2_android_nogpu.c, d3d_vulkan.c and gta2_present_vk.c.
    (cd "$REPO" && NM=$NDK_BIN/llvm-nm python3 -I tools/android/check_gpu_symbols.py "$GTA2_ANDROID_BUILD")
    printf 'libmain.so: %.1f MB\n' $(( $(stat -f %z "$lib") / 1048576.0 ))
} 2>&1 | tee "$LOG"
