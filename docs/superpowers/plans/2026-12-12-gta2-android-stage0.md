# GTA2 on Android, stage 0: the 2D game on the owner's tablet — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** GTA2's 2D game boots on the owner's Lenovo TB390FU through win32hle's software Direct3D on SDL2. It reaches the frontend, enters a game, plays with a gamepad (and a keyboard), and has sound. Every check is proven by our own adb scripts.

**Architecture:**
- **One shared library.** `libmain.so` is built by the NDK from three parts:
  - the lift;
  - win32hle's C, with the staged `screen.c`/`ddraw.c` plus two Android-only staged patches (`kernel32.c`, `gdidc.c`);
  - the 46 portable `src/macos/*.c` files of the Mac `gta2` target.
- **Android-only files.** New files in `src/android/` supply the rest:
  - the 51 GPU-side symbols with the Mac's own "no GPU" behaviour;
  - checked reads and SHA-256;
  - the SDL entry with a log pipe and a big-stack game thread;
  - a file-driven virtual gamepad for tests.
- **The app.** A Gradle-free APK (the resistance-recomp pipeline) wraps SDL2's `SDLActivity`. A push script puts the owner's game files in the app's internal storage, and a smoke script proves the whole loop on the device.

**Tech Stack:**
- C17, NDK r30 (`/Users/Shared/r1android/toolchains/sdk/ndk/30.0.16248370`), CMake + Ninja;
- SDL2 2.32.10 and SDL2_ttf 2.24.0 built from source;
- JDK 17 `javac`/`d8`/`aapt2`/`zipalign`/`apksigner` (build-tools 35.0.1, platform android-35);
- zsh scripts; Python 3 standard library run with `python3 -I`;
- adb to serial `HND2UPL6`.

**Spec:** `docs/superpowers/specs/2026-12-12-gta2-android-design.md` (decisions D1–D7 and the controller rulings A1–A8). Research: `.superpowers/sdd/gta2-android-research/pipeline.md` and `portability.md`.

**Starts:**
- The tasks run in order, each on the previous one's output.
- Worktree `/Users/erik-martins/Desktop/recomp-new-worl/.claude/worktrees/android`, branch `android-s0`.
- **First, once:** copy the git-ignored lift: `rsync -a /Users/erik-martins/Desktop/recomp-new-worl/src/recomp/ src/recomp/`. Check it with `ls src/recomp`, which should list `gen gen_d3ddll gen_dmavideo gen_gta2`.
- If `build-macos/build.ninja` is missing, build the Mac once through the slot. The command is in the common rules:

  `cmake -S . -B build-macos -G Ninja -DPCRECOMP_HOME=/Users/erik-martins/Desktop/pcrecomp -DGTA2_BUILD_TESTS=ON -DGTA_FAST_ICALLS=ON -DWITH_FFMPEG=ON && cmake --build build-macos -j8`

## Global Constraints

- **A1, isolation.**
  - Vulkan is not used in stage 0 at all. The Mac build stays Metal-only, with identical behaviour.
  - Android code lives only in `src/android/`, `android/`, `tools/android/`, `tests/android/` and `cmake/Gta2Android.cmake`. The root `CMakeLists.txt` gains one `if(ANDROID)` block.
  - A shared source file changes only inside `#ifdef __ANDROID__` / `#ifndef __ANDROID__` blocks.
  - Proof that the Mac is unchanged: the touched Mac objects are byte-identical before and after (Task 1), and `build-macos/build.ninja` is unchanged.
- **Mac gate,** after every task that touches a shared file and in the final task:

  `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "android s0 Mac gate (recomp-new-worl): ~12 min" zsh -c 'cd /Users/erik-martins/Desktop/recomp-new-worl/.claude/worktrees/android && cmake --build build-macos -j8 && GTA2_DATA=/Users/erik-martins/Desktop/recomp-new-worl/gta2-game/extracted/data GTA_AUDIO_MUTE=1 ctest --test-dir build-macos'`

  - Every target builds, `gta1` included, and every test passes.
  - Only the two known warnings are allowed (`src/macos/main.c:243`, `src/macos/gta1_replay.c:168`).
- **GTA1 and London:** no change. `gta_menu.c` is shared with `gta1`, so its `gta1` object is in the identity check too.
- **A6, no stubs or fake returns.**
  - Every Android definition of a Mac GPU symbol returns what the Mac returns when no Metal device exists, or refuses with a log line and a failure value.
  - A function never reports work it did not do.
- **A7:** `RECOMP_MEM_BASE=0x2000000000ull` on Android (CMake cache `GTA2_ANDROID_MEM_BASE`; empty = the runtime `g_mem_base`). The lift is recompiled, not re-lifted.
- **A4, data and package.**
  - Package `io.github.gta2recomp`, activity `io.github.gta2recomp.GTA2Activity`.
  - Game data comes only from `/Users/erik-martins/Desktop/recomp-new-worl/gta2-game/extracted` and goes by `run-as` into `files/gta2/game/`. Never into the APK, never into git.
  - The ini is `files/gta2/gta2-android.ini`, written by the push script.
- **Ini defaults (D2):**
  - `[present]`: `scale=integer`, `fullscreen=1`, `picture=Classic`, `aa=off`, `scaler=off`;
  - `[game]`: `res=1752x1095`, `widescreen=1`, `fps=60`, `mode3d=off`;
  - `[sound]`: `mute=0`.
  - Performance rule: under 50 drawn frames a second while walking, the default becomes `1168x730`. If it is still under 50, it becomes `fps=30` (Task 6).
- **Toolchain values:**
  - `ANDROID_PLATFORM=android-31`, `ANDROID_ABI=arm64-v8a`, `ANDROID_STL=c++_shared`, `CMAKE_BUILD_TYPE=Release`;
  - APK minSdk 31, targetSdk 35, `aapt2 --debug-mode` (so `run-as` works);
  - native libraries stored uncompressed, `zipalign -P 16 -f 4`, signed with `~/.android/debug.keystore` (alias `androiddebugkey`, password `android`);
  - link flags `-Wl,--no-undefined -Wl,-z,max-page-size=16384`.
- **Pinned sources:**
  - SDL2 2.32.10: tarball `~/Android/dl/SDL2-2.32.10.tar.gz`, SHA-256 `5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165`, already unpacked in `~/Android/src/SDL2-2.32.10`.
  - SDL2_ttf 2.24.0: `https://github.com/libsdl-org/SDL_ttf/releases/download/release-2.24.0/SDL2_ttf-2.24.0.tar.gz`, SHA-256 `0b2bf1e7b6568adbdbc9bb924643f79d9dedafe061fa1ed687d1d9ac4e453bfd`. It vendors freetype and harfbuzz. Build it with `SDL2TTF_VENDORED=ON`, `SDL2TTF_HARFBUZZ=OFF`, static.
  - pcrecomp at `1f2ec771184a0efee103cdc60a69d6eed1f970c1`: `kernel32.c` SHA-256 `bb5c48036880568dfa5689b2db4bc06bdf5c0b9b753acec4d8b0b9f835fbfff1`, `gdidc.c` SHA-256 `b72716040fea00f4a15e0b637310a0e5d045dd42e9a142679a82f6098bd3e605`.
- **A8, device runs.**
  - Device runs are allowed in any task whose deliverable needs them. Keep them short.
  - Every build, test and device run goes through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`, `host_tests.sh` (~1 min) included. The slot needs AC power: if it refuses, wait and retry, with bounded waits of at most 9 minutes.
  - Device runs are unmuted, because sound is a stage-0 deliverable. Mac tests keep `GTA_AUDIO_MUTE=1`.
  - Every adb call targets the serial through `$ADB` (`adb -s HND2UPL6`).
- **Evidence** goes to `work/android/<task>/` (git-ignored). The final numbers go into `docs/android.md` and the audit section.
- **Commits:** English, the repo's style (a title, a blank line, a body), starting "GTA2 on Android, stage 0: ...".
  - No Co-Authored-By and no attribution line. No push.
  - Stage only the task's files (`git add <paths>`, never `-A`).
  - Never `git stash`.

## Review Focus

1. **The owner launches the app from the launcher after a test run.** No test variable may survive: no `env.txt`, no `pad.txt`, no virtual pad, no key script. `stop.sh` deletes both files, `smoke.sh` calls it from a `trap` on every exit path, and `launch.sh` without an env file deletes `env.txt`. Pinned in Task 5, Step 6, which checks that `files/env.txt` and `files/pad.txt` are gone after a smoke run.
2. **A second push after the owner has played.** It must keep `player/` (saves) and the ini (F10 changes), unless `--reset-ini`. Pinned in Task 3, Step 5 (an ini marker survives a re-push and goes with `--reset-ini`; `player/` is not re-sent).
3. **The tablet's accelerometer or the test pad shows up as "the controller" in a normal run.** `SDL_HINT_ACCELEROMETER_AS_JOYSTICK=0`, and the virtual pad exists only with `GTA2_PAD_FILE`. Pinned in Task 4, Step 6: a run without an env file logs no `[pad]` line naming an accelerometer and no `[android] pad file` line.
4. **The tablet is asleep or locked when a script starts.** The smoke wakes it and tries to dismiss the keyguard. If the keyguard stays up, it fails fast with `SMOKE FAIL: device locked (unlock the tablet)` (exit 2), never with a false FAIL from black screenshots. Pinned in Task 5, Step 1 (`test_locked_device_line`) and its device check.
5. **Another adb device is attached** (an emulator, a phone). Every script must talk to `HND2UPL6` only. Pinned by the lint in `tools/android/host_tests.sh` (Task 1, Step 2): no `tools/android/*.sh` line runs a bare `adb `.

---

### Task 1: The native build: `libmain.so` links for arm64 Android, the Mac unchanged

**Files:**
- Modify: `CMakeLists.txt`. After the pcrecomp include (line 29, `include_directories(BEFORE ...recomp32)`) and before the GTA1 glob, insert:
  ```cmake
  if(ANDROID)
      include(cmake/Gta2Android.cmake)   # GTA2 on Android (docs/android.md): libmain.so for the APK
      return()
  endif()
  ```
- Create: `cmake/Gta2Android.cmake`.
- Create: `src/android/gta2_android_nogpu.c`.
- Create: `src/android/android_vm_read.c`, `src/android/android_vm_read.h`.
- Create: `src/android/android_sha256.c`, `src/android/android_sha256.h`.
- Create: `src/android/hle-patches/kernel32-exe-path.patch`, `src/android/hle-patches/gdidc-fonts.patch`.
- Modify, inside `#ifdef __ANDROID__` blocks only:
  - `src/macos/gta2_diagnostics.c` (includes, `read_at`);
  - `src/macos/gta2_replay.c` (includes, `gta2_replay_read_at`);
  - `src/macos/gta2_hd.c` (includes, `sha256`, the read in `identify_style`, the top of `gta2_hd_start`);
  - `src/macos/gta_menu.c`:
    - the ini name at line 653;
    - the GTA2 items "3D view" through "3D controls" (lines 543-596) and "Picture", "Anti-aliasing" and "Resampling" (lines 611-626). "Widescreen", "View" and "Frame rate" stay;
    - F9 in `menu_key`, which on Android logs the `[3d]` line below and takes the key without changing `g_gta2_3d_want`.
- Create: `tools/android/env.sh`, `tools/android/fetch_deps.sh`, `tools/android/build.sh`, `tools/android/check_sources.py`, `tools/android/host_tests.sh`.
- Test: `tests/android/android_sha256_test.c`, plus the lint and the parity check in `host_tests.sh`.

**Interfaces:**
- Produces:
  - `int android_vm_read(const void *src, void *dst, size_t n);` (`android_vm_read.h`): 1 when all `n` bytes were copied, else 0. It uses `process_vm_readv(getpid(), …)`, which gives EFAULT on an unreadable page.
  - `void android_sha256(const void *data, size_t n, uint8_t out[32]);` (`android_sha256.h`): FIPS 180-4.
  - CMake target `gta2_android`, `OUTPUT_NAME main`, giving `build-android/libmain.so` next to SDL's `libSDL2.so` (path printed by `build.sh`).
  - Cache variables `GTA2_ANDROID_SRC` (default `$ENV{HOME}/Android/src`, holding `SDL2-2.32.10/` and `SDL2_ttf-2.24.0/`) and `GTA2_ANDROID_MEM_BASE` (default `0x2000000000ull`).
  - `gta2_main.c` is compiled with `COMPILE_DEFINITIONS "main=gta2_host_main;SDL_MAIN_HANDLED"`, so the file is unchanged and exports `int gta2_host_main(int argc, char **argv)`. Task 2 calls it.
  - `tools/android/env.sh`, sourced by every script. It exports:
    - `ANDROID_HOME` (default `/Users/Shared/r1android/toolchains/sdk`) and `ANDROID_NDK` (`$ANDROID_HOME/ndk/30.0.16248370`);
    - `BT` (`$ANDROID_HOME/build-tools/35.0.1`) and `NDK_BIN` (`$ANDROID_NDK/toolchains/llvm/prebuilt/darwin-x86_64/bin`);
    - `GTA2_ANDROID_SRC`, `GTA2_ANDROID_SERIAL` (default `HND2UPL6`) and `ADB="adb -s $GTA2_ANDROID_SERIAL"`;
    - `PKG=io.github.gta2recomp`;
    - `GTA2_ANDROID_BUILD` (default `<repo>/build-android`), `PCRECOMP` (default `/Users/erik-martins/Desktop/pcrecomp`) and `GTA2_GAME` (default `/Users/erik-martins/Desktop/recomp-new-worl/gta2-game/extracted`);
    - `REPO` (the repository root, found from the script's own path).
  - Log lines (exact):
    - `[3d] the 3D view needs Vulkan (Android stage 3): off in this build`, printed once, from `gta2_view3d_toggle` and from `gta2_view3d_*_start` when `g_gta2_3d_want`;
    - `[present] <effect> needs the GPU presenter (Android stage 4): not applied`, once per effect, from a `gta2_present_*` setter asked for anything but off/classic;
    - `[hd] HD packs need Direct3D on the GPU (Android stage 4): not loaded`, from `gta2_hd_start`, which then returns -1.

- [ ] **Step 1: Capture the Mac baseline.**
  - Through the slot, run the Mac build once (`cmake --build build-macos -j8`).
  - Save `shasum` of `build-macos/build.ninja` and of the objects `build-macos/CMakeFiles/gta2.dir/src/macos/{gta2_diagnostics,gta2_replay,gta2_hd,gta_menu}.c.o` and `build-macos/CMakeFiles/gta1.dir/src/macos/gta_menu.c.o` to `work/android/t1/mac-before.sha`.
- [ ] **Step 2: Write the host tests first** (`tools/android/host_tests.sh`, zsh, `set -eu`). They must fail now, because the sources don't exist yet.
  - **SHA-256 test.** Compile `tests/android/android_sha256_test.c` with `src/android/android_sha256.c` using `cc -std=c17 -Wall -Wextra -Werror`, then run it. It checks four vectors with exact digests:
    - `""` → `e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`;
    - `"abc"` → `ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad`;
    - `"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"` → `248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1`;
    - one million `a` → `cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0`.

    It prints `android_sha256: 4 vectors ok`.
  - **adb lint.** `grep -nE '(^|[^$A-Za-z_])adb ' tools/android/*.sh`, ignoring comment lines, must match only `env.sh`'s `ADB=` line, then print `adb lint: ok`.
  - **Parity.** Run `python3 -I tools/android/check_sources.py`. It reads the `.c` entries of `add_executable(gta2 …)` in `CMakeLists.txt` and of the `GTA2_ANDROID_HOST_SOURCES` list in `cmake/Gta2Android.cmake`. Every Mac `.c` must be in the Android list. It prints `android sources: 46 C files as the Mac gta2 target, 15 .m left out`. A Mac `.c` missing from the Android list exits 1 and names the file.

  Run `zsh tools/android/host_tests.sh`. Expected: FAIL (`android_sha256.c` missing).
- [ ] **Step 3: Implement** `android_sha256`, `android_vm_read`, `env.sh` and `check_sources.py`. Run `zsh tools/android/host_tests.sh`. Expected: `android_sha256: 4 vectors ok` and `adb lint: ok`. The parity check still exits 1, naming the first file, until Step 5 writes the CMake list. After Step 5, all three lines print and the exit is 0.
- [ ] **Step 4: `fetch_deps.sh`.**
  - It verifies the SDL2 tarball hash.
  - It downloads the SDL2_ttf tarball to `~/Android/dl/` if absent, verifies the pinned SHA-256 (a mismatch deletes the file and exits 1), and unpacks it to `$GTA2_ANDROID_SRC/SDL2_ttf-2.24.0`.
  - Run it. Expected: `deps: SDL2 2.32.10 ok, SDL2_ttf 2.24.0 ok`.
- [ ] **Step 5: `cmake/Gta2Android.cmake`.**
  - It fails configure unless `ANDROID_ABI` is `arm64-v8a`, and unless `src/recomp/gen_gta2` holds `*.c`. That error message names the rsync command from "Starts".
  - `add_subdirectory` SDL2 with `SDL_SHARED ON`, `SDL_STATIC OFF`, `SDL_TEST OFF`, and SDL2_ttf with the pinned options. `<SDL2/SDL.h>` and `<SDL2/SDL_ttf.h>` must resolve for the win32hle and host sources.
  - Set `HLE`, `include(cmake/Gta2Hle.cmake)` (staged `screen.c` and `ddraw.c`), and add a local `gta2_android_stage_hle(name sha patch out)`, a copy of `gta2_stage_hle` that reads `src/android/hle-patches/`. Stage `kernel32.c` and `gdidc.c` with their pinned hashes.
  - **`kernel32-exe-path.patch`** adds an `#elif defined(__ANDROID__)` branch to `hle_exe_path`. It copies `getenv("HLE_EXE_PATH")` when set and shorter than `n`, else returns 0.
  - **`gdidc-fonts.patch`** works only under `__ANDROID__`. It skips the `fc-match` `popen`, and maps the faces to `/system/fonts/`:
    - sans → `DroidSans.ttf` (bold `DroidSans-Bold.ttf`);
    - serif → `NotoSerif-Regular.ttf`, `-Bold`, `-Italic`, `-BoldItalic`;
    - mono → `DroidSansMono.ttf`;
    - then `Roboto-Regular.ttf` as the last resort.
  - **The `gta2_android` SHARED target.**
    - Sources: `GTA2_ANDROID_HOST_SOURCES` (the 46 `.c` files, in the Mac list's order), the Android files of this task, the win32hle `*.c` minus selftests with the four staged copies in place of `screen.c`, `ddraw.c`, `kernel32.c` and `gdidc.c`, and the three lift folders (same globs and filters as the Mac).
    - Defines: `RECOMP_RETADDR=0u`, `RECOMP_MEM_BASE=${GTA2_ANDROID_MEM_BASE}` (omitted when empty), `RECOMP_LOCAL_REGS`, `RECOMP_TRACE`.
    - Compile options: the lift `-O2;-w;-fno-strict-aliasing;-fwrapv`; `-g0` on the lift.
    - Include dirs: `src/android src/macos src/remaster ${HLE}`.
    - Links: `SDL2::SDL2`, the static SDL2_ttf target, `log android m dl`, and the pinned link flags.
- [ ] **Step 6: `src/android/gta2_android_nogpu.c`.**
  - It defines exactly the 51 symbols the Mac's `.m` files give the C side. Take each signature from its header: `gta2_metal_present.h`, `gta2_hle_extensions.h`, `gta2_view3d.h`, `gta2_view3d_{cars,peds,props,marks,sky,fx,night,rain}.h`, and `d3d_gpu.h`.
  - Each body is the Mac's value with no Metal device or with the 3D view off:
    - `gta2_present_start` returns -1;
    - `gta2_present_direct`, `gta2_view3d_drawn`, `gta2_view3d_cam_yaw`, `gta2_view3d_offscreen_kept` and `hle_metal_fault` return 0;
    - `gta2_display_top_inset` returns 0. The activity is fullscreen with no cutout area;
    - `gta2_present_preset_of` and `gta2_present_scaler_of` parse the same names as `gta2_present_hle.m` (`classic/enhanced/remastered`, `off/lanczos/metalfx`, -1 when unknown);
    - `gta2_present_scaler` returns 0, the mode in effect;
    - `gta2_present_load_lut` logs and returns -1;
    - `hle_d3d_metal_enable` logs `[d3d] no GPU Direct3D in this build (Android stage 2): the software rasteriser draws` and returns the "not enabled" value `d3d_gpu.h` documents;
    - the hook variables are defined with the Mac's initial values;
    - the lift's hooks and the `_start/_exit/_stop` functions return at once, apart from the logs above.
- [ ] **Step 7: The shared-file blocks.**
  - In `gta2_diagnostics.c`, `gta2_replay.c` and `gta2_hd.c`, `#ifdef __ANDROID__` swaps the mach includes and calls for `android_vm_read(hle_ptr(va), dst, n)`, and CommonCrypto for `android_sha256`.
  - `gta2_hd_start` begins with the Android refusal.
  - `gta_menu.c` names the ini `gta2-android.ini` on Android and puts `#ifndef __ANDROID__` around the GTA2 items listed in Files.
- [ ] **Step 8: `tools/android/build.sh`.** It sources `env.sh`, refuses with exit 2 when there is under 6 GB free or another build holds `build-android.lock`, runs `check_sources.py`, configures once with the toolchain values, then `ninja -C $GTA2_ANDROID_BUILD -j8 gta2_android`. It logs to `$GTA2_ANDROID_BUILD/build-last.log`.

  Run: `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "android s0 T1 NDK build (recomp-new-worl): ~25 min" zsh tools/android/build.sh`. Expected: it ends with `libmain.so: <size> MB` and exit 0, with no undefined-symbol error (`--no-undefined`).
- [ ] **Step 9: Check the library.**
  - `$NDK_BIN/llvm-readelf -d build-android/libmain.so | grep NEEDED` lists nothing outside `libSDL2.so libc++_shared.so liblog.so libandroid.so libz.so libm.so libdl.so libc.so`.
  - `$NDK_BIN/llvm-readelf --dyn-syms -W build-android/libmain.so | grep -c ' gta2_host_main$'` prints `1`.
  - `$NDK_BIN/llvm-objdump -d build-android/CMakeFiles/gta2_android.dir/src/recomp/gen_gta2/recomp_0000.c.o | grep -m1 -c '#0x2000000000'` prints `1`, so the base is a constant.
  - Save the outputs to `work/android/t1/lib-checks.txt`.
- [ ] **Step 10: The Mac gate and the identity proof.** Run the Mac gate. Expected: build and all tests pass. Then recompute the hashes from Step 1 into `work/android/t1/mac-after.sha`. `diff work/android/t1/mac-before.sha work/android/t1/mac-after.sha` must be empty. If an object differs, `otool -tvV` of both must show no difference, and the reason goes into the commit body.
- [ ] **Step 11: Commit** all the files above: "GTA2 on Android, stage 0: libmain.so builds for arm64, the Mac objects unchanged".

### Task 2: The app: SDL entry, log, guest memory at its base, APK, launch on the tablet

**Files:**
- Create: `src/android/gta2_android_main.c`, `src/android/gta2_android_log.c`, `src/android/gta2_android_log.h`.
- Modify: `cmake/Gta2Android.cmake` (add the two sources).
- Create:
  - `android/app/AndroidManifest.xml`;
  - `android/app/java/io/github/gta2recomp/GTA2Activity.java`;
  - `android/app/res/values/strings.xml` (`app_name` = `GTA2 Recomp`);
  - `tools/android/package_apk.sh`, `tools/android/launch.sh`, `tools/android/stop.sh`, `tools/android/log.sh`.

**Interfaces:**
- Consumes: `gta2_host_main` and the `gta2_android` target (Task 1); `hle_mem_init()` and `g_mem_base` (`win32hle.h`, `recomp_types.h`).
- Produces:
  - `int SDL_main(int argc, char *argv[])`, with default visibility. It never returns: it ends the process with `exit(rc)`, so a relaunch is always a fresh process.
  - `int gta2_android_log_start(const char *files_dir);`: 0 on success. It moves `files/log/gta2-last.log` to `gta2-prev.log`, pipes fds 1 and 2, and a thread writes each line to logcat (tag `GTA2`, INFO) and to the file, flushed per line.
  - `void gta2_android_log_stop(void);`: flushes stdio, closes the pipe's write end and joins the thread, so the last lines reach the file before `exit`.
  - **`env.txt` format** (`files/env.txt`): `VAR=value` lines; `#` starts a comment; a leading `@FILES@` in a value becomes the files dir. The variables are set with overwrite *after* the glue's defaults.
    - Default: `HLE_EXE_PATH=@FILES@/gta2/gta2`.
    - Always forced after `env.txt`: `GTA2_SOFTWARE_D3D=1`.
  - **`args.txt`** (optional, `files/args.txt`): one extra argument per line, appended to `gta2 --run --fullscreen --game <files>/gta2/game`.
  - **Log lines (exact, in this order):**
    - `[android] GTA2 stage 0, files at <dir>`
    - `[android] Bink movies: no decoder in this build (stage 1): each movie ends at once`
    - `[android] guest memory at 0x2000000000 (RECOMP_MEM_BASE), 4 GB reserved`
    - `[android] maps: <the /proc/self/maps line holding the base>`
    - `[android] checked reads: a mapped page reads, a reserved page does not` (on failure: `[android] checked reads broken: <detail>`)
    - `[android] game thread: 64 MB stack`
    - `[android] game returned <rc>`
  - **SDL hints set before the game:** `SDL_HINT_ORIENTATIONS` `"LandscapeLeft LandscapeRight"`, `SDL_HINT_ANDROID_TRAP_BACK_BUTTON` `"1"`, `SDL_HINT_ACCELEROMETER_AS_JOYSTICK` `"0"`.
  - **Scripts:**
    - `package_apk.sh [--install]` → `build-android/gta2-recomp.apk`;
    - `launch.sh [ENVFILE]`: wakes the screen, force-stops, pushes ENVFILE as `files/env.txt` or deletes `files/env.txt`, starts `io.github.gta2recomp/.GTA2Activity`, and prints `launched pid <n>`;
    - `stop.sh`: force-stop, then delete `files/env.txt` and `files/pad.txt`, so no test variable survives into the owner's next launch;
    - `log.sh`: prints `files/log/gta2-last.log`. `log.sh -f` follows `logcat -s GTA2`.

- [ ] **Step 1: The manifest and activity.**
  - **Manifest:**
    - `package="io.github.gta2recomp"`, `installLocation="internalOnly"`;
    - permissions `INTERNET` and `VIBRATE`;
    - `uses-feature` touchscreen and gamepad with `required="false"`;
    - application: `allowBackup="false"`, `hasFragileUserData="true"`, `extractNativeLibs="false"`, `isGame="true"`, `appCategory="game"`, theme `@android:style/Theme.NoTitleBar.Fullscreen`;
    - one exported launcher activity `.GTA2Activity`: `launchMode="singleTask"`, `screenOrientation="sensorLandscape"`, `preferMinimalPostProcessing="true"`, `configChanges="layoutDirection|locale|orientation|uiMode|screenLayout|screenSize|smallestScreenSize|keyboard|keyboardHidden|navigation"`.
  - **Activity:** `GTA2Activity extends org.libsdl.app.SDLActivity`. `getLibraries()` returns `{"c++_shared", "SDL2", "main"}`, and `onCreate` adds `FLAG_KEEP_SCREEN_ON`.
  - Use `/Users/erik-martins/Desktop/resistance-recomp/android/app/` as the pattern, without its two-process and token parts.
- [ ] **Step 2: The glue,** `gta2_android_main.c` and `gta2_android_log.c`, per Interfaces. Order: log, banner, `env.txt`, the forced variables, `hle_mem_init()`, the maps line, the checked-read self-test, the hints, the game pthread (64 MB stack), join, the `game returned` line, `gta2_android_log_stop()`, `exit(rc)`.
  - The self-test reads a local variable through `android_vm_read`, which must succeed.
  - It then reads `(void *)(g_mem_base + 0x10000)`, reserved and `PROT_NONE`, which must fail.
- [ ] **Step 3: `package_apk.sh`.** Adapt `/Users/erik-martins/Desktop/resistance-recomp/android/package_apk.sh`:
  - `javac --release 11` over SDL's `android-project/.../org/libsdl/app/*.java` and `GTA2Activity.java`;
  - `d8 --min-api 31`;
  - `aapt2 compile` and `link`, with SDL's stock `mipmap-*` icons copied from the SDL source at package time (not committed);
  - the libraries stripped with `$NDK_BIN/llvm-strip --strip-unneeded`, plus the NDK's `libc++_shared.so`;
  - zip with the libraries stored, zipalign, apksigner, `zipalign -c -P 16 4`;
  - `--install` runs `$ADB install -r -g`.

  Run, through the slot: `zsh tools/android/build.sh && zsh tools/android/package_apk.sh --install`. Expected: `Success`, and `$ADB shell pm path io.github.gta2recomp` prints one `package:` line.
- [ ] **Step 4: Device run without data.**

  `zsh .../slot.sh "android s0 T2 device (recomp-new-worl): ~3 min" zsh -c 'zsh tools/android/launch.sh; sleep 15; zsh tools/android/log.sh > work/android/t2/gta2.log'`

  Expected, in `work/android/t2/gta2.log`, the Interfaces lines in order, then `no game folder at /data/user/0/io.github.gta2recomp/files/gta2/game` and `[android] game returned 1`. If the log shows `cannot reserve the guest's 4 GB`, stop and report with the maps line. Do not change the base without the controller.
- [ ] **Step 5: Re-run the Task 1 host tests** (the lint now covers the new scripts). Expected: all three lines.
- [ ] **Step 6: Commit:** "GTA2 on Android, stage 0: the app starts on the tablet, its guest memory at 0x2000000000".

### Task 3: The owner's data on the tablet, the Android ini, and the frontend reached

**Files:**
- Create: `tools/android/push_data.sh`, `tools/android/tar_stream.py`.

**Interfaces:**
- Consumes: `env.sh`, `launch.sh`, `log.sh` and the installed APK (Task 2).
- Produces:
  - `push_data.sh [--reset-ini] [--res WxH] [--fps 30|60]`.
    - It streams `gta2.exe d3ddll.dll Dmavideo.dll data` from `$GTA2_GAME` into `files/gta2/game/`.
    - It sends `player/` only when the device has no `files/gta2/game/player`.
    - It writes `files/gta2/gta2-android.ini` with the Global Constraints defaults (overridden by `--res`/`--fps`) when the file is absent or with `--reset-ini`.
    - Its last lines are `ini: written (res=<WxH> fps=<n>)` or `ini: kept`, and `push: ok, <MB> MB in files/gta2/game`.
  - `tar_stream.py <base> <path>...`: the resistance script, with `.DS_Store` entries dropped. Every entry gets mode `|= 0700` for directories and `0600` for files, and uid/gid 0.
  - The on-device layout: `files/gta2/game/`, `files/gta2/gta2-android.ini`, `files/env.txt`, `files/log/`.

- [ ] **Step 1: Write both scripts.** `push_data.sh` refuses (exit 2) when the APK is not installed, or when `df -k /data` shows under 1 GB free. It checks after the copy that the device's `gta2.exe` byte count equals the local one.
- [ ] **Step 2: First push,** through the slot (~3 min): `zsh tools/android/push_data.sh`. Expected: `ini: written (res=1752x1095 fps=60)` and `push: ok, 38x MB in files/gta2/game`.
- [ ] **Step 3: Device run to the frontend.**
  - Write `work/android/t3/env.txt` with `GTA2_STATE_LOG=@FILES@/gta2/state.jsonl`.
  - Through the slot (~4 min): `launch.sh work/android/t3/env.txt`, wait 60 s, then `$ADB exec-out screencap -p > work/android/t3/frontend.png`.
  - Pull `files/gta2/state.jsonl` and `log.sh`, then `stop.sh`, which also deletes `env.txt`.
- [ ] **Step 4: Check the evidence.**
  - `state.jsonl` has an entry with `"frontend":1`.
  - `gta2.log` has `[host] GTA2 at 1752x1095`, `[widescreen] Hor+ on`, `[fps] 60 frames a second` and `MIXER: SDL audio`, and no `running silent`, `fault: signal` or `hle_fatal`.
  - `frontend.png` shows GTA2's frontend (look at it).
  - Write the findings to `work/android/t3/notes.txt`.
- [ ] **Step 5: Re-push keeps the owner's state.**
  - `$ADB exec-in run-as io.github.gta2recomp sh -c 'echo "; t3 kept" >> files/gta2/gta2-android.ini'`.
  - `push_data.sh` prints `ini: kept`, and the marker is still there (`run-as … grep -c "t3 kept" files/gta2/gta2-android.ini` → `1`). The log shows `player/` was not sent.
  - `push_data.sh --reset-ini` prints `ini: written …`, and the marker count is `0`.
- [ ] **Step 6: Commit:** "GTA2 on Android, stage 0: the owner's game files on the tablet, the frontend reached with sound".

### Task 4: Test input: a gamepad driven by a file, keys and screenshots by adb

**Files:**
- Create: `src/android/gta2_android_pad.c`, `src/android/gta2_android_pad.h`.
- Modify: `src/android/gta2_android_main.c` (start the pad), `cmake/Gta2Android.cmake` (add the source).
- Create: `tools/android/pad.sh`, `tools/android/key.sh`, `tools/android/shot.sh`.

**Interfaces:**
- Consumes: `SDL_JoystickAttachVirtualEx` (SDL 2.32), and `env.txt` with `@FILES@` (Task 2).
- Produces:
  - `int gta2_android_pad_start(const char *path);`: 0 when the virtual pad is attached and its poll thread runs, -1 otherwise (logged). The glue calls it after `SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER)`, only when `GTA2_PAD_FILE` is set and before the game thread starts.
  - **The virtual pad:** name `GTA2 pad file`, type `SDL_JOYSTICK_TYPE_GAMECONTROLLER`, 6 axes, and the 15 standard buttons in `button_mask`, so SDL builds its mapping and `gta_pad.c` opens it like any pad.
  - **`pad.txt` format:** one line, `SEQ BUTTONS LX LY MS`.
    - `SEQ`: an unsigned 64-bit number. A line is applied once, when its SEQ is new.
    - `BUTTONS`: a hex mask with bit *i* = `SDL_GameControllerButton` *i* (A `0x1`, B `0x2`, X `0x4`, Y `0x8`, BACK `0x10`, START `0x40`, LB `0x200`, RB `0x400`, DPAD_UP `0x800`, DPAD_DOWN `0x1000`, DPAD_LEFT `0x2000`, DPAD_RIGHT `0x4000`).
    - `LX LY`: the left stick, -32768..32767, up negative.
    - `MS`: 1..30000. The pad returns to neutral after that many milliseconds.
    - The file is polled every 10 ms. A malformed line is logged once and ignored.
  - **Log lines:** `[android] pad file <path>: virtual pad attached` and `[android] pad file: seq <n> buttons <hex4> stick <lx> <ly> for <ms> ms`.
  - **Scripts:**
    - `pad.sh NAME MS` (NAME: `a b x y start back lb rb dup ddown dleft dright` or the stick `up down left right`) and `pad.sh raw MASK LX LY MS`. SEQ is the epoch in ms (`python3 -I -c 'import time;print(time.time_ns()//10**6)'`). The write is atomic: `cat > files/pad.tmp && mv files/pad.tmp files/pad.txt` under `run-as`.
    - `key.sh NAME` (NAME: `esc enter f10 up down left right space`) → `$ADB shell input keyevent KEYCODE_<…>`.
    - `shot.sh OUT.png` → `$ADB exec-out screencap -p`.

- [ ] **Step 1: Implement** the pad and the three scripts. Rebuild, package and install through the slot.
- [ ] **Step 2: Device run (~5 min, slot).**
  - The env file has `GTA2_STATE_LOG=@FILES@/gta2/state.jsonl` and `GTA2_PAD_FILE=@FILES@/pad.txt`.
  - Launch it and wait for an entry with `"frontend":1` (pull `state.jsonl` every 2 s and `grep` it, at most 120 s).
  - Then `pad.sh a 250` every 5 s until one entry holds both `"frontend":0` and `"game_state":1` (at most 8 presses). They are not adjacent in the JSON.
  - The log has `[android] pad file … virtual pad attached` and a `[pad] … connected` line.
- [ ] **Step 3: Walk with the pad.** `pad.sh up 5000`, `shot.sh work/android/t4/walk.png` 2.5 s in, then pull `state.jsonl`. Expected: in-game entries with at least two different `ped_position_q14` values, and `held_actions & 1` set while walking.
- [ ] **Step 4: Keyboard.** `key.sh esc` makes an entry with `"quit_prompt":1` appear within 8 s, and `shot.sh work/android/t4/quit.png` shows the question.
- [ ] **Step 5: The F10 menu's font.** Pull the log and `stop.sh`. In a fresh run, wait for the frontend, then `key.sh f10` and `shot.sh work/android/t4/f10.png`. The log has no `[screen] no font for the menu`, and the screenshot shows the menu's text and no 3D or Picture items. Then `stop.sh`.
- [ ] **Step 6: A normal run has no test pad.** Run `launch.sh` with no env file, wait 30 s, pull the log, then `stop.sh`. Expected: no `[android] pad file` line, and no `[pad]` line containing `ccelerometer`.
- [ ] **Step 7: Commit:** "GTA2 on Android, stage 0: a gamepad driven by a file, keys and screenshots by adb".

### Task 5: The smoke test: one command, evidence and a PASS/FAIL line

**Files:**
- Create: `tools/android/smoke_check.py`, `tools/android/smoke.sh`.
- Test: `tests/android/smoke_check_test.py` (`unittest`, run by `host_tests.sh`).
- Modify: `tools/android/host_tests.sh` (run the new test).

**Interfaces:**
- Consumes: `pad.sh`, `key.sh`, `shot.sh`, `launch.sh`, `stop.sh` and `log.sh` (Tasks 2-4). `observations(states, before, after)` from `tools/audit_gta2_macos.py`, imported through an explicit `sys.path` insert of `tools/` (its `movement` check is reused, not copied).
- Produces:
  - `smoke_check.py state FILE frontend|game|quit`: exit 0 when an entry matches. `frontend` means `frontend == 1`; `game` means `frontend == 0 and game_state == 1`; `quit` means `quit_prompt == 1`. Exit 1 otherwise.
  - `smoke_check.py verdict DIR`: one line per check, `check <name>: ok` or `check <name>: FAIL (<why>)`, then `fps: <x.x> drawn a second while walking (target <n>)`, then the last line `SMOKE PASS` (exit 0) or `SMOKE FAIL: <name>, <name>` (exit 1).
  - **Evidence files** it reads from DIR: `gta2.log`, `state.jsonl`, `logcat.txt`, `audio.txt`, `uid.txt`, `ini.txt`, `walk_lines.txt`, `frontend.png`, `game.png`, `walk.png`, `quit.png`.
  - **The checks, in order:**
    - `boot`: `[android] guest memory at 0x2000000000`;
    - `reads`: `[android] checked reads: a mapped page reads`;
    - `settings`: `[host] GTA2 at <res from ini.txt>`; `[widescreen] Hor+ on` when `widescreen=1`; `[fps] <fps> frames a second` when fps > 30;
    - `frontend`: a state entry with `frontend == 1`;
    - `in_game`: a state entry with `frontend == 0 and game_state == 1`;
    - `pad`: `[android] pad file` and a `[pad] … connected` line;
    - `walk`: `observations(...)["movement"]`;
    - `keyboard`: a state entry with `quit_prompt == 1`;
    - `audio`: `MIXER: SDL audio`, no `running silent`, and an `audio.txt` line with `u/pid:<uid>/` and `state:started`;
    - `screens`: each PNG exists and has at least 16 distinct colours on a 64x64 sample grid (PNG decoded with `zlib`, filter types 0-4);
    - `no_crash`: no `fault: signal`, `hle_fatal`, `[watchdog]` or `cannot reserve` in `gta2.log`, and no `Fatal signal` in `logcat.txt`.
  - `fps`: the run sets `HLE_PRESENTTRACE=1`. The value is the mean of `<flips> / 5` over the `[screen] … (<flips> of them flips)` lines whose log line numbers fall inside `walk_lines.txt` (`A B`, the log's line counts at the walk's start and end). It is approximate within a few percent, because each window is at least 5 s.
  - `smoke.sh` → `work/android/smoke-<YYYYmmdd-HHMMSS>/` holding the evidence and `result.txt`. It prints `result.txt`'s last line and exits 0 on PASS, 1 on FAIL, and 2 when the device is unavailable or locked.

- [ ] **Step 1: Write the failing tests** in `tests/android/smoke_check_test.py`. Each builds a fixture directory in a `tempfile.TemporaryDirectory`, with PNGs written by `zlib` + `struct`.
  - `test_pass`: the full fixture gives exit 0 and the last line `SMOKE PASS`.
  - `test_no_game`: the state has no in-game entry. The last line starts `SMOKE FAIL:` and names `in_game`.
  - `test_black_screen`: `walk.png` is one colour. The fail list names `screens`.
  - `test_silent`: `gta2.log` has `MIXER: SDL audio init failed: x -- running silent`. The fail list names `audio`.
  - `test_crash`: `logcat.txt` has `Fatal signal 11 (SIGSEGV)`. The fail list names `no_crash`.
  - `test_wrong_res`: `ini.txt` says `res=1168x730` and the log says 1752x1095. The fail list names `settings`.
  - `test_state_cli`: `state FILE game` exits 0 on a playing entry and 1 on a frontend-only file.
  - `test_locked_device_line`: `smoke.sh`'s locked message is the constant `SMOKE FAIL: device locked (unlock the tablet)`, grep-checked in the script.

  Run `python3 -I tests/android/smoke_check_test.py`. Expected: errors (no `smoke_check.py`).
- [ ] **Step 2: Implement `smoke_check.py`** and run the test again. Expected: `OK`, 8 tests.
- [ ] **Step 3: Implement `smoke.sh`.** In order:
  1. **Preflight.** `$ADB get-state` is `device`; the APK is installed; `files/gta2/game/gta2.exe` exists; `input keyevent KEYCODE_WAKEUP` and `wm dismiss-keyguard`. If `dumpsys window` still shows the keyguard showing, print the locked line and exit 2.
  2. **Start.** Write the env (`GTA2_STATE_LOG`, `GTA2_PAD_FILE`, `HLE_PRESENTTRACE=1`), delete the device's old `state.jsonl`, and `launch.sh`.
  3. **Frontend.** Wait for `frontend` (≤ 120 s), then `frontend.png`.
  4. **Into the game.** `pad.sh a 250` every 5 s until `game` (≤ 8 presses). Then wait 3 s and take `game.png`.
  5. **Walk.** Record the log's line count, then `pad.sh up 10000`. At 5 s take `walk.png` and `$ADB shell dumpsys audio > audio.txt`. When the walk ends, record the line count again into `walk_lines.txt`.
  6. **Keyboard.** `key.sh esc`, wait for `quit` (≤ 8 s), then `quit.png`.
  7. **Pull and judge.** Pull the log, the state, `logcat -d --pid=<pid>`, `uid.txt` (from `cmd package list packages -U io.github.gta2recomp`) and `ini.txt`. Then `stop.sh`, which deletes `files/env.txt` and `files/pad.txt` (it runs from a `trap` on every exit path after step 2), and run `verdict`.

  A missed wait goes straight to step 7, so a failure still leaves evidence.
- [ ] **Step 4: Host tests.** `zsh tools/android/host_tests.sh`. Expected: the earlier three lines, then `OK`.
- [ ] **Step 5: Device smoke (~5 min, slot):** `zsh tools/android/smoke.sh`. Expected: `SMOKE PASS`. On FAIL, read the evidence and fix the cause in the task that owns it. Never relax a check.
- [ ] **Step 6: Nothing left behind.** `$ADB shell run-as io.github.gta2recomp ls files/env.txt files/pad.txt` reports both missing.
- [ ] **Step 7: Commit:** "GTA2 on Android, stage 0: the smoke test, from boot to walking, with its evidence".

### Task 6: The final run on the tablet, the frame-rate rule, and the docs

**Files:**
- Create: `docs/android.md` (English).
- Modify: `docs/gta2-remaster-audit.md`. Add a dated section in Portuguese at the end: "## GTA 2 no Android, etapa 0 (12 de dezembro de 2026)".
- Modify: `README.md` (one line under the platforms, pointing to `docs/android.md`).
- Modify, only if the rule changes the defaults: `tools/android/push_data.sh`.

**Interfaces:**
- Consumes: every script above.
- Produces:
  - `docs/android.md`, with:
    - what stage 0 is;
    - the device;
    - the one-time setup (`fetch_deps.sh`, the rsync of `src/recomp`);
    - build, package, push and smoke commands;
    - the `env.txt`, `args.txt` and `pad.txt` formats;
    - the pad mapping (from `gta_pad.c`: A vehicle, B attack, X brake, Y special, Start Esc, the DualSense touchpad opens F10);
    - what is off and why (3D, picture effects, HD packs, Bink, with the log lines);
    - the measured numbers;
    - the troubleshooting lines (locked device, `cannot reserve`, no data);
    - the stage plan.
  - The audit section, with the evidence paths and the PASS line.

- [ ] **Step 1: A clean build and install (slot, ~30 min).** `rm -rf build-android`, then `build.sh`, `package_apk.sh --install` and `push_data.sh --reset-ini`.
- [ ] **Step 2: The smoke twice (slot, ~10 min).** Expected: `SMOKE PASS` both times. Keep both evidence folders.
- [ ] **Step 3: Apply the frame-rate rule.**
  - If both runs' `fps:` lines are ≥ 50, keep the defaults.
  - Otherwise run `push_data.sh --reset-ini --res 1168x730` and the smoke again. Below 50 again, run `push_data.sh --reset-ini --res 1168x730 --fps 30` and the smoke again.
  - Make the result the new `push_data.sh` default and say so in the docs. Every decisive run must end in `SMOKE PASS`.
- [ ] **Step 4: The Mac gate,** a last time, plus `zsh tools/android/host_tests.sh`. Expected: everything passes.
- [ ] **Step 5: Write the docs.**
  - Record the APK and `libmain.so` sizes, push time, boot-to-frontend seconds (first `frontend` entry's `time_ms`), fps, and the evidence folder names.
  - Record what was not verified on purpose: a physical gamepad, by hand only (the owner's DualSense works through the same SDL path as the virtual pad); background and resume (stage 1); movies (stage 1).
- [ ] **Step 6: Commit:** "GTA2 on Android, stage 0: the game plays on the owner's tablet, measured and written up".
