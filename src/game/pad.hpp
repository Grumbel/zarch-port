// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Zarch with a gamepad. The game itself only knows mouse and keyboard.
#pragma once

#include "acorn/machine.hpp"

#include <array>
#include <cstdint>
#include <string>

namespace game {

enum class PadButton { A, B, X, Y, LB, RB, LT, RT, Start, Back, Up, Down, Left, Right, Count };

// By the name used in scripts ("a", "lb", "start", ...); Count if there is none.
PadButton pad_button_by_name(const std::string& name);

class Pad {
public:
  explicit Pad(acorn::Machine& machine) : m_(machine) {}

  // How far the ship tilts with the stick at its end, in degrees up to 180.
  void set_tilt(double degrees) { tilt_ = degrees; }

  void button(PadButton button, bool down);
  void stick(float x, float y);  // -1 to 1, right and down
  void frame();                  // before each frame
  void release();                // everything, as when the gamepad is unplugged

private:
  void press(PadButton button);
  void edit_name(PadButton button);

  acorn::Machine& m_;
  double tilt_ = 90;
  float x_ = 0, y_ = 0;
  bool steering_ = false;
  std::array<bool, size_t(PadButton::Count)> down_{};
  PadButton repeated_ = PadButton::Count;
  int repeat_in_ = 0;
};

}  // namespace game
