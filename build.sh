#!/bin/sh
# Builds the wallpaper in build/vivarium and its panel for Omarchy's bar in build/vivarium.panel/.
set -e
cd "$(dirname "$0")"
export PATH="$PATH:$HOME/.blood/bin"
mkdir -p build
shared=$(pkg-config --variable=pkgdatadir wayland-protocols)
: > build/protocols-licence.txt
for xml in "$shared/stable/viewporter/viewporter.xml" "$shared/stable/xdg-shell/xdg-shell.xml" \
           "$shared/stable/tablet/tablet-v2.xml" "$shared/staging/cursor-shape/cursor-shape-v1.xml" \
           "$shared/unstable/xdg-output/xdg-output-unstable-v1.xml" protocols/wlr-layer-shell-unstable-v1.xml; do
  name=$(basename "$xml" .xml)
  wayland-scanner client-header "$xml" "build/$name.h"
  wayland-scanner private-code "$xml" "build/$name.c"
  sed -n '/<copyright>/,/<\/copyright>/p' "$xml" >> build/protocols-licence.txt
done
blood build --release --opt 3 -o build/vivarium

# The shell only loads the code of a panel again when its path changes: its folder is named after its content.
panel=build/vivarium.panel
code=$(cksum panel/code/Panel.qml | cut -d' ' -f1)
rm -rf "$panel"
mkdir -p "$panel/pictures" "$panel/$code"
cp panel/code/* "$panel/$code/"
cp -R panel/i18n "$panel/"
version=$(sed -n 's/^ *version: "\(.*\)"/\1/p' package.blood)
sed "s|\"code/|\"$code/|; s|@VERSION@|$version|" panel/manifest.json > "$panel/manifest.json"
build/vivarium portraits "$panel/pictures"
build/vivarium previews "$panel/pictures"

# The icon is a close-up of the wallpaper itself, as on macOS.
build/vivarium shot build/shot.png 30 2 species=8 scene=2 tall=34 mood=60 2>/dev/null
magick build/shot.png -gravity center -crop 1024x1024+0+0 +repage \
  \( -size 1024x1024 xc:none -fill white -draw 'roundrectangle 0,0,1023,1023,228,228' \) -compose DstIn -composite build/icon.png
for size in 64 128 256 512; do magick build/icon.png -resize ${size}x$size "build/icon-$size.png"; done
echo "Built version $version in $PWD/build. Next: ./install.sh"
