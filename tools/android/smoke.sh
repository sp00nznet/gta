#!/bin/zsh
# GTA2 on Android (docs/android.md): the smoke test, from boot to walking, on
# the owner's tablet. One command:
#   zsh tools/android/smoke.sh [--env FILE] [--expect software|memory|vulkan|fallback]
# --env FILE: its lines are appended to the run's env file (a test's
# variables, e.g. GTA2_SOFTWARE_D3D=1). --expect: the renderer gta2.log must
# show (smoke_check.py's check renderer), written to expect.txt; the default
# is memory (stage 2a: Direct3D drawn by Vulkan, frames through memory).
# Evidence goes to work/android/smoke-<YYYYmmdd-HHMMSS>/, judged there by
# tools/android/smoke_check.py into result.txt. Progress goes to stderr (and
# run.txt); stdout gets result.txt's last line only. Exit 0 on SMOKE PASS, 1
# on SMOKE FAIL, 2 when the smoke could not run: the device unavailable or
# locked, the tablet in use by its owner, the device lock held elsewhere, or
# the app or its game files not on the tablet.
#
# The scaffolding (lock, traps, preflight, launch, pull, cleanup read-back) is tools/android/session.sh,
# shared with stage1.sh.
# 1. Preflight, holding env.sh's device_lock for the whole run (released by
#    the exit hook): env.sh's tablet_preflight. The tablet must be asleep or
#    dozing, or show this app or the launcher; another app in front of an
#    awake tablet is its owner using it: waited for up to 9 minutes, never
#    closed. Then KEYCODE_WAKEUP and wm dismiss-keyguard (KEYCODE_MENU after
#    it, which dismisses a keyguard without a PIN on this tablet); a keyguard
#    still showing ends the smoke with its locked line, exit 2, not a game
#    FAIL. Then the app and its game files must be on the tablet.
# 2. Start: an env file (state log, test pad, HLE_PRESENTTRACE=1, HLE_VKSTATS=1,
#    then --env's lines), the old
#    state log deleted, launch.sh (which goes HOME first). From here on the
#    exit hook runs stop.sh, which deletes files/env.txt, files/pad.txt and
#    files/pad.tmp and needs no lock.
# 3. Frontend (<= 120 s); the intro waits for a press: pad A, then
#    frontend.png at the menu.
# 4. pad A every 5 s until in game (<= 8 presses), 3 s, game.png.
# 5. Walk: the stick up for 10 s; walk.png and dumpsys audio at 5 s; the log's
#    line counts at its start and end in walk_lines.txt.
# 6. Esc by key.sh, the quit prompt (<= 8 s), quit.png.
# 7. Pull the log, the app's pid (alive.txt), the state, logcat of the app's pid, its uid and the ini;
#    stop.sh; then env.txt and pad.txt must be gone from the tablet (else SMOKE FAIL: cleanup, exit 1); the verdict. A missed wait goes straight to 7, so a failure
#    still leaves its evidence.
set -u
setopt pipefail
source "${0:A:h}/env.sh"
source "${0:A:h}/session.sh"

usage() { print -u2 "usage: smoke.sh [--env FILE] [--expect software|memory|vulkan|fallback]"; exit 2 }
env_extra= expect=memory
while (( $# )); do
    case $1 in
    --env) (( $# >= 2 )) || usage; env_extra=${2:A}; shift 2 ;;
    --expect) (( $# >= 2 )) || usage; expect=$2; shift 2 ;;
    *) usage ;;
    esac
done
[[ $expect == (software|memory|vulkan|fallback) ]] || usage
[[ -z $env_extra || -f $env_extra ]] || { print -u2 "smoke: no env file $env_extra"; exit 2 }

# --- 1. Preflight (session.sh: the lock, the traps, env.sh's tablet_preflight, the app and its files) ---
session_open SMOKE smoke
print -r -- "$expect" > "$D/expect.txt"

# --- 2. Start ---
print -l 'GTA2_STATE_LOG=@FILES@/gta2/state.jsonl' 'GTA2_PAD_FILE=@FILES@/pad.txt' 'HLE_PRESENTTRACE=1' 'HLE_VKSTATS=1' \
    > "$D/env.txt"
[[ -n $env_extra ]] && cat "$env_extra" >> "$D/env.txt"
say "expect: $expect; env: $(grep -v '^[[:space:]]*#' "$D/env.txt" | tr '\n' ' ')"
session_launch "$D/env.txt"

log_lines() { $ADB shell run-as $PKG wc -l files/log/gta2-last.log </dev/null | tr -d '\r' | awk '{print $1}' }

play() {
    [[ -n $pid ]] || return 1
    # --- 3. Frontend; the intro has no picture and waits for a press ---
    wait_state frontend 120 || return 1
    pad a 250 || return 1
    sleep 5
    shot frontend.png || return 1
    # --- 4. Into the game ---
    local presses=0
    while ! check state "$D/state.jsonl" game; do
        (( presses < 8 )) || { say "state: no game after 8 presses of A"; return 1 }
        pad a 250 || return 1
        (( ++presses ))
        sleep 5
        pull_state
    done
    say "state: game after $presses presses of A"
    sleep 3
    shot game.png || return 1
    # --- 5. Walk ---
    local first t0 states_first
    first=$(log_lines)
    pull_state
    states_first=$(check count "$D/state.jsonl")
    [[ $first == <-> ]] || { say "the log's line count: '$first'"; return 1 }
    t0=$EPOCHREALTIME
    pad up 10000 || return 1
    sleep_until $t0 5
    shot walk.png
    $ADB shell dumpsys audio </dev/null > "$D/audio.txt" 2>&1
    sleep_until $t0 10.5
    print -r -- "$first $(log_lines)" > "$D/walk_lines.txt"
    pull_state
    print -r -- "$states_first $(check count "$D/state.jsonl")" > "$D/walk_states.txt"
    say "walk: log lines $(<"$D/walk_lines.txt")"
    # --- 6. Keyboard ---
    key esc || return 1
    local i
    for (( i = 1; i <= 8; i++ )); do
        sleep 1
        pull_state
        check state "$D/state.jsonl" quit && break
    done
    (( i <= 8 )) && say "state: quit after ~$i s" || say "state: no quit in 8 s"
    shot quit.png
}
play || say "a step missed: straight to the pull and the verdict"

# --- 7. Pull and judge ---
session_pull
$ADB exec-out run-as $PKG cat files/gta2/gta2-android.ini </dev/null > "$D/ini.txt" 2>>"$D/run.txt"
session_finish verdict
