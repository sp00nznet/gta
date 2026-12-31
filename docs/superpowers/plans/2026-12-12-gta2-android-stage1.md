# GTA2 on Android, stage 1: touch, Bink movies, pause and resume — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** On the owner's Lenovo TB390FU, GTA2 can be played by touch, plays its intro movie with picture and sound until it ends by itself, and survives HOME, the power button and screen turns with the game paused and resumed where it stopped. Every check is run by our own adb scripts.

**Architecture:**
- **Movies.** We build our own LGPL ffmpeg 9.1 for arm64 (the Bink demuxer, the video decoder and the two audio decoders, plus swresample). win32hle's own `bink.c`, the one the Mac plays movies with, is compiled in through an Android-only staged patch that gives its BINK struct GTA2's older Bink 1.x layout. Sound goes through SDL's AAudio driver, which lets two devices play at once.
- **Touch.** A Java overlay (`TouchPad` over SDL's view) sends its state by JNI to a native SDL virtual gamepad, `GTA2 touch`. `gta_pad.c` opens it as it opens any pad. The overlay detaches itself while Android reports a real gamepad. Its F10 button sends SDL the F10 key.
- **Lifecycle.** An SDL event watch stops a guest clock and pauses every open audio device when the app goes to the background, and starts them again when it comes back. win32hle's `GetTickCount`, `QueryPerformanceCounter` and `timeGetTime` read that clock through Android-only staged patches. SDL's own pause blocks the game thread meanwhile.
- **The F10 menu.** One more Android staged patch, on GTA2's `screen.c`, sizes the menu by the display's DPI and makes Back act as Esc.
- **Tests.** One test-bench script, `stage1.sh MODE`, shares the smoke's preflight. Each mode writes an evidence folder and a PASS/FAIL line judged by `smoke_check.py`.

**Tech Stack:**
- Stage 0's tools: C17, NDK r30, CMake + Ninja, SDL2 2.32.10, SDL2_ttf 2.24.0, JDK 17 `javac`/`d8`, zsh, `python3 -I`, and adb to `HND2UPL6` through `$ADB`.
- ffmpeg 9.1 cross-built with its own `configure`.
- Android's `input` and `uinput` shell tools.

**Spec:** `docs/superpowers/specs/2026-12-12-gta2-android-design.md`: the stage-1 row of "As etapas", A1–A8, D1–D7, risks 4, 6 and 7. Precedent and format: `docs/superpowers/plans/2026-12-12-gta2-android-stage0.md`, its rulings AN1–AN7 (`.claude/worktrees/android/.superpowers/sdd/2026-12-12-gta2-android-stage0/progress.md`) and its task reports. Research: `.superpowers/sdd/gta2-android-research/pipeline.md` §5 and `portability.md` §3.

**Starts:**
- The tasks run in order, each on the previous one's output.
- Worktree `/Users/erik-martins/Desktop/recomp-new-worl/.claude/worktrees/android-s1`, branch `android-s1`.
- **First, once:**
  - The controller lands stage 0's last commit `37f1e4a` on main ("the game plays on the owner's tablet": `docs/android.md`, the 1168x730-at-30 defaults, the smoke's stricter walk check), then `git rebase main`.
  - Copy the lift: `rsync -a /Users/erik-martins/Desktop/recomp-new-worl/src/recomp/ src/recomp/`.
  - Configure `build-macos` for the final Mac gate, as stage 0's "Starts" says.

## Global Constraints

- **A1, isolation.** Stage 1 changes no shared file.
  - Android code lives only in `src/android/`, `android/`, `tools/android/`, `tests/android/` and `cmake/Gta2Android.cmake`.
  - pcrecomp's `bink.c`, `kernel32.c` and `winmm.c`, and GTA2's staged `screen.c`, change only through Android patches in `src/android/hle-patches/`. Only `cmake/Gta2Android.cmake` applies them.
  - `gta_pad.c`, `gta_menu.c`, `src/macos/hle-patches/*`, the root `CMakeLists.txt` and `tools/audit_gta2_macos.py` stay as they are.
  - A task that finds it must touch a shared file does so only inside `#ifdef __ANDROID__`, with stage 0's object-identity proof and the Mac gate, and says so in its report.
- **The Mac stays as it is.** That includes its movie path: Homebrew ffmpeg and `bink.c`'s present layout.
- **Mac gate** (Task 6, and any task that touched a shared file): stage 0's command, run from this worktree. Every target builds, every test passes, and only the two known warnings appear.
- **A6, no stubs, fake returns or fake frames.** Every refusal logs a line and returns failure. `src/android/gta2_android_bink.c` (stage 0's picture-less BinkBuffer answers) is deleted: with ffmpeg, `bink.c` answers those calls for real.
- **A4, data.** Game data never goes into git or the APK. The APK may carry ffmpeg's licence text and configure line (`assets/licenses/`), which are not game data.
- **A7:** `RECOMP_MEM_BASE=0x2000000000ull`, unchanged.
- **A8 and the device rules.**
  - Every build, test and device run goes through `zsh /Users/erik-martins/Desktop/recomp-new-worl/work/scripts/slot.sh "<what> (recomp-new-worl): ~N min" <cmd...>`.
  - `$ADB` is env.sh's zsh array (AN2).
  - A device sequence holds `device_lock` (AN4). `pad.sh`, `key.sh`, `shot.sh` and the new `touch.sh` and `uinput_pad.sh` check `device_lock_held`.
  - AN5 (amended): run only while the tablet is asleep or dozing, or shows this app or the launcher. Never interrupt another app, and never force-stop one.
  - Device runs are unmuted.
- **S1-1, touch.**
  - An on-screen overlay feeds a real SDL virtual gamepad, the path a physical pad uses (resistance's TouchPad + `res_touch.cpp` pattern).
  - It covers a movement stick, attack, enter/exit vehicle, jump/brake, special, the weapon cycle, Start/Esc and the F10 menu.
  - It hides itself while a physical gamepad is connected and comes back when the pad goes. Its layout scales with the screen.
  - Tests drive it with `$ADB shell input tap/swipe/motionevent` at the coordinates the overlay logs, with screenshots, plus our file-driven virtual pad.
- **S1-2, movies.**
  - The intro plays with picture and sound, through ffmpeg on Android, mirroring the Mac's ffmpeg `bink.c` path.
  - GTA2's Bink 1.x struct offsets are fixed, so a movie ends by itself. AN7's key press is no longer needed: the smoke may still skip the intro, as the owner can.
  - The owner's data holds one Bink movie, `data/Movie/intro.bik` (640x480, 1661 frames at 1873/125 fps, Bink audio RDFT 44.1 kHz stereo). There is no other cutscene file to play.
- **S1-3, lifecycle.**
  - Backgrounding pauses the game and its audio, and resuming continues: same process, the logic not skipped ahead.
  - A test drives HOME, then a relaunch, and checks that the state log continues and the sound resumes.
  - Turning or resizing the screen does not crash (`sensorLandscape`, `configChanges` as in stage 0).
- **S1-4:** the F10 menu is scaled by DPI: `scale = clamp(lroundf(ddpi / 96), 1, 8)`, which is 4 at the tablet's 360 dpi.
- **S1-5:** every check is automated through stage 0's scripts (`smoke.sh`, `pad.sh`, `shot.sh`, `device_lock`, AN4/AN5) and the new `stage1.sh`, plus our own look at each screenshot, described in the report. The owner never tests.
- **ffmpeg, the decision.**
  - Version 9.1 (the Mac's Homebrew version), from tarball `ffmpeg-9.1.tar.xz`, SHA-256 `1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433`. A copy is at `/Users/Shared/r1android/dl/`; the URL is `https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz`.
  - **LGPL 2.1 or later only:** never `--enable-gpl`, `--enable-version3` or `--enable-nonfree`. Shared libraries, linked dynamically. Configure must print `License: LGPL version 2.1 or later`.
  - The licence text (`COPYING.LGPLv2.1`) and the configure line ship in the APK and are named in `docs/android.md`.
  - Not resistance's build. `/Users/Shared/r1android/ffmpeg-android` has only avcodec and avutil, with the h264, mpeg2video and ac3 decoders: no avformat, no swresample, no Bink. Its source tree `/Users/Shared/r1android/src/ffmpeg-9.1` is configured in place. Neither is ever written to.
- **Audio driver:** SDL's AAudio (`SDL_HINT_AUDIODRIVER` = `"aaudio"`), with no fallback.
  - SDL2 2.32's OpenSL ES backend keeps one playback player in file-scope globals (`SDL_openslES.c:85-89`; `PlayDevice` enqueues into the global queue).
  - During a movie GTA2 has two SDL devices open: `gta_mixer.c`'s and `dsound.c`'s, the movie's sound.
  - AAudio gives each device its own stream. Its `SDL_assert((audioDevice == NULL) || iscapture)` compiles out at SDL's release assert level 1.
- **Pinned pcrecomp files** (commit `1f2ec771…`): `bink.c` `6318c61bce48b97140322165c6ba157dbb05e930ed8404965bf1c8885e36625c`, `winmm.c` `a1b07fa340e909a393e29f11b4190724e91e333f86dbca99e3dc365021e36597`, `kernel32.c` `bb5c48036880568dfa5689b2db4bc06bdf5c0b9b753acec4d8b0b9f835fbfff1`. GTA2's staged `screen.c` (`cmake/Gta2Hle.cmake`) is the base of the Android screen patch.
- **Evidence:**
  - task folders `work/android/s1t<N>/`;
  - `stage1.sh` folders `work/android/<mode>-<YYYYmmdd-HHMMSS>/`;
  - all git-ignored.
- **Commits:**
  - English, starting "GTA2 on Android, stage 1: ...";
  - no attribution line, no push;
  - `git add <paths>` only, never `-A`, never `git stash`.

## Review Focus

1. **The owner's DualSense is connected before launch, or connects mid-game.** The overlay must be hidden from the start, and `gta_pad.c` must open the real pad, never `GTA2 touch`. When the pad goes, the overlay returns and the touch pad is opened within seconds. Pinned in Task 4 (`pads` mode): a uinput gamepad registered before launch, then again mid-run.
2. **A finger is on a control when the overlay hides or the app leaves the screen.** No key may stay held after resume: no stuck walk or attack. The overlay sends neutral on `ACTION_CANCEL` and `onPause`, and before detaching. Pinned in Task 5 (`life` mode, check `no_stuck`): the stick is held down through HOME.
3. **HOME during the intro.** The movie's picture, its clock (`BinkWait` reads `hle_ticks_ms`) and its sound all stop, and they continue where they stopped. The intro still ends by itself, within its own length in guest time. Pinned in Task 5 (`life` phase 1, check `intro_resumed`).
4. **The power button mid-game and a wake later, with the keyguard between.** This is the same pause path as HOME, and the game must resume without a burst of logic ticks. Pinned in Task 5 (`life` phase 3).
5. **The turn test leaves the owner's display changed** (a `wm size` override or a rotation lock). The test saves both, restores them in its exit trap, and refuses to start while an override already exists. Pinned in Task 5 (`turn` mode, check `restored`, plus the refusal line).

---

### Task 1: ffmpeg 9.1 for Android, and Bink through win32hle's `bink.c` in GTA2's Bink 1.x layout

**Files:**
- Modify: `tools/android/fetch_deps.sh` (the ffmpeg tarball).
- Create: `tools/android/build_ffmpeg.sh`.
- Modify: `tools/android/build.sh`. It runs `build_ffmpeg.sh` when `$GTA2_ANDROID_BUILD/ffmpeg-install/lib/libavformat.so` is missing.
- Modify: `cmake/Gta2Android.cmake`:
  - the imported ffmpeg libraries;
  - `gta2_android_stage_hle` takes a list of patches;
  - `bink.c` staged with `HLE_WITH_FFMPEG` on that file only;
  - `gta2_android_bink.c` removed.
- Create: `src/android/hle-patches/bink-gta2-layout.patch`.
- Delete: `src/android/gta2_android_bink.c`.
- Modify: `src/android/gta2_android_main.c`:
  - the banner, the Bink line and the AAudio hint;
  - no `win32hle_register(gta2_android_bink)`;
  - `#include <libavutil/avutil.h>` for `av_version_info()`.
- Modify: `android/app/java/io/github/gta2recomp/GTA2Activity.java` (`getLibraries`).
- Modify: `tools/android/package_apk.sh` (the four libraries and `assets/licenses/`).
- Modify: `tools/android/host_tests.sh` (the `bink layout` check).

**Interfaces:**
- Consumes: stage 0's `env.sh`, `build.sh`, `package_apk.sh`, `smoke.sh`; win32hle's `hle_audio_stream_*` (`dsound.c`).
- Produces:
  - **`build_ffmpeg.sh`:**
    - It unpacks nothing itself: it needs `$GTA2_ANDROID_SRC/ffmpeg-9.1` from `fetch_deps.sh`.
    - It configures out of tree in `$GTA2_ANDROID_BUILD/ffmpeg`, installs to `$GTA2_ANDROID_BUILD/ffmpeg-install`, and writes `ffmpeg-install/CONFIGURATION.txt` (the configure line and the licence line).
    - Last line: `ffmpeg: 9.1, LGPL version 2.1 or later, bink demuxer, bink + binkaudio_rdft + binkaudio_dct decoders, 4 libraries, <n.n> MB`.
  - **The configure flags (exact):**
    - Toolchain, as resistance's line (`config.h` there):
      - `--target-os=android --arch=aarch64 --cpu=armv8-a --enable-cross-compile`;
      - `--cc=$NDK_BIN/aarch64-linux-android31-clang`, with `--ar`, `--nm`, `--ranlib` and `--strip` from `$NDK_BIN`'s llvm tools;
      - `--sysroot=$ANDROID_NDK/toolchains/llvm/prebuilt/darwin-x86_64/sysroot`.
    - Then:
      - `--enable-shared --disable-static --enable-pic --disable-programs --disable-doc --disable-everything`;
      - `--disable-network --disable-autodetect --disable-iconv --disable-avdevice --disable-avfilter --disable-swscale`;
      - `--enable-demuxer=bink --enable-decoder=bink --enable-decoder=binkaudio_rdft --enable-decoder=binkaudio_dct`;
      - `--extra-ldflags=-Wl,-z,max-page-size=16384 --prefix=$GTA2_ANDROID_BUILD/ffmpeg-install`.
  - CMake cache `GTA2_ANDROID_FFMPEG` (default `${CMAKE_BINARY_DIR}/ffmpeg-install`). Configure fails without its `lib/libavformat.so`, naming `build_ffmpeg.sh`. There are four imported SHARED targets, `ffmpeg::avformat`, `ffmpeg::avcodec`, `ffmpeg::swresample` and `ffmpeg::avutil`, all linked to `gta2_android`.
  - `gta2_android_stage_hle(name sha out patch...)`: as stage 0's function, with the patches applied in order, each with `-F 0`. The two existing calls are rewritten to the new argument order.
  - **The staged `bink.c`** (`bink-gta2-layout.patch`, on the `HLE_WITH_FFMPEG` branch's `bink_t` only):
    - It adds `uint32_t StretchWidth, StretchHeight;` after `Height`.
    - Then `_Static_assert(offsetof(bink_t, Height) == 0x04 && offsetof(bink_t, Frames) == 0x10 && offsetof(bink_t, FrameNum) == 0x14, "GTA2's Bink 1.x BINK")`.
    - Why: GTA2's movie loop `sub_00481E00` ends the movie when `[bink+0x14] == [bink+0x10]` (0x481EF0–0x481EFD), and it reads Height at `+4`.
    - In `push_audio`, once per movie, when a second of samples has been pushed: `[bink] sound: <rate> Hz, <ch> channels, the first second pushed to the mixer, peak <p> of 32767`.
  - `GTA2Activity.getLibraries()` returns `{"c++_shared", "SDL2", "avutil", "swresample", "avcodec", "avformat", "main"}`.
  - **Log lines (exact):**
    - `[android] GTA2 stage 1, files at <dir>`
    - `[android] Bink movies: win32hle's bink.c on ffmpeg <av_version_info()> (LGPL 2.1+), GTA2's Bink 1.x layout`
    - `[android] audio: SDL's AAudio driver (two devices play at once during a movie)`
  - **The APK** holds:
    - `lib/arm64-v8a/{libavformat,libavcodec,libavutil,libswresample}.so`, stripped;
    - `assets/licenses/ffmpeg-COPYING.LGPLv2.1`, copied from the tarball's `COPYING.LGPLv2.1`;
    - `assets/licenses/ffmpeg-configuration.txt`.

- [ ] **Step 1: Write the failing host test.** Add to `host_tests.sh` the `bink layout` check:
  - copy `$PCRECOMP/runtime/win32hle/bink.c` to the temporary folder and verify its pinned SHA-256;
  - apply `src/android/hle-patches/bink-gta2-layout.patch` with `patch -s -F 0 -p1`;
  - run `cc -std=c17 -fsyntax-only -DHLE_WITH_FFMPEG $(pkg-config --cflags libavformat libavcodec libswresample)` with the win32hle and `recomp32` include folders on the patched copy. Homebrew's ffmpeg 9.1 headers are the same version.

  It prints `bink layout: GTA2's Bink 1.x fields (Frames 0x10, FrameNum 0x14), the patch applies with no fuzz`.

  Run `zsh tools/android/host_tests.sh`. Expected: FAIL, the patch file is missing.
- [ ] **Step 2: The ffmpeg tarball.**
  - `fetch_deps.sh` takes `~/Android/dl/ffmpeg-9.1.tar.xz`, else copies `/Users/Shared/r1android/dl/ffmpeg-9.1.tar.xz`, else downloads the URL. It checks the pinned SHA-256: a mismatch deletes the file and exits 1.
  - It unpacks into `$GTA2_ANDROID_SRC/ffmpeg-9.1`, and refuses if that folder already holds a `config.h`, since an in-tree configure blocks out-of-tree builds.
  - Once, record `curl -fsSL https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz | shasum -a 256` in `work/android/s1t1/ffmpeg-hash.txt`. It must equal the pin. If not, stop and report.

  Run it. Expected: `deps: SDL2 2.32.10 ok, SDL2_ttf 2.24.0 ok, ffmpeg 9.1 ok`.
- [ ] **Step 3: `build_ffmpeg.sh`.** It fails with exit 1 unless:
  - configure's output has `License: LGPL version 2.1 or later`;
  - `config_components.h` defines `CONFIG_BINK_DEMUXER 1`, `CONFIG_BINK_DECODER 1`, `CONFIG_BINKAUDIO_RDFT_DECODER 1` and `CONFIG_BINKAUDIO_DCT_DECODER 1`, with exactly 3 `_DECODER 1` lines and 1 `_DEMUXER 1` line;
  - each library's `llvm-readelf -d` SONAME is unversioned (`[libavcodec.so]`). Android loads only `lib*.so` names from an APK.

  Run through the slot (~6 min). Expected: the last line above. `/Users/Shared/r1android` must be unchanged: compare `ls -lR` before and after into `work/android/s1t1/r1android-{before,after}.txt` and `diff` them.
- [ ] **Step 4: Implement** the patch, the CMake changes, the `gta2_android_main.c` changes and the deletion. `SDL_SetHint(SDL_HINT_AUDIODRIVER, "aaudio")` goes beside the other hints, before the game thread, so it comes before `gta_mixer.c` brings up SDL audio. Then do the Activity and the packer. Run `zsh tools/android/host_tests.sh`. Expected: every earlier line, plus `bink layout: …`.
- [ ] **Step 5: Build, package, install** (slot, ~25 min): `zsh tools/android/build.sh && zsh tools/android/package_apk.sh --install`. Expected:
  - `Success`, and no undefined symbol.
  - `llvm-readelf -d build-android/libmain.so | grep NEEDED` adds exactly the four ffmpeg libraries to stage 0's list.
  - `unzip -l build-android/gta2-recomp.apk` lists the four libraries and both `assets/licenses/` files.
  - `zipalign -c -P 16 4` passes.
  - The outputs go to `work/android/s1t1/lib-checks.txt`.
- [ ] **Step 6: The smoke on the tablet** (slot, ~5 min): `zsh tools/android/smoke.sh`. Expected:
  - `SMOKE PASS`. The intro is now real, and the smoke's A press skips it.
  - Its `gta2.log` has:
    - `[bink] 640x480, 1661 frames at 1873/125 fps, with sound`;
    - a `[dsound] AAudio, ` line;
    - `MIXER: SDL audio`;
    - and none of `no movie decoder`, `running silent`, `unimplemented import _Bink`.
  - Look at `frontend.png` (the main menu) and say what it shows.
- [ ] **Step 7: Commit:** "GTA2 on Android, stage 1: Bink movies on our LGPL ffmpeg 9.1, in GTA2's Bink 1.x layout".

### Task 2: The stage-1 test bench, and the intro played to its end with picture and sound

**Files:**
- Create: `tools/android/session.sh`. It holds `smoke.sh`'s preflight, lock, trap, launch and pull, as functions.
- Modify: `tools/android/smoke.sh`. It uses `session.sh`; its output, exit codes and result lines stay the same.
- Modify: `tools/android/launch.sh`. It becomes `launch.sh [ENVFILE [ARGSFILE]]`: ARGSFILE goes to `files/args.txt` with the same read-back as the env file. Without it, `files/args.txt` is deleted.
- Create: `tools/android/stage1.sh` (this task: mode `movie`).
- Modify: `tools/android/smoke_check.py` (`state … page=N`, `movie DIR`) and `tests/android/smoke_check_test.py`.

**Interfaces:**
- Consumes: Task 1's build on the tablet, and stage 0's `launch.sh`, `stop.sh`, `shot.sh` and `smoke_check.py` (`read_png`, the screens rule: ≥ 16 colours and spread ≥ 8.0 on the 64x64 grid).
- Produces:
  - **`session.sh`,** sourced after `env.sh`:
    - `session_open WORD MODE`: makes `D=$REPO/work/android/<MODE>-<ts>`, defines `say`, and defines `cannot LINE`, which writes the line as `result.txt`'s last line and stdout's, then exits 2. It takes `device_lock "android s1 <MODE>"`, sets the EXIT/INT/TERM/HUP traps, and runs the smoke's preflight with the words `<WORD> FAIL: device busy|device unavailable|not set up|tablet in use|device locked (…)`.
    - `session_launch ENVFILE [ARGSFILE]`: sets `started=1` and `pid`.
    - `session_pull`: writes `gta2.log`, `state.jsonl`, `logcat.txt` (`--pid`), `uid.txt` and `alive.txt`, the last being the pid's `ps -p` taken before the stop.
    - `stop_app`, then `wait_state ARG SECONDS`. The latter polls `state.jsonl` every 2 s through `smoke_check.py state` and returns 0 or 1.
    - `dismiss_keyguard`: the smoke's wake and keyguard sequence, reused by Task 5.
  - **`smoke_check.py state FILE page=N`:** exit 0 when an entry has `frontend == 1 and frontend_page == N`.
  - **`smoke_check.py movie DIR`:** `check <name>: ok|FAIL (<why>)` lines, then `MOVIE PASS` or `MOVIE FAIL: <names>`. The checks, in order:
    - `decoder`: `[bink] 640x480, 1661 frames at 1873/125 fps, with sound` and the Task 1 Bink line; no `no movie decoder`;
    - `aaudio`: `[dsound] AAudio, ` and `MIXER: SDL audio`; no `running silent` and no `[dsound] no audio`;
    - `sound`: a `[bink] sound:` line with peak > 0, and `audio-intro.txt` with at least 2 lines holding both `u/pid:<uid>/` and `state:started`;
    - `picture`: `movie-20.png` and `movie-60.png` each pass the screens rule, and their 64x64 grids differ in at least 5% of samples;
    - `self_end`: page-8 entries, then a page-0 entry. (first page-0 `time_ms`) − (first page-8 `time_ms`) is in [100000, 130000] (the intro lasts 110.85 s). The log has no `[android] pad file: seq` line;
    - `music_after`: `audio-menu.txt` has a started player of our uid;
    - `no_crash`: as the smoke's.
  - **`stage1.sh MODE`:** runs a mode and prints `result.txt`'s last line. Exit 0 on PASS, 1 on FAIL, 2 when the run could not happen. Mode `movie`:
    - The env holds only `GTA2_STATE_LOG`. There is no pad file and no key or touch input at any point.
    - Launch, then `wait_state page=8 60`.
    - At +20 s: `movie-20.png` and `dumpsys audio > audio-intro.txt`. At +60 s: `movie-60.png`.
    - `wait_state page=0 150`. Then at +5 s: `menu.png` and `audio-menu.txt`.
    - Then `session_pull` and the verdict.

- [ ] **Step 1: Write the failing tests** in `smoke_check_test.py`, with fixtures built as stage 0's are:
  - `test_state_page`;
  - `test_movie_pass`;
  - `test_movie_never_ends`: no page 0 → `self_end`;
  - `test_movie_black`: `movie-20.png` is one colour → `picture`;
  - `test_movie_frozen`: two identical shots → `picture`;
  - `test_movie_silent`: peak 0 → `sound`;
  - `test_movie_one_player`: one started player → `sound`;
  - `test_movie_opensl`: `[dsound] openslES, 44100 Hz` → `aaudio`.

  Run `python3 -I tests/android/smoke_check_test.py`. Expected: the new tests fail.
- [ ] **Step 2: Implement** the two subcommands. Expected: `OK`, with every old test still passing.
- [ ] **Step 3: Implement** `session.sh`, the `launch.sh` argument and `stage1.sh movie`, and move `smoke.sh` onto `session.sh`. `zsh tools/android/host_tests.sh` passes, its adb lint included.
- [ ] **Step 4: The device runs** (slot, ~12 min):
  - `zsh tools/android/smoke.sh` → `SMOKE PASS`: the refactor changed nothing.
  - `zsh tools/android/stage1.sh movie` → `MOVIE PASS`.
  - Look at `movie-20.png`, `movie-60.png` and `menu.png`. Say what each shows: two different frames of GTA2's live-action intro, then the main menu.
- [ ] **Step 5: Commit:** "GTA2 on Android, stage 1: the test bench's session, and the intro played to its end with picture and sound".

### Task 3: GTA2's `screen.c` on Android: the F10 menu at the tablet's density, Back as Esc

**Files:**
- Create: `src/android/hle-patches/screen-android.patch`, applied on top of GTA2's staged `screen.c`.
- Modify: `cmake/Gta2Android.cmake`. It adds `gta2_android_restage(name in patch out)`: copy the already-staged `${GTA2_HLE_SCREEN}`, then `patch -F 0`. On failure the message reads `screen-android.patch no longer applies to GTA2's staged screen.c (src/macos/hle-patches/screen-present.patch changed): rebase it`. Its output replaces `${GTA2_HLE_SCREEN}` in the Android source list.
- Modify: `tools/android/key.sh` (add `back` → `KEYCODE_BACK`).
- Modify: `tools/android/stage1.sh` (mode `f10`), `smoke_check.py` (`f10 DIR`), `smoke_check_test.py`.

**Interfaces:**
- Consumes: Task 2's `session.sh`, `stage1.sh` and `smoke_check.py`; the pad file and `pad.sh` (stage 0).
- Produces:
  - **In `hle_screen_menu`:**
    - `scale = clamp(lroundf(ddpi / 96.0f), 1, 8)`, with `ddpi` from `SDL_GetDisplayDPI(SDL_GetWindowDisplayIndex(g_win), &ddpi, NULL, NULL)`. The reason: 16 px at 96 dpi is the menu's size on a Windows desktop.
    - If `SDL_GetDisplayDPI` fails, the stock 1x/2x rule applies and is logged.
    - Logged once per new scale: `[screen] menu at <scale>x for <ddpi> dpi (16 px at 96 dpi, its size on a Windows desktop)`.
    - `menu_place` keeps every level inside the renderer's output. Add the clamp if it is not already there.
  - **Back:** the top of the event loop, before `menu_event`, rewrites a `SDL_KEYDOWN`/`SDL_KEYUP` with `SDL_SCANCODE_AC_BACK` to `SDL_SCANCODE_ESCAPE`/`SDLK_ESCAPE`. Back then closes a menu level or opens GTA2's quit prompt, as Esc does. The app stays open (`SDL_HINT_ANDROID_TRAP_BACK_BUTTON=1` since stage 0).
  - **`smoke_check.py f10 DIR`:** the checks, in order, then `F10 PASS` or `F10 FAIL: …`:
    - `scale`: the `[screen] menu at` line, with `scale == clamp(lroundf(dpi/96),1,8)` and scale ≥ 2;
    - `opened`: the grids of `f10.png` and `menu0.png` (before F10) differ in ≥ 5% of samples;
    - `back_menu`: the grids of `closed.png` (after Back) and `menu0.png` are equal in ≥ 99% of samples. The frontend is still;
    - `back_quit`: an entry with `quit_prompt == 1` after the in-game Back;
    - `alive`: `alive.txt` shows the pid;
    - `no_crash`.
  - **`stage1.sh f10`:**
    - The env holds the state log and the pad file. Launch, `wait_state frontend 120`, `key.sh enter` (it skips the intro), `wait_state page=0 30`, 3 s, `menu0.png`.
    - `key.sh f10`, 2 s, `f10.png`. `key.sh back`, 2 s, `closed.png`.
    - `pad.sh a 250` every 5 s until `game` (≤ 8), 3 s, `key.sh back`, `wait_state quit 8`, `quit.png`.
    - Pull, verdict.

- [ ] **Step 1: Write the failing tests:**
  - `test_f10_pass`;
  - `test_f10_small`: `[screen] menu at 1x for 360 dpi` → `scale`;
  - `test_f10_not_closed`: `closed.png` = `f10.png` → `back_menu`;
  - `test_f10_back_no_quit` → `back_quit`.

  Expected: fail, then `OK` after Step 2.
- [ ] **Step 2: Implement** `f10 DIR` and the `stage1.sh` mode.
- [ ] **Step 3: Implement** the patch and the restage. Rebuild, package and install (slot).
- [ ] **Step 4: Device run** (slot, ~4 min): `zsh tools/android/stage1.sh f10` → `F10 PASS`.
  - The log line must read `menu at 4x for 360 dpi`.
  - Look at `f10.png`: the menu's text at about 64 px, legible, with no 3D or Picture items (AN1). Look at `closed.png`: the frontend with no menu. Look at `quit.png`: GTA2's "Is that it?" prompt.
- [ ] **Step 5:** `zsh tools/android/smoke.sh` → `SMOKE PASS`.
- [ ] **Step 6: Commit:** "GTA2 on Android, stage 1: the F10 menu at the tablet's density, Back as Esc".

### Task 4: Touch controls: an SDL gamepad drawn on the screen, which steps aside for a real one

**Files:**
- Create: `android/app/java/io/github/gta2recomp/TouchLayout.java` (pure Java, no `android.*`) and `TouchPad.java` (the View).
- Modify: `GTA2Activity.java`. It adds a `TouchPad` to `SDLActivity.mLayout` after `super.onCreate`, unless the libraries failed to load. It registers the pad's `InputManager.InputDeviceListener`, unregisters it in `onDestroy`, and forwards `onPause`.
- Create: `src/android/gta2_android_touch.c`, `src/android/gta2_android_touch.h`.
- Modify: `src/android/gta2_android_main.c`:
  - `SDL_InitSubSystem(SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER)` always, logged on failure;
  - the file pad first, as now, then `gta2_android_touch_start()`;
  - the order matters: the file pad is index 0, so the smoke's pad is the one `gta_pad.c` opens.
- Modify: `cmake/Gta2Android.cmake` (the source).
- Create: `tests/android/TouchLayoutTest.java`. `host_tests.sh` compiles it with `javac --release 11` beside `TouchLayout.java` and runs it with `java`.
- Create: `tools/android/touch.sh`, `tools/android/uinput_pad.sh`.
- Modify: `smoke_check.py`:
  - `touch DIR` and `pads DIR`;
  - the smoke's `pad` check now needs `[pad] GTA2 pad file connected` by name.
- Modify: `smoke_check_test.py`, `stage1.sh` (modes `touch` and `pads`), `host_tests.sh`.

**Interfaces:**
- Consumes: Task 3's patched `screen.c` (the F10 check reads its `[screen] menu at` line); `session.sh`, `stage1.sh` and `smoke_check.py` (Task 2); `gta_pad.c`'s mapping (A Enter, B left Ctrl, X Space, Y Tab, LB Z, RB X, Start Esc, stick arrows); `host_key_mask` bits from `gta2_main.c:501`: up 1, attack 16, enter 32, space 64, Z 128, X 256, Tab 512.
- Produces:
  - **JNI** (class `io.github.gta2recomp.TouchPad`, all `static native`), defined in `gta2_android_touch.c` with `JNIEXPORT`:
    - `void nativeAttach()` and `void nativeDetach()`;
    - `void nativeState(int buttons, int lx, int ly)`: buttons is the stage-0 `pad.txt` mask (A `0x1`, B `0x2`, X `0x4`, Y `0x8`, START `0x40`, LB `0x200`, RB `0x400`); `lx`/`ly` run from -32768 to 32767, y down;
    - `void nativeLog(String line)`, which prints `[touch] <line>`.
  - **`int gta2_android_touch_start(void);`:**
    - It attaches the pad if Java asked for it before SDL's joystick subsystem was up.
    - It returns 0 when attached, 1 when waiting (the overlay is hidden, or not made yet) and -1 on failure (logged).
    - After start, `nativeAttach`/`nativeDetach` act at once, under a mutex. State goes through `SDL_JoystickSetVirtualButton/Axis`, as the file pad's does.
  - **The virtual pad:** name `GTA2 touch`, type `SDL_JOYSTICK_TYPE_GAMECONTROLLER`, 6 axes, 15 buttons, `button_mask 0x7fff`, the same shape as `GTA2 pad file`. F10 is not a pad button: SDL2 2.32's virtual mapping has no touchpad button (`SDL_virtualjoystick.c:591-688`). The overlay calls `SDLActivity.onNativeKeyDown/Up(KeyEvent.KEYCODE_F10)` and `nativeLog("F10")`.
  - **`TouchLayout`:**
    - `static final String[] NAMES = {"stick","a","b","x","y","lb","rb","start","f10"}`;
    - `static int[][] compute(int w, int h)` → `{cx, cy, r}` per name, rounded with `Math.round`;
    - `static int buttonBit(int i)` (0 for the stick and f10);
    - `static String describe(int w, int h, int ox, int oy)` → `layout <w>x<h> at <ox>,<oy>: stick=<cx>,<cy>,<r> a=… f10=…`, in screen coordinates;
    - `static boolean isGamepad(int sources)`: true when the sources hold all of `SOURCE_GAMEPAD` (0x401) or all of `SOURCE_JOYSTICK` (0x1000010).
  - **The layout,** with `s = min(w, h)` (the owner can redraw it later; the spec leaves the design to him):

    | control | label | cx | cy | r |
    |---|---|---|---|---|
    | stick | | 0.22s | h−0.24s | 0.17s |
    | a | Car | w−0.22s | h−0.12s | 0.075s |
    | b | Fire | w−0.10s | h−0.24s | 0.075s |
    | x | Jump | w−0.34s | h−0.24s | 0.075s |
    | y | Special | w−0.22s | h−0.36s | 0.075s |
    | lb | ◀ Weapon | w−0.34s | h−0.50s | 0.06s |
    | rb | Weapon ▶ | w−0.10s | h−0.50s | 0.06s |
    | start | Esc | w/2+0.09s | 0.07s | 0.05s |
    | f10 | F10 | w/2−0.09s | 0.07s | 0.05s |

    At 3504x2190 this gives stick 482,1664,372; a 3022,1927,164; b 3285,1664,164; x 2759,1664,164; y 3022,1402,164; lb 2759,1095,131; rb 3285,1095,131; start 1949,153,110; f10 1555,153,110.
  - **`TouchPad` behaviour:**
    - Hit areas are 1.25r for buttons and 1.5r for the stick.
    - Stick deflection is the offset over r, clamped to the unit circle, × 32767.
    - Each pointer is tracked by id. An `ACTION_DOWN` off every control returns false, so SDL's view gets it (mouse, the F10 menu).
    - `ACTION_CANCEL` and `onPause` send `nativeState(0,0,0)` and drop all pointers.
    - `onSizeChanged` recomputes the layout and logs `describe(...)`.
    - Visible: `nativeAttach`. Hidden: `nativeState(0,0,0)`, then `nativeDetach` 200 ms later, so `gta_pad.c` pumps a neutral state first.
    - Log lines: `[touch] hidden: a gamepad is connected (<InputDevice name>)` and `[touch] shown: no gamepad connected`. The check also runs at creation.
    - Drawing: translucent white circles (alpha 0.35, 0.6 while pressed) with the labels above.
  - **`touch.sh`:**
    - Forms: `touch.sh NAME HOLD_MS`, `touch.sh tap NAME`, `touch.sh stick DIR HOLD_MS`, `touch.sh stick-down DIR` (no release) and `touch.sh at X Y`.
    - DIR is `up`, `down`, `left` or `right`, with the target at 0.9r from the centre.
    - Coordinates come from the newest `[touch] layout` line in `files/log/gta2-last.log`.
    - The verbs: `input tap` for a tap, `input swipe X Y X Y HOLD_MS` for a held button, and `input motionevent DOWN|MOVE|UP` for the stick.
    - It prints `touch: <what> at <x>,<y> for <ms> ms` and checks `device_lock_held`.
  - **`uinput_pad.sh SECONDS [A_AT_S]`:**
    - It runs `$ADB shell uinput -`, fed a JSON script: register `GTA2 test gamepad` (vid 0x045e, pid 0x02ea, an Xbox-shaped pad with `EV_KEY` BTN_SOUTH…BTN_THUMBR and `EV_ABS` X, Y, RX, RY, Z, RZ, HAT0X, HAT0Y), optionally inject BTN_SOUTH down then up at `A_AT_S`, then delay until `SECONDS`. The device goes away when the command ends.
    - Probed on 2026-12-12: `/system/bin/uinput` exists, and adb's shell is in group `uhid` (3011).
    - Take the JSON schema from AOSP's `frameworks/base/cmds/uinput/README.md` at the android-16 tag.
    - While it runs, `dumpsys input` must list the device. Otherwise exit 2 with its output.
  - **`smoke_check.py touch DIR`:** the checks, in order, then `TOUCH PASS` or `TOUCH FAIL: …`:
    - `layout`: a `[touch] layout 3504x2190` line with all nine names, every button at r ≥ 54 (48 dp at 360 dpi);
    - `pad`: `[pad] GTA2 touch connected`, and no `[android] pad file`;
    - `intro_skip`: page 8, then page 0 after the A tap;
    - `f10`: `[touch] F10`, then a `[screen] menu at` line after it, and `f10.png` differs from `overlay.png` in ≥ 5% of samples;
    - `menu_tap`: `closed.png` (after the tap at the screen's centre) equals `overlay.png` in ≥ 99% of samples;
    - `in_game`;
    - `walk`: `observations` movement, and a sample with `host_key_mask & 1`;
    - `buttons`: in-game samples show bits 16, 32, 64, 128, 256 and 512. The check names any missing control (b, a, x, lb, rb, y). Nothing else presses those keys in this run;
    - `esc`: `quit_prompt` 1, then 0 after the second Start;
    - `screens` (`overlay.png`, `game.png`, `walk.png`, `quit.png`);
    - `no_crash`.
  - **`stage1.sh touch`:**
    - The env holds only the state log.
    - Launch; `wait_state page=8 60`; `touch.sh tap a`; `wait_state page=0 20`; 3 s; `overlay.png`.
    - `touch.sh tap f10`, 2 s, `f10.png`; `touch.sh at <w/2> <h/2>`, 2 s, `closed.png`.
    - `touch.sh tap a` every 5 s until `game` (≤ 8), 3 s, `game.png`.
    - `touch.sh stick up 5000` with `walk.png` at 2.5 s.
    - `touch.sh b 1500`, x, y, lb, rb, then a, 2 s apart.
    - `touch.sh tap start`, `wait_state quit 8`, `quit.png`, `touch.sh tap start`, 3 s.
    - Pull, verdict.
  - **`smoke_check.py pads DIR`:** the checks, in order, then `PADS PASS` or `PADS FAIL: …`:
    - `hidden_at_start`: `[touch] hidden: a gamepad is connected (GTA2 test gamepad)` and `[pad] GTA2 test gamepad connected`, with no `[pad] GTA2 touch connected` before them;
    - `drive`: page 8, then page 0 after the injected BTN_SOUTH. No other input is sent;
    - `shown`: after the pad's end, `[touch] shown: no gamepad connected`, `[pad] disconnected`, then `[pad] GTA2 touch connected`;
    - `again`: a second hidden → test-gamepad-connected → shown → touch-connected cycle;
    - `screens` (`hidden.png`, `shown.png`);
    - `no_crash`.
  - **`stage1.sh pads`:**
    - `uinput_pad.sh 50 15` in the background, then 3 s, then launch (env: the state log).
    - `wait_state page=8 60`, the press at 15 s, `wait_state page=0 30`, `hidden.png`.
    - After the pad ends: 8 s (SDL polls Android's devices every 3 s, and `gta_pad.c` looks every 1 s), then `shown.png`.
    - `uinput_pad.sh 20` again, waiting 8 s after both its start and its end.
    - Pull, verdict.

- [ ] **Step 1: Write the failing tests.**
  - `TouchLayoutTest.java` (plain `main`, exit 1 on the first failure, printing `touch layout: <n> sizes, every control inside, apart and large enough`), with these cases:
    - the exact nine triples at 3504x2190 (from the table);
    - at 3504x2190, 2190x2190, 1920x1080 and 1280x800: every control inside the view, any two at least `0.015s` apart edge to edge, and button diameters at least `0.10s`;
    - the `describe` format;
    - `isGamepad`: 0x401, 0x1000010 and 0x1000511 true; 0x101, 0x301 and 0x1002 false.
  - `smoke_check_test.py`, with these cases:
    - `test_touch_pass`;
    - `test_touch_missing_bit`: no 256 → `buttons` naming rb;
    - `test_touch_small_layout`: r 40 → `layout`;
    - `test_touch_file_pad`: `[pad] GTA2 pad file connected` only → `pad`;
    - `test_pads_pass`;
    - `test_pads_not_hidden` → `hidden_at_start`;
    - `test_pads_not_back`: no touch reconnect → `shown`;
    - `test_smoke_touch_pad_not_file`: a smoke fixture whose only `[pad]` line is `GTA2 touch` → `pad`.

  Run both. Expected: fail.
- [ ] **Step 2: Implement** `TouchLayout.java` and the `smoke_check.py` subcommands. Expected: `touch layout: 4 sizes, every control inside, apart and large enough` and `OK`.
- [ ] **Step 3: Implement** `TouchPad.java`, the Activity changes, `gta2_android_touch.c`, the glue, `touch.sh`, `uinput_pad.sh` and the two modes. Rebuild, package and install (slot). `zsh tools/android/host_tests.sh` passes.
- [ ] **Step 4: Device runs** (slot, ~15 min):
  - `stage1.sh touch` → `TOUCH PASS`.
  - `stage1.sh pads` → `PADS PASS`.
  - `smoke.sh` → `SMOKE PASS`: the file pad is still the one opened.
  - Look at:
    - `overlay.png`: the nine controls, translucent, labelled, inside the screen, not over the HUD's corners;
    - `f10.png`: the menu at 4x;
    - `walk.png`;
    - `hidden.png`: no overlay;
    - `shown.png`: the overlay back.
- [ ] **Step 5: Commit:** "GTA2 on Android, stage 1: touch controls, an SDL gamepad on the screen that steps aside for a real one".

### Task 5: Pause and resume with the guest's clock stopped; turning and resizing the screen

**Files:**
- Create: `src/android/gta2_android_clock.c`, `.h` (no SDL; host-testable).
- Create: `src/android/gta2_android_life.c`, `.h`.
- Create: `src/android/hle-patches/kernel32-clock.patch` (`ticks_ms` and `k_QueryPerformanceCounter`) and `winmm-clock.patch` (`m_timeGetTime`). Each swaps `clock_gettime(CLOCK_MONOTONIC, &ts)` for `gta2_android_clock(&ts)` and declares it.
- Modify: `cmake/Gta2Android.cmake`. The `kernel32.c` call gets `kernel32-exe-path.patch kernel32-clock.patch`. `winmm.c` is staged with its pin. The two new sources are added.
- Modify: `src/android/gta2_android_main.c`. It sets `SDL_SetHint(SDL_HINT_ANDROID_BLOCK_ON_PAUSE, "1")` and calls `gta2_android_life_start()` before the game thread.
- Create: `tests/android/android_clock_test.c`, run by `host_tests.sh` (`cc -std=c17 -Wall -Wextra -Werror -pthread`).
- Modify: `smoke_check.py` (`life DIR`, `turn DIR`), `smoke_check_test.py`, `stage1.sh` (modes `life` and `turn`).

**Interfaces:**
- Consumes: `touch.sh` and the overlay's neutral-on-pause (Task 4); `session.sh` with `dismiss_keyguard` (Task 2); `launch.sh … ARGSFILE` (Task 2).
- Produces:
  - **`gta2_android_clock.h`:**
    - `void gta2_android_clock(struct timespec *ts);`: `CLOCK_MONOTONIC` minus all stopped time. While stopped it returns the value at the stop, frozen. It never goes backwards, also under concurrent readers.
    - `void gta2_android_clock_stop(void);`
    - `uint64_t gta2_android_clock_go(void);`: the nanoseconds of the stop that ends, 0 when not stopped.
  - **`int gta2_android_life_start(void);`:** it installs `SDL_AddEventWatch`.
    - On `SDL_APP_DIDENTERBACKGROUND`:
      - `gta2_android_clock_stop()`;
      - for SDL device ids 1..16 with `SDL_GetAudioDeviceStatus(id) == SDL_AUDIO_PLAYING`, `SDL_PauseAudioDevice(id, 1)`, remembering each.
    - On `SDL_APP_DIDENTERFOREGROUND`: `gta2_android_clock_go()`, then resume the remembered devices.
    - Both run on the game thread inside `SDL_PumpEvents`. SDL's AAudio pause holds the last-opened device's mixer lock on that same thread, and SDL's mutexes are recursive, so this does not deadlock.
    - **Log lines:**
      - `[android] background: the game waits, its clock stops, <n> audio devices paused (<id>,<id>)`
      - `[android] foreground after <ms> ms: the clock goes on where it stopped, <n> audio devices resumed (<id>:<status>,…)`, where status is `playing` from `SDL_GetAudioDeviceStatus`.
  - **`smoke_check.py life DIR`.** It reads `bg.txt`, which holds:
    - `pid <before> <after>`;
    - per phase, `phase <n> away <state-lines> <epoch-ms>` and `phase <n> back <state-lines> <epoch-ms>`.

    The checks, in order, then `LIFE PASS` or `LIFE FAIL: …`:
    - `same_process`: the pids are equal, and there is one `[android] GTA2 stage 1` banner;
    - `paused`: three `background` lines and three `foreground after` lines. Each ms is ≥ that phase's wall away-time − 3000. Phase 1 pauses 2 devices (mixer and movie); the later phases pause ≥ 1;
    - `intro_resumed`: page 0 comes after phase 1's return with no input before it, and (first page-0 `time_ms`) − (first page-8 `time_ms`) is in [100000, 130000];
    - `clock`: no two consecutive entries more than 2500 `time_ms` apart. Every consecutive in-game pair has Δ`world_tick_u16` (mod 65536) ≤ 45 × max(1, Δtime_ms / 1000);
    - `no_stuck`: the in-game entries between phase 2's return and the next touch have `host_key_mask & 15 == 0` and one position;
    - `continues`: ≥ 5 in-game entries after phases 2 and 3 with `world_tick_u16` advancing, and the post-resume walk moves (`observations` over those entries);
    - `sound_back`: `audio-back.txt` has a started player of our uid. In `af1.txt` and `af2.txt` (`dumpsys media.audio_flinger`, 2 s apart), the "Server" frame position of a track of our pid advanced;
    - `screens` (`pre.png`, `back.png`, `wake.png`);
    - `no_crash`.
  - **`stage1.sh life`.** The env holds the state log. ARGSFILE holds `--fps` and `60`, the game's catch-up mode (`gta2_fps.c`), the case where a clock jump would turn into a burst of ticks. All input is touch.
    - **Phase 1:**
      - `wait_state page=8 60`; 20 s; `input keyevent KEYCODE_HOME`;
      - 15 s;
      - `am start -a android.intent.action.MAIN -c android.intent.category.LAUNCHER -n $PKG/.GTA2Activity` (no force-stop);
      - `wait_state page=0 150`, with no input.
    - **Phase 2:**
      - `touch.sh tap a` until `game`; `touch.sh stick-down up`; 2 s; `pre.png`;
      - HOME, with the finger never lifted;
      - 20 s, with `dumpsys audio > audio-bg.txt` at 10 s;
      - relaunch as above; 3 s; `back.png`;
      - `af1.txt`, 2 s, `af2.txt`, `audio-back.txt`;
      - 6 s with no input; `touch.sh stick up 3000`.
    - **Phase 3:**
      - `input keyevent KEYCODE_SLEEP`; 10 s;
      - `dismiss_keyguard`; 6 s; `wake.png`;
      - pull, verdict.
  - **`smoke_check.py turn DIR`.** It reads `turn.txt`. The checks, in order, then `TURN PASS` or `TURN FAIL: …`:
    - `alive`: the same pid throughout, alive at the end;
    - `rotated`: `rotation 3`, then `rotation 1`;
    - `relayout`: `[touch] layout 2190x2190`, then `[touch] layout 3504x2190` after it;
    - `continues`: no gap of more than 2500 `time_ms`;
    - `restored`: `restored: ok`;
    - `screens` (`r270.png`, `r90.png`, `fold.png`, `unfold.png`);
    - `no_crash`.
  - **`stage1.sh turn`:**
    - Save `wm size`, `wm user-rotation` and `settings get system accelerometer_rotation` into `turn.txt`. If `wm size` shows an `Override size`, stop with `TURN FAIL: the tablet has a display override (<line>): left alone`, exit 2.
    - The exit trap restores the user-rotation mode and value and `accelerometer_rotation`, and runs `wm size reset`. It then reads them back into `restored: ok` or `restored: <difference>`.
    - In game (by touch): `wm user-rotation lock 3`, 4 s, the rotation read into `rotation <n>`, `r270.png`. `wm user-rotation lock 1`, the same, `r90.png`. Read the rotation from `dumpsys window displays` (`mCurrentRotation`), or a field the implementer shows to track it.
    - `wm size 2190x2190`, 6 s, `fold.png`. `wm size reset`, 6 s, `unfold.png`.
    - Pull, verdict.
  - **If `back.png` is black or frozen** after the GLES surface comes back (SDL sends `SDL_RENDER_TARGETS_RESET` or `SDL_RENDER_DEVICE_RESET`), add the texture rebuild to `screen-android.patch` and say so. Never relax `screens`.

- [ ] **Step 1: Write the failing tests.**
  - `android_clock_test.c`, printing `android clock: stops, freezes, goes on, never backwards`:
    - two reads 100 ms apart while stopped are equal;
    - `go` after a 200 ms stop returns ≥ 200 ms;
    - the first read after `go` is within 5 ms of the frozen value;
    - a double `stop`/`go` is harmless;
    - a reader thread over 50 stop/go cycles never sees time go backwards.
  - `smoke_check_test.py`, with these cases:
    - `test_life_pass`;
    - `test_life_clock_gap`: a 20000 ms gap → `clock`;
    - `test_life_burst`: Δtick 600 in 1000 ms → `clock`;
    - `test_life_new_process` → `same_process`;
    - `test_life_stuck`: mask 1 after the return → `no_stuck`;
    - `test_life_intro_not_resumed` → `intro_resumed`;
    - `test_turn_pass`;
    - `test_turn_not_restored` → `restored`;
    - `test_turn_no_relayout` → `relayout`.

  Expected: fail.
- [ ] **Step 2: Implement** the clock, the two subcommands, and the `life` and `turn` modes of `stage1.sh`. Expected: the clock line and `OK`.
- [ ] **Step 3: Probe first** (slot, ~4 min). Build the current tree as it stands, with no clock patch and no `gta2_android_life.c` (`kernel32.c` staged with only its exe-path patch), then run `stage1.sh life`. Keep the folder as `work/android/s1t5/before/`. Its verdict shows what stage 0's behaviour does with a background at fps 60: a `clock` FAIL is expected. Record it in the report.
- [ ] **Step 4: Implement** the patches, `gta2_android_life.c` and the glue. Rebuild, package and install. `zsh tools/android/host_tests.sh` passes.
- [ ] **Step 5: Device runs** (slot, ~10 min):
  - `stage1.sh life` → `LIFE PASS`.
  - `stage1.sh turn` → `TURN PASS`.
  - Then `$ADB shell wm size` and `wm user-rotation` show the values saved at the start.
  - Look at `pre.png`, `back.png` (the same scene, the game going on) and `wake.png`, and at `r270.png`, `fold.png` (the game in a square window, the overlay laid out for 2190x2190) and `unfold.png`.
- [ ] **Step 6:** `smoke.sh` → `SMOKE PASS`.
- [ ] **Step 7: Commit:** "GTA2 on Android, stage 1: the game pauses in the background and resumes where it stopped; the screen turns and resizes".

### Task 6: The final stage-1 run, the Mac gate, and the docs

**Files:**
- Modify: `docs/android.md`. Add a "Stage 1" section:
  - the touch layout and mapping table, and how the overlay steps aside;
  - the F10 scale and Back;
  - movies: the ffmpeg build, its LGPL licence, the configure line, and rebuilding with `build_ffmpeg.sh`;
  - AAudio and why;
  - pause and resume;
  - every `stage1.sh` mode and its evidence;
  - the measured numbers;
  - what is not verified, and why.
- Modify: `docs/gta2-remaster-audit.md`. Add a Portuguese section at the end, "## GTA 2 no Android, etapa 1 (DD de dezembro de 2026, the day of the run)", with the evidence folders, the PASS lines and our description of each screenshot.

**Interfaces:**
- Consumes: every script above.
- Produces: the docs, and the final evidence set.

- [ ] **Step 1: A clean build and install** (slot, ~35 min):
  - `rm -rf build-android`, then `build.sh` (ffmpeg included), `package_apk.sh --install` and `push_data.sh`.
  - Not `--reset-ini`: the owner's F10 choices stay.
- [ ] **Step 2: Every check, on the tablet** (slot, ~45 min, in one device-lock window per script):
  - `smoke.sh` twice, then `stage1.sh movie`, `f10`, `touch`, `pads`, `life` and `turn`.
  - Expected: `SMOKE PASS` ×2, `MOVIE PASS`, `F10 PASS`, `TOUCH PASS`, `PADS PASS`, `LIFE PASS`, `TURN PASS`.
  - A FAIL is fixed in the task that owns it. Never relax a check.
- [ ] **Step 3: Our visual check.** Open every screenshot of Step 2 (`sips -Z 1000` copies) and describe each in the audit section.
- [ ] **Step 4: The Mac gate** (stage 0's command, from this worktree), plus `zsh tools/android/host_tests.sh`. Expected: everything passes. No Mac object changed: no shared file was touched.
- [ ] **Step 5: Write the docs.** Record:
  - the APK size and each ffmpeg library's size;
  - the intro's measured length (wall and `time_ms`);
  - the three background lengths and their `foreground after` lines;
  - the F10 scale line;
  - the evidence folder names.

  Record what was not verified, and why:
  - The owner's DualSense by hand: a uinput Xbox-shaped pad takes the same Android → SDL path.
  - Real folding: the TB390FU does not fold, so `wm size` stands in.
  - The Mac's intro end: the same layout mismatch remains there by the A1 ruling (see Notes).
- [ ] **Step 6: Commit:** "GTA2 on Android, stage 1: touch, movies and pause on the owner's tablet, checked and written up".

---

## Notes for the controller

- **The Mac's intro.** `bink.c`'s ffmpeg variant has the same layout, so the Mac's end test also compares FrameRate (1873) with LastFrameNum (at most 1661). The Mac intro therefore probably never ends without a key either. Stage 1 leaves the Mac as it is (A1). The same patch, without the Android guard, would fix it if the controller allows a Mac change.
- **F9.** The spec's stage-1 row names an F9 button, but S1-1 does not. F9 would only log the stage-3 refusal today, so it is left for the stage that brings the 3D view.
- **Background audio.** Every device is SDL-paused: its callback stops and it outputs silence. SDL's AAudio backend pauses the AAudio stream itself for only the last-opened device, so the other stream keeps sending silence while the app is in the background. It is inaudible, but it costs a little power: an SDL2 backend limit, recorded in `docs/android.md`.
