#!/bin/bash
# The settings, the socket of the panel and the pause on battery, on a wallpaper of its own: another home, another
# socket, and power supplies that exist only here. Run it in a session, after ./build.sh. It needs jq and python.
set -uo pipefail
cd "$(dirname "$(readlink -f "$0")")/.." || exit

if [[ ${1-} != inside ]]; then
  export desktop=$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY T
  T=$(mktemp -d)
  trap 'rm -rf "$T"' EXIT
  unshare --map-root-user --mount --net "$PWD/tests/settings.sh" inside
  exit
fi

export HOME=$T XDG_CONFIG_HOME=$T/not/yet/config XDG_STATE_HOME=$T/state XDG_RUNTIME_DIR=$T/run WAYLAND_DISPLAY=$desktop
file=$XDG_CONFIG_HOME/vivarium/settings.json
bad=0
mkdir -m 700 "$T/run"
mkdir -p "$T"/power/{AC,BAT0,mouse}
put() { printf '%s\n' "$2" > "$T/power/$1"; }
put AC/type Mains; put AC/online 1
put BAT0/type Battery; put BAT0/present 1
put mouse/type Battery; put mouse/scope Device
mount --bind "$T/power" /sys/class/power_supply

start() {
  build/vivarium 2>> "$T/log" &
  wallpaper=$!
  for _ in {1..80}; do [[ -S $T/run/vivarium.sock ]] && build/vivarium panel '{}' > /dev/null 2>&1 && return; sleep .1; done
  echo "NO  it starts"; cat "$T/log"; exit 1
}
stop() { kill "$wallpaper"; wait "$wallpaper"; }
say() { build/vivarium panel "$1" > /dev/null || { echo "NO  it answers $1"; bad=1; }; }
is() {                               # is "what should be true" QUESTION ANSWER
  local got
  got=$(build/vivarium panel '{}' | jq -c "$2")
  if [[ $got == "$3" ]]; then echo "ok  $1"; else echo "NO  $1: $got, not $3"; bad=1; fi
}
expect() { if [[ $2 == "$3" ]]; then echo "ok  $1"; else echo "NO  $1: $2, not $3"; bad=1; fi; }
plugged() {                          # writes it, then tells everyone as the kernel would
  put AC/online "$1"
  python3 -c '
import socket
s = socket.socket(socket.AF_NETLINK, socket.SOCK_DGRAM, 15)
s.sendto(b"change@/devices/AC\0ACTION=change\0SUBSYSTEM=power_supply\0", (0, 1))'
  sleep .3
}
resting='[.paused, .resting]'

start
is "a first launch: 80 %, 60 %, 55 %, all twelve species" '[.crowd, .tall, .mood, .species, .speed]' '[0.128,133.3,0.55,4095,1]'
is "it lives when plugged in" "$resting" '[false,false]'

plugged 0; is "it rests on battery" "$resting" '[true,true]'
plugged 0; is "and still does at the next news of the battery" "$resting" '[true,true]'
plugged 1; is "plugged in, it lives again" "$resting" '[false,false]'
plugged 0; say '{"paused": false}'; is "brought back to life by hand on battery" "$resting" '[false,false]'
plugged 0; is "it stays so until the next unplugging" "$resting" '[false,false]'
plugged 1; plugged 0; is "then rests again" "$resting" '[true,true]'
say '{"restOnBattery": false}'; is "unless told not to" "$resting" '[false,false]'
say '{"restOnBattery": true}'; is "or told to" "$resting" '[true,true]'
plugged 1; say '{"paused": true}'; plugged 0; plugged 1
is "a pause by hand outlives the battery" "$resting" '[true,false]'
say '{"paused": false}'

say '{"crowd": 99, "tall": -5, "tool": 77, "scene": 1.9, "species": -1, "unknown": [1, {}]}'
is "values out of reach stop at the edge" '[.crowd, .tall, .tool, .scene, .species]' '[0.3,45,6,1,4095]'
for line in 'nonsense' '[]' '"text"' '{"mood": ' ''; do build/vivarium panel "$line" > /dev/null && { echo "NO  it accepts $line"; bad=1; }; done
is "nonsense is refused, and changes nothing" '[.crowd, .mood]' '[0.3,0.55]'
say '{"crowd": "many", "species": "all", "mood": null, "paused": "no"}'
is "nor does a word in place of a number" '[.crowd, .species, .mood, .paused]' '[0.3,4095,0.55,false]'
say $'{\n  "dim": 0.75\n}'; is "a request may be written on several lines" .dim 0.75
say "{\"mood\": 0.25, \"filler\": \"$(printf '%.0s.' {1..1900})\"}"; is "a long line is heard" .mood 0.25
python3 - "$T/run/vivarium.sock" <<'PY'
import socket, sys, time
def visit():
    s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); return s
crowd = [visit() for _ in range(40)]                    # more than it can hear
crowd[0].sendall(b"x" * 5000)                           # a line without an end
crowd[1].sendall(b'{"dim": 0.')                         # a line in two parts
time.sleep(.2)
crowd[1].sendall(b'5}\n')
time.sleep(.2)
PY
is "it survives a crowd, and hears a line in two parts" .dim 0.5

say '{"tool": 3, "ground": 2}'
for _ in {1..50}; do [[ $(jq .ground "$file" 2> /dev/null) == 2 ]] && break; sleep .1; done     # it is written a little later
expect "the settings are kept in a folder that didn't exist" "$(jq -c '[.mood, .dim, .ground]' "$file")" '[0.25,0.5,2]'
build/vivarium 2>> "$T/log"; expect "only one lives at a time" $? 1
stop; start
is "they come back at the next launch, but not the drawing tool" '[.mood, .dim, .ground, .tool]' '[0.25,0.5,2,0]'
say '{"reset": true}'; is "and the original ones on demand" '[.crowd, .tall, .mood, .dim, .ground, .species]' '[0.128,133.3,0.55,0,0,4095]'
say '{"shade": 0.4, "restOnBattery": false, "tab": 2}'; say '{"reset": true}'
is "which leave the desktop as it was chosen" '[.shade, .restOnBattery, .tab]' '[0.4,false,2]'
say '{"mood": 0.35, "tool": 6}'; stop; start
is "a change made just before leaving is kept, but not the eraser" '[.mood, .tool]' '[0.35,0]'
mkdir "$T/dotfiles"; mv "$file" "$T/dotfiles/"; ln -s "$T/dotfiles/settings.json" "$file"
say '{"mood": 0.45}'; stop; start
expect "and written where a link leads, for those who keep their settings elsewhere" "$(readlink "$file") $(jq .mood "$file")" "$T/dotfiles/settings.json 0.45"
stop; rm "$file"; echo '{"mood": 0.1' > "$file"; start
is "a damaged file gives the original settings" .mood 0.55
kill -9 "$wallpaper"; wait "$wallpaper" 2> /dev/null; start
is "it starts again after a brutal end" .mood 0.55
stop; expect "it leaves politely" $? 0
exit $bad
