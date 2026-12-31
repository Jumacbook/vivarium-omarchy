#!/bin/bash
# The `vivarium` command: what it joins the first time, what it leaves to you after that, and the wallpaper that it
# gives back. Stand-ins play systemd, Omarchy and the wallpaper itself: it needs no screen, and touches nothing of yours.
# Run it after ./build.sh.
set -uo pipefail
cd "$(dirname "$(readlink -f "$0")")/.." || exit
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir -p "$T"/{tools,systemd,omarchy,bin,lib/vivarium,share/vivarium/vivarium.panel}
for tool in bash cat cp dirname basename find install ln mkdir mv readlink realpath rm sed stat touch; do ln -s "$(command -v $tool)" "$T/tools/"; done
cp desktop/vivarium "$T/bin/"

echo '#!/bin/bash' > "$T/tools/sleep"            # nobody has to wait
cat > "$T/lib/vivarium/vivarium" <<'SH'
#!/bin/bash
[[ $1 == panel && -e $HOME/alive ]] || exit 1
stills=$HOME/.local/state/vivarium current=$HOME/.local/state/omarchy/current
case $2 in
  *true*)
    echo true > "$HOME/alive"
    if [[ -d $current && $(readlink "$current/background") != "$stills"/* ]]; then
      mkdir -p "$stills"
      readlink "$current/background" > "$stills/previous-$(cat "$current/theme.name")"
      touch "$stills/vivarium-1.png"
      omarchy-theme-bg-set "$stills/vivarium-1.png"
    fi ;;
  *false*)
    echo false > "$HOME/alive"
    [[ ! -d $current ]] || omarchy-theme-bg-set "$(cat "$stills/previous-$(cat "$current/theme.name")")" ;;
esac
echo "{\"shown\":$(cat "$HOME/alive")}"
SH
cat > "$T/systemd/systemctl" <<'SH'
#!/bin/bash
shift; [[ $1 != -q ]] || shift
case "$*" in
  "enable vivarium.service") touch "$HOME/enabled" ;;
  "disable vivarium.service") rm -f "$HOME/enabled" ;;
  "disable --now vivarium.service") rm -f "$HOME/enabled" "$HOME/alive" ;;
  "is-active vivarium.service") if [[ -e $HOME/alive ]]; then echo active; elif [[ -e $HOME/broken ]]; then echo failed; else echo inactive; fi ;;
  "start vivarium.service") [[ -e $HOME/broken ]] || echo false > "$HOME/alive" ;;
  "reset-failed vivarium.service" | "is-active graphical-session.target" | daemon-reload) ;;
  *) echo "systemctl $*?" >> "$HOME/surprises" ;;
esac
SH
cat > "$T/omarchy/omarchy" <<'SH'
#!/bin/bash
case "$*" in
  "bar put vivarium.panel --section right") touch "$HOME/bar" ;;
  "plugin remove vivarium.panel --yes") rm -f "$HOME/bar" "$HOME/.config/omarchy/plugins/vivarium.panel" ;;
  *) echo "omarchy $*?" >> "$HOME/surprises" ;;
esac
SH
cat > "$T/omarchy/omarchy-theme-bg-set" <<'SH'
#!/bin/bash
# The shell does nothing when it believes that this wallpaper is already there.
[[ $(cat "$HOME/believes" 2> /dev/null) != "$1" ]] || exit 0
ln -nsf "$1" "$HOME/.local/state/omarchy/current/background"
echo "$1" > "$HOME/believes"
SH
cat > "$T/omarchy/omarchy-theme-bg-next" <<'SH'
#!/bin/bash
omarchy-theme-bg-set "$HOME/next.png"
SH
cat > "$T/omarchy/omarchy-shell" <<'SH'
#!/bin/bash
[[ $* == "shell selectedBackground" ]] || { echo ok; exit; }
if [[ -e $HOME/meanwhile ]]; then mv "$HOME/meanwhile" "$HOME/ran"; bash "$HOME/ran"; fi
cat "$HOME/believes" 2> /dev/null
[[ ! -e $HOME/read ]] || mv "$HOME/read" "$HOME/believes"         # it knows its wallpaper some time after it has started
SH
printf '#!/bin/bash\necho "$*" > "$HOME/told"\n' > "$T/omarchy/omarchy-notification-send"
chmod +x "$T"/{tools/sleep,systemd/*,omarchy/*,lib/vivarium/*}

home() {
  export HOME=$T/home-$1 PATH=$T/systemd:$T/tools XDG_RUNTIME_DIR=$T/home-$1
  unset XDG_STATE_HOME XDG_CONFIG_HOME
  mkdir "$HOME"
}
vivarium() { "$T/bin/vivarium" "$@" > /dev/null 2>&1; }
restart() {                                      # the session: systemd starts what it was told to, then vivarium-login.service
  rm -f "$HOME"/{alive,believes}
  readlink "$current" > "$HOME/read"             # the shell of Omarchy starts at the same time
  if [[ -e $HOME/enabled && ! -e $HOME/broken ]]; then
    [[ $(readlink "$current") == */vivarium-1.png ]] && echo true > "$HOME/alive" || echo false > "$HOME/alive"
  fi
  vivarium login
  [[ ! -e $HOME/read ]] || mv "$HOME/read" "$HOME/believes"
}
theme() {                                        # each one comes back with its last wallpaper, as long as that file is there
  readlink "$current" > "$HOME/last-$(cat "$theme")"
  echo "$1" > "$theme"
  local last
  last=$(cat "$HOME/last-$1" 2> /dev/null)
  [[ -f $last ]] || last=$HOME/$1.png
  omarchy-theme-bg-set "$last"
}
now() {
  [[ -e $HOME/enabled ]] && echo -n "at login, " || echo -n "not at login, "
  if [[ ! -e $HOME/alive ]]; then echo -n "stopped"; elif [[ $(cat "$HOME/alive") == true ]]; then echo -n "alive"; else echo -n "asleep"; fi
  [[ -e $current ]] || return
  local wallpaper
  wallpaper=$(readlink "$current")
  echo -n ", ${wallpaper##*/}"
  [[ $(cat "$HOME/believes") == "$wallpaper" ]] || echo -n " but the shell doesn't know it"
}
failed=0
is() { if [[ $(now) == "$2" ]]; then echo "ok  $1"; else echo "NO  $1: $(now), and not: $2"; failed=1; fi; }
ok() { local what=$1; shift; if "$@"; then echo "ok  $what"; else echo "NO  $what"; failed=1; fi; }
no() { ! "$@"; }

home omarchy
PATH=$T/omarchy:$PATH
current=$HOME/.local/state/omarchy/current/background
theme=${current%/*}/theme.name
link=$HOME/.config/omarchy/plugins/vivarium.panel
mkdir -p "${current%/*}"
echo night > "$theme"
touch "$HOME"/{chosen,next,night,day}.png
omarchy-theme-bg-set "$HOME/chosen.png"
vivarium
is "the first time, it joins the session" "at login, alive, vivarium-1.png"
ok "and the bar" test -e "$HOME/bar" -a -e "$link"
restart
is "it comes back with the session" "at login, alive, vivarium-1.png"

systemctl --user -q disable vivarium.service     # the switch of the panel
restart
is "switched off, it stays out and gives the wallpaper back" "not at login, stopped, chosen.png"
vivarium on
is "started by hand, it stays out of the next session" "not at login, alive, vivarium-1.png"
vivarium login
is "and nothing disturbs it" "not at login, alive, vivarium-1.png"
echo "'$T/bin/vivarium' on" > "$HOME/meanwhile"
restart
is "even started by your own script as the session opens" "not at login, alive, vivarium-1.png"
rm "$HOME/bar"
before=$(stat -c %i "$link")
vivarium
is "nor does the launcher change that choice" "not at login, alive, vivarium-1.png"
ok "but it puts the flask back in the bar" test -e "$HOME/bar"
ok "without a new link, or the shell would close the panel" test "$(stat -c %i "$link")" = "$before"
ln -sfn "$HOME" "$link"
vivarium
ok "unless it leads elsewhere" test "$(readlink "$link")" = "$(realpath "$T/share/vivarium/vivarium.panel")"
omarchy plugin remove vivarium.panel --yes       # from Omarchy's own menu
vivarium off
vivarium on
is "on doesn't undo that choice either" "not at login, alive, vivarium-1.png"
ok "nor bring the flask back" test ! -e "$HOME/bar" -a ! -e "$link"
vivarium
ok "the launcher does" test -e "$HOME/bar" -a -e "$link"

theme day
vivarium on
is "it follows the themes" "not at login, alive, vivarium-1.png"
restart
is "each one gets its own wallpaper back" "not at login, stopped, day.png"
theme night
is "and no frozen picture with another theme" "not at login, stopped, night.png"
vivarium on
rm "$HOME/night.png"
restart
is "a wallpaper that is gone is replaced by the next one" "not at login, stopped, next.png"
ok "off says when there is nothing to turn off" no vivarium off

systemctl --user -q enable vivarium.service
vivarium on
rm "$HOME/alive"                                 # it crashed
vivarium off
is "off also takes a frozen picture away" "at login, stopped, next.png"
vivarium on
touch "$HOME/broken"
restart
is "when it can't start any more, the wallpaper comes back" "at login, stopped, next.png"
ok "on says so" no vivarium on
ok "even without a terminal" test -s "$HOME/told"
omarchy-theme-bg-set "$HOME/chosen.png"; rm "$HOME/broken"
vivarium on
rm "$HOME/alive"; touch "$HOME/broken"
vivarium on
is "and gives back the wallpaper it had frozen" "at login, stopped, chosen.png"
rm "$HOME/broken"
restart
is "repaired, it waits to be asked" "at login, asleep, chosen.png"
vivarium toggle
is "toggle turns it on" "at login, alive, vivarium-1.png"
vivarium toggle
is "and off" "at login, asleep, chosen.png"
vivarium on
rm "$HOME/alive"; touch "$HOME/omarchy-tiny"
ok "it stays out of Omarchy's Tiny mode" no vivarium on
rm "$HOME/omarchy-tiny"
restart
is "and comes back after it" "at login, alive, vivarium-1.png"
vivarium remove
is "remove leaves nothing at login" "not at login, stopped, chosen.png"
ok "nor in the bar" test ! -e "$HOME/bar" -a ! -e "$link"
ok "nor on the disk" test ! -e "$HOME/.local/state/vivarium"
vivarium
is "and the next time is a first time again" "at login, alive, vivarium-1.png"
ok "it asked for nothing else" no cat "$HOME/surprises" 2> /dev/null

home elsewhere
current=$HOME/none
vivarium
is "on another desktop, on joins the session" "at login, alive"
vivarium off
is "and off leaves it" "not at login, stopped"
vivarium on
rm "$HOME/alive"                                 # it crashed
vivarium off
is "even after a crash" "not at login, stopped"

home own
./install.sh > /dev/null
ok "install.sh puts it in the home" test -x "$HOME/.local/bin/vivarium"
"$HOME/.local/bin/vivarium" remove > /dev/null
ok "and remove takes all of it away" test -z "$(find "$HOME/.local" ! -type d)"
exit $failed
