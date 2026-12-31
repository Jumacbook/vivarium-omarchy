# Vivarium

A living wallpaper for [Omarchy](https://omarchy.org): a small ecosystem of soft creatures, with its settings in the bar.

![The vivarium on an Omarchy desktop, with its panel open](docs/vivarium.jpg)

Nothing here is a video. Each creature is a body of a few dozen grains held together by its own rules, and lives its life: flowers
filter the plankton, grazers nibble the flowers, hunters chase the grazers, giants chase the hunters, cleaners eat what is left.
They smell each other, flee, feed, split in two and die. Your mouse, or your finger on a touch screen, can push them, gather them,
feed them, or draw walls in their way.

| | |
|---|---|
| ![Under water, among the rocks](docs/underwater.jpg) | ![In space, in a crystal maze](docs/space.jpg) |

- **Twelve species** to mix as you like, in three sceneries: night, space and under water, with a maze or rocks if you want.
  Now and then one of them dies out: untick it, then tick it again, and it is back.
- **A panel in the bar** that follows your theme, in English and in French: speed, population, size, colours, what the mouse does…
- **One wallpaper among the others.** Choose another one and the vivarium goes to sleep; your lock screen shows a picture of it.
- **Light when it can be.** It stops when a window in full screen hides it, and rests on battery unless you say otherwise.

There is a page with [the wallpaper running in the browser](https://jumacbook.github.io/vivarium/), if you want to see it move first.
On a Mac, take its twin: [vivarium-macos](https://github.com/Jumacbook/vivarium-macos).

## Install

You need Omarchy 4.6 or later, on a PC (`x86_64`) or an ARM computer (`aarch64`), with graphics that speak OpenGL ES 3. The
Raspberry Pi 4 is too small for it.

The packages are signed. The first time, tell pacman to trust their key:

```bash
curl -fsSLO https://raw.githubusercontent.com/Jumacbook/vivarium-omarchy/main/packaging/jumacbook.asc
sudo pacman-key --add jumacbook.asc
sudo pacman-key --lsign-key FF9A9ABE31532C296C2BC1135EE6DDED48885B95
```

Then copy the command of the [latest release](https://github.com/Jumacbook/vivarium-omarchy/releases/latest). It looks like this one:

```bash
sudo pacman -U "https://github.com/Jumacbook/vivarium-omarchy/releases/download/v1.0.2/vivarium-1.0.2-1-$(uname -m).pkg.tar.zst"
vivarium
```

Give pacman the address, as here, rather than a file that you have downloaded: it checks the signature, and `omarchy update` won't
look in the AUR for another package of the same name. I have none there.

The flask appears in the bar: click on it for the settings, right-click to pause. A theme that brings its own bar hides it:
`vivarium` puts it there too.

On a touch screen, your finger replaces the mouse on the wallpaper. While the creatures are awake, a double tap there is for them:
to open the wallpapers of Omarchy that way, pause the vivarium, or choose No effect in the Mouse tab. A double-click still opens
them. Draw walls and Erase keep every click and every tap for the walls, even on a paused vivarium.

From then on, the vivarium comes back each time you log in, unless you say otherwise in the Desktop tab. To update, run the command
of the new release. To remove it, `sudo pacman -R vivarium`: you get your previous wallpaper back.

## Commands

| | |
|---|---|
| `vivarium` | brings the wallpaper to life and opens its panel |
| `vivarium on`, `off`, `toggle` | the vivarium, or the wallpaper you had before |
| `vivarium pause` | pauses it, or lets it live again |
| `vivarium set '{"speed": 2, "scene": 1}'` | changes settings and prints them all |
| `vivarium shot FILE.png 30 7 species=12` | a picture of the world number 7 after 30 seconds |

They are easy to bind to a key. On another Hyprland desktop, the wallpaper works without the panel: use `vivarium set`. If it
doesn't come back when you log in, add `vivarium on` to what that desktop runs at login.

## Build it yourself

For you alone, in `~/.local`, once [Blood 0.0.25](https://github.com/anomalyco/blood/releases/tag/v0.0.25) is unpacked in
`~/.blood/bin`:

```bash
sudo pacman -S --needed clang imagemagick json-c libglvnd libpng mesa wayland wayland-protocols
./build.sh && ./install.sh
```

`vivarium remove` takes it away again. Do that before you install the package, or yours would hide it.

`packaging/build.sh` makes the packages of a release in a clean container, with podman. [AGENTS.md](AGENTS.md) says how the code is
organised and tested.

## What has been tried

It is developed on an Omarchy 4.6 virtual machine, on `aarch64`, where a virtual touch screen plays the part of a real one. The
packages for both processors pass the same tests and draw the same creatures, to the last grain. If something looks wrong on your
Intel, AMD or NVIDIA graphics, please [tell me](https://github.com/Jumacbook/vivarium-omarchy/issues), with the output of
`journalctl --user -u vivarium`.

## Licence

[MIT](LICENSE). The program contains parts of Blood, whose licences come with the package.
