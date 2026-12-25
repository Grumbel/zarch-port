// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Checks the conversion of a headset's poses to the game's axes.
#include "vr/pose.hpp"

#include <cstdio>

using game::Vec3;

static int failures = 0;

static void near(const char* what, const Vec3& a, const Vec3& b) {
  const Vec3 d = a - b;
  if (game::dot(d, d) < 1e-8f) return;
  printf("%s: %g %g %g instead of %g %g %g\n", what, a.x, a.y, a.z, b.x, b.y, b.z);
  ++failures;
}

// Angles in OpenXR's sense: around x lifts the view, around y turns it to the left.
static XrPosef pose(float x, float y, float z, float angle, Vec3 at) {
  const float s = std::sin(angle / 2);
  return {{x * s, y * s, z * s, std::cos(angle / 2)}, {at.x, at.y, at.z}};
}

int main() {
  constexpr float A = 0.5f, H = 1.57079633f;
  const float c = std::cos(A), s = std::sin(A);
  // Where the eye sees a point, given as right, down, forward.
  const Vec3 ahead{0, 0, 1};
  near("straight", vr::eye(pose(0, 0, 0, 0, {}), {}).rotation * ahead, ahead);
  near("turned right", vr::eye(pose(0, 1, 0, -A, {}), {}).rotation * ahead, {-s, 0, c});
  near("looking up", vr::eye(pose(1, 0, 0, A, {}), {}).rotation * ahead, {0, s, c});
  near("tilted right", vr::eye(pose(0, 0, 1, -A, {}), {}).rotation * Vec3{0, -1, 0}, {-s, -c, 0});
  near("position", vr::eye(pose(0, 0, 0, 0, {1, 2, 3}), {}).position, {1, -2, -3});

  // From the seat, the head that defined it is in the middle and looks ahead.
  const XrPosef l = pose(0, 1, 0, -H, {4, 1, 1.97f}), r = pose(0, 1, 0, -H, {4, 1, 2.03f});
  const vr::Seat seat = vr::seat(l, r);
  near("seat ahead", vr::eye(l, seat).rotation * ahead, ahead);
  near("seat left eye", vr::eye(l, seat).position, {-0.03f, 0, 0});
  near("seat right eye", vr::eye(r, seat).position, {0.03f, 0, 0});
  return failures != 0;
}
