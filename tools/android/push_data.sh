#!/bin/zsh
# GTA2 on Android (docs/android.md): puts the owner's own game files in the
# app's internal storage, streamed as tar through run-as (the debug APK).
#   zsh tools/android/push_data.sh [--reset-ini] [--res WxH] [--fps 30|60]
#
# - Sends gta2.exe, d3ddll.dll, Dmavideo.dll and data/ from $GTA2_GAME (env.sh:
#   the owner's extracted copy) into files/gta2/game/, every time. Nothing of
#   it goes into the APK or into git.
# - Sends player/ (the saves) only when the tablet has no
#   files/gta2/game/player, so a second push keeps what the owner has played.
# - Writes files/gta2/gta2-android.ini with the stage-0 defaults (1168x730, 30 frames a second: the frame-rate rule's result, docs/android.md) when it is
#   absent or with --reset-ini; --res and --fps change those defaults. An ini
#   that is there already (F10's changes) is kept, and --res/--fps do nothing.
# - Refuses (exit 2) when the APK is not installed or /data has under 1 GB
#   free, and stops (exit 2) when the tablet gives no clear yes or no on
#   whether player/ or the ini is there (env.sh's tablet_test), so a failed
#   adb call is never taken for "absent". After the copy, every file sent
#   must be on the tablet with its byte count (gta2.exe first), else exit 1.
# - Sends the 3D view's GTA III caches and mapping tables into files/gta2 (stage
#   3, below), each file checked on the tablet by its byte count.
# The last lines are "ini: written (res=<WxH> fps=<n>)" or "ini: kept", then
# "push: ok, <MB> MB in files/gta2/game". It takes no focus: no device lock.
set -eu
setopt pipefail
export GTA2_ADB_TIMEOUT=${GTA2_ADB_TIMEOUT:-3600}   # the game data goes in one call
source "${0:A:h}/env.sh"
here=${0:A:h}

usage() { print -u2 "usage: push_data.sh [--reset-ini] [--res WxH] [--fps 30|60]"; exit 1 }
die() { print -u2 "push: $*"; exit 1 }
refuse() { print -u2 "push: $*"; exit 2 }
# on_tablet <test words>: env.sh's tablet_test, 0 yes and 1 no; any other answer stops the push (exit 2),
# never read as "absent".
on_tablet() {
    local st=0
    tablet_test "$@" || st=$?
    (( st < 2 )) || refuse "cannot tell whether [ $* ] holds on the tablet: stopped, nothing more sent or written"
    return $st
}

reset_ini=0 res=1168x730 fps=30 res_set=0
while (( $# )); do
    case $1 in
    --reset-ini) reset_ini=1 ;;
    --res)
        (( $# >= 2 )) || usage
        # The game takes a resolution of at least 640x480 (gta_menu.c).
        [[ $2 =~ '^([0-9]+)x([0-9]+)$' ]] && (( match[1] >= 640 && match[2] >= 480 )) \
            || die "--res $2 is not WxH, at least 640x480"
        res=$2 res_set=1; shift ;;
    --fps)
        (( $# >= 2 )) || usage
        [[ $2 == (30|60) ]] || die "--fps $2 is not 30 or 60"
        fps=$2 res_set=1; shift ;;
    *) usage ;;
    esac
    shift
done

sent=(gta2.exe d3ddll.dll Dmavideo.dll data)
for p in $sent player; do
    [[ -e $GTA2_GAME/$p ]] || die "no $GTA2_GAME/$p (GTA2_GAME is the owner's extracted copy)"
done

[[ $($ADB get-state 2>/dev/null) == device ]] || die "no tablet $GTA2_ANDROID_SERIAL attached (USB debugging on, this Mac allowed)"
$ADB shell pm path $PKG 2>/dev/null </dev/null | grep -q '^package:' \
    || refuse "$PKG is not installed (zsh tools/android/package_apk.sh --install)"
$ADB shell run-as $PKG true 2>/dev/null </dev/null || refuse "$PKG is not debuggable: run-as refused it"
free_kb=$($ADB shell df -k /data </dev/null | awk 'NR==2 {print $4}')
[[ $free_kb == <-> ]] || die "cannot read the free space of /data"
(( free_kb >= 1024 * 1024 )) || refuse "/data has $(( free_kb / 1024 )) MB free, under 1 GB"
print "push: $(( free_kb / 1024 / 1024 )) GB free in /data"

# run-as's umask is 0: the folders are made private by hand (an earlier push may have left them 0777).
$ADB shell run-as $PKG sh -c "'umask 077; mkdir -p files/gta2/game files/log && chmod 700 files/gta2 files/gta2/game'" </dev/null

# tar_in <dest> <base> <path>...: tar_stream.py's tar of <base>/<path>... into <dest> on the tablet.
# exec-in neither waits for the command there nor gives back its exit code (the first push found
# player/ missing just after its tar had "returned"), and a command that reads its stdin to the end
# gets EIO there (cat ends with 1, its data written). So only tar, which stops at the archive's
# end blocks, goes through it; its exit code is put in files/gta2/push.rc, waited for (up to 5 min).
# The adb shell calls read /dev/null: adb shell forwards stdin.
tar_in() {
    local dest=$1 base=$2 rc=files/gta2/push.rc st= i
    shift 2
    $ADB shell run-as $PKG rm -f $rc $rc.tmp </dev/null
    python3 -I "$here/tar_stream.py" "$base" "$@" \
        | $ADB exec-in run-as $PKG sh -c "umask 077; tar -xf - -C $dest; echo \$? > $rc.tmp && mv $rc.tmp $rc" || return 1
    for i in {1..600}; do
        st=$($ADB shell run-as $PKG cat $rc 2>/dev/null </dev/null | tr -d '\r' || true)
        [[ -n $st ]] && break
        sleep 0.5
    done
    $ADB shell run-as $PKG rm -f $rc </dev/null
    [[ -n $st ]] || { print -u2 "push: no end from the tar into $dest in 5 min"; return 1 }
    [[ $st == 0 ]] || { print -u2 "push: the tar into $dest ended with $st on the tablet"; return 1 }
}

# What is sent: one "<bytes> <path>" line per file, .DS_Store left out as tar_stream.py does.
local_list() { (cd "$GTA2_GAME" && find "$@" -type f ! -name .DS_Store -exec stat -f '%z %N' {} + | LC_ALL=C sort) }
want=$(local_list $sent)
local_mb=$(( $(print -r -- "$want" | awk '{s += $1} END {printf "%d", s / 1048576}') ))
print "push: $GTA2_GAME -> files/gta2/game ($sent, $(print -r -- "$want" | wc -l | tr -d ' ') files, $local_mb MB)"
tar_in files/gta2/game "$GTA2_GAME" $sent || die "the copy into files/gta2/game failed"

if on_tablet -d files/gta2/game/player; then
    print "push: player/ is on the tablet already: kept, not sent"
else
    print "push: player/ sent (none on the tablet yet)"
    tar_in files/gta2/game "$GTA2_GAME" player || die "the copy of player/ failed"
    on_tablet -d files/gta2/game/player || die "player/ did not arrive in files/gta2/game"
    sent+=(player)
fi

# The files are checked on the tablet too: gta2.exe first, by itself, then every file sent.
exe_local=$(stat -f %z "$GTA2_GAME/gta2.exe")
exe_dev=$($ADB shell run-as $PKG stat -c %s files/gta2/game/gta2.exe 2>/dev/null </dev/null | tr -d '\r' || true)
[[ $exe_dev == $exe_local ]] || die "files/gta2/game/gta2.exe has ${exe_dev:-no} bytes, the Mac's has $exe_local"
want=$(local_list $sent)
# A path missing on the tablet makes find fail: what it did list is still compared.
have=$( { $ADB shell run-as $PKG sh -c "'cd files/gta2/game && find ${sent[*]} -type f -exec stat -c \"%s %n\" {} +'" </dev/null || true } \
    | tr -d '\r' | LC_ALL=C sort)
missing=$(LC_ALL=C comm -23 <(print -r -- "$want") <(print -r -- "$have"))
if [[ -n $missing ]]; then
    print -r -- "$missing" | head -20 >&2
    die "$(print -r -- "$missing" | wc -l | tr -d ' ') files (above, up to 20) are missing on the tablet or differ in size"
fi
print "push: $(print -r -- "$want" | wc -l | tr -d ' ') files on the tablet, each with the Mac's byte count"

# Stage 3, the 3D view (docs/android.md): the converted GTA III caches and the tables that map GTA2's
# cars, people and props onto them go beside gta2-android.ini (files/gta2), where the game looks for
# them as the Mac does beside its ini. They come from $GTA2_GTA3_BIN (default: this checkout's
# build-macos/bin, where tools/gta3_xbox writes them). One that is not there is named: the 3D view
# then draws without it, as on the Mac. What is sent is checked on the tablet, byte count by byte count.
# sent_3d <base> <path>...: tar_in into files/gta2, then every file compared with the tablet's.
sent_3d() {
    local base=$1 want have missing
    shift
    tar_in files/gta2 "$base" "$@" || die "the copy of $* into files/gta2 failed"
    want=$( (cd "$base" && find "$@" -type f ! -name .DS_Store -exec stat -f '%z %N' {} + | LC_ALL=C sort) )
    have=$( { $ADB shell run-as $PKG sh -c "'cd files/gta2 && find $* -type f -exec stat -c \"%s %n\" {} +'" </dev/null || true } \
        | tr -d '\r' | LC_ALL=C sort)
    missing=$(LC_ALL=C comm -23 <(print -r -- "$want") <(print -r -- "$have"))
    if [[ -n $missing ]]; then
        print -r -- "$missing" | head -20 >&2
        die "$(print -r -- "$missing" | wc -l | tr -d ' ') 3D files (above, up to 20) are missing on the tablet or differ in size"
    fi
    print "push: $(print -r -- "$want" | wc -l | tr -d ' ') 3D files ($*) on the tablet, each with the Mac's byte count"
}
gta3_src=${GTA2_GTA3_BIN:-$REPO/build-macos/bin}
gta3_dirs=()
for d in gta3-cars gta3-peds gta3-props gta3-marks gta3-sky; do
    if [[ -d $gta3_src/$d ]]; then gta3_dirs+=($d)
    else print -u2 "push: no $gta3_src/$d: not sent, the 3D view draws without it (GTA2_GTA3_BIN names another folder)"; fi
done
if (( ${#gta3_dirs[@]} )); then sent_3d "$gta3_src" $gta3_dirs; fi
gta3_cfgs=()
for f in gta2-gta3-cars.txt gta2-gta3-peds.txt gta2-gta3-props.txt gta3-ped-animgroups.txt; do
    if [[ -f $REPO/config/$f ]]; then gta3_cfgs+=($f)
    else print -u2 "push: no $REPO/config/$f: not sent"; fi
done
if (( ${#gta3_cfgs[@]} )); then sent_3d "$REPO/config" $gta3_cfgs; fi

ini=files/gta2/gta2-android.ini
if (( reset_ini )) || ! on_tablet -f $ini; then
    body="[present]
scale=integer
fullscreen=1
picture=Classic
aa=off
scaler=off
[game]
res=$res
widescreen=1
fps=$fps
mode3d=off
[sound]
mute=0"
    # Through a tar too (see tar_in), from a private folder on the Mac, then read back.
    tmp=$(mktemp -d "${TMPDIR:-/tmp}/gta2-push-ini.XXXXXX")
    print -r -- "$body" > "$tmp/gta2-android.ini"
    tar_in files/gta2 "$tmp" gta2-android.ini || { rm -rf "$tmp"; die "$ini not written" }
    rm -rf "$tmp"
    $ADB exec-out run-as $PKG cat $ini </dev/null | cmp -s - <(print -r -- "$body") || die "$ini on the tablet is not the one written"
    print "ini: written (res=$res fps=$fps)"
else
    (( res_set )) && print -u2 "push: --res/--fps change only a new ini: add --reset-ini to replace the owner's"
    print "ini: kept"
fi

kb=$($ADB shell run-as $PKG du -sk files/gta2/game </dev/null | awk '{print $1}')
[[ $kb == <-> ]] || die "cannot read the size of files/gta2/game"
print "push: ok, $(( kb / 1024 )) MB in files/gta2/game"
