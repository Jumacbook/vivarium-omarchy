#!/bin/sh
# What the creatures get of the mouse and of a finger. Run it after ./build.sh; it needs no screen.
set -e
cd "$(dirname "$0")/.."
test=$(mktemp)
trap 'rm -f "$test"' EXIT
# shellcheck disable=SC2046
clang -std=c23 -D_GNU_SOURCE -DWL_EGL_PLATFORM -fsigned-char -pthread -I. -Ibuild -Wall -Wextra -Wno-unused-parameter -UNDEBUG \
  tests/hand.c loop.c control.c hyprland.c omarchy.c render_gl.c shot.c build/*-v[0-9].c build/viewporter.c build/xdg-shell.c \
  $(pkg-config --libs wayland-client wayland-egl egl glesv2 libpng json-c) -lm -o "$test"
"$test"
