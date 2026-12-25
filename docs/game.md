<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# What is known about Zarch

## Disk

800 KB ADFS E format, one directory `!Zarch`. `tools/adfs_extract.py IMAGE [DIR]`
lists and extracts it.

- `!RunImage` makes room: it changes the CMOS settings and removes modules, then loads
  Percussion again and runs `Zarch`. The port does not need it. It leaves the voices
  numbered 1 WaveSynth-Beep, 2-5 Percussion-Soft, -Medium, -Snare, -Noise.
- `Zarch` is the game: absolute code, load address &8000, entry &DBA8, 97 KB. Not
  packed or protected. It modifies itself in places.

## Calls

OS_WriteC, OS_Byte (4, 15, 19, 112, 113, 126, 129, 200), OS_Word 21,3, OS_ReadLine,
OS_Mouse, OS_BinaryToDecimal, Sound_Configure, Sound_AttachVoice, Sound_Control.
&E1DC uses SWI &40186 to attach voices by name, but nothing calls it.

The screen is mode 13 (320x256, 256 colors) in two banks. The game writes into them
at fixed addresses, bank 1 at &1FD8000 and bank 2 at &1FEC000.

## Addresses

R11 is &1FEC0 almost everywhere and points at the variables:

| | |
|---|---|
| +&60 | position of the ship (x, y, z), then its velocity |
| +&84 | position of the camera, probably |
| +&1D4 | pictures drawn |
| +&1E0 | score |
| +&1E8 | best score |
| +&1EC | fuel, up to &1400 |
| +&266 | ships left |
| +&267 | the ship is intact |
| +&228 | heading of the ship, 2^32 is a full turn; from the right, clockwise |
| +&22C | its tilt |
| +&268 | last key, "p" while paused |
| +&269 | cheat keys are on |
| +&26C | attack wave, from 0 |
| +&270 | sound is on |
| +&271 | demo |
| +&26A | in the air |
| +&26E | smart bombs |
| +&273 | homing missiles |
| +&275 | mouse buttons |
| +&4400 | map, 256x256 bytes |
| +&14400 | objects that move, 32 bytes each |

Code:

| | |
|---|---|
| &DD5C | main loop: keys, movement, drawing, change of the bank |
| &A9CC | reads the mouse |
| &CED0 | draws a triangle: x0, y0, x1, y1, x2, y2 in R2-R7 or R0-R5 |
| &CD58 | shows the bank that is finished |
| &DADC | draws a horizontal line, R10 pixels of R8 at R11 |
| &C7D0 | draws the status line |
| &E260-&E3FC | sounds |

Holding U and T while pressing Q turns on cheat keys: L gives a ship, F fuel, and D
turns the demo on or off.

&F0E8 is 1 during the title and 3 after it.

## Steering

&C2C8 makes an angle and a distance from the mouse's position relative to (512, 512).
The angle becomes the heading, the distance the tilt: 0.35 degrees per unit, 180 at 511.
Up to a distance of 32 the tilt is 0, but the heading still follows. Heading and tilt go
half of the way with each picture.

## Timing

The main loop does not wait for the vertical sync, so the speed of the game is that
of the processor. `src/arm/cpu.cpp` counts the cycles of an ARM2 with MEMC at 8 MHz
and `machine.cpp` takes off what the video chip needs. The times of the operating
system's calls are estimates. This has not been compared with a real machine.
