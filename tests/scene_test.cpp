// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Movement between two pictures, and the triangles of a made-up landscape.
#include "game/scene.hpp"
#include "render/mesh.hpp"

#include <cmath>
#include <cstdio>

namespace {

int failures = 0;

void expect(const char* what, bool ok) {
  if (ok) return;
  printf("failed: %s\n", what);
  ++failures;
}

bool close(game::Vec3 a, game::Vec3 b, float by = 1e-3f) {
  const game::Vec3 d = a - b;
  return dot(d, d) < by * by;
}

uint32_t tiles(double n) { return uint32_t(int64_t(std::llround(n * game::TILE))); }

}  // namespace

int main() {
  game::Model square;  // flat, one tile wide
  square.points = {{-0.5f, 0, -0.5f}, {0.5f, 0, -0.5f}, {0.5f, 0, 0.5f}, {-0.5f, 0, 0.5f}};
  square.faces = {{{0, -1, 0}, {0, 1, 2}, {8, 8, 8}, 0}, {{0, -1, 0}, {0, 2, 3}, {8, 8, 8}, 0}};
  square.turns = square.shadow = true;

  // Over the edge of the world, where positions start again from 0.
  game::Scene a, b;
  a.ground = b.ground = true;
  a.map = b.map = std::make_shared<const std::vector<uint8_t>>(size_t(256 * 256));
  a.eye = {tiles(-0.25), 0, tiles(10)};
  b.eye = {tiles(0.25), 0, tiles(10)};
  game::Matrix turned;  // by 90 degrees less a bit, around y
  const float angle = 1.5f;
  turned.x = {std::cos(angle), 0, std::sin(angle)};
  turned.z = {-std::sin(angle), 0, std::cos(angle)};
  a.objects = {{&square, {tiles(1), tiles(3), tiles(22)}, {0.5f, 0, 0}, {}}, {&square, {tiles(-3), tiles(3), tiles(22)}, {}, {}}};
  b.objects = {{&square, {tiles(-3), tiles(3), tiles(22)}, {}, {}}, {&square, {tiles(1.5), tiles(3), tiles(22)}, {0.5f, 0, 0}, turned}};
  b.particles = {{{tiles(2), tiles(1), tiles(24)}, {0, 1, 0}, 0xFFFFFF}};
  const game::Scene half = between(a, b, 0.5f);
  expect("the eye is half way", close(half.eye - game::Position{0, 0, tiles(10)}, {}));
  expect("objects that change places in the list are found", close(half.objects[1].at - half.eye, {1.25f, 3, 12}) && close(half.objects[0].at - half.eye, {-3, 3, 12}));
  expect("half of the turn", close(half.objects[1].rotation.x, {std::cos(angle / 2), 0, std::sin(angle / 2)}));
  expect("particles come from where they were", close(half.particles[0].at - half.eye, {2, 0.5f, 14}));
  expect("the end is the second picture", close(between(a, b, 1).objects[1].at - b.objects[1].at, {}));
  game::Scene far = b;
  far.eye.x += tiles(50);
  expect("no movement after a jump", between(a, far, 0.5f).eye.x == far.eye.x);

  // As fast as the ship can be, next to an enemy.
  game::Scene c = b, d = b;
  c.objects = {{&square, c.eye + game::Vec3{0, 1, 14}, {}, {}, true}};
  d.eye = c.eye + game::Vec3{4, 0, 2};
  d.objects = {{&square, d.eye + game::Vec3{0.2f, 1, 14}, {}, {}, false}, {&square, d.eye + game::Vec3{0, 1.5f, 14}, {}, {}, true}};
  for (const float part : {0.0f, 0.3f, 0.9f}) {
    const game::Scene s = between(c, d, part);
    expect("the ship stays before the eye", close(s.objects[1].at - s.eye, {0, 1 + part / 2, 14}));
  }

  // Hills of up to one tile.
  game::World world;
  world.heights.resize(256 * 256);
  for (size_t i = 0; i < world.heights.size(); ++i) world.heights[i] = tiles(4 + double(i * 7919 % 100) / 100);
  std::vector<render::Vertex> mesh;
  const render::Extent extent;
  build(half, world, extent, mesh);
  double area = 0;
  bool inside = true, shadows = false;
  for (size_t i = 0; i < mesh.size(); i += 3) {
    const game::Vec3 u = mesh[i + 1].at - mesh[i].at, v = mesh[i + 2].at - mesh[i].at;
    if (mesh[i].layer == 0) area += std::abs(double(u.x * v.z - u.z * v.x)) / 2;
    if (mesh[i].layer == 1) shadows = true;
    if (mesh[i].layer <= 1)
      for (size_t k = i; k < i + 3; ++k) {
        const game::Vec3 p = mesh[k].at;
        inside = inside && std::abs(p.x) <= extent.side + 1e-3f && p.z >= extent.near_edge - 1e-3f && p.z <= extent.far_edge + 1e-3f && p.y > 3.999f && p.y < 5.001f;
      }
  }
  expect("the landscape has the size of the original's", std::abs(area - 12 * 9) < 0.01);
  expect("ground and shadows end at its edges", inside);
  expect("there are shadows", shadows);
  if (!failures) printf("ok\n");
  return failures ? 1 : 0;
}
