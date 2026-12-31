#!/bin/bash
# Brings the macOS version over, from ../blood-vivarium or the folder you give:
#   ./from-mac.sh [FOLDER]   copies what is the same in both, and shows what is left to do by hand
#   ./from-mac.sh done       once that is done, so that the next time only shows what is new
# AGENTS.md says which file here answers to which file there.
set -euo pipefail
shopt -s extglob
cd "$(dirname "$0")"
if [[ ${1-} == "done" ]]; then rm -rf .mac/done; cp -R .mac/shown .mac/done; exit; fi
mac=${1:-../blood-vivarium}
[[ -f $mac/panel_mac.m ]] || { echo "no macOS version in $mac" >&2; exit 1; }

# These files change on macOS first, never here. .mac/same/ has them as they last came, or as they are the first time.
[[ -d .mac/same ]] || { mkdir -p .mac/same; cp !(package).blood .mac/same/; }
for file in !(package).blood; do
  [[ -f $mac/$file ]] || { echo "$file isn't in $mac: remove it here, or take it there first." >&2; exit 1; }
  cmp -s "$mac/$file" "$file" || diff -u ".mac/same/$file" "$file" >&2 ||
    { echo "$file has changed here: take that to $mac first, then copy it from there." >&2; exit 1; }
done
for file in "$mac"/!(package).blood; do cmp -s "$file" "${file##*/}" || { cp "$file" .; echo "copied ${file##*/}"; }; done
cp !(package).blood .mac/same/
git add !(package).blood

# What the wallpaper must look like, for tests/likeness.sh.
app=$mac/Vivarium.app/Contents/MacOS/vivarium
if [[ -x $app ]]; then tests/likeness.sh --renew "$(cd "${app%/*}" && pwd)/vivarium"; else echo "no Vivarium.app there: tests/pictures/ stay as they are"; fi

# All the rest: as it was when it was last done here, and as it is now.
rm -rf .mac/shown
mkdir .mac/shown
cp "$mac"/{package.blood,*.h,*.m,*.inc,*.sh} .mac/shown/
[[ -d .mac/done ]] || { echo "First time here: nothing to compare with yet. ./from-mac.sh done keeps the macOS files for the next time."; exit; }
if diff -urN .mac/done .mac/shown; then echo "Nothing to do by hand."; else echo "Do the same here, by hand. Then: ./from-mac.sh done"; fi
