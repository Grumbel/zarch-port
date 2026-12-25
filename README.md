<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Zarch

Port of the Acorn Archimedes game *Zarch* (David Braben/Superior Software, 1987)
to Linux. The original code runs on an emulated ARM2; the parts of RISC OS that it
calls are reimplemented, and picture, sound and input go through SDL3. No RISC OS
ROM is needed, but the disk is, as an ADF image:

    nix run . -- "Zarch (1987)(Superior Software).adf"

or, with SDL3 installed:

    cmake -B build && cmake --build build
    build/zarch DISK

`--help` shows all options.

## Controls

Press a key at the title to start; without one, the game shows its demo. Click into
the window to let the game have the mouse.

| | Mouse and keyboard | Gamepad |
|---|---|---|
| tilt and turn the ship | mouse | left stick |
| thrust | left button | right trigger |
| weaker thrust, to hover | middle button | left trigger |
| fire | right button | A, right shoulder |
| homing missile (in the air) | Space | X, left shoulder |
| smart bomb | B | B |
| pause / go on | P / any other key | Start |
| end the game | Escape | Back while paused |
| leave the demo | Escape | Start or Back |
| type a name | | D-pad: up and down choose a letter, right adds, left removes one; A when done |
| sound off / on | Q / S | |
| release the mouse | F12 | |
| full screen | F11, Alt+Return | |
| OpenGL / original graphics | F10 | |

The ship stays level when the mouse is in the middle; the further it is from there,
the more the ship tilts. `--mouse-speed` changes how far the mouse has to move.

## Graphics

The landscape and everything in it are drawn with OpenGL 3.3 (or OpenGL ES 3.0) at the
resolution of the window, and move smoothly between the pictures of the game.

- `--rows 120` shows the land up to the horizon, up to 240 are possible; the original
  stops after 9 rows of tiles. After 128 rows the world, which is round, begins to repeat.
- `--original-motion` leaves the movement out; this also shows the game about 80 ms earlier
- `--original` starts with the original's graphics; F10 changes at any time

See [docs/graphics.md](docs/graphics.md).

## VR

    nix run . -- --vr DISK

shows the game in a headset, through the OpenXR runtime that is set up (SteamVR, Monado,
...). The land lies before you like a model on a table, 2 m wide, with the ship about 1 m
away; status and radar float over it. The window shows the game as without VR.

| | Keyboard | Gamepad |
|---|---|---|
| make the present place and direction of the head the seat | Ctrl+R | Y |
| larger / smaller world | Up / Down | D-pad up / down |
| sit higher / lower | Right / Left | D-pad right / left |

- `--vr-tile 100` starts with tiles of 100 cm instead of 8
- `--rows 60` shows the land all around, 60 tiles far, instead of the table. As
  everything around you then moves, this is harder on the stomach.

A gamepad is recommended, since the keyboard cannot be seen. Without Nix, VR needs the OpenXR
loader, X11, GL and EGL; `-DZARCH_OPENXR=OFF` builds without it.

## Gamepad

The stick tilts the ship by up to 90 degrees; `--stick-tilt 180` lets it turn upside
down, as with the mouse, and less than 90 makes it tamer. When the stick is let go, the
ship levels out and keeps its heading. Gamepads can be plugged in at any time; the first
one is used.

## Speed

The game has no clock: it runs as fast as the processor draws, 12 to 14 pictures per
second on the emulated 8 MHz machine. `--cpu-speed 2` makes the picture smoother, but
the game faster as well.

High scores are lost at the end, as on the original.

## License

GPL-3.0-or-later. The system font and the sound system are taken from the RISC OS
sources (Apache-2.0, see the files). The game itself is not included.
