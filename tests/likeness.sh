#!/bin/bash
# Is it still the twin of the macOS version? Draws the scenes of tests/pictures/ again: the same creatures must be there,
# to the last grain, and look the same. Run it after ./build.sh; it needs ImageMagick, and no screen.
# `tests/likeness.sh --renew PROGRAM` draws the references again, with the program of the macOS version.
set -euo pipefail
cd "$(dirname "$0")/pictures"

draw() {                             # PROGRAM FOLDER
  local name options
  while read -r name options; do
    # shellcheck disable=SC2086
    { "$1" shot "$2/$name.png" $options 2>&1 | sed 's/^[0-9]* us per frame, //' > "$2/$name.txt"
      magick "$2/$name.png" -alpha off -resize 25% -strip "$2/$name.png"; } &
  done < scenes
  wait
}

if [[ ${1-} == --renew ]]; then draw "$2" .; exit; fi
new=../../build/likeness             # it stays there, for you to look at
rm -rf "$new"
mkdir -p "$new"
draw ../../build/vivarium "$new"
failed=0
while read -r name _; do
  if ! diff "$name.txt" "$new/$name.txt"; then
    echo "NO  $name: other creatures"
    failed=1
    continue
  fi
  # Two graphics drivers never agree on the last star: 0.001 to 0.003.
  gap=$(magick compare -metric RMSE "$name.png" "$new/$name.png" null: 2>&1 | sed 's/.*(\(.*\))/\1/') || true
  if awk -v gap="$gap" 'BEGIN { exit !(gap < .006) }'; then echo "ok  $name ($gap)"; else echo "NO  $name looks different ($gap)"; failed=1; fi
done < scenes
exit $failed
