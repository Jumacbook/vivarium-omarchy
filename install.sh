#!/bin/sh
# Installs what build.sh made: `./install.sh` for you alone, in ~/.local and without a password.
# A package calls `DESTDIR=somewhere ./install.sh /usr`.
set -e
cd "$(dirname "$0")"
prefix=${1:-$HOME/.local}
to=${DESTDIR:-}$prefix
[ "$prefix" = /usr ] && units=$to/lib/systemd/user || units=$to/share/systemd/user

install -Dm755 build/vivarium "$to/lib/vivarium/vivarium"
install -Dm755 desktop/vivarium "$to/bin/vivarium"
mkdir -p "$to/share/applications" "$to/share/vivarium" "$units/graphical-session.target.wants"
for unit in vivarium.service vivarium-login.service; do sed "s|@PREFIX@|$prefix|" "desktop/$unit" > "$units/$unit"; done
ln -sf ../vivarium-login.service "$units/graphical-session.target.wants/"
sed "s|@PREFIX@|$prefix|" desktop/vivarium.desktop > "$to/share/applications/vivarium.desktop"
for size in 64 128 256 512; do
  install -Dm644 "build/icon-$size.png" "$to/share/icons/hicolor/${size}x$size/apps/vivarium.png"
done
# Only the code goes: the shell watches the words, and would lose sight of a folder that is made again.
rm -rf "$to/share/vivarium/vivarium.panel"/[0-9]*
cp -R build/vivarium.panel "$to/share/vivarium/"

if [ -z "${DESTDIR:-}" ]; then
  systemctl --user daemon-reload
  systemctl --user try-restart vivarium.service
  echo "Installed in $prefix. Run \`vivarium\`, or look for Vivarium in the launcher."
fi
