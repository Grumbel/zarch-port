// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// OpenXR has y up and looks along -z; the game has y down and look along z.
#pragma once

#include "render/renderer.hpp"

#include <openxr/openxr.h>

#include <cmath>

namespace vr {

struct Seat {
  game::Vec3 position;  // in the runtime's space, with the game's axes
  float heading = 0;    // to the right
};

inline game::Vec3 position(const XrVector3f& p) { return {p.x, -p.y, -p.z}; }

// The rows are the eye's axes: right, down, forward.
inline game::Matrix axes(const XrQuaternionf& q) {
  return {{1 - 2 * (q.y * q.y + q.z * q.z), -2 * (q.x * q.y + q.w * q.z), -2 * (q.x * q.z - q.w * q.y)},
           {-2 * (q.x * q.y - q.w * q.z), 1 - 2 * (q.x * q.x + q.z * q.z), 2 * (q.y * q.z + q.w * q.x)},
           {-2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y)}};
}

inline render::Eye eye(const XrPosef& pose, const Seat& seat) {
  const float c = std::cos(seat.heading), s = std::sin(seat.heading);
  const game::Matrix to_seat{{c, 0, -s}, {0, 1, 0}, {s, 0, c}};
  render::Eye e;
  e.rotation = axes(pose.orientation) * transposed(to_seat);
  e.position = to_seat * (position(pose.position) - seat.position);
  return e;
}

// Pitch and roll stay as they are, so that the horizon is level.
inline Seat seat(const XrPosef& left, const XrPosef& right) {
  Seat s;
  s.position = (position(left.position) + position(right.position)) * 0.5f;
  const game::Vec3 forward = axes(left.orientation).z + axes(right.orientation).z;
  s.heading = std::atan2(forward.x, forward.z);
  return s;
}

}  // namespace vr
