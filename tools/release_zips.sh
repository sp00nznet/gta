#!/bin/zsh
# tools/release_zips.sh VERSION [OUTDIR]: the release files RecompLauncher installs from
# (recomplauncher.json, README "The installer"): GTA-Recomp-vVERSION-macos-arm64.zip and
# GTA-Recomp-vVERSION-windows-x64.zip in OUTDIR (default dist/), each `git archive` of HEAD: the
# tracked sources and setup scripts, with recomplauncher.json at the top. Only tracked files go in, so
# no game file, executable or asset of the game can (the player's own copy is the `game` input).
# Refuses a dirty tree, so a zip is always exactly a commit.
set -eu
cd "${0:A:h}/.."
(( $# >= 1 )) || { print -u2 "usage: tools/release_zips.sh VERSION [OUTDIR]"; exit 2 }
ver=${1#v} out=${2:-dist}
[[ -z $(git status --porcelain --untracked-files=no) ]] || { print -u2 "release_zips: the tree has changes: commit first"; exit 1 }
git ls-files --error-unmatch recomplauncher.json >/dev/null
mkdir -p "$out"
for sys in macos-arm64 windows-x64; do
    f=$out/GTA-Recomp-v$ver-$sys.zip
    git archive --format=zip -o "$f" HEAD
    unzip -l "$f" recomplauncher.json >/dev/null || { print -u2 "release_zips: $f has no recomplauncher.json on top"; exit 1 }
    print -r -- "$f ($(du -h "$f" | cut -f1))"
done
