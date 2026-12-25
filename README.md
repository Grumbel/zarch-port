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

| | |
|---|---|
| tilt and turn the ship | mouse |
| thrust | left button |
| weaker thrust, to hover | middle button |
| fire | right button |
| homing missile | Space (in the air) |
| smart bomb | B |
| pause / go on | P / any other key |
| sound off / on | Q / S |
| end the game | Escape |
| release the mouse | F12 |
| full screen | F11, Alt+Return |

The ship stays level when the mouse is in the middle; the further it is from there,
the more the ship tilts. `--mouse-speed` changes how far the mouse has to move.

## Speed

The game has no clock: it runs as fast as the processor draws, 12 to 14 pictures per
second on the emulated 8 MHz machine. `--cpu-speed 2` makes the picture smoother, but
the game faster as well.

High scores are lost at the end, as on the original.

## License

GPL-3.0-or-later. The system font and the sound system are taken from the RISC OS
sources (Apache-2.0, see the files). The game itself is not included.
