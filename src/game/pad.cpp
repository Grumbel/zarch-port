// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "game/pad.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace game {

namespace {

using acorn::Machine;

// The game's variables, see docs/game.md.
constexpr uint32_t LAST_KEY = 0x20128, DEMO = 0x20131, TITLE = 0xF0E8;

constexpr float DEAD_ZONE = 0.24f;

// The game takes the mouse's direction from the middle as the heading of the ship
// and the distance as its tilt. Up to LEVEL the ship is level but still turns.
constexpr double UPSIDE_DOWN = 511, LEVEL = 32, PARKED = 28;

constexpr uint8_t ANY_KEY = 'n', ESCAPE = 27, RETURN = 13, DELETE = 127;
constexpr std::string_view LETTERS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789.-!";
constexpr int REPEAT_DELAY = 20, REPEAT_RATE = 5;  // frames

}  // namespace

PadButton pad_button_by_name(const std::string& name) {
  constexpr std::string_view NAMES[] = {"a", "b", "x", "y", "lb", "rb", "lt", "rt", "start", "back", "up", "down", "left", "right"};
  static_assert(std::size(NAMES) == size_t(PadButton::Count));
  return PadButton(std::find(std::begin(NAMES), std::end(NAMES), name) - std::begin(NAMES));
}

void Pad::button(PadButton b, bool down) {
  bool& state = down_[size_t(b)];
  if (state == down) return;
  state = down;
  auto held = [this](PadButton x) { return down_[size_t(x)]; };
  m_.mouse_button(Machine::SELECT, held(PadButton::RT), Machine::PAD);
  m_.mouse_button(Machine::MENU, held(PadButton::LT), Machine::PAD);
  m_.mouse_button(Machine::ADJUST, held(PadButton::A) || held(PadButton::RB), Machine::PAD);
  if (down) press(b);
  if (repeated_ == b && !down) repeated_ = PadButton::Count;
}

void Pad::press(PadButton b) {
  if (m_.reading_line()) {
    edit_name(b);
    if (b == PadButton::Up || b == PadButton::Down) { repeated_ = b; repeat_in_ = REPEAT_DELAY; }
    return;
  }
  const bool title = m_.memory.read32(TITLE) == 1;
  const bool demo = !title && m_.memory.read8(DEMO);
  const bool paused = !title && !demo && m_.memory.read8(LAST_KEY) == 'p';
  switch (b) {
    case PadButton::Start:
      m_.type(title || paused ? ANY_KEY : demo ? ESCAPE : uint8_t('p'));
      break;
    case PadButton::Back:
      if (demo || paused) m_.type(ESCAPE);
      break;
    case PadButton::A: m_.type(ANY_KEY); break;  // the mouse button does not count as a key
    case PadButton::B: m_.type(title || paused ? ANY_KEY : uint8_t('b')); break;
    case PadButton::X: case PadButton::LB: m_.type(title || paused ? ANY_KEY : uint8_t(' ')); break;
    default: break;
  }
}

// Up and down choose the last letter, right adds one, left removes it.
void Pad::edit_name(PadButton b) {
  const uint8_t last = m_.last_of_line();
  switch (b) {
    case PadButton::Up: case PadButton::Down: {
      if (!last) { m_.type(uint8_t(LETTERS.front())); break; }
      const size_t n = LETTERS.size(), at = LETTERS.find(char(last >= 'a' && last <= 'z' ? last - 32 : last));
      m_.type(DELETE);
      m_.type(uint8_t(at == LETTERS.npos ? LETTERS.front() : LETTERS[(at + (b == PadButton::Up ? 1 : n - 1)) % n]));
      break;
    }
    case PadButton::Right: m_.type(uint8_t(LETTERS.front())); break;
    case PadButton::Left: case PadButton::B: m_.type(DELETE); break;
    case PadButton::A: case PadButton::Start: m_.type(RETURN); break;
    default: break;
  }
}

void Pad::stick(float x, float y) {
  x_ = x;
  y_ = y;
}

void Pad::frame() {
  if (repeated_ != PadButton::Count && --repeat_in_ <= 0) {
    if (m_.reading_line()) edit_name(repeated_);
    repeat_in_ = REPEAT_RATE;
  }

  // The mouse is left alone while the stick is in the middle, so both can be used.
  const float length = std::hypot(x_, y_);
  if (length > DEAD_ZONE) {
    const double far = std::max(LEVEL, UPSIDE_DOWN * tilt_ / 180);
    const double amount = std::min(1.0f, (length - DEAD_ZONE) / (1 - DEAD_ZONE));
    const double distance = LEVEL + (far - LEVEL) * amount;
    m_.mouse_from_center(x_ / length * distance, -y_ / length * distance);
    steering_ = true;
  } else if (steering_) {
    // Level, but still in the same direction: the gun points there.
    m_.level_mouse(PARKED);
    steering_ = false;
  }
}

void Pad::release() {
  for (size_t i = 0; i < down_.size(); ++i) button(PadButton(i), false);
  stick(0, 0);
}

}  // namespace game
