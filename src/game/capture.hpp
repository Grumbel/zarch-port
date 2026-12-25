// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Reads the 3D scene out of the running game. The game itself is not changed and
// still draws its own picture, as its speed depends on that. What it draws in 3D
// gets layer 0 of the screen, status, radar and text get layer 1.
#pragma once

#include "acorn/machine.hpp"
#include "game/scene.hpp"

#include <array>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <utility>

namespace game {

class Capture {
public:
  explicit Capture(acorn::Machine& machine);
  Capture(const Capture&) = delete;

  // The scene behind the picture that is shown, if it has one. `time` is in frames;
  // with `motion` it is a little earlier, between two pictures of the game.
  std::optional<Scene> scene(double time, bool motion) const;
  const World& world() const { return world_; }

private:
  struct Shot {
    Scene scene;
    double time = 0;
  };

  void called(uint32_t address);
  void object(Position at, Vec3 speed, uint32_t matrix, bool ship = false);
  void finish();
  void read_world();
  const Model* model(uint32_t address);
  Matrix matrix(uint32_t address);
  Position position(uint32_t address);
  Vec3 vector(uint32_t address, float one);
  int drawn_bank();

  acorn::Machine& m_;
  World world_;
  std::map<std::pair<uint32_t, uint8_t>, std::unique_ptr<const Model>> models_;  // by address and flags
  Scene next_;
  bool found_ = false;  // something for it
  std::array<std::shared_ptr<const Shot>, 2> banks_;
  std::deque<std::shared_ptr<const Shot>> last_;  // the newest at the end, without gaps
  double delay_ = 0;  // frames; a bit more than the time between two pictures
};

}  // namespace game
