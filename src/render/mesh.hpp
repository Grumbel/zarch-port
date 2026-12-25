// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The triangles of a scene, seen from its eye, with the game's colors and light.
#pragma once

#include "game/scene.hpp"

#include <cstdint>
#include <vector>

namespace render {

struct Vertex {
  game::Vec3 at;  // from the eye
  float layer;    // lies on top of what is in the same place with a lower one
  uint8_t color[4];
};

// The part of the world that is shown. The original's is 9 to 18 tiles
// ahead and 6 to each side.
struct Extent {
  float near_edge = 9, far_edge = 18, side = 6;
  bool all_sides = false;  // it is not looked at from the origin, but from everywhere
  game::Vec3 viewer;       // about there
  float spread = 0;  // if not 0, only what is within `spread` * z + 2 to each side
};

void build(const game::Scene& scene, const game::World& world, const Extent& extent, std::vector<Vertex>& out);

}  // namespace render
