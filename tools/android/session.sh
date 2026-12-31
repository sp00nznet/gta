# GTA2 on Android (docs/android.md): the device-session scaffolding that
# smoke.sh and stage1.sh share. Sourced after env.sh, never run:
#   source "${0:A:h}/env.sh"; source "${0:A:h}/session.sh"
# A script (word SMOKE, mode smoke) is:
#   session_open SMOKE smoke      lock, traps, preflight, app and data on the tablet
#   session_launch ENVFILE [ARGSFILE]
#   wait_state page=8 60 ...      the steps; shot, key, pad, finger, uinput_bg, check, pull_state
#   session_pull                  the evidence that every verdict needs
#   stop_app; session_finish verdict|movie     the judge, the cleanup read-back, the exit
# Exit codes: 0 PASS, 1 FAIL, 2 the run could not happen (cannot).
# The preflight is env.sh's tablet_preflight, the one copy: this file only
# puts the script's own word in front of its exit-2 lines (SMOKE FAIL: ...).
TOOLS=${${(%):-%x}:A:h}
zmodload zsh/datetime

# session_open WORD MODE [DIR]: D=DIR (default $REPO/work/android/<MODE>-<ts>), say, cannot, then the device lock (held to
# the end, given back by the exit hook), the hooks that stop the app and give the lock back on any exit
# (zshexit, not an EXIT trap: zsh runs an EXIT trap set inside a function when that function returns),
# the preflight, and the checks that the app and the game files are on the tablet.
session_open() {
    SESSION_WORD=$1 SESSION_MODE=$2
    D=${3:-$REPO/work/android/$2-$(date +%Y%m%d-%H%M%S)}
    mkdir -p "$D" || { print -u2 "$2: cannot make $D"; exit 2 }
    started=0 stopped=0 pid=
    session_bg=()
    say "$2: evidence in $D"
    device_lock "android s1 $2" || cannot "$1 FAIL: device busy (the device lock $GTA2_DEVICE_LOCK stayed held)"
    zshexit_functions+=(session_cleanup)
    trap 'exit 130' INT TERM HUP

    local pf
    pf=$(tablet_preflight 2> >(tee -a "$D/run.txt" >&2))
    case $? in
    0) ;;
    # M23: fail closed. Whatever the preflight said, anything but its own exit-2 line is no answer.
    *) [[ $pf == "SMOKE FAIL: "* ]] || pf="SMOKE FAIL: device unavailable (the preflight gave no answer: '${pf:-nothing}')"
       cannot "$1${pf#SMOKE}" ;;
    esac
    [[ $($ADB shell pm path $PKG </dev/null 2>&1) == *package:* ]] \
        || cannot "$1 FAIL: not set up ($PKG is not installed: tools/android/package_apk.sh)"
    tablet_test -f files/gta2/game/gta2.exe
    case $? in
    0) ;;
    1) cannot "$1 FAIL: not set up (no files/gta2/game/gta2.exe on the tablet: tools/android/push_data.sh)" ;;
    *) cannot "$1 FAIL: device unavailable (cannot tell whether files/gta2/game/gta2.exe is on the tablet)" ;;
    esac
}

# Progress to stderr and run.txt. D exists once session_open has made it (say is first used there).
say() { print -r -- "$(date +%H:%M:%S) $*" | tee -a "$D/run.txt" >&2 }
# The run could not happen: the line is result.txt's last, and stdout's. Exit 2.
cannot() { print -r -- "$1" > "$D/result.txt"; say "$1"; print -r -- "$1"; exit 2 }

# stop.sh (it needs no lock), once, only after a launch; then the state log is deleted and files/ listed.
stop_app() {
    if (( started && ! stopped )); then
        stopped=1
        zsh "$TOOLS/stop.sh" >> "$D/run.txt" 2>&1 || say "stop.sh failed (see run.txt)"
        $ADB shell run-as $PKG rm -f files/gta2/state.jsonl </dev/null >/dev/null 2>&1
        say "files/ after the stop: $($ADB shell run-as $PKG ls files </dev/null 2>&1 | tr -s '\r\n' ' ')"
    fi
}
# The exit hook: stop the app if this run launched it and nothing stopped it yet, then give the lock back.
# It calls no function of ours: when `exit` is called from inside a function (cannot, the traps), zsh keeps
# unwinding as each function the hook calls returns, so a second command after one such call never ran
# (the lock stayed held). Only builtins and programs here; device_unlock's test is written out.
session_cleanup() {
    local owner p
    # Background helpers (uinput_pad.sh) first: TERM makes each end its device and check it is gone.
    for p in $session_bg; do kill -TERM $p 2>/dev/null && wait $p 2>/dev/null; done
    if (( started && ! stopped )); then
        stopped=1
        zsh "$TOOLS/stop.sh" >> "$D/run.txt" 2>&1
        $ADB shell run-as $PKG rm -f files/gta2/state.jsonl </dev/null >/dev/null 2>&1
    fi
    owner=$(cat "$GTA2_DEVICE_LOCK/owner" 2>/dev/null)
    if [[ $owner == "$GTA2_LOCK_TAG "*" pid $$" ]]; then       # device_unlock, written out
        [[ -n $GTA2_LOCK_HB ]] && kill $GTA2_LOCK_HB 2>/dev/null
        $ADB shell am force-stop $PKG </dev/null >/dev/null 2>&1
        $ADB shell input keyevent KEYCODE_HOME </dev/null >/dev/null 2>&1
        rm -rf "$GTA2_DEVICE_LOCK"
    fi
}

check() { python3 -I "$TOOLS/smoke_check.py" "$@" }
pull_state() { $ADB exec-out run-as $PKG cat files/gta2/state.jsonl </dev/null > "$D/state.jsonl" 2>/dev/null || true }
# wait_state ARG SECONDS: the state log, pulled every 2 s, until an entry matches ARG (frontend, game,
# quit or page=N). Returns 0 at once on a match, 1 after SECONDS.
wait_state() {
    local i
    for (( i = 0; i <= $2; i += 2 )); do
        pull_state
        check state "$D/state.jsonl" $1 && { say "state: $1 after ~${i} s"; return 0 }
        sleep 2
    done
    say "state: no $1 in $2 s"
    return 1
}
pad() { zsh "$TOOLS/pad.sh" "$@" 2>&1 | tee -a "$D/run.txt" >&2 }
key() { zsh "$TOOLS/key.sh" "$@" 2>&1 | tee -a "$D/run.txt" >&2 }
shot() { zsh "$TOOLS/shot.sh" "$D/$1" 2>&1 | tee -a "$D/run.txt" >&2 }
# finger ARGS: tools/android/touch.sh on the overlay's controls (touch is a command's name, hence finger).
finger() { zsh "$TOOLS/touch.sh" "$@" 2>&1 | tee -a "$D/run.txt" >&2 }
# uinput_bg OUT SECONDS [A_AT_S]: tools/android/uinput_pad.sh in the background, its output in D/OUT; its pid in
# upid and in session_bg, which the exit hook ends (TERM: the device removed and checked gone) if the run ends early.
uinput_bg() {
    uout=$1; shift
    zsh "$TOOLS/uinput_pad.sh" "$@" > "$D/$uout" 2>&1 &
    upid=$!
    session_bg+=($upid)
    say "uinput_pad.sh $* started (pid $upid, output in $uout)"
}
# uinput_wait: waits for the last uinput_bg's script; its output goes into run.txt. Returns its exit code.
uinput_wait() {
    local rc=0
    wait $upid || rc=$?
    session_bg=(${session_bg:#$upid})
    cat "$D/$uout" >> "$D/run.txt"
    say "uinput_pad.sh (pid $upid) ended with exit $rc: $(tail -1 "$D/$uout")"
    return $rc
}
# sleep_until T0 SECS: sleeps until SECS after $EPOCHREALTIME T0 (not at all when that is past).
sleep_until() { local left=$(( $2 - (EPOCHREALTIME - $1) )); (( left > 0 )) && sleep $left; return 0 }

# session_launch ENVFILE [ARGSFILE]: the old state log deleted, then launch.sh (HOME first, then a fresh
# start). Sets started=1 (the exit hook then stops the app) and pid. Returns 1 when no pid came back.
session_launch() {
    local out
    $ADB shell run-as $PKG rm -f files/gta2/state.jsonl </dev/null
    started=1
    out=$(zsh "$TOOLS/launch.sh" "$@" 2>&1)
    print -r -- "$out" >> "$D/run.txt"
    [[ $out =~ 'launched pid ([0-9]+)' ]] && pid=$match[1]
    if [[ -n $pid ]]; then say "launch: pid $pid"; return 0; fi
    say "launch: failed (see run.txt)"
    return 1
}

# session_pull: the state log; alive.txt ("LAUNCHPID NOWPID": pidof just before our own stop); gta2.log;
# logcat.txt of the app's pid; uid.txt.
session_pull() {
    pull_state
    print -r -- "${pid} $($ADB shell pidof $PKG </dev/null 2>/dev/null | tr -d '\r' | awk '{print $1}')" > "$D/alive.txt"
    zsh "$TOOLS/log.sh" > "$D/gta2.log" 2>>"$D/run.txt" || say "log.sh failed"
    [[ -n $pid ]] && $ADB logcat -d --pid=$pid </dev/null > "$D/logcat.txt" 2>>"$D/run.txt"
    $ADB shell cmd package list packages -U $PKG </dev/null | tr -d '\r' > "$D/uid.txt"
    return 0
}

# dismiss_keyguard: KEYCODE_WAKEUP and the keyguard sequence (env.sh's tablet_wake). 0 when no keyguard
# shows; else this script's "<WORD> FAIL: device locked|unavailable (...)" line on stdout, return 2.
dismiss_keyguard() {
    local line
    line=$(tablet_wake 2> >(tee -a "$D/run.txt" >&2))
    local rc=$?
    (( rc == 0 )) || print -r -- "${SESSION_WORD}${line#SMOKE}"
    return $rc
}

# session_finish JUDGE: stops the app, judges D with smoke_check.py JUDGE (verdict or movie) into
# result.txt, reads back that no test file stays on the tablet (a failed cleanup is "<WORD> FAIL: cleanup",
# exit 1, whatever the verdict), prints result.txt's last line and exits 0 or 1.
session_finish() {
    local rc w=$SESSION_WORD
    stop_app
    check $1 "$D" > "$D/result.txt"
    rc=$?
    # The cleanup must have worked: a test variable left on the tablet reaches the owner's next launch.
    if ! test_vars_gone 2>>"$D/run.txt"; then
        print -r -- "check cleanup: FAIL (files/env.txt, args.txt, pad.txt or pad.tmp may still be on the tablet: run tools/android/stop.sh)" >> "$D/result.txt"
        print -r -- "$w FAIL: cleanup (test files may remain on the tablet)" >> "$D/result.txt"
        rc=1
    fi
    if (( rc > 1 )); then
        print -r -- "$w FAIL: smoke_check.py $1 ended with exit $rc" >> "$D/result.txt"
        rc=1
    fi
    cat "$D/result.txt" >> "$D/run.txt"
    grep -v "^$w " "$D/result.txt" >&2
    tail -1 "$D/result.txt"
    exit $rc
}
