#!/bin/zsh
# GTA2 on Android (docs/android.md), stage 2: one audit scenario of
# config/gta2-audit-scenarios.json on the owner's tablet, its world ticks
# logged and its frames captured at listed ticks, in the folder layout
# tools/compare_gta2_replay.py reads, for tools/android/parity_check.py:
#   zsh tools/android/scenario.sh NAME --mode software|vulkan|readback OUTDIR
#       [--fps 30|60] [--res WxH] [--seconds N] [--env FILE]
# NAME: a scenario with "keys" (the frontend, by the clock) and, for parity,
# "tick_keys" and "tick_shots" (by world tick: replay-walk, classic-driving).
# --mode: software (GTA2_SOFTWARE_D3D=1), vulkan (nothing: the default
# renderer) or readback (GTA2_PRESENT_READBACK=1). --res (default 1752x1095,
# the Mac runs' size, so frames compare at one size) and --fps go into a test
# copy of the game's ini for this run only (below). --seconds: the scenario's
# own by default. --env FILE: its lines are appended to the run's env file.
# OUTDIR must be new or empty; it gets:
#   ticks.log, presented/tickNNNNN.ppm   the comparison's two inputs
#   gta2.log, logcat.txt, state.jsonl, alive.txt, uid.txt, run.txt, env.txt
#   ini-saved.ini, ini-test.ini          the owner's ini as found, and this run's
#   drive_lines.txt                      "A B": gta2.log's line counts when ticks.log first showed
#                                        "car <n>" and when it next showed "car -" ("-" for never),
#                                        polled every 2 s (the driving window's frame rate)
#   result.txt                           the lines below, the last one also on stdout
# Exit 0 with "scenario <NAME> <mode>: <n> ticks, <k> shots". Exit 1 when no
# tick was logged, the shots pulled are not one for each tick_shots entry
# (parity_check.py checks which ticks, from env.txt's GTA2_TICK_SHOTS line),
# the renderer is not the mode's, the intro press missed its
# window, or the cleanup or the ini's restore failed. Exit 2 when the run could
# not happen (session.sh's preflight cases: the device unavailable or locked,
# the tablet in use, the lock held elsewhere, the app or its files missing).
#
# The session (the device lock, env.sh's tablet_preflight, launch, pull, stop and the cleanup read-back) is
# tools/android/session.sh's, as for smoke.sh. The order:
# 1. session_open; the owner's files/gta2/gta2-android.ini saved to ini-saved.ini. ini-test.ini is that
#    file with [game] res= (and fps=, with --fps) changed; when it differs it is pushed and read back, and
#    from then on the exit hook pushes ini-saved.ini back and compares it, whatever ends the run. The game
#    writes its ini only from the F10 menu, which no scenario opens.
# 2. The env: the state log, the test pad, HLE_PRESENTTRACE=1, HLE_VKSTATS=1, GTA_KEYS, GTA2_TICK_KEYS,
#    GTA2_TICK_SHOTS, GTA2_TICK_LOG=@FILES@/gta2/ticks.log, GTA_SHOTS=@FILES@/gta2/shots (emptied first),
#    the mode's variable, then --env's lines.
# 3. The intro (AN7): pad A once the state log shows the frontend, then the main menu (page 0) must show
#    before the scenario's keys start. A scenario's first key is its intro press: on the Mac, Enter at 4 s
#    ends the intro movie (the Mac's state log goes from page 8 to page 0 at it). Here the pad press takes
#    its place, so GTA_KEYS holds the scenario's other keys, each KEYS_LATER seconds later than the
#    scenario says (the frontend shows about 4 s after the launch, and the pad press comes after it):
#    the frontend sees the same three presses as on the Mac, in the same order, and none reaches the city.
# 4. Until seconds + 15 + KEYS_LATER after the launch: ticks.log pulled every 2 s for drive_lines.txt.
# 5. ticks.log and shots/tick*.ppm pulled (each checked against its size on the tablet), session_pull, the
#    app stopped, the ini restored and compared, ticks.log and shots/ deleted on the tablet, env.txt,
#    args.txt and the pad files checked gone, the renderer checked (smoke_check.py's renderer check:
#    software for software, memory or vulkan for the others).
set -u
setopt pipefail
source "${0:A:h}/env.sh"
source "${0:A:h}/session.sh"

KEYS_LATER=6
INI=files/gta2/gta2-android.ini

usage() { print -u2 "usage: scenario.sh NAME --mode software|vulkan|readback OUTDIR [--fps 30|60] [--res WxH] [--seconds N] [--env FILE]"; exit 2 }
(( $# >= 1 )) || usage
name=$1; shift
mode= outdir= fps= res=1752x1095 seconds= env_extra=
while (( $# )); do
    case $1 in
    --mode) (( $# >= 2 )) || usage; mode=$2; shift 2 ;;
    --fps) (( $# >= 2 )) || usage; fps=$2; shift 2 ;;
    --res) (( $# >= 2 )) || usage; res=$2; shift 2 ;;
    --seconds) (( $# >= 2 )) || usage; seconds=$2; shift 2 ;;
    --env) (( $# >= 2 )) || usage; env_extra=${2:A}; shift 2 ;;
    -*) usage ;;
    *) [[ -z $outdir ]] || usage; outdir=${1:A}; shift ;;
    esac
done
[[ $mode == (software|vulkan|readback) && -n $outdir ]] || usage
[[ -z $fps || $fps == (30|60) ]] || usage
[[ $res =~ '^[0-9]+x[0-9]+$' ]] && (( ${res%x*} >= 640 && ${res#*x} >= 480 )) || { print -u2 "scenario: --res $res is not WxH, at least 640x480"; exit 2 }
[[ -z $seconds || ( $seconds == <-> && seconds -ge 10 ) ]] || { print -u2 "scenario: --seconds $seconds is not a number of seconds, 10 or more"; exit 2 }
[[ -z $env_extra || -f $env_extra ]] || { print -u2 "scenario: no env file $env_extra"; exit 2 }
[[ ! -e $outdir || -z $(ls -A "$outdir" 2>/dev/null) ]] || { print -u2 "scenario: $outdir is not empty (evidence is never overwritten)"; exit 2 }

# The scenario's fields, one a line: seconds, GTA_KEYS (step 3: the keys after the intro press, each
# KEYS_LATER s later), the time of its first key, tick_keys, tick_shots, then "end".
fields=("${(@f)$(python3 -I - "$REPO/config/gta2-audit-scenarios.json" "$name" $KEYS_LATER <<'EOF'
import json, re, sys
path, name, later = sys.argv[1], sys.argv[2], float(sys.argv[3])
scenarios = json.load(open(path))
s = scenarios.get(name)
if s is None or not s.get("keys"):
    sys.exit("scenario: no scenario '%s' with keys in %s (there are: %s)" % (name, path, ", ".join(scenarios)))
items = s["keys"].split(",")
if not re.fullmatch(r"[0-9.]+:enter", items[0]):
    sys.exit("scenario: %s's first key '%s' is not Enter, its intro press" % (name, items[0]))
if len(items) < 2:
    sys.exit("scenario: %s has no key after its intro press" % name)
moved = []
for item in items[1:]:
    m = re.fullmatch(r"([0-9.]+):(.+)", item)
    if not m:
        sys.exit("scenario: %s's key '%s' has no time" % (name, item))
    moved.append((float(m[1]) + later, m[2]))
print(s.get("seconds", 45))
print(",".join("%g:%s" % m for m in moved))
print("%g" % moved[0][0])
print(s.get("tick_keys", ""))
print(s.get("tick_shots", ""))
print("end")
EOF
)}")
(( ${#fields} == 6 )) && [[ $fields[6] == end ]] || exit 2
[[ -n $seconds ]] || seconds=$fields[1]
gta_keys=$fields[2] keys_start=$fields[3] tick_keys=$fields[4] tick_shots=$fields[5]

mkdir -p "$outdir" || { print -u2 "scenario: cannot make $outdir"; exit 2 }

# --- 1. The session, and the owner's ini ---
started=0 stopped=0 ini_pushed=0 ini_back=0
session_open SCENARIO scenario "$outdir"
say "scenario $name, mode $mode, res $res${fps:+, fps $fps}, $seconds s; GTA_KEYS $gta_keys (the intro press by pad)"

# ini_restore [exit]: ini-saved.ini pushed back as the game's ini and read back (ini_back=1 when they match).
# Programs and builtins only, and session_cleanup last with "exit": the exit hook (session.sh's note: in
# an exit hook, nothing after a function call that returns runs).
ini_restore() {
    local i
    if (( ini_pushed && ! ini_back )); then
        for i in 1 2 3; do
            $ADB shell run-as $PKG sh -c "'cat > $INI.tmp && mv $INI.tmp $INI'" < "$D/ini-saved.ini" >/dev/null 2>&1
            if $ADB exec-out run-as $PKG cat $INI </dev/null 2>/dev/null | cmp -s - "$D/ini-saved.ini"; then
                ini_back=1
                print -r -- "$(date +%H:%M:%S) ini: the owner's ini is back (read back, the same bytes)" >> "$D/run.txt"
                break
            fi
        done
        (( ini_back )) || print -u2 -r -- "scenario: the owner's ini may not be back on the tablet: push $D/ini-saved.ini to $INI"
    fi
    [[ ${1:-} == exit ]] && session_cleanup
}
# The exit hook in session_cleanup's place: the app stopped first (as session_cleanup would), then the
# ini, then session_cleanup (the lock).
scenario_exit() {
    if (( started && ! stopped )); then
        stopped=1
        zsh "$TOOLS/stop.sh" >> "$D/run.txt" 2>&1
        $ADB shell run-as $PKG rm -f files/gta2/state.jsonl </dev/null >/dev/null 2>&1
    fi
    ini_restore exit
}
zshexit_functions[${zshexit_functions[(i)session_cleanup]}]=scenario_exit

tablet_test -f $INI
case $? in
0) ;;
1) cannot "SCENARIO FAIL: not set up (no $INI on the tablet: tools/android/push_data.sh)" ;;
*) cannot "SCENARIO FAIL: device unavailable (cannot tell whether $INI is on the tablet)" ;;
esac
$ADB exec-out run-as $PKG cat $INI </dev/null > "$D/ini-saved.ini" 2>>"$D/run.txt" && [[ -s $D/ini-saved.ini ]] \
    || cannot "SCENARIO FAIL: device unavailable ($INI could not be read)"
python3 -I - "$D/ini-saved.ini" "$D/ini-test.ini" "$res" "$fps" <<'EOF' || cannot "SCENARIO FAIL: the test ini could not be made"
import sys
src, dst, res, fps = sys.argv[1:]
text = open(src, newline="").read()
nl = "\r\n" if "\r\n" in text else "\n"
lines = text.split(nl)
want = {"res": res}
if fps:
    want["fps"] = fps
section, game_at, done = None, None, set()
for i, line in enumerate(lines):
    s = line.strip()
    if s.startswith("[") and s.endswith("]"):
        section = s[1:-1].strip().lower()
        if section == "game" and game_at is None:
            game_at = i
        continue
    key = s.split("=", 1)[0].strip().lower() if "=" in s else None
    if section == "game" and key in want:
        lines[i] = "%s=%s" % (key, want[key])
        done.add(key)
missing = ["%s=%s" % (k, v) for k, v in want.items() if k not in done]
if missing:
    if game_at is None:
        end = len(lines) - 1 if lines and lines[-1] == "" else len(lines)
        lines[end:end] = ["[game]"] + missing
    else:
        lines[game_at + 1:game_at + 1] = missing
open(dst, "w", newline="").write(nl.join(lines))
EOF
if ! cmp -s "$D/ini-saved.ini" "$D/ini-test.ini"; then
    ini_pushed=1
    $ADB shell run-as $PKG sh -c "'cat > $INI.tmp && mv $INI.tmp $INI'" < "$D/ini-test.ini" >/dev/null 2>>"$D/run.txt"
    $ADB exec-out run-as $PKG cat $INI </dev/null 2>/dev/null | cmp -s - "$D/ini-test.ini" \
        || cannot "SCENARIO FAIL: device unavailable (the test ini on the tablet is not ini-test.ini)"
    say "ini: the test ini is on the tablet ([game] res=$res${fps:+ fps=$fps}); the owner's comes back at the end"
else
    say "ini: the owner's ini already says res=$res${fps:+ fps=$fps}; left as it is"
fi

# --- 2. The env, and an empty shots folder ---
print -l 'GTA2_STATE_LOG=@FILES@/gta2/state.jsonl' 'GTA2_PAD_FILE=@FILES@/pad.txt' 'HLE_PRESENTTRACE=1' 'HLE_VKSTATS=1' \
    "GTA_KEYS=$gta_keys" 'GTA2_TICK_LOG=@FILES@/gta2/ticks.log' 'GTA_SHOTS=@FILES@/gta2/shots' > "$D/env.txt"
[[ -n $tick_keys ]] && print -r -- "GTA2_TICK_KEYS=$tick_keys" >> "$D/env.txt"
[[ -n $tick_shots ]] && print -r -- "GTA2_TICK_SHOTS=$tick_shots" >> "$D/env.txt"
case $mode in
software) print 'GTA2_SOFTWARE_D3D=1' >> "$D/env.txt" ;;
readback) print 'GTA2_PRESENT_READBACK=1' >> "$D/env.txt" ;;
esac
[[ -n $env_extra ]] && cat "$env_extra" >> "$D/env.txt"
say "env: $(grep -v '^[[:space:]]*#' "$D/env.txt" | tr '\n' ' ')"
$ADB shell run-as $PKG sh -c "'rm -rf files/gta2/shots files/gta2/ticks.log && mkdir files/gta2/shots'" </dev/null 2>>"$D/run.txt"
[[ -z $($ADB shell run-as $PKG ls -A files/gta2/shots </dev/null 2>&1 | tr -d '\r') ]] && tablet_test -d files/gta2/shots \
    || cannot "SCENARIO FAIL: device unavailable (files/gta2/shots could not be emptied)"

# --- 3. Launch, and the intro press ---
log_lines() { $ADB shell run-as $PKG wc -l files/log/gta2-last.log </dev/null | tr -d '\r' | awk '{print $1}' }
faults=()
session_launch "$D/env.txt" || faults+=("launch")
t0=$EPOCHREALTIME

# intro: 0 once pad A was pressed on the frontend and the main menu showed, 2 s before the keys start.
intro() {
    [[ -n $pid ]] || return 1
    local deadline=$(( keys_start - 2 ))
    until pull_state; check state "$D/state.jsonl" frontend; do
        (( EPOCHREALTIME - t0 < deadline - 3 )) || { say "intro: no frontend by $(( deadline - 3 )) s"; return 1 }
        sleep 1
    done
    say "intro: frontend at $(printf %.1f $(( EPOCHREALTIME - t0 ))) s; pad A"
    pad a 250 || return 1
    until pull_state; check state "$D/state.jsonl" page=0; do
        (( EPOCHREALTIME - t0 < deadline )) || { say "intro: no main menu by ${deadline} s, before the keys at ${keys_start} s"; return 1 }
        sleep 1
    done
    say "intro: main menu at $(printf %.1f $(( EPOCHREALTIME - t0 ))) s; the scenario's keys from ${keys_start} s"
}
(( ${#faults} )) || intro || faults+=("intro (the pad press did not reach the main menu before the scenario's keys)")

# --- 4. The run; drive_lines.txt from ticks.log every 2 s ---
end=$(( seconds + 15 + KEYS_LATER ))
drive_a=- drive_b=- car_at=
if [[ -n $pid ]]; then
    say "running until $end s after the launch"
    while (( EPOCHREALTIME - t0 < end )); do
        if [[ $drive_b == - ]]; then
            $ADB exec-out run-as $PKG cat files/gta2/ticks.log </dev/null > "$D/ticks.poll" 2>/dev/null
            if [[ -z $car_at ]]; then
                car_at=$(awk '/ car -?[0-9]/ { print NR; exit }' "$D/ticks.poll")
                [[ -n $car_at ]] && { drive_a=$(log_lines); say "drive: ticks.log shows a car (line $car_at); gta2.log at line $drive_a" }
            else
                if [[ -n $(awk -v L=$car_at 'NR > L && / car - / { print NR; exit }' "$D/ticks.poll") ]]; then
                    drive_b=$(log_lines)
                    say "drive: ticks.log shows no car again; gta2.log at line $drive_b"
                fi
            fi
        fi
        sleep_until $EPOCHREALTIME 2
    done
fi
rm -f "$D/ticks.poll"
print -r -- "$drive_a $drive_b" > "$D/drive_lines.txt"

# --- 5. Pull, stop, restore, judge ---
$ADB exec-out run-as $PKG cat files/gta2/ticks.log </dev/null > "$D/ticks.log" 2>>"$D/run.txt"
mkdir -p "$D/presented"
for shot in ${(f)"$($ADB shell run-as $PKG ls files/gta2/shots </dev/null 2>/dev/null | tr -d '\r' | grep -E '^tick[0-9]+\.ppm$')"}; do
    size=$($ADB shell run-as $PKG stat -c %s files/gta2/shots/$shot </dev/null | tr -d '\r')
    $ADB exec-out run-as $PKG cat files/gta2/shots/$shot </dev/null > "$D/presented/$shot"
    [[ $(stat -f %z "$D/presented/$shot") == $size ]] || { faults+=("pull ($shot: $(stat -f %z "$D/presented/$shot") of $size bytes)"); rm -f "$D/presented/$shot" }
done
session_pull
stop_app
ini_restore
(( ! ini_pushed || ini_back )) || faults+=("ini (the owner's ini is not back: push ini-saved.ini to $INI)")
$ADB shell run-as $PKG rm -rf files/gta2/shots files/gta2/ticks.log </dev/null 2>>"$D/run.txt"
test_vars_gone 2>>"$D/run.txt" || faults+=("cleanup (files/env.txt, args.txt, pad.txt or pad.tmp may still be on the tablet: run tools/android/stop.sh)")

case $mode in
software) expects=(software) ;;
*) expects=(memory vulkan) ;;
esac
renderer=$(python3 -I - "$REPO/tools/android" "$D/gta2.log" $expects <<'EOF'
import sys
sys.path.insert(0, sys.argv[1])
from smoke_check import renderer_faults
log = open(sys.argv[2], errors="replace").read()
faults = [renderer_faults(e, log) for e in sys.argv[3:]]
ok = [e for e, f in zip(sys.argv[3:], faults) if not f]
print("ok (%s)" % ok[0] if ok else "FAIL (" + "; ".join(faults[0]) + ")")
EOF
)
say "renderer: $renderer"
[[ $renderer == ok* ]] || faults+=("renderer $renderer")

ticks=$(python3 -I - "$REPO/tools" "$D/ticks.log" <<'EOF'
import sys
sys.path.insert(0, sys.argv[1])
from pathlib import Path
from compare_gta2_replay import read_ticks
print(len(read_ticks(sys.argv[2])) if Path(sys.argv[2]).is_file() else 0)
EOF
)
nshots=$(ls "$D/presented" | grep -c '^tick')
(( ticks > 0 )) || faults+=("no tick logged")
want_shots=${#${(s:,:)tick_shots}}
(( nshots == want_shots )) || faults+=("shots ($nshots pulled, $want_shots in tick_shots: $tick_shots)")
{
    print -r -- "drive_lines: $drive_a $drive_b"
    (( ${#faults} )) && print -r -- "SCENARIO FAIL: ${(j:, :)faults}"
    print -r -- "scenario $name $mode: $ticks ticks, $nshots shots"
} > "$D/result.txt"
cat "$D/result.txt" >> "$D/run.txt"
grep -v '^scenario ' "$D/result.txt" >&2
tail -1 "$D/result.txt"
(( ${#faults} == 0 ))
exit $?
