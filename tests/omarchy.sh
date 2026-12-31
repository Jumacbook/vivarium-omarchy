#!/bin/bash
# The vivarium among the wallpapers of Omarchy: turned on and off, with other wallpapers and themes chosen at the
# worst moments. Each case has a home of its own, where stand-ins play Omarchy. All of them live at the same time,
# for half a minute. Run it in a Hyprland session, after ./build.sh: sway sends no frames to those that others hide.
# It needs jq.
set -uo pipefail
cd "$(dirname "$(readlink -f "$0")")/.." || exit
desktop=$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
mkdir "$T/bin" "$T/said"

cat > "$T/bin/omarchy-theme-bg-set" <<'SH'
#!/bin/bash
# The shell shows the wallpaper first, then moves the link. On a busy computer, the next command may be faster.
picture=$(realpath -- "$1")
[[ -f $picture ]] || exit 1
if [[ $picture == */vivarium-*.png ]]; then touch "$HOME/setting"; sleep .4; fi
exec 9> "$HOME/lock"
change() { flock 9; sleep "$1"; ln -nsf "$picture" "$HOME/.local/state/omarchy/current/background"; }
if [[ -e $HOME/clip ]]; then change .8 & else change .3; fi          # before a clip, the command ends at once
SH
cat > "$T/bin/omarchy-theme-bg-next" <<'SH'
#!/bin/bash
omarchy-theme-bg-set "$HOME/next.png"
SH
chmod +x "$T"/bin/*

theme() {                            # the name comes first, then the last wallpaper of that theme if it still exists
  local picture
  readlink "$current/background" > "$HOME/last-$(< "$current/theme.name")"
  echo "$1" > "$current/theme.name"
  sleep .8
  picture=$(cat "$HOME/last-$1" 2> /dev/null)
  [[ -f $picture ]] || picture=$HOME/$1.png
  ln -nsf "$picture" "$current/background"
}
start() {
  build/vivarium 2>> "$HOME/log" &
  wallpaper=$!
  for _ in {1..80}; do [[ -S $XDG_RUNTIME_DIR/vivarium.sock ]] && say '{}' && return; sleep .1; done
}
stop() { kill "$wallpaper"; wait "$wallpaper"; }
say() { build/vivarium panel "$1" > /dev/null 2>&1; }
on() { say '{"shown": true}'; }
off() { say '{"shown": false}'; }
now() {                              # whether it lives, and the current wallpaper
  local picture
  picture=$(basename "$(readlink "$current/background")")
  echo "$(build/vivarium panel '{}' | jq .shown) ${picture/vivarium-[12].png/vivarium}"
}
becomes() {                          # in time, and for good: it stays so for that many seconds. No timer lasts longer than 6
  local since=
  for _ in {1..32}; do
    if [[ $(now) != "$2" ]]; then since=; elif ((SECONDS - ${since:=$SECONDS} >= ${3:-3})); then echo "ok  $1"; return; fi
    sleep .5                         # more often, all these cases would slow each other down
  done
  echo "NO  $1: $(now), not $2"; cat "$HOME/log"
}

try() {
  export HOME=$T/$1 XDG_RUNTIME_DIR=$T/$1/run WAYLAND_DISPLAY=$desktop PATH=$T/bin:$PATH
  unset XDG_STATE_HOME XDG_CONFIG_HOME
  current=$HOME/.local/state/omarchy/current
  stills=$HOME/.local/state/vivarium
  mkdir -p "$current" && mkdir -m 700 "$XDG_RUNTIME_DIR"
  touch "$HOME"/{night,day,chosen,next}.png
  echo night > "$current/theme.name"
  ln -s "$HOME/chosen.png" "$current/background"
  "$1"
  kill "$wallpaper"
}
living() { start; say '{"paused": true}'; on; becomes "it takes its place among the wallpapers" "true vivarium" 1; }

on_then_off() { start; on; off; becomes "on, then off at once" "false chosen.png"; }
on_then_off_later() { start; on; sleep .5; off; becomes "on, then off half a second later" "false chosen.png"; }
setting() { for _ in {1..200}; do [[ -e $HOME/setting ]] && return; sleep .05; done; }      # its picture is on its way
on_then_off_late() {
  start; on; setting
  off; becomes "on, then off just as its picture takes its place" "false chosen.png"
}
off_then_on() { living; off; on; becomes "off, then on at once" "true vivarium"; }
restarted() {
  living; stop; start; becomes "it comes back at the next login" "true vivarium" 1
  off; becomes "and still knows which wallpaper it replaced" "false chosen.png"
}
other_wallpaper() {
  living; say '{"scene": 1}'; sleep 2
  omarchy-theme-bg-set "$HOME/next.png"
  becomes "another wallpaper, chosen while it was about to renew its picture" "false next.png"
  if compgen -G "$stills/vivarium-*.png" > /dev/null; then echo "NO  it leaves no picture behind"; else echo "ok  it leaves no picture behind"; fi
}
other_wallpaper_late() {
  living; rm "$HOME/setting"; say '{"scene": 1}'; setting
  omarchy-theme-bg-set "$HOME/next.png"
  becomes "another wallpaper, chosen just as its new picture takes its place" "false next.png"
}
other_wallpaper_after_a_clip() {
  living; rm "$HOME/setting"; touch "$HOME/clip"; say '{"scene": 1}'; setting
  omarchy-theme-bg-set "$HOME/next.png"
  becomes "the same, with a clip that comes first" "false next.png"
}
two_other_wallpapers() {
  living; rm "$HOME/setting"; say '{"scene": 1}'; setting
  omarchy-theme-bg-set "$HOME/next.png"; sleep .1; omarchy-theme-bg-set "$HOME/night.png"
  becomes "two others, one right after the other: the last one stays" "false night.png"
}
on_then_other_wallpaper() {
  start; on; setting
  omarchy-theme-bg-set "$HOME/next.png"
  becomes "on, then another wallpaper before it has taken its place" "false next.png"
}
off_while_painting() { living; say '{"scene": 1}'; sleep 2.6; off; becomes "off while it renews its picture" "false chosen.png"; }
other_theme() {
  living; theme day; becomes "another theme while it is paused" "true vivarium" 7
  off; becomes "which has its own wallpaper to go back to" "false day.png"
  theme night; becomes "then the first theme again: it stays asleep" "false night.png" 7
}
other_theme_alive() { living; say '{"paused": false}'; theme day; becomes "another theme while it lives" "true vivarium" 7; }
there_and_back() {
  living; theme day; becomes "there" "true vivarium" 7; theme night; becomes "and back between two themes" "true vivarium" 7
  off; becomes "then off, to the first wallpaper of all" "false chosen.png"
}
there_and_back_at_once() {
  living; say '{"scene": 1}'; sleep 1.4; theme day; theme night
  becomes "and back at once, while it renews its picture" "true vivarium" 7
}
behind_a_link() {
  mkdir "$HOME/elsewhere"; ln -s "$HOME/elsewhere" "$stills"
  living; off; becomes "with its folder behind a link" "false chosen.png"
}
before_behind_a_link() {
  ln -s "$HOME" "$HOME/elsewhere"; ln -nsf "$HOME/elsewhere/chosen.png" "$current/background"
  living; off; on; becomes "off, then on at once, with the wallpaper from before behind a link" "true vivarium"
}
renewed() {
  living
  local first; first=$(readlink "$current/background")
  say '{"scene": 1}'
  for _ in {1..60}; do [[ $(readlink "$current/background") == "$first" ]] || break; sleep .2; done
  if [[ $(readlink "$current/background") == "$first" ]]; then echo "NO  another scenery, another picture"
  else becomes "another scenery, another picture" "true vivarium" 1; fi
}
gone() { living; rm "$HOME/chosen.png"; off; becomes "a wallpaper that is gone is replaced by the next one" "false next.png"; }
gone_then_on() { living; rm "$HOME/chosen.png"; off; on; becomes "then on at once" "true vivarium"; }

cases=(renewed gone gone_then_on on_then_off on_then_off_later on_then_off_late off_then_on restarted
  other_wallpaper other_wallpaper_late other_wallpaper_after_a_clip two_other_wallpapers on_then_other_wallpaper off_while_painting
  other_theme other_theme_alive there_and_back there_and_back_at_once behind_a_link before_behind_a_link)
for one in "${cases[@]}"; do (try "$one") > "$T/said/$one" 2> /dev/null & done
wait
cd "$T/said" || exit
cat "${cases[@]}"
! grep -q '^NO' "${cases[@]}"
