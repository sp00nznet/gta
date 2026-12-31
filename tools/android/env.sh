# GTA2 on Android (docs/android.md): the paths and names every script in
# tools/android sources. Each value can be set in the environment first.
# Every device call goes through $ADB (an array), pinned to the owner's tablet, so a
# second device (an emulator, a phone) is never touched; host_tests.sh's
# lint keeps it so.
REPO=${${(%):-%x}:A:h:h:h}
export REPO

export ANDROID_HOME=${ANDROID_HOME:-/Users/Shared/r1android/toolchains/sdk}
export ANDROID_NDK=${ANDROID_NDK:-$ANDROID_HOME/ndk/30.0.16248370}
export BT=${BT:-$ANDROID_HOME/build-tools/35.0.1}
export NDK_BIN=${NDK_BIN:-$ANDROID_NDK/toolchains/llvm/prebuilt/darwin-x86_64/bin}

export GTA2_ANDROID_SRC=${GTA2_ANDROID_SRC:-$HOME/Android/src}
export GTA2_ANDROID_SERIAL=${GTA2_ANDROID_SERIAL:-HND2UPL6}
# An array, so zsh runs it as a command with its words: $ADB shell ... or "${ADB[@]}" shell ...
# (zsh does not split a scalar). Arrays are not exported: every script sources this file.
# Every call has a watchdog (PES, 2026-12-25: one adb call sat 22 h in "waiting for device" while its run
# held the device lock, and a heartbeat keeps a held lock fresh): perl's alarm survives the exec, so adb
# ends with SIGALRM (exit 142) after GTA2_ADB_TIMEOUT seconds (600; push_data.sh's copy takes 3600).
typeset -ga ADB
ADB=(perl -e 'alarm shift; exec @ARGV or die "adb: $!\n"' "${GTA2_ADB_TIMEOUT:-600}" adb -s "$GTA2_ANDROID_SERIAL")
export PKG=io.github.gta2recomp

export GTA2_ANDROID_BUILD=${GTA2_ANDROID_BUILD:-$REPO/build-android}
export PCRECOMP=${PCRECOMP:-/Users/erik-martins/Desktop/pcrecomp}
export GTA2_GAME=${GTA2_GAME:-/Users/erik-martins/Desktop/recomp-new-worl/gta2-game/extracted}

# The tablet is shared with other sessions (other ports' tests); the rules all of them follow (Erik's,
# 2026-12-21): one session at a time, no app started outside the lock, holds of 5 minutes or less. A
# whole device sequence (launch, wait, pull, stop) holds this lock, taken once around it, never inside
# stop.sh. A mkdir lock; its owner file says "gta2 recomp-new-worl <what> <date> pid <pid>", rewritten every
# $GTA2_LOCK_BEAT seconds (20) while it is held. The queue: while waiting, $GTA2_DEVICE_LOCK.want holds
# this pid, refreshed; someone else's .want under 6 minutes old goes first. A lock is abandoned (moved
# to a stale name, then taken) only when its pid is dead AND its owner file is over 15 minutes old (or
# with no owner file, the folder is); an owner line starting with "erik" (the owner's own use) never is.
# The livelock rule (2026-12-22, after 3 hours with the lock free and every session deferring to someone
# else's fresh .want): a waiter that has seen the lock folder absent for $GTA2_LOCK_FREE seconds (120) in a
# row while it defers takes it anyway (mkdir is atomic; a real next waiter takes a free lock within
# seconds), and leaves the other .want as it is.
# device_lock waits up to $2 seconds (default 540), polling every $GTA2_LOCK_POLL (5), then fails.
#   device_lock "android s0 T2 device run" || exit 2; trap device_unlock EXIT; ...
export GTA2_DEVICE_LOCK=${GTA2_DEVICE_LOCK:-/Users/Shared/r1android/device-$GTA2_ANDROID_SERIAL.lock}
# The tablet's priority (Erik's, 2026-12-23): $GTA2_PRIO_FILE lists tiers of tags (the first word of a
# want/owner line; ours is "gta2"); a lower tier goes first. A fresh (< 6 min) want of a better tier holds
# us back even when the lock is free; a want of a worse tier (or an unlisted tag) is not deferred to.
# With no priority file the old queue rule stands (every fresh foreign want goes first).
GTA2_LOCK_TAG="gta2 recomp-new-worl"
export GTA2_PRIO_FILE=${GTA2_PRIO_FILE:-/Users/Shared/r1android/device-priority.txt}
# _prio_tier TAG: the tag's tier in $GTA2_PRIO_FILE (9 if not listed, or no file).
_prio_tier() {
    [[ -f $GTA2_PRIO_FILE ]] || { print 9; return }
    awk -v t="$1" '$1 ~ /^[0-9]+$/ { for (i = 2; i <= NF; i++) if (t ~ ("^" $i "$")) { print $1; f = 1; exit } }
                   END { if (!f) print 9 }' "$GTA2_PRIO_FILE"
}
# _prio_better PREFIX: 0 when a fresh want file PREFIX*want* (the lock's path without ".lock", so both
# device-HND2UPL6.lock.want and device-HND2UPL6.want count) has a better tier than ours; its line in $REPLY.
_prio_better() {
    [[ -f $GTA2_PRIO_FILE ]] || return 1
    local mine=$(_prio_tier gta2) f line
    for f in ${1}*want*(N.); do
        [[ -n $(find "$f" -mmin -6 2>/dev/null) ]] || continue
        line=$(head -1 "$f" 2>/dev/null); [[ -n $line ]] || continue
        (( $(_prio_tier "${line%% *}") < mine )) && { REPLY=$line; return 0 }
    done
    return 1
}
GTA2_LOCK_BEAT=${GTA2_LOCK_BEAT:-20} GTA2_LOCK_POLL=${GTA2_LOCK_POLL:-5} GTA2_LOCK_FREE=${GTA2_LOCK_FREE:-120} GTA2_LOCK_HB=
# _lock_beat WHAT: the heartbeat, in the background: the owner line rewritten (same pid, the time now)
# while this shell holds the lock and lives. No output: it must not hold a caller's pipe open.
_lock_beat() {
    local what=$1 me=$$ owner
    while sleep $GTA2_LOCK_BEAT; do
        kill -0 $me 2>/dev/null || return 0
        owner=$(cat "$GTA2_DEVICE_LOCK/owner" 2>/dev/null) || return 0
        [[ $owner == "$GTA2_LOCK_TAG "*" pid $me" ]] || return 0
        print -r -- "$GTA2_LOCK_TAG $what $(date '+%Y-%m-%d %H:%M:%S') pid $me" > "$GTA2_DEVICE_LOCK/owner.new" &&
            mv -f "$GTA2_DEVICE_LOCK/owner.new" "$GTA2_DEVICE_LOCK/owner"
    done
}
device_lock() {
    local what=$1 max=${2:-540} waited=0 owner pid stale want wpid defer jump free_since=
    local wantf=$GTA2_DEVICE_LOCK.want
    while true; do
        want=$(cat "$wantf" 2>/dev/null || true)
        wpid=${want##* pid }
        defer= jump=
        if _prio_better "${GTA2_DEVICE_LOCK%.lock}"; then
            defer=1 free_since= want=$REPLY             # a better tier is waiting: never take it, even free
        elif [[ -n $want && $wpid != $$ && -n $(find "$wantf" -mmin -6 2>/dev/null) ]] &&
             { [[ ! -f $GTA2_PRIO_FILE ]] || (( $(_prio_tier "${want%% *}") <= $(_prio_tier gta2) )); }; then
            defer=1                                     # someone of our tier or better is first in the queue
            if [[ -d $GTA2_DEVICE_LOCK ]]; then
                free_since=
            elif [[ -z $free_since ]]; then
                free_since=$SECONDS
            elif (( SECONDS - free_since >= GTA2_LOCK_FREE )); then
                print -u2 -r -- "device_lock: the lock stayed free for ${GTA2_LOCK_FREE} s while the queue's first ($want) never took it: taken"
                defer= jump=1
            fi
        else
            free_since=
        fi
        if [[ -n $defer ]]; then
            owner="(queue) $want"
        else
            [[ -n $jump ]] || print -r -- "$GTA2_LOCK_TAG $what $(date '+%Y-%m-%d %H:%M:%S') pid $$" > "$wantf"
            if mkdir "$GTA2_DEVICE_LOCK" 2>/dev/null; then
                print -r -- "$GTA2_LOCK_TAG $what $(date '+%Y-%m-%d %H:%M:%S') pid $$" > "$GTA2_DEVICE_LOCK/owner"
                [[ $(cat "$wantf" 2>/dev/null) == *" pid $$" ]] && rm -f "$wantf"
                _lock_beat "$what" >/dev/null 2>&1 </dev/null &!
                GTA2_LOCK_HB=$!
                return 0
            fi
            owner=$(cat "$GTA2_DEVICE_LOCK/owner" 2>/dev/null || true)
            pid=${owner##* pid }
            stale=
            if [[ $owner == erik* ]]; then
                :                                       # the owner's own use: never abandoned
            elif [[ -n $owner && $pid == <-> ]]; then
                kill -0 $pid 2>/dev/null || [[ -z $(find "$GTA2_DEVICE_LOCK/owner" -mmin +15 2>/dev/null) ]] ||
                    stale="its pid $pid is gone and its owner file is over 15 minutes old"
            elif [[ -z $owner && -d $GTA2_DEVICE_LOCK && -n $(find "$GTA2_DEVICE_LOCK" -maxdepth 0 -mmin +15 2>/dev/null) ]]; then
                stale="no owner file for over 15 minutes"
            fi
            if [[ -n $stale ]]; then
                print -u2 "device_lock: $GTA2_DEVICE_LOCK ($owner) is abandoned, $stale: taken over"
                mv "$GTA2_DEVICE_LOCK" "$GTA2_DEVICE_LOCK.stale.$$" 2>/dev/null && rm -rf "$GTA2_DEVICE_LOCK.stale.$$"
                continue
            fi
        fi
        if (( waited >= max )); then
            print -u2 "device_lock: $GTA2_DEVICE_LOCK held for ${max} s by: $owner"
            [[ $(cat "$wantf" 2>/dev/null) == *" pid $$" ]] && rm -f "$wantf"
            return 1
        fi
        (( waited == 0 )) && print -u2 "device_lock: waiting for $GTA2_DEVICE_LOCK, held by: $owner"
        sleep $GTA2_LOCK_POLL
        (( waited += GTA2_LOCK_POLL ))
    done
}
# Gives the lock back, only if this process holds it: the heartbeat ended, the app force-stopped (ours
# only), HOME pressed, then the lock removed.
device_unlock() {
    local owner
    owner=$(cat "$GTA2_DEVICE_LOCK/owner" 2>/dev/null || true)
    if [[ $owner == "$GTA2_LOCK_TAG "*" pid $$" ]]; then
        [[ -n $GTA2_LOCK_HB ]] && kill $GTA2_LOCK_HB 2>/dev/null
        $ADB shell am force-stop $PKG </dev/null >/dev/null 2>&1
        $ADB shell input keyevent KEYCODE_HOME </dev/null >/dev/null 2>&1
        rm -rf "$GTA2_DEVICE_LOCK"
    fi
    return 0
}

# tablet_test <test words>: runs "[ <test words> ]" in the app's folder on the tablet (run-as), where
# it prints "yes" or "no". Returns 0 for yes and 1 for no. Any other answer (adb or run-as failed, the
# tablet went away) is never read as "no": it says so on stderr and returns 2, and the caller stops
# (exit 2). So a failed call cannot send player/ over the owner's saves, nor a default ini over theirs.
#   tablet_test -d files/gta2/game/player
tablet_test() {
    local out
    out=$($ADB shell run-as $PKG sh -c "'[ $* ] && echo yes || echo no'" </dev/null | tr -d '\r' || true)
    case $out in
    yes) return 0 ;;
    no) return 1 ;;
    esac
    print -u2 -r -- "tablet_test: [ $* ] on the tablet answered '$out', not yes or no"
    return 2
}

# test_vars_gone: 0 when none of files/env.txt, files/args.txt (launch.sh's), files/pad.txt and
# files/pad.tmp (the test pad's) is on the tablet. Anything else (a file still there, or an answer that
# is not a clean "no") returns 1 with a line on stderr: the run then never reports PASS, because the
# owner's next launcher start would read those files.
test_vars_gone() {
    local f
    for f in files/env.txt files/args.txt files/pad.txt files/pad.tmp; do
        tablet_test -e $f 2>/dev/null
        (( $? == 1 )) || { print -u2 -r -- "$f may still be on the tablet (run tools/android/stop.sh)"; return 1 }
    done
    return 0
}

# device_lock_held: 0 when env.sh's device lock is held by this process or one of its ancestors (the
# device sequence that runs this script), else 1 with a line on stderr. A live lock of another
# process, even another of this repo's, does not count. The input and screenshot scripts check it
# instead of taking the lock themselves, which would wait on their own caller's lock.
device_lock_held() {
    local owner pid p=$$ i
    owner=$(cat "$GTA2_DEVICE_LOCK/owner" 2>/dev/null || true)
    pid=${owner##* pid }
    if [[ $owner == "$GTA2_LOCK_TAG "* && $pid == <-> ]]; then
        # Up the parent chain from this shell; ps answers nothing once the chain has ended.
        for (( i = 0; i < 64; i++ )); do
            [[ $p == $pid ]] && return 0
            (( p > 1 )) || break
            p=$(ps -o ppid= -p $p 2>/dev/null | tr -d ' ')
            [[ $p == <-> ]] || break
        done
    fi
    print -u2 -r -- "the device lock $GTA2_DEVICE_LOCK is not held by this process or its callers (owner: ${owner:-none}): take it with device_lock first"
    return 1
}

# tablet_preflight: may the tablet be used now? Every device script calls it, holding device_lock.
# Returns 0 when it may: the tablet answers (get-state is "device"); it is asleep or dozing, or shows
# this app or the launcher (another app in front of an awake tablet is its owner using it: waited for,
# up to 9 minutes, checked every 30 s, never closed); then KEYCODE_WAKEUP, and a keyguard dismissed
# (wm dismiss-keyguard, then KEYCODE_MENU, which dismisses one with no PIN on this tablet). Otherwise
# it prints one of the smoke's exit-2 lines on stdout and returns 2:
#   SMOKE FAIL: device unavailable (...)
#   SMOKE FAIL: tablet in use (another app in front for 9 minutes, left alone)
#   SMOKE FAIL: device locked (unlock the tablet)
# Its progress goes to stderr, one "HH:MM:SS ..." line per step.
#   line=$(tablet_preflight) || { print -r -- "$line"; exit 2 }
_pf_say() { print -u2 -r -- "$(date +%H:%M:%S) $*" }

# other_recomp_pkgs: the tablet's other recomp games, one per line: a package whose name has recomp or
# erikomis in it, except com.recomp.toolchain, io.github.erikomis.punisher (a tablet rule: never touched)
# and ours. stop_other_recomp force-stops each. Both run only while we hold the device lock: a recomp game
# still running then is a leftover of the last holder (the owner's own use takes the "erik" lock), and in
# front it keeps the surface from ours (R2's hold of 2026-12-24 was lost that way; PES's guard).
other_recomp_pkgs() {
    $ADB shell pm list packages </dev/null | tr -d '\r' | sed -n 's/^package://p' | grep -E 'recomp|erikomis' \
        | grep -v toolchain | grep -vx io.github.erikomis.punisher | grep -vx "$PKG"
}
stop_other_recomp() {
    local op
    device_lock_held || return 0
    for op in $(other_recomp_pkgs); do
        $ADB shell am force-stop $op </dev/null
    done
}
_pf_keyguard() { $ADB shell dumpsys window </dev/null | grep -o 'isKeyguardShowing=[a-z]*' | head -1 | cut -d= -f2 }
tablet_preflight() {
    local state home wake top kg waited
    state=$($ADB get-state </dev/null 2>&1 | tr -d '\r')
    if [[ $state != device ]]; then
        print -r -- "SMOKE FAIL: device unavailable (get-state of $GTA2_ANDROID_SERIAL: ${state:-nothing})"
        return 2
    fi
    home=$($ADB shell cmd package resolve-activity --brief -c android.intent.category.HOME -a android.intent.action.MAIN \
        </dev/null 2>/dev/null | tr -d '\r' | tail -1)
    home=${home%%/*}
    for (( waited = 0; ; waited += 30 )); do
        wake=$($ADB shell dumpsys power </dev/null | grep -o 'mWakefulness=[A-Za-z]*' | head -1 | cut -d= -f2)
        top=$($ADB shell dumpsys activity activities </dev/null | grep -m1 -E 'topResumedActivity|ResumedActivity' \
            | grep -oE '[A-Za-z0-9_.]+/[A-Za-z0-9_.$]+' | head -1)
        _pf_say "tablet: ${wake:-unknown}, in front: ${top:-nothing}"
        # Under our lock, a recomp game in front is the last holder's leftover: force-stopped, not waited for.
        if [[ $wake == Awake && -n $top ]] && device_lock_held && other_recomp_pkgs | grep -qx "${top%%/*}"; then
            _pf_say "${top%%/*} is a recomp game the last holder left in front: force-stopping it"
            $ADB shell am force-stop ${top%%/*} </dev/null
            sleep 2
            top=$($ADB shell dumpsys activity activities </dev/null | grep -m1 -E 'topResumedActivity|ResumedActivity' \
                | grep -oE '[A-Za-z0-9_.]+/[A-Za-z0-9_.$]+' | head -1)
            _pf_say "in front now: ${top:-nothing}"
        fi
        if [[ -z $wake ]]; then
            print -r -- "SMOKE FAIL: device unavailable (dumpsys power gave no wakefulness)"
            return 2
        fi
        # M23, fail closed: an awake tablet whose front app cannot be read is not known to be free.
        if [[ $wake == Awake && -z $top ]]; then
            print -r -- "SMOKE FAIL: device unavailable (the tablet is awake and dumpsys activity names no app in front)"
            return 2
        fi
        if [[ $wake != Awake || ${top%%/*} == $PKG || ( -n $home && ${top%%/*} == $home ) ]]; then
            break
        fi
        if (( waited >= 540 )); then
            print -r -- "SMOKE FAIL: tablet in use (another app in front for 9 minutes, left alone)"
            return 2
        fi
        (( waited == 0 )) && _pf_say "the owner is using the tablet (${top%%/*} in front): waiting, up to 9 minutes"
        sleep 30
    done
    tablet_wake
}

# tablet_wake: KEYCODE_WAKEUP until dumpsys power says Awake (three tries), then a keyguard dismissed (wm
# dismiss-keyguard, then KEYCODE_MENU, which dismisses one with no PIN on this tablet). Returns 0 once the
# tablet is awake and no keyguard shows. Else it prints the smoke's exit-2 line on stdout and returns 2:
# "device asleep" when it does not wake, "device locked" while a keyguard shows, "device unavailable" when
# what dumpsys window says cannot be read (fail closed: an empty answer is never "no keyguard"). A game
# started on a sleeping screen gets no surface and stops at boot with no Vulkan device: it looks like a
# hang and is not (the screen sleeps after 30 s on this tablet). The wake and keyguard steps of the
# preflight, of launch.sh, and of session.sh's dismiss_keyguard (a test that wakes the tablet mid-run).
tablet_wake() {
    local kg wake try
    for try in 1 2 3; do
        $ADB shell input keyevent KEYCODE_WAKEUP </dev/null
        sleep 1
        wake=$($ADB shell dumpsys power </dev/null | grep -o 'mWakefulness=[A-Za-z]*' | head -1 | cut -d= -f2)
        _pf_say "tablet after the wake-up ($try): ${wake:-unknown}"
        [[ $wake == Awake ]] && break
    done
    if [[ $wake != Awake ]]; then
        print -r -- "SMOKE FAIL: device asleep (mWakefulness ${wake:-unreadable} after three KEYCODE_WAKEUP)"
        return 2
    fi
    kg=$(_pf_keyguard)
    _pf_say "keyguard showing after the wake-up: ${kg:-unknown}"
    if [[ $kg == true ]]; then
        $ADB shell wm dismiss-keyguard </dev/null
        sleep 1
        kg=$(_pf_keyguard)
        _pf_say "keyguard showing after wm dismiss-keyguard: ${kg:-unknown}"
    fi
    if [[ $kg == true ]]; then
        $ADB shell input keyevent KEYCODE_MENU </dev/null
        sleep 1
        kg=$(_pf_keyguard)
        _pf_say "keyguard showing after KEYCODE_MENU: ${kg:-unknown}"
    fi
    if [[ -z $kg ]]; then
        print -r -- "SMOKE FAIL: device unavailable (dumpsys window gave no isKeyguardShowing: cannot tell if the tablet is locked)"
        return 2
    fi
    if [[ $kg != false ]]; then
        print -r -- "SMOKE FAIL: device locked (unlock the tablet)"
        return 2
    fi
    return 0
}
