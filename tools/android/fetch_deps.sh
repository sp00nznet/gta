#!/bin/zsh
# GTA2 on Android (docs/android.md): the pinned sources the NDK build takes,
# checked by SHA-256. SDL2 2.32.10 is already in ~/Android (its tarball is
# checked, not fetched); SDL2_ttf 2.24.0 (freetype vendored) is fetched once
# into ~/Android/dl, checked, and unpacked into $GTA2_ANDROID_SRC.
# ffmpeg 9.1 (stage 1's Bink movies, tools/android/build_ffmpeg.sh): the
# tarball in ~/Android/dl, else a copy of /Users/Shared/r1android/dl's (read,
# never written), else downloaded; checked, and unpacked into
# $GTA2_ANDROID_SRC/ffmpeg-9.1, which must hold no config.h (an in-tree
# configure there would block build_ffmpeg.sh's out-of-tree build).
#   zsh tools/android/fetch_deps.sh
set -eu
source "${0:A:h}/env.sh"

DL=$HOME/Android/dl
SDL_TGZ=$DL/SDL2-2.32.10.tar.gz
SDL_SHA=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
TTF_URL=https://github.com/libsdl-org/SDL_ttf/releases/download/release-2.24.0/SDL2_ttf-2.24.0.tar.gz
TTF_TGZ=$DL/SDL2_ttf-2.24.0.tar.gz
TTF_SHA=0b2bf1e7b6568adbdbc9bb924643f79d9dedafe061fa1ed687d1d9ac4e453bfd
FF_URL=https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz
FF_TXZ=$DL/ffmpeg-9.1.tar.xz
FF_SHARED=/Users/Shared/r1android/dl/ffmpeg-9.1.tar.xz
FF_SHA=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
FF_SRC=$GTA2_ANDROID_SRC/ffmpeg-9.1

sha() { shasum -a 256 "$1" | awk '{print $1}' }

[[ -f $SDL_TGZ ]] || { print -u2 "deps: $SDL_TGZ is missing"; exit 1 }
got=$(sha "$SDL_TGZ")
[[ $got == $SDL_SHA ]] || { print -u2 "deps: $SDL_TGZ has SHA-256 $got, not the pinned $SDL_SHA"; exit 1 }
[[ -f $GTA2_ANDROID_SRC/SDL2-2.32.10/CMakeLists.txt ]] \
    || { print -u2 "deps: $GTA2_ANDROID_SRC/SDL2-2.32.10 is not unpacked (tar -xzf $SDL_TGZ -C $GTA2_ANDROID_SRC)"; exit 1 }

mkdir -p "$DL" "$GTA2_ANDROID_SRC"
if [[ ! -f $TTF_TGZ ]]; then
    curl -fsSL --retry 2 -o "$TTF_TGZ.part" "$TTF_URL"
    mv "$TTF_TGZ.part" "$TTF_TGZ"
fi
got=$(sha "$TTF_TGZ")
if [[ $got != $TTF_SHA ]]; then
    rm -f "$TTF_TGZ"
    print -u2 "deps: SDL2_ttf tarball had SHA-256 $got, not the pinned $TTF_SHA: deleted"
    exit 1
fi
if [[ ! -f $GTA2_ANDROID_SRC/SDL2_ttf-2.24.0/CMakeLists.txt ]]; then
    tar -xzf "$TTF_TGZ" -C "$GTA2_ANDROID_SRC"
    [[ -f $GTA2_ANDROID_SRC/SDL2_ttf-2.24.0/CMakeLists.txt ]] \
        || { print -u2 "deps: the SDL2_ttf tarball did not unpack to $GTA2_ANDROID_SRC/SDL2_ttf-2.24.0"; exit 1 }
fi

if [[ ! -f $FF_TXZ ]]; then
    if [[ -f $FF_SHARED ]]; then
        cp "$FF_SHARED" "$FF_TXZ.part"
    else
        curl -fsSL --retry 2 -o "$FF_TXZ.part" "$FF_URL"
    fi
    mv "$FF_TXZ.part" "$FF_TXZ"
fi
got=$(sha "$FF_TXZ")
if [[ $got != $FF_SHA ]]; then
    rm -f "$FF_TXZ"
    print -u2 "deps: ffmpeg tarball had SHA-256 $got, not the pinned $FF_SHA: deleted"
    exit 1
fi
[[ ! -f $FF_SRC/config.h ]] \
    || { print -u2 "deps: $FF_SRC holds a config.h (configured in place): an out-of-tree build cannot use it; move it away"; exit 1 }
if [[ ! -f $FF_SRC/configure ]]; then
    tar -xJf "$FF_TXZ" -C "$GTA2_ANDROID_SRC"
    [[ -f $FF_SRC/configure && -f $FF_SRC/COPYING.LGPLv2.1 ]] \
        || { print -u2 "deps: the ffmpeg tarball did not unpack to $FF_SRC"; exit 1 }
fi
print "deps: SDL2 2.32.10 ok, SDL2_ttf 2.24.0 ok, ffmpeg 9.1 ok"
