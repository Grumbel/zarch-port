<!-- SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com> -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The 3D graphics of Zarch

Axes: x to the right, y down, z forward. The world has 256 x 256 tiles and no edges;
2^24 is a tile. Angles are 32 bits for a turn, matrices have 2^31 for 1. Products and
quotients come from tables of logarithms (&17C90).

## Camera and landscape

- The camera (+&210) has the x of the ship and never sinks below y = 0; it does not
  turn. The eye is 14 tiles before the ship. A picture position is 160 + 256 x / z,
  80 + 256 y / z.
- &A8FC computes the height of a corner of the tiles from eight sines, never below
  the sea at &5600000. The landing pad is x, z < 8.
- &A45C draws the landscape from z = 18 to 9 and x = -6 to 6, from far to near. A tile
  is two triangles of one color, from its height and bit 5 of the map (infected), plus
  one step of light for each row nearer, and more on slopes that face left.
- Colors are 12 bits, &RGB. The screen has two bits for each and two in common (&A81C).

## Things

- Map (+&4400): the lower 6 bits choose the building from the table at &B89C, bit 4 is
  a ruin, &B a radar, which has a dish (&118AC) 1.5 tiles above it.
- A model: number of points, number of triangles, offset of these, flags (1 turns, 2 has a
  shadow; the game changes this for the ship), points; triangles of normal, three
  points, color. &BD98 draws the one at +&1D0 with the matrix at R3.
- Light: 0 to 15 steps by how far up the normal points, one more if it points left,
  less one for every two tiles of distance.
- Shadows are the triangles moved straight down to the ground, in black.
- Particles (+&600): position, speed, time left, flags with the color in the lowest byte;
  &40000 is a model, with &80000 &113E8, otherwise &EF7C.
- Everything goes into a list for each row (&A3FC), which is drawn after the row.

## With OpenGL

The game runs as before and draws its own picture, because its speed depends on the time
this takes. `src/game/capture.cpp` watches the calls of the routines above and keeps what
is needed when the bank changes. Its watched calls also set the layer of what is written
to the screen: 0 for 3D, which becomes transparent, 1 for status, radar and text, which are put
over the picture of OpenGL.

`src/render/mesh.cpp` makes the triangles from that. Different from the original:

- a depth buffer instead of the lists; shadows are cut along the tiles, so that they lie
  on the ground
- the edges of the landscape stay where they are and do not follow the tiles; light
  changes smoothly
- between two pictures of the game everything moves on (`game::between`). This shows the
  game by the time of its slowest recent picture later, about 80 ms. The ship is moved
  relative to the eye, everything else in the world.
- `--rows` draws more of the world; the light then fades over the longer distance, and
  the last quarter ends in darkness

## VR

- The world is shrunk around the head: `render::Headset::tile` is the size of a tile. As
  this does not change what one eye sees, the ship is where the game has it for any size.
  `raised` lifts the seat, to look at the land more from above.
- Without `--rows`, the land is a table of 24 x 24 tiles, 5 to 29 before the eye. With it,
  the land goes as far to all sides. Triangles that face away are not left out, as there is
  a depth buffer and each eye sees others.
- Status and radar are two panels, and the whole picture is one while there is text
  (`has_text`). They have a depth, too, so that the ship can be before them.
- The headset sets the rhythm (`Frontend::run_vr`), and the game does its frames when they
  are due.

To test without a headset: the script command `eyes FILE YAW PITCH X Y Z` draws both eyes
without a runtime. Monado has a simulated headset; `headset FILE` saves what it gets:

    XRT_COMPOSITOR_NULL=1 SIMULATED_ENABLE=1 monado-service
    XR_RUNTIME_JSON=.../openxr_monado.json build/zarch --offscreen --vr --script FILE DISK
