#!/bin/bash
# Starts a built game for recomplauncher.json: ./play.sh gta1 | gta2 (setup.sh
# builds them; the "(recomp).command" files setup.sh leaves do the same).
cd "$(dirname "$0")" || exit 1
case "${1:-gta1}" in
  gta1) exec build-macos/bin/gta1 --run --game game/extracted_full "${@:2}" ;;
  gta2) exec build-macos/bin/gta2 --run --game gta2-game/extracted "${@:2}" ;;
  *) echo "usage: ./play.sh gta1|gta2" >&2; exit 2 ;;
esac
