#!/bin/zsh
# GTA2 on Android (docs/android.md): the checks that run on the Mac, no
# device and no NDK. Run through the machine slot:
#   zsh tools/android/host_tests.sh
# 1. android_sha256 against the FIPS 180-4 vectors (tests/android/), and the
#    log's redirect: lines survive _exit and SIGKILL, the rotation (tests/android/).
# 2. The serial lint: no script here runs a bare adb; every call goes
#    through $ADB, which env.sh pins to the owner's tablet.
# 3. $ADB (an array) runs as a command in a fresh zsh that sources env.sh.
# 4. Parity: every C file of the Mac gta2 target is in the Android build.
# 5. The test pad's line parser (tests/android/android_pad_test.c), and
#    env.sh's tablet_test: only a clean yes or no from the tablet counts.
# 6. env.sh's device_lock_held: only a lock of this shell or an ancestor.
# 7. The smoke test's judge, tools/android/smoke_check.py
#    (tests/android/smoke_check_test.py).
# 8. Every shader of src/android/shaders/shaders.txt and
#    tests/android/shaders/shaders.txt through the build's chain:
#    glslangValidator, spirv-opt -O, spirv-val, tools/android/spv_embed.py.
# 9. spv_embed.py: a known file's words read back from its header; a file
#    that is not whole words, or not SPIR-V, refused.
# 10. The bink layout: the audited win32hle bink.c, patched with no fuzz by
#     src/android/hle-patches/bink-gta2-layout.patch, compiles with ffmpeg
#     (Homebrew's 9.1 headers, the Android build's version) and its
#     _Static_assert holds GTA2's Bink 1.x offsets.
# 11. tools/android/check_gpu_symbols.py against llvm-nm-style listings
#     (tests/android/check_gpu_symbols_test.py), then against the last build
#     (build-android's objects, with the NDK's llvm-nm), when there is one.
# 12. The touch overlay's layout (tests/android/TouchLayoutTest.java, beside
#     android/app/java/io/github/gta2recomp/TouchLayout.java, javac --release 11).
# 13. The parity judge, tools/android/parity_check.py
#     (tests/android/parity_check_test.py).
# 14. The two 3D views call the same shared helpers (tests/android/view3d_shared_test.py):
#     a helper the Mac's view calls and the tablet's does not is a gap.
# 15. vkh_transient's ring against a mock timeline (tests/android/vkh_ring_test.c,
#     Homebrew's Vulkan headers): the timeline is asked only when the cached done
#     value says the ring is full, and no allocation overlaps bytes the GPU may read.
# 16. d3ddll's corner lighting in C (src/macos/gta2_light_native.c) against the lifted
#     sub_00E02A80 built at -O0 and -O2, with the tablet's defines (the guest at the Mac's base)
#     (tests/gta2_light_native_test.c), when the lift is here.
set -eu
REPO=${0:A:h:h:h}

tmp=$(mktemp -d "${TMPDIR:-/tmp}/gta2-android-host.XXXXXX")
trap 'rm -rf "$tmp"' EXIT INT TERM

cc -std=c17 -Wall -Wextra -Werror -I "$REPO/src/android" \
    "$REPO/tests/android/android_sha256_test.c" "$REPO/src/android/android_sha256.c" \
    -o "$tmp/android_sha256_test"
"$tmp/android_sha256_test"
cc -std=c17 -Wall -Wextra -Werror -I "$REPO/src/android" \
    "$REPO/tests/android/android_log_test.c" "$REPO/src/android/gta2_android_log.c" \
    -o "$tmp/android_log_test"
"$tmp/android_log_test"
cc -std=c17 -Wall -Wextra -Werror -DGTA2_PAD_PARSE_ONLY -I "$REPO/src/android" \
    "$REPO/tests/android/android_pad_test.c" "$REPO/src/android/gta2_android_pad.c" \
    -o "$tmp/android_pad_test"
"$tmp/android_pad_test"
cc -std=c17 -Wall -Wextra -Werror -I "$REPO/src/android" -I /opt/homebrew/include \
    "$REPO/tests/android/vkh_ring_test.c" -o "$tmp/vkh_ring_test"
"$tmp/vkh_ring_test"
if [[ -d "$REPO/src/recomp/gen_d3ddll" ]]; then
    lightdefs=(-DRECOMP_RETADDR=0u -DRECOMP_MEM_BASE=0x100000000000ull -DRECOMP_LOCAL_REGS -DRECOMP_TRACE
               -fno-strict-aliasing -fwrapv -I "${PCRECOMP:-/Users/erik-martins/Desktop/pcrecomp}/runtime/recomp32" -I "$REPO/src/macos")
    for o in o0 o2; do
        python3 -I "$REPO/tools/extract_lifted_fn.py" "$REPO/src/recomp/gen_d3ddll" sub_00E02A80 lifted_light_$o "$tmp/lifted_light_$o.c"
        cc -c -${o:u} -w $lightdefs "$tmp/lifted_light_$o.c" -o "$tmp/lifted_light_$o.o"
    done
    cc -c -O2 -ffp-contract=off -Wall -Wextra -Werror $lightdefs "$REPO/src/macos/gta2_light_native.c" -o "$tmp/light_native.o"
    cc -O1 -Wall -Wextra -Werror $lightdefs "$REPO/tests/gta2_light_native_test.c" "$tmp/light_native.o" \
        "$tmp/lifted_light_o0.o" "$tmp/lifted_light_o2.o" -o "$tmp/light_native_test"
    "$tmp/light_native_test" 20000 2
else
    print "corner lighting: no lift in src/recomp/gen_d3ddll, not checked"
fi

# The touch overlay's layout: plain Java, compiled with the JDK the APK's javac uses (tools/android/package_apk.sh).
(
    JAVA_HOME=${JAVA_HOME:-/opt/homebrew/opt/openjdk@17/libexec/openjdk.jdk/Contents/Home}
    mkdir "$tmp/touch"
    "$JAVA_HOME/bin/javac" -nowarn --release 11 -encoding UTF-8 -d "$tmp/touch" "$REPO/tests/android/TouchLayoutTest.java" \
        "$REPO/android/app/java/io/github/gta2recomp/TouchLayout.java"
    "$JAVA_HOME/bin/java" -cp "$tmp/touch" io.github.gta2recomp.TouchLayoutTest
)

# env.sh after the compile test, which needs nothing from it.
source "$REPO/tools/android/env.sh"

# The pattern and the name are put together so that this file's own lines do not match.
pat='(^|[^$A-Za-z_])'"ad"'b '
what="ad""b lint"
hits=$(cd "$REPO" && grep -nE "$pat" tools/android/*.sh || true)
bad=$(print -r -- "$hits" | grep -vE '^[^:]+:[0-9]+:[[:space:]]*#' \
    | grep -vE '^tools/android/env\.sh:[0-9]+:[[:space:]]*ADB=\(' | grep -v '^$' || true)
if [[ -n $bad ]]; then
    print -r -- "$bad" >&2
    print -r -- "$what: FAIL, the lines above do not go through \$ADB" >&2
    exit 1
fi
print "$what: ok"

# $ADB runs as a command in the scripts' own shell: env.sh sourced in a fresh zsh, then $ADB version (no device needed).
if ! out=$(zsh -f -c 'source "$1" && $ADB version' zsh "$REPO/tools/android/env.sh" 2>&1) \
    || [[ $out != *"Android Debug Bridge"* ]]; then
    print -r -- "$out" >&2
    print -r -- "\$ADB check: FAIL, env.sh's \$ADB does not run as a command in zsh" >&2
    exit 1
fi
print "\$ADB check: ok (${${(f)out}[1]})"

# env.sh's tablet_test with a stand-in for $ADB: only a clean "yes" or "no" from the tablet is an
# answer; an empty reply, a failed adb, an error text or two lines return 2 (push_data.sh then stops).
tablet_case() {
    local reply=$1 rc=$2 want=$3 got=0
    fake_reply=$reply fake_rc=$rc
    tablet_test -d files/gta2/game/player 2>/dev/null || got=$?
    if (( got != want )); then
        print -r -- "tablet_test: FAIL, the reply ${(q)reply} (exit $rc) gave $got, not $want" >&2
        return 1
    fi
}
(
    fake_adb() { print -rn -- "$fake_reply"; return $fake_rc }
    ADB=(fake_adb)
    n=0
    for reply rc want in yes 0 0  no 0 1  $'yes\r\n' 0 0  $'no\r\n' 0 1  '' 1 2  '' 0 2 \
            'run-as: package not debuggable: io.github.gta2recomp' 1 2  'error: device offline' 1 2 \
            $'yes\nno' 0 2  'yes ' 0 2  'YES' 0 2; do
        tablet_case "$reply" $rc $want
        (( ++n ))
    done
    print "tablet_test: $n replies, only a clean yes or no taken"
)

# env.sh's device_lock_held, against a lock in the temporary folder: only a lock whose owner is this
# shell or one of its ancestors counts; a live process off the chain, a dead pid or no owner does not.
(
    export GTA2_DEVICE_LOCK=$tmp/device.lock
    mkdir "$GTA2_DEVICE_LOCK"
    owner() { print -r -- "gta2 recomp-new-worl host test $(date '+%Y-%m-%d %H:%M:%S') pid $1" > "$GTA2_DEVICE_LOCK/owner" }
    child() { zsh -f -c 'source "$1" && device_lock_held' zsh "$REPO/tools/android/env.sh" 2>/dev/null }
    fail() { print -r -- "device_lock_held: FAIL, $*" >&2; exit 1 }
    owner $$
    device_lock_held 2>/dev/null || fail "a lock of this shell was not taken as held"
    child || fail "a lock of the caller's shell was not taken as held by its child"
    zsh -f -c 'zsh -f -c "source \"\$1\" && device_lock_held" zsh "$1"' zsh "$REPO/tools/android/env.sh" 2>/dev/null \
        || fail "a lock of the grandparent was not taken as held"
    sleep 30 &
    other=$!
    owner $other
    child && { kill $other; fail "a lock of a live process off the chain was taken as held" }
    kill $other; wait $other 2>/dev/null || true
    owner $other
    child && fail "a lock of a dead pid was taken as held"
    rm -f "$GTA2_DEVICE_LOCK/owner"
    child && fail "a lock with no owner file was taken as held"
    print "device_lock_held: 5 owners, only this shell and its ancestors taken"
)

# env.sh's test_vars_gone (the runs' cleanup check): each of env.txt, args.txt, pad.txt and pad.tmp must
# answer a clean "no"; a file left or an unreadable answer is a failure, never a pass.
(
    # The fake tablet has only $left on it (if set); every other test answers no.
    fake_adb() { [[ -n ${left:-} && $* == *"files/$left ]"* ]] && print -rn -- yes || print -rn -- $fake_reply; return ${fake_rc:-0} }
    ADB=(fake_adb)
    gone() { local got=0; left=$1 fake_reply=$2 fake_rc=$3; test_vars_gone 2>/dev/null || got=$?; (( got == $4 )) \
        || { print -r -- "test_vars_gone: FAIL, left '$1', reply '$2' (exit $3) gave $got, not $4" >&2; exit 1 } }
    gone '' no 0 0
    for f in env.txt args.txt pad.txt pad.tmp; do gone $f no 0 1; done
    gone '' '' 1 1
    gone '' 'error: device offline' 1 1
    print "test_vars_gone: gone passes; env.txt, args.txt, pad.txt or pad.tmp left, an empty reply and a failed call fail"
)

# launch.sh without the device lock exits 2 before any adb call (a fake adb on PATH records its calls).
(
    mkdir "$tmp/fakebin"
    print -r -- '#!/bin/sh
echo "$@" >> "$FAKE_ADB_LOG"' > "$tmp/fakebin/adb"
    chmod +x "$tmp/fakebin/adb"
    export FAKE_ADB_LOG=$tmp/fake_adb.log GTA2_DEVICE_LOCK=$tmp/no-such.lock
    : > "$FAKE_ADB_LOG"
    rc=0
    PATH=$tmp/fakebin:$PATH zsh "$REPO/tools/android/launch.sh" 2>/dev/null || rc=$?
    if (( rc != 2 )) || [[ -s $FAKE_ADB_LOG ]]; then
        print -r -- "launch.sh without the lock: FAIL, exit $rc, device calls: $(<$FAKE_ADB_LOG)" >&2
        exit 1
    fi
    print "launch.sh without the lock: exit 2, no device call"
)

# touch.sh and uinput_pad.sh: without the device lock, exit 2 before any device call; with it, touch.sh taps,
# holds and pushes at the newest "[touch] layout" line of the game's log (a fake adb serves two, records calls).
(
    mkdir "$tmp/tfake"
    cat > "$tmp/tfake/adb" <<'FAKE'
#!/bin/sh
shift 2
echo "$@" >> "$FAKE_ADB_LOG"
case "$*" in
"exec-out run-as io.github.gta2recomp cat files/log/gta2-last.log")
    echo "[touch] layout 1280x800 at 0,0: stick=176,608,136 a=1104,704,60 b=1200,608,60 x=1008,608,60 y=1104,512,60 lb=1008,400,48 rb=1200,400,48 start=712,56,40 f10=568,56,40"
    echo "[pad] GTA2 touch connected"
    echo "[touch] layout 3504x2190 at 0,0: stick=482,1664,372 a=3022,1927,164 b=3285,1664,164 x=2759,1664,164 y=3022,1402,164 lb=2759,1095,131 rb=3285,1095,131 start=1949,153,110 f10=1555,153,110" ;;
*"exec uinput -"*)    # the device is listed from its registration to the end of uinput's input
    echo "remote pid 4242"; cat > "$FAKE_UI_SCRIPT.part"; mv "$FAKE_UI_SCRIPT.part" "$FAKE_UI_SCRIPT" ;;
"shell dumpsys input") [ -f "$FAKE_UI_SCRIPT.part" ] && [ -z "$FAKE_UI_UNLISTED" ] && echo "  2: GTA2 test gamepad" ;;
esac
exit 0
FAKE
    chmod +x "$tmp/tfake/adb"
    export FAKE_ADB_LOG=$tmp/tfake.log PATH=$tmp/tfake:$PATH
    fail() { print -r -- "touch.sh: FAIL, $*" >&2; exit 1 }
    for cmd in "touch.sh tap a" "uinput_pad.sh 5"; do
        : > "$FAKE_ADB_LOG"
        rc=0; GTA2_DEVICE_LOCK=$tmp/no-such.lock zsh "$REPO/tools/android/${=cmd}" >/dev/null 2>&1 || rc=$?
        (( rc == 2 )) && [[ ! -s $FAKE_ADB_LOG ]] || fail "$cmd without the lock: exit $rc, device calls: $(<$FAKE_ADB_LOG)"
    done
    export GTA2_DEVICE_LOCK=$tmp/touch.lock
    mkdir "$GTA2_DEVICE_LOCK"
    print -r -- "gta2 recomp-new-worl host test $(date '+%Y-%m-%d %H:%M:%S') pid $$" > "$GTA2_DEVICE_LOCK/owner"
    calls() { : > "$FAKE_ADB_LOG"; zsh "$REPO/tools/android/touch.sh" "$@" > "$tmp/touch.out" 2>&1 || fail "touch.sh $* exited $?: $(<$tmp/touch.out)"
              grep '^shell' "$FAKE_ADB_LOG" | tr '\n' ';' }
    [[ $(calls tap rb) == "shell input tap 3285 1095;" ]] || fail "tap rb: $(<$FAKE_ADB_LOG)"
    [[ $(<$tmp/touch.out) == "touch: tap rb at 3285,1095 for 0 ms" ]] || fail "tap rb said '$(<$tmp/touch.out)'"
    [[ $(calls b 1500) == "shell input swipe 3285 1664 3285 1664 1500;" ]] || fail "b 1500: $(<$FAKE_ADB_LOG)"
    # 0.9r of 372 is 335 (rounded): up to 1664 - 335, left to 482 - 335.
    [[ $(calls stick up 1) == "shell input motionevent DOWN 482 1664;shell input motionevent MOVE 482 1329;shell input motionevent UP 482 1329;" ]] \
        || fail "stick up: $(<$FAKE_ADB_LOG)"
    [[ $(calls stick-down left) == "shell input motionevent DOWN 482 1664;shell input motionevent MOVE 147 1664;" ]] \
        || fail "stick-down left: $(<$FAKE_ADB_LOG)"
    [[ $(calls at 1752 1095) == "shell input tap 1752 1095;" ]] || fail "at: $(<$FAKE_ADB_LOG)"
    rc=0; zsh "$REPO/tools/android/touch.sh" tap z >/dev/null 2>&1 || rc=$?
    (( rc == 1 )) || fail "an unknown control gave exit $rc, not 1"
    print "touch.sh: no lock, no call (uinput_pad.sh too); tap, hold, stick and at go to the newest layout's coordinates"

    # uinput_pad.sh: the script registers the pad and presses A at A_AT_S; the device is gone at the end, and
    # after a TERM; a pad dumpsys input never lists is exit 2.
    export FAKE_UI_SCRIPT=$tmp/ui.json FAKE_UI_UNLISTED=
    ufail() { print -r -- "uinput_pad.sh: FAIL, $*" >&2; exit 1 }
    out=$(zsh "$REPO/tools/android/uinput_pad.sh" 3 1 2>&1) || ufail "a 3 s pad exited $?: $out"
    [[ $out == *"registered (remote pid 4242) for 3 s, BTN_SOUTH at 1 s"*"GTA2 test gamepad gone" ]] || ufail "said: $out"
    [[ ! -e $FAKE_UI_SCRIPT.part ]] || ufail "the device is still listed after the end"
    for want in '"name": "GTA2 test gamepad", "vid": 0x045e, "pid": 0x02ea' '"BTN_SOUTH", 1' '"BTN_SOUTH", 0' \
            '"ABS_HAT0Y"' '"BTN_THUMBR"' '"command": "delay", "duration": 1000}'; do
        grep -qF -- "$want" "$FAKE_UI_SCRIPT" || ufail "the script has no $want"
    done
    rm -f "$FAKE_UI_SCRIPT"
    zsh "$REPO/tools/android/uinput_pad.sh" 60 > "$tmp/ui.out" 2>&1 &
    upid=$!
    for (( i = 0; i < 40; i++ )); do [[ -e $FAKE_UI_SCRIPT.part ]] && break; sleep 0.25; done
    sleep 1
    kill -TERM $upid; rc=0; wait $upid || rc=$?
    (( rc == 130 )) && [[ ! -e $FAKE_UI_SCRIPT.part ]] || ufail "TERM: exit $rc, device listed: $([[ -e $FAKE_UI_SCRIPT.part ]] && echo yes || echo no): $(<$tmp/ui.out)"
    rc=0; FAKE_UI_UNLISTED=1 zsh "$REPO/tools/android/uinput_pad.sh" 3 >/dev/null 2>&1 || rc=$?
    (( rc == 2 )) || ufail "an unlisted pad gave exit $rc, not 2"
    print "uinput_pad.sh: registered, A pressed and gone at the end; gone after a TERM; an unlisted pad is exit 2"
)

# A fake adb on PATH for the next three blocks: it keeps the tablet's files/ in $FAKE_DEV, answers what
# tablet_preflight and launch.sh ask from FAKE_* variables, and logs every call. KEYCODE_WAKEUP wakes it
# (the file awake next to $FAKE_DEV: Awake from then on, the launcher in front when FAKE_TOP is empty)
# unless FAKE_NOWAKE is set.
fake_adb_bin() {
    mkdir -p "$1/bin" "$1/dev"
    cat > "$1/bin/adb" <<'FAKE'
#!/bin/sh
shift 2   # -s SERIAL
echo "$@" >> "$FAKE_DEV/../calls.log"
[ -n "$FAKE_HANG" ] && exec sleep 30   # a call that never answers ("waiting for device")
last=$(printf '%s' "$*" | grep -o 'files/[a-z0-9./-]*$' | sed 's|files/||')
case "$1 $2" in
"get-state ") echo device ;;
"exec-in run-as") cat > "$FAKE_DEV/$last" ;;
"exec-out run-as") cat "$FAKE_DEV/$last" ;;
"logcat -d") [ -n "$FAKE_NOPROC" ] || echo "01-01 00:00:00.000 I/ActivityManager(1): Start proc 4242:io.github.gta2recomp/u0a1 for activity" ;;
esac
case "$*" in
*"&& mv "*) cat > "$FAKE_DEV/$(printf '%s' "$*" | sed -n "s/.* mv [^ ]* files\/\([^ ']*\)'.*/\1/p")" ;;
*"mkdir files/gta2/shots"*) [ -n "$FAKE_NO_SHOTS" ] || mkdir -p "$FAKE_DEV/gta2/shots" ;;
"shell run-as io.github.gta2recomp rm -f"*) [ -n "$FAKE_KEEP" ] || for f in ${*#*rm -f }; do rm -f "$FAKE_DEV/${f#files/}"; done ;;
"shell run-as io.github.gta2recomp sh -c '[ "*) t=$(printf '%s' "$*" | sed -n "s/.*\[ \(-[a-z]\) files\/\([^ ]*\) \].*/\1 \2/p")
    if test ${t%% *} "$FAKE_DEV/${t#* }"; then echo yes; else echo no; fi ;;
"shell pm path"*) echo "package:/data/app/x/base.apk" ;;
"shell pm list packages") printf 'package:%s\n' io.github.gta2recomp com.recomp.toolchain io.github.erikomis.punisher \
    com.erikomis.pes13 org.x.r2recomp com.android.chrome ;;
"shell am force-stop "*) [ "$4" = "${FAKE_TOP%%/*}" ] && touch "$FAKE_DEV/../top.stopped" ;;
"shell pidof"*) echo 4242 ;;
"shell cmd package list packages"*) echo "package:io.github.gta2recomp uid:10321" ;;
"shell date"*) echo "01-01 00:00:00.000" ;;
"shell am start"*) echo "Starting: Intent" ;;
"shell input keyevent KEYCODE_WAKEUP") [ -n "$FAKE_NOWAKE" ] || touch "$FAKE_DEV/../awake" ;;
"shell dumpsys power") if [ -f "$FAKE_DEV/../awake" ]; then echo "  mWakefulness=Awake"; else echo "  mWakefulness=$FAKE_WAKE"; fi ;;
"shell dumpsys activity activities") top=$FAKE_TOP; [ -f "$FAKE_DEV/../top.stopped" ] && top=com.launcher/.Home; [ -z "$top" ] && [ -f "$FAKE_DEV/../awake" ] && top=com.launcher/.Home
    [ -n "$top" ] && echo "  topResumedActivity=ActivityRecord{1 u0 $top t1}" ;;
"shell dumpsys window") [ -n "$FAKE_KG" ] && echo "  isKeyguardShowing=$FAKE_KG" ;;
"shell cmd package resolve-activity"*) echo "com.launcher/.Home" ;;
*"exec uinput -"*) echo "remote pid 4242"; touch "$FAKE_DEV/../ui.on"; cat > /dev/null; rm -f "$FAKE_DEV/../ui.on" ;;
"shell dumpsys input") [ -f "$FAKE_DEV/../ui.on" ] && echo "  2: GTA2 test gamepad" ;;
esac
exit 0
FAKE
    chmod +x "$1/bin/adb"
}

# device_lock and device_unlock, the shared tablet rules (Erik's, 2026-12-21), against a lock in the
# temporary folder and the fake adb: someone else's fresh .want goes first, a stale one does not; a dead
# pid's lock is abandoned only once its owner file is over 15 minutes old; an "erik" lock never is; the
# heartbeat rewrites the owner file; device_unlock force-stops our app, presses HOME, ends the heartbeat;
# a lock left free while everyone defers to a fresh .want is taken after $GTA2_LOCK_FREE s, a held one never.
(
    fake_adb_bin "$tmp/dl"
    export FAKE_DEV=$tmp/dl/dev PATH=$tmp/dl/bin:$PATH GTA2_DEVICE_LOCK=$tmp/dl.lock GTA2_LOCK_POLL=1 GTA2_LOCK_BEAT=1
    export GTA2_PRIO_FILE=$tmp/no-priority-file     # the queue rules alone; the tiers are tested below
    fail() { print -r -- "device_lock: FAIL, $*" >&2; exit 1 }
    old() { touch -t $(date -v-16M +%Y%m%d%H%M.%S) "$1" }
    take() { zsh -f -c 'source "$1"; device_lock "host test" 2 2>/dev/null' zsh "$REPO/tools/android/env.sh" }
    sleep 300 & other=$!
    print -r -- "someone wait 2026-12-21 pid $other" > "$GTA2_DEVICE_LOCK.want"
    take && fail "a fresh .want of someone else did not go first"
    [[ ! -d $GTA2_DEVICE_LOCK ]] || fail "the lock was taken past a fresh .want"
    zsh -f -c 'source "$1"; GTA2_LOCK_FREE=2 device_lock "host test" 6 2>/dev/null' zsh "$REPO/tools/android/env.sh" \
        || fail "a lock left free while everyone deferred to a fresh .want was never taken (the livelock rule)"
    [[ $(<$GTA2_DEVICE_LOCK.want) == "someone wait 2026-12-21 pid $other" ]] || fail "the livelock rule overwrote the other .want"
    rm -rf "$GTA2_DEVICE_LOCK"; mkdir "$GTA2_DEVICE_LOCK"; print -r -- "other-game run 2026-12-21 pid $other" > "$GTA2_DEVICE_LOCK/owner"
    zsh -f -c 'source "$1"; GTA2_LOCK_FREE=1 device_lock "host test" 3 2>/dev/null' zsh "$REPO/tools/android/env.sh" \
        && fail "the livelock rule took a lock that was held"
    rm -rf "$GTA2_DEVICE_LOCK"
    # The tiers: a better tier's fresh want (either file name) holds us back even with the lock free and
    # the livelock rule due; an unlisted (worse) tag's fresh want is not deferred to.
    print -l "1 r1.* r2.*" "3 pes13.* gta2.*" > $tmp/prio.txt
    print -r -- "r1 bench 2026-12-23 pid $other" > "$tmp/dl.want"
    zsh -f -c 'source "$1"; GTA2_PRIO_FILE=$2 GTA2_LOCK_FREE=1 device_lock "host test" 3 2>/dev/null' zsh "$REPO/tools/android/env.sh" $tmp/prio.txt \
        && fail "the lock was taken while a better tier (r1) waited"
    rm -f "$tmp/dl.want"; rm -rf "$GTA2_DEVICE_LOCK"
    print -r -- "newgame run 2026-12-23 pid $other" > "$GTA2_DEVICE_LOCK.want"
    zsh -f -c 'source "$1"; GTA2_PRIO_FILE=$2 device_lock "host test" 2 2>/dev/null' zsh "$REPO/tools/android/env.sh" $tmp/prio.txt \
        || fail "an unlisted (worse-tier) want held the lock back"
    [[ $(<$GTA2_DEVICE_LOCK/owner) == "gta2 recomp-new-worl host test "* ]] || fail "the owner line does not start with the gta2 tag"
    rm -rf "$GTA2_DEVICE_LOCK"
    print -r -- "pes13 run 2026-12-23 pid $other" > "$GTA2_DEVICE_LOCK.want"
    zsh -f -c 'source "$1"; GTA2_PRIO_FILE=$2 device_lock "host test" 2 2>/dev/null' zsh "$REPO/tools/android/env.sh" $tmp/prio.txt \
        && fail "a same-tier (pes13) fresh want did not go first"
    rm -rf "$GTA2_DEVICE_LOCK"
    print -r -- "someone wait 2026-12-21 pid $other" > "$GTA2_DEVICE_LOCK.want"
    old "$GTA2_DEVICE_LOCK.want"
    take || fail "a .want over 6 minutes old held the lock back"
    rm -rf "$GTA2_DEVICE_LOCK" "$GTA2_DEVICE_LOCK.want"
    mkdir "$GTA2_DEVICE_LOCK"; print -r -- "other-game run 2026-12-21 pid 999999" > "$GTA2_DEVICE_LOCK/owner"
    take && fail "a dead pid's lock with a fresh owner file was taken"
    old "$GTA2_DEVICE_LOCK/owner"
    take || fail "a dead pid's lock with an owner file over 15 minutes old was not taken"
    rm -rf "$GTA2_DEVICE_LOCK"; mkdir "$GTA2_DEVICE_LOCK"; print -r -- "erik playing" > "$GTA2_DEVICE_LOCK/owner"
    old "$GTA2_DEVICE_LOCK/owner"; old "$GTA2_DEVICE_LOCK"
    take && fail "an erik lock was taken"
    rm -rf "$GTA2_DEVICE_LOCK" "$GTA2_DEVICE_LOCK.want"; : > "$tmp/dl/calls.log"
    zsh -f -c 'source "$1"; device_lock "host test" 2 2>/dev/null || exit 3
        old=$(stat -f %m "$GTA2_DEVICE_LOCK/owner"); sleep 2.5
        [[ $(stat -f %m "$GTA2_DEVICE_LOCK/owner") != $old ]] || exit 4
        device_lock_held 2>/dev/null || exit 5
        hb=$GTA2_LOCK_HB; device_unlock
        [[ ! -d $GTA2_DEVICE_LOCK ]] || exit 6
        sleep 1.5; kill -0 $hb 2>/dev/null && exit 7; exit 0' zsh "$REPO/tools/android/env.sh"
    rc=$?
    (( rc == 0 )) || fail "take, beat and give back: step $rc (3 take, 4 no beat, 5 not held, 6 lock left, 7 heartbeat alive)"
    grep -q "am force-stop io.github.gta2recomp" "$tmp/dl/calls.log" || fail "device_unlock did not force-stop the app"
    grep -q "KEYCODE_HOME" "$tmp/dl/calls.log" || fail "device_unlock did not press HOME"
    kill $other 2>/dev/null
    print "device_lock: the queue, the priority tiers, the livelock rule, the 15-minute abandon rule, erik's lock, the heartbeat and the release"
)

# tablet_preflight and tablet_wake fail closed (M23): an awake tablet whose front app cannot be read, and
# a keyguard state that cannot be read, are "device unavailable", never "free"; a readable asleep tablet
# with no keyguard passes.
(
    fake_adb_bin "$tmp/pf"
    export FAKE_DEV=$tmp/pf/dev PATH=$tmp/pf/bin:$PATH
    fail() { print -r -- "preflight: FAIL, $*" >&2; exit 1 }
    pf() { rm -f "$tmp/pf/awake"; zsh -f -c 'source "$1"; tablet_preflight 2>/dev/null' zsh "$REPO/tools/android/env.sh"; }
    out=$(FAKE_WAKE=Awake FAKE_TOP= FAKE_KG=false pf) && fail "an awake tablet with no readable front app passed"
    [[ $out == "SMOKE FAIL: device unavailable (the tablet is awake"* ]] || fail "awake, no front app: '$out'"
    out=$(FAKE_WAKE=Asleep FAKE_TOP= FAKE_KG= pf) && fail "an unreadable keyguard passed"
    [[ $out == "SMOKE FAIL: device unavailable (dumpsys window gave no isKeyguardShowing"* ]] || fail "no keyguard answer: '$out'"
    out=$(FAKE_WAKE=Asleep FAKE_TOP= FAKE_KG=true pf) && fail "a keyguard that stays up passed"
    [[ $out == "SMOKE FAIL: device locked (unlock the tablet)" ]] || fail "keyguard up: '$out'"
    out=$(FAKE_WAKE=Asleep FAKE_TOP= FAKE_KG=false pf) || fail "an asleep tablet with no keyguard: '$out'"
    out=$(FAKE_WAKE=Awake FAKE_TOP=io.github.gta2recomp/.GTA2Activity FAKE_KG=false pf) || fail "our app in front: '$out'"
    out=$(FAKE_WAKE= FAKE_TOP= FAKE_KG=false pf) && fail "no wakefulness passed"
    out=$(FAKE_WAKE=Asleep FAKE_TOP= FAKE_KG=false FAKE_NOWAKE=1 pf) && fail "a tablet that does not wake passed"
    [[ $out == "SMOKE FAIL: device asleep"* ]] || fail "no wake: '$out'"
    (( $(grep -c KEYCODE_WAKEUP "$tmp/pf/calls.log") >= 3 )) || fail "fewer than three wake-ups before giving up"
    # Under our lock, another recomp game in front is force-stopped (the last holder's leftover), and the
    # list of other recomp games never holds ours, the toolchain, Punisher or a non-recomp app.
    export GTA2_DEVICE_LOCK=$tmp/pf.lock; mkdir "$GTA2_DEVICE_LOCK"
    print -r -- "gta2 recomp-new-worl host test $(date '+%Y-%m-%d %H:%M:%S') pid $$" > "$GTA2_DEVICE_LOCK/owner"
    : > "$tmp/pf/calls.log"; rm -f "$tmp/pf/top.stopped"
    out=$(FAKE_WAKE=Awake FAKE_TOP=com.erikomis.pes13/.Main FAKE_KG=false pf) || fail "a leftover recomp game in front: '$out'"
    grep -qx "shell am force-stop com.erikomis.pes13" "$tmp/pf/calls.log" || fail "the leftover recomp game in front was not force-stopped"
    rm -f "$tmp/pf/top.stopped"
    [[ $(zsh -f -c 'source "$1"; other_recomp_pkgs' zsh "$REPO/tools/android/env.sh" | tr '\n' ' ') == "com.erikomis.pes13 org.x.r2recomp " ]] \
        || fail "other_recomp_pkgs: $(zsh -f -c 'source "$1"; other_recomp_pkgs' zsh "$REPO/tools/android/env.sh" | tr '\n' ' ')"
    rm -rf "$GTA2_DEVICE_LOCK"; : > "$tmp/pf/calls.log"
    zsh -f -c 'source "$1"; stop_other_recomp' zsh "$REPO/tools/android/env.sh"
    ! grep -q force-stop "$tmp/pf/calls.log" || fail "stop_other_recomp force-stopped without the lock"
    # The adb watchdog: a call that never answers ends after GTA2_ADB_TIMEOUT s with SIGALRM (142).
    zmodload zsh/datetime; t0=$EPOCHREALTIME; rc=0
    FAKE_HANG=1 GTA2_ADB_TIMEOUT=1 zsh -f -c 'source "$1"; $ADB shell true' zsh "$REPO/tools/android/env.sh" || rc=$?
    (( rc == 142 && EPOCHREALTIME - t0 < 10 )) || fail "a hung call gave exit $rc after $(( EPOCHREALTIME - t0 )) s, not 142 within 10 s"
    print "preflight: unreadable front app or keyguard and a tablet that stays asleep fail closed; asleep then woken, our app in front and no keyguard pass; under our lock a leftover recomp game in front is force-stopped (never Punisher or the toolchain), without it nothing; a hung call ends after GTA2_ADB_TIMEOUT s"
)

# launch.sh ARGSFILE: files/args.txt on the tablet is ARGSFILE read back; without it a stale args.txt (and
# env.txt) is deleted; ENVFILE alone leaves no args.txt.
(
    fake_adb_bin "$tmp/ln"
    export FAKE_DEV=$tmp/ln/dev PATH=$tmp/ln/bin:$PATH GTA2_DEVICE_LOCK=$tmp/ln.lock FAKE_WAKE=Asleep FAKE_TOP= FAKE_KG=false
    mkdir "$GTA2_DEVICE_LOCK"
    print -r -- "gta2 recomp-new-worl host test $(date '+%Y-%m-%d %H:%M:%S') pid $$" > "$GTA2_DEVICE_LOCK/owner"
    fail() { print -r -- "launch args: FAIL, $*" >&2; exit 1 }
    print -l 'A=1' > "$tmp/ln.env"; print -l '--fps' '60' > "$tmp/ln.args"
    launch() { zsh "$REPO/tools/android/launch.sh" "$@" > "$tmp/ln.out" 2>&1 || fail "launch.sh $* exited $?: $(<$tmp/ln.out)"; }
    launch "$tmp/ln.env" "$tmp/ln.args"
    cmp -s "$FAKE_DEV/args.txt" "$tmp/ln.args" || fail "args.txt is not the ARGSFILE"
    [[ $(<$FAKE_DEV/env.txt) == $'A=1\nGTA_AUDIO_MUTE=1' ]] || fail "env.txt is not the ENVFILE plus GTA_AUDIO_MUTE=1: $(<$FAKE_DEV/env.txt)"
    grep -q 'launched pid 4242' "$tmp/ln.out" || fail "no launched pid line"
    grep -qx "shell am force-stop com.erikomis.pes13" "$tmp/ln/calls.log" && grep -qx "shell am force-stop org.x.r2recomp" "$tmp/ln/calls.log" \
        || fail "launch.sh did not force-stop the other recomp games"
    ! grep -qE "force-stop (com.recomp.toolchain|io.github.erikomis.punisher|com.android.chrome)" "$tmp/ln/calls.log" \
        || fail "launch.sh force-stopped the toolchain, Punisher or a non-recomp app"
    launch "$tmp/ln.env"
    [[ ! -e $FAKE_DEV/args.txt ]] || fail "a stale args.txt survived a launch with no ARGSFILE"
    [[ -e $FAKE_DEV/env.txt ]] || fail "env.txt missing"
    print x > "$FAKE_DEV/args.txt"
    launch
    [[ ! -e $FAKE_DEV/args.txt ]] || fail "a launch with no ARGSFILE left args.txt"
    [[ $(<$FAKE_DEV/env.txt) == GTA_AUDIO_MUTE=1 ]] || fail "a launch with no files is not muted: $(<$FAKE_DEV/env.txt 2>/dev/null)"
    print -l 'A=1' 'GTA_AUDIO_MUTE=' > "$tmp/ln.env2"; launch "$tmp/ln.env2"
    [[ $(<$FAKE_DEV/env.txt) == $'A=1\nGTA_AUDIO_MUTE=1' ]] || fail "an ENVFILE's own GTA_AUDIO_MUTE line was not replaced"
    GTA2_TEST_SOUND=1 launch "$tmp/ln.env"
    cmp -s "$FAKE_DEV/env.txt" "$tmp/ln.env" || fail "GTA2_TEST_SOUND=1 did not push the ENVFILE as it is"
    print x > "$FAKE_DEV/args.txt"; GTA2_TEST_SOUND=1 launch
    [[ ! -e $FAKE_DEV/args.txt && ! -e $FAKE_DEV/env.txt ]] || fail "a GTA2_TEST_SOUND launch with no files left env.txt or args.txt"
    rc=0; zsh "$REPO/tools/android/launch.sh" "$tmp/ln.env" "$tmp/no-such" >/dev/null 2>&1 || rc=$?
    (( rc == 1 )) || fail "a missing ARGSFILE gave exit $rc, not 1"
    rm -f "$tmp/ln/awake"; : > "$tmp/ln/calls.log"
    rc=0; FAKE_NOWAKE=1 zsh "$REPO/tools/android/launch.sh" "$tmp/ln.env" >/dev/null 2>&1 || rc=$?
    (( rc == 2 )) || fail "a tablet that stays asleep gave exit $rc, not 2"
    ! grep -q 'am start' "$tmp/ln/calls.log" || fail "the game was started on a sleeping tablet"
    rm -f "$tmp/ln/awake"; FAKE_KG=true; rc=0; zsh "$REPO/tools/android/launch.sh" "$tmp/ln.env" >/dev/null 2>&1 || rc=$?
    (( rc == 2 )) || fail "a keyguard that stays up gave exit $rc, not 2"
    print "launch.sh ARGSFILE: pushed and read back, deleted when not given; every test run muted (GTA2_TEST_SOUND=1 keeps sound); the other recomp games force-stopped first (never Punisher or the toolchain); no start on a sleeping or locked tablet"
)

# session.sh against the fake adb: the cleanup read-back, the fail-closed preflight and the exit hook.
# run_session SCRIPT: a fresh zsh with env.sh and session.sh sourced, a lock and an evidence folder of
# its own; the script's lines run after session_open's arguments are known. Prints its stdout.
(
    fake_adb_bin "$tmp/ss"
    mkdir -p "$tmp/ss/dev/gta2/game" "$tmp/ss/repo"
    : > "$tmp/ss/dev/gta2/game/gta2.exe"
    export FAKE_DEV=$tmp/ss/dev PATH=$tmp/ss/bin:$PATH GTA2_DEVICE_LOCK=$tmp/ss.lock FAKE_WAKE=Asleep FAKE_TOP= FAKE_KG=false
    fail() { print -r -- "session: FAIL, $*" >&2; exit 1 }
    run_session() {
        : > "$tmp/ss/calls.log"
        print -l A=1 > "$tmp_env"
        zsh -f -c 'source "$1/tools/android/env.sh"; source "$1/tools/android/session.sh"; REPO=$2; '"$1" \
            zsh "$REPO" "$tmp/ss/repo" 2>>"$tmp/ss/err.txt"
    }
    export tmp_env=$tmp/ss/env.txt
    stopped() { grep -q 'files/pad.tmp' "$tmp/ss/calls.log" }   # only stop.sh removes pad.tmp

    # (a) The cleanup read-back: an rm that removes nothing must end in "<WORD> FAIL: cleanup", exit 1;
    # the same run with a working rm must not.
    out=$(FAKE_KEEP=1 run_session 'session_open TST tst; session_launch $tmp_env; session_pull; session_finish movie' 2>/dev/null) && fail "(a) a run whose cleanup failed exited 0"
    [[ ${out##*$'\n'} == "TST FAIL: cleanup (test files may remain on the tablet)" ]] || fail "(a) last line is '${out##*$'\n'}'"
    rc=0; out=$(run_session 'session_open TST tst; session_launch $tmp_env; session_pull; session_finish movie' 2>/dev/null) || rc=$?
    (( rc == 1 )) && [[ ${out##*$'\n'} != *cleanup* ]] || fail "(a) control: a clean cleanup gave exit $rc, last line '${out##*$'\n'}'"
    [[ ! -d $GTA2_DEVICE_LOCK ]] || fail "(a) the lock is still held after the run"

    # (b) A preflight that says nothing, or fails with no line of its own, is exit 2 "device unavailable";
    # its own exit-2 line keeps its meaning, with the script's word.
    rc=0; out=$(run_session 'tablet_preflight() { return 3 }; session_open TST tst' 2>/dev/null) || rc=$?
    (( rc == 2 )) && [[ $out == "TST FAIL: device unavailable (the preflight gave no answer: 'nothing')" ]] || fail "(b) silent preflight: exit $rc, '$out'"
    rc=0; out=$(run_session 'tablet_preflight() { print -r -- "SMOKE FAIL: device locked (unlock the tablet)"; return 2 }; session_open TST tst' 2>/dev/null) || rc=$?
    (( rc == 2 )) && [[ $out == "TST FAIL: device locked (unlock the tablet)" ]] || fail "(b) locked: exit $rc, '$out'"
    [[ ! -d $GTA2_DEVICE_LOCK ]] || fail "(b) the lock is still held after a refused run"

    # (c) The exit hook: on `cannot` and on a TERM sent to the script itself, the app is stopped (stop.sh
    # ran: it alone removes pad.tmp) and the lock is given back.
    rc=0; out=$(run_session 'session_open TST tst; session_launch $tmp_env; cannot "TST FAIL: test"' 2>/dev/null) || rc=$?
    (( rc == 2 )) && [[ $out == "TST FAIL: test" ]] || fail "(c) cannot: exit $rc, '$out'"
    stopped || fail "(c) cannot did not stop the app"
    [[ ! -d $GTA2_DEVICE_LOCK ]] || fail "(c) cannot left the lock held"
    rc=0; out=$(run_session 'session_open TST tst; session_launch $tmp_env; kill -TERM $$; sleep 2; print reached' 2>/dev/null) || rc=$?
    (( rc == 130 )) && [[ $out != *reached* ]] || fail "(c) TERM: exit $rc, '$out'"
    stopped || fail "(c) TERM did not stop the app"
    [[ ! -d $GTA2_DEVICE_LOCK ]] || fail "(c) TERM left the lock held"
    # No launch, no stop: the hook only stops an app this run started.
    rc=0; out=$(run_session 'session_open TST tst; cannot "TST FAIL: early"' 2>/dev/null) || rc=$?
    ! stopped && [[ ! -d $GTA2_DEVICE_LOCK ]] || fail "(c) a run that never launched stopped the app or kept the lock"
    # (d) A uinput pad still running when the run ends early is ended by the exit hook: the device is gone.
    rc=0; out=$(run_session 'session_open TST tst; uinput_bg u.txt 60; for i in {1..40}; do [[ -e $FAKE_DEV/../ui.on ]] && break; sleep 0.25; done; cannot "TST FAIL: early"' 2>/dev/null) || rc=$?
    (( rc == 2 )) && [[ ! -e $FAKE_DEV/../ui.on && ! -d $GTA2_DEVICE_LOCK ]] || fail "(d) uinput pad: exit $rc, device left: $([[ -e $FAKE_DEV/../ui.on ]] && echo yes || echo no)"
    print "session.sh: cleanup failure is FAIL: cleanup; a silent preflight is exit 2; cannot and TERM stop the app and free the lock; a running uinput pad is ended"
)

# scenario.sh against the fake adb: the owner's ini (res=1168x730 fps=60) is saved, a test copy with
# res=1752x1095 fps=30 goes on, and the owner's comes back byte for byte however the run ends: (a) `cannot`
# after the test ini went on (no shots folder), exit 2; (b) a TERM to the script during its launch, exit
# 130, the app stopped; (c) the whole normal path with a launch that starts no process, exit 1 naming the
# launch, the renderer, the missing ticks and the shots (none of the 5 in tick_shots). Each time the lock
# is given back.
(
    fake_adb_bin "$tmp/sc"
    mkdir -p "$tmp/sc/dev/gta2/game"
    : > "$tmp/sc/dev/gta2/game/gta2.exe"
    print -l '[present]' 'scale=integer' '[game]' 'res=1168x730' 'widescreen=1' 'fps=60' '[sound]' 'mute=0' > "$tmp/sc/owner.ini"
    export FAKE_DEV=$tmp/sc/dev PATH=$tmp/sc/bin:$PATH GTA2_DEVICE_LOCK=$tmp/sc.lock FAKE_WAKE=Asleep FAKE_TOP= FAKE_KG=false
    fail() { print -r -- "scenario: FAIL, $*" >&2; exit 1 }
    prepare() { cp "$tmp/sc/owner.ini" "$FAKE_DEV/gta2/gta2-android.ini"; : > "$tmp/sc/calls.log"; rm -rf "$tmp/sc/out" }
    SCEN=("$REPO/tools/android/scenario.sh" replay-walk --mode vulkan "$tmp/sc/out" --fps 30)
    back() {   # the owner's ini back on the fake tablet, after a test ini was pushed; the lock free
        grep -q 'cat > files/gta2/gta2-android.ini.tmp' "$tmp/sc/calls.log" || fail "($1) no test ini was pushed"
        cmp -s "$FAKE_DEV/gta2/gta2-android.ini" "$tmp/sc/owner.ini" || fail "($1) the owner's ini is not back: $(<$FAKE_DEV/gta2/gta2-android.ini)"
        [[ ! -d $GTA2_DEVICE_LOCK ]] || fail "($1) the lock is still held"
    }

    prepare
    rc=0; out=$(FAKE_NO_SHOTS=1 zsh $SCEN 2>/dev/null) || rc=$?
    (( rc == 2 )) && [[ $out == "SCENARIO FAIL: device unavailable (files/gta2/shots could not be emptied)" ]] || fail "(a) exit $rc, '$out'"
    back a
    cmp -s "$tmp/sc/out/ini-saved.ini" "$tmp/sc/owner.ini" || fail "(a) ini-saved.ini is not the owner's ini"
    diff "$tmp/sc/owner.ini" "$tmp/sc/out/ini-test.ini" | grep -c '^>' | grep -qx 2 && grep -qx 'res=1752x1095' "$tmp/sc/out/ini-test.ini" \
        && grep -qx 'fps=30' "$tmp/sc/out/ini-test.ini" || fail "(a) ini-test.ini is not the owner's with res=1752x1095 fps=30"

    prepare
    FAKE_NOPROC=1 zsh $SCEN > "$tmp/sc/b.out" 2>/dev/null &
    spid=$!
    for i in {1..100}; do [[ -f $FAKE_DEV/env.txt ]] && break; sleep 0.1; done
    [[ -f $FAKE_DEV/env.txt ]] || fail "(b) the launch never pushed env.txt"
    kill -TERM $spid
    rc=0; wait $spid || rc=$?
    (( rc == 130 )) || fail "(b) TERM: exit $rc"
    back b
    grep -q 'files/pad.tmp' "$tmp/sc/calls.log" && [[ ! -f $FAKE_DEV/env.txt ]] || fail "(b) TERM did not stop the app (stop.sh)"

    prepare
    rc=0; out=$(FAKE_NOPROC=1 zsh $SCEN 2>/dev/null) || rc=$?
    (( rc == 1 )) && [[ $out == "scenario replay-walk vulkan: 0 ticks, 0 shots" ]] || fail "(c) exit $rc, '$out'"
    back c
    grep -q '^SCENARIO FAIL: launch, renderer FAIL (.*), no tick logged, shots (0 pulled, 5 in tick_shots: 30,100,160,230,280)$' "$tmp/sc/out/result.txt" || fail "(c) result.txt: $(<$tmp/sc/out/result.txt)"
    grep -qx 'GTA_KEYS=15:enter,20:enter' "$tmp/sc/out/env.txt" && grep -qx 'GTA2_TICK_SHOTS=30,100,160,230,280' "$tmp/sc/out/env.txt" \
        && ! grep -q 'GTA2_SOFTWARE_D3D' "$tmp/sc/out/env.txt" || fail "(c) env.txt: $(<$tmp/sc/out/env.txt)"
    print "scenario.sh: the owner's ini back byte for byte after cannot, TERM and a failed run; the lock given back"
)

(cd "$REPO" && python3 -I tools/android/check_sources.py)

# The smoke test's judge (tools/android/smoke_check.py) against built evidence folders.
python3 -I "$REPO/tests/android/smoke_check_test.py"

# The shaders, through the chain cmake/Gta2Android.cmake's gta2_android_spirv runs on each line.
(
    setopt extendedglob
    n=0
    typeset -A seen
    for list in "$REPO/src/android/shaders/shaders.txt" "$REPO/tests/android/shaders/shaders.txt"; do
        [[ -f $list ]] || { print -r -- "shaders: FAIL, no $list" >&2; exit 1 }
        while IFS= read -r line || [[ -n $line ]]; do
            words=(${=${line%%\#*}})
            (( $#words )) || continue
            name=$words[1] stage=${words[2]:-} file=${words[3]:-}
            if (( $#words < 3 )) || [[ $stage != (vert|frag|comp) || $name != [A-Za-z_][A-Za-z0-9_]# ]]; then
                print -r -- "shaders: FAIL, $list: '$line' is not <name> <vert|frag|comp> <file> [-DNAME=VALUE ...]" >&2
                exit 1
            fi
            for d in ${words[4,-1]}; do
                [[ $d == -D[A-Za-z_][A-Za-z0-9_]#(=*|) ]] || { print -r -- "shaders: FAIL, $list: '$d' is not -DNAME=VALUE" >&2; exit 1 }
            done
            [[ -z ${seen[$name]:-} ]] || { print -r -- "shaders: FAIL, $name is listed twice" >&2; exit 1 }
            seen[$name]=1
            src=${list:h}/$file o=$tmp/spv-$name
            glslangValidator --target-env vulkan1.3 -S $stage ${words[4,-1]} -o $o.spv "$src" > $o.txt 2>&1 \
                && spirv-opt -O $o.spv -o $o.opt.spv >> $o.txt 2>&1 \
                && spirv-val --target-env vulkan1.3 $o.opt.spv >> $o.txt 2>&1 \
                && python3 -I "$REPO/tools/android/spv_embed.py" $o.opt.spv $name $o.spv.h >> $o.txt 2>&1 \
                || { cat $o.txt >&2; print -r -- "shaders: FAIL, $name ($src)" >&2; exit 1 }
            (( ++n ))
        done < "$list"
    done
    print "shaders: $n compiled, optimised and valid"
)

# spv_embed.py: a known 20-byte SPIR-V-looking file comes back word for word from its header, with its
# size; a 6-byte file and a file with a wrong magic are refused (exit 1).
(
    fail() { print -r -- "spv_embed: FAIL, $*" >&2; exit 1 }
    embed() { python3 -I "$REPO/tools/android/spv_embed.py" "$@" }
    printf '\x03\x02\x23\x07\x00\x00\x01\x00\x0b\x00\x08\x00\x2a\x00\x00\x00\xef\xbe\xad\xde' > $tmp/e20.spv
    embed $tmp/e20.spv known $tmp/known.spv.h || fail "the 20-byte file was refused"
    cat > $tmp/known.c <<'C'
#include <stdio.h>
#include "known.spv.h"
int main(void) {
    static const uint32_t want[] = { 0x07230203u, 0x00010000u, 0x0008000bu, 0x0000002au, 0xdeadbeefu };
    if (sizeof gta2_spv_known != 20 || gta2_spv_known_size != 20) { printf("size %zu %d\n", sizeof gta2_spv_known, (int)gta2_spv_known_size); return 1; }
    for (int i = 0; i < 5; i++) if (gta2_spv_known[i] != want[i]) { printf("word %d: %08x\n", i, gta2_spv_known[i]); return 1; }
    return 0;
}
C
    cc -std=c17 -Wall -Wextra -Werror -I $tmp $tmp/known.c -o $tmp/known || fail "the header does not compile"
    $tmp/known || fail "the words read back differ"
    printf '\x03\x02\x23\x07\x00\x00' > $tmp/e6.spv
    rc=0; embed $tmp/e6.spv six $tmp/six.spv.h 2>/dev/null || rc=$?
    (( rc == 1 )) || fail "a 6-byte file gave exit $rc, not 1"
    [[ ! -e $tmp/six.spv.h ]] || fail "a 6-byte file left a header"
    printf '\x07\x23\x02\x03\x00\x00\x01\x00' > $tmp/magic.spv
    rc=0; embed $tmp/magic.spv magic $tmp/magic.spv.h 2>/dev/null || rc=$?
    (( rc == 1 )) || fail "a wrong magic gave exit $rc, not 1"
    [[ ! -e $tmp/magic.spv.h ]] || fail "a wrong magic left a header"
    print "spv_embed: ok"
)

# The bink layout: cmake/Gta2Android.cmake's staging of bink.c, by hand, then a syntax-only compile
# with HLE_WITH_FFMPEG, where the patch's _Static_assert checks GTA2's Bink 1.x offsets.
(
    sha=6318c61bce48b97140322165c6ba157dbb05e930ed8404965bf1c8885e36625c
    fail() { print -r -- "bink layout: FAIL, $*" >&2; exit 1 }
    mkdir "$tmp/bink"
    cp "$PCRECOMP/runtime/win32hle/bink.c" "$tmp/bink/bink.c"
    got=$(shasum -a 256 "$tmp/bink/bink.c" | awk '{print $1}')
    [[ $got == $sha ]] || fail "$PCRECOMP/runtime/win32hle/bink.c has SHA-256 $got, not the audited $sha"
    diff=$REPO/src/android/hle-patches/bink-gta2-layout.patch
    [[ -f $diff ]] || fail "no $diff"
    (cd "$tmp/bink" && patch -s -F 0 -p1 -i "$diff") || fail "the patch does not apply with no fuzz"
    cflags=$(pkg-config --cflags libavformat libavcodec libswresample) || fail "pkg-config has no ffmpeg"
    cc -std=c17 -fsyntax-only -DHLE_WITH_FFMPEG ${=cflags} -I "$PCRECOMP/runtime/win32hle" \
        -I "$PCRECOMP/runtime/recomp32" "$tmp/bink/bink.c" || fail "the patched bink.c does not compile"
    print "bink layout: GTA2's Bink 1.x fields (Frames 0x10, FrameNum 0x14), the patch applies with no fuzz"
)

# The parity judge (tools/android/parity_check.py) against session folders made here.
python3 -I "$REPO/tests/android/parity_check_test.py"

# The Vulkan 3D view calls the shared helpers the Mac's Metal view calls.
python3 -I "$REPO/tests/android/view3d_shared_test.py"

# The 51 Mac GPU symbols: the checker against listings made here, then the last build's objects.
python3 -I "$REPO/tests/android/check_gpu_symbols_test.py"
if [[ -f $GTA2_ANDROID_BUILD/CMakeFiles/gta2_android.dir/src/android/gta2_android_nogpu.c.o ]]; then
    NM=$NDK_BIN/llvm-nm python3 -I "$REPO/tools/android/check_gpu_symbols.py" "$GTA2_ANDROID_BUILD"
else
    print "gpu symbols: no build in $GTA2_ANDROID_BUILD yet, the last build not checked (tools/android/build.sh checks each)"
fi
