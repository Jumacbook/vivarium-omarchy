#!/bin/bash
# The installed vivarium in your own Omarchy session: the command, the panel, systemd and the wallpapers together, for real.
# Your desktop moves by itself for half a minute, and ends with the vivarium on. Run it after ./install.sh. It needs jq.
set -uo pipefail
stills=$(realpath -m -- "${XDG_STATE_HOME:-$HOME/.local/state}/vivarium")
current=$HOME/.local/state/omarchy/current/background
settings=${XDG_CONFIG_HOME:-$HOME/.config}/vivarium/settings.json
unit=vivarium.service
failed=0
ok() { local what=$1; shift; if "$@"; then echo "ok  $what"; else echo "NO  $what"; failed=1; fi; }
no() { ! "$@"; }
soon() { for _ in {1..40}; do "$@" && return; sleep .1; done; return 1; }     # within four seconds
stays() { soon "$@" && sleep 2.5 && "$@"; }                                    # and not only for a moment
panel() { hyprctl layers -j | jq -e '[.[].levels[][].namespace] | index("omarchy-keyboard-panel")' > /dev/null; }
pictured() { [[ $(readlink "$current") == "$stills"/* ]]; }
alive() { [[ $(vivarium set '{}' 2> /dev/null) == *'"shown":true'* ]]; }
at_login() { systemctl --user -q is-enabled "$unit"; }
picture_left() { compgen -G "$stills/vivarium-*.png" > /dev/null; }
close() { omarchy-shell shell hideAll; soon no panel; }

vivarium on
soon pictured
kept=$(cat "$settings")
before=$(cat "$stills/previous-$(cat "${current%/*}/theme.name")")
yours() { [[ $(readlink "$current") == "$before" ]]; }

vivarium remove > /dev/null
ok "removed, it gives your wallpaper back" yours
ok "and leaves nothing at login" no at_login
ok "nor on the disk" test ! -e "$stills"
hash -r; command -v vivarium > /dev/null || "$(dirname "$0")/../install.sh" > /dev/null     # its own copy has gone too
vivarium
ok "the first time, the panel opens and stays open" stays panel
ok "the vivarium lives" alive
ok "it is among the wallpapers" stays pictured
ok "and at login" at_login
close
vivarium
ok "the next time, the panel opens and stays open too" stays panel
close

vivarium off
ok "off, your wallpaper is back" stays yours
ok "without a picture left behind" no picture_left
vivarium on
ok "on again" stays pictured
vivarium off; vivarium on; vivarium off
ok "however fast you change your mind, the last word wins" stays yours

vivarium on
soon pictured
systemctl --user -q disable --now "$unit"        # the switch of the panel, then a new session
systemctl --user start vivarium-login.service
ok "out of the session, it gives your wallpaper back" stays yours
ok "without a picture left behind" no picture_left
vivarium on
ok "started by hand, it stays out of the next session" no at_login
systemctl --user -q enable "$unit"
ok "your settings haven't changed" test "$(cat "$settings")" = "${kept/\"tool\":3/\"tool\":0}"      # it never starts with walls to draw
ok "and here it is again" stays pictured
vivarium set '{"paused": false}' > /dev/null       # on battery it rests, and sees too late that the bar has moved
edge=$(omarchy bar position) first=$(readlink "$current")
renewed() { [[ $(readlink "$current") != "$first" ]]; }
omarchy bar position "$([[ $edge == bottom ]] && echo top || echo bottom)" > /dev/null
soon renewed || soon renewed || soon renewed
ok "the bar moves, and the picture that Omarchy reads is made again" renewed
omarchy bar position "$edge" > /dev/null
vivarium set "$kept" > /dev/null                   # and now it may rest again
exit $failed
