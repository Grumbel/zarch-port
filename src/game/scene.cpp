// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "game/scene.hpp"

#include <cmath>

namespace game {

namespace {

constexpr float SAME = 0.75f;  // tiles between where an object was and should have been
constexpr float JUMP = 4;      // farther than anything moves in one picture

Vec3 mix(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
Vec3 unit(Vec3 v) {
  const float length = std::sqrt(dot(v, v));
  return length > 1e-6f ? v * (1 / length) : v;
}
Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

Matrix mix(const Matrix& a, const Matrix& b, float t) {
  Matrix m;
  m.x = unit(mix(a.x, b.x, t));
  m.y = mix(a.y, b.y, t);
  m.y = unit(m.y - m.x * dot(m.x, m.y));
  m.z = cross(m.x, m.y);
  if (dot(m.z, b.z) < 0) m.z = m.z * -1;
  return m;
}

// Large turns look better as jumps.
bool near(const Matrix& a, const Matrix& b) { return dot(a.x, b.x) > 0 && dot(a.y, b.y) > 0 && dot(a.z, b.z) > 0; }

}  // namespace

Position operator+(Position a, Vec3 b) {
  auto add = [](uint32_t p, float d) { return p + uint32_t(int64_t(std::llround(double(d) * TILE))); };
  return {add(a.x, b.x), add(a.y, b.y), add(a.z, b.z)};
}

Scene between(const Scene& from, const Scene& to, float part) {
  const Vec3 way = to.eye - from.eye;
  if (from.ground != to.ground || dot(way, way) > JUMP * JUMP) return to;
  Scene out = to;
  out.eye = from.eye + way * part;
  for (size_t i = 0; i < out.turning.size(); ++i)
    if (near(from.turning[i], to.turning[i])) out.turning[i] = mix(from.turning[i], to.turning[i], part);

  for (Object& object : out.objects) {
    const Position expected = object.at + object.speed * -1;
    const Object* before = nullptr;
    float best = SAME * SAME;
    for (const Object& o : from.objects) {
      const Vec3 d = o.at - expected;
      if (dot(d, d) < best) { best = dot(d, d); before = &o; }
    }
    if (!before) {
      object.at = object.at + object.speed * (part - 1);
      continue;
    }
    object.at = before->at + (object.at - before->at) * part;
    if (near(before->rotation, object.rotation)) object.rotation = mix(before->rotation, object.rotation, part);
  }
  for (Particle& p : out.particles) p.at = p.at + p.speed * (part - 1);
  return out;
}

}  // namespace game
