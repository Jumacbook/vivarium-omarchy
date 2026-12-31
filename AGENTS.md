# Vivarium for Omarchy

A living wallpaper written in [Blood](https://github.com/anomalyco/blood), with its settings panel in the bar of Omarchy. It is
the twin of a macOS app, https://github.com/Jumacbook/vivarium-macos, looked for in `../blood-vivarium` unless you say otherwise.
**Both stay as close as possible**: the same creatures, the same look, the same settings with the same words, order and defaults.

## A change goes in both

1. Make it in the macOS version, and test it there as its own AGENTS.md says. Without a Mac, tell what it does in an
   [issue](https://github.com/Jumacbook/vivarium-omarchy/issues): it will be made there first.
2. Run `./from-mac.sh`. It copies the simulation, draws the reference pictures again, and shows what has changed in the files that
   can't be shared.
3. Bring that here by hand:

   | | macOS | here |
   |---|---|---|
   | simulation, commands and their tests | `*.blood` | the same files: they never change here first |
   | how everything looks | `shader.metal.inc` | `shaders/`: same names, same order |
   | window, screens, frames, mouse and fingers | `host_mac.m` | `host_linux.c`, `render_gl.c`, `hyprland.c`, `loop.c`, `shot.c` |
   | settings, their limits and defaults | `panel_mac.m` (`USUAL`, `recall`), `next_frame` in `host_mac.m` | `control.c` (`USUAL`, `NUMBERS`), `viv_wait` in `host_linux.c` |
   | panel | `panel_mac.m` | `panel/code/Panel.qml`, its words in `panel/i18n/` in French and English |
   | pause on battery | `panel_mac.m` (`watchPower`) | `control.c` |
   | start at login | `panel_mac.m` (`SMAppService`) | `desktop/vivarium.service`, which the panel enables or disables; when it is out, or can't live, `vivarium-login.service` gives the wallpaper back |
   | darkness behind the bar | `desktop_mac.h` | `shade` in `shaders/gel.frag` |

   Only here: `omarchy.c`, because a picture of the vivarium is the current wallpaper as far as Omarchy knows, for the colours of its
   bar and for its lock screen; and `desktop/vivarium`, the command.
4. Build, test, look at it, on Omarchy. Then `./from-mac.sh done`.

## Build and test

`./build.sh` makes `build/`, `./install.sh` puts it in `~/.local` and restarts the wallpaper. Then:

| | checks | needs |
|---|---|---|
| `~/.blood/bin/blood test` | the simulation | nothing |
| `tests/likeness.sh` | the same creatures and the same look as on macOS | ImageMagick |
| `tests/launcher.sh` | the `vivarium` command | nothing |
| `tests/hand.sh` | what the creatures get of the mouse and of a finger | nothing |
| `tests/settings.sh` | the settings, their file and their socket | a Wayland session, `jq`, Python |
| `tests/omarchy.sh` | its place among Omarchy's wallpapers and themes | a Hyprland session, `jq` |
| `tests/session.sh` | all of it together, once installed: command, panel, login | your own Omarchy session, `jq` |

Omarchy's screensaver hides the vivarium, which then draws nothing, and the last two tests fail: move the mouse first.

`packaging/build.sh` makes the package in a clean container, with the first four.

To know how many frames it draws, and what they cost, stop its service while it is alive, and run it by hand: `systemctl --user stop
vivarium`, then `VIVARIUM_STATS=1 build/vivarium`. It says so every five seconds.

## Rules

- Plain, direct code; comments say why, in English. No name of a user, folder or computer anywhere.
- A setting exists in both versions, or doesn't exist. Its words exist in French and in English, under the same key.
- The wallpaper costs nothing when nobody sees it: no timer or frame may survive a pause or a window in full screen.
- Whatever happens, the user gets the previous wallpaper back: when the vivarium is turned off, removed, or doesn't start with the session.
- The bar shows a flask. There is no fish in this vivarium.

## Release

Write the new version in `package.blood`, in `packaging/PKGBUILD` and in the command of `README.md`, then push to `main`. GitHub
Actions builds and tests the packages for both processors, and publishes them as a release when that version has none yet.

The page that presents Vivarium runs the simulation and the shaders of this folder: https://github.com/Jumacbook/vivarium. Its AGENTS.md
says how it takes a new version, and which command there holds the number.
