// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// SDL's gamepads for game::Pad. The first one is used until it is unplugged.
#pragma once

#include "game/pad.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>

class Gamepad {
public:
  explicit Gamepad(game::Pad& pad) : pad_(pad) {}
  Gamepad(const Gamepad&) = delete;
  ~Gamepad() { if (device_) SDL_CloseGamepad(device_); }

  void event(const SDL_Event& e) {
    switch (e.type) {
      case SDL_EVENT_GAMEPAD_ADDED: open(); break;
      case SDL_EVENT_GAMEPAD_REMOVED:
        if (!ours(e.gdevice.which)) break;
        SDL_CloseGamepad(device_);
        device_ = nullptr;
        pad_.release();
        open();
        break;
      case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (ours(e.gbutton.which))
          if (const game::PadButton b = translate(SDL_GamepadButton(e.gbutton.button)); b != game::PadButton::Count) pad_.button(b, e.gbutton.down);
        break;
      default: break;
    }
  }

  // Sticks and triggers, before each frame.
  void poll() {
    if (!device_) return;
    pad_.stick(axis(SDL_GAMEPAD_AXIS_LEFTX), axis(SDL_GAMEPAD_AXIS_LEFTY));
    trigger(game::PadButton::LT, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, left_);
    trigger(game::PadButton::RT, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, right_);
  }

private:
  bool ours(SDL_JoystickID id) const { return device_ && SDL_GetGamepadID(device_) == id; }

  void open() {
    int count = 0;
    if (SDL_JoystickID* ids = device_ ? nullptr : SDL_GetGamepads(&count)) {
      for (int i = 0; !device_ && i < count; ++i) device_ = SDL_OpenGamepad(ids[i]);
      SDL_free(ids);
    }
  }

  float axis(SDL_GamepadAxis a) const { return std::max(-1.0f, float(SDL_GetGamepadAxis(device_, a)) / 32767); }

  // Two thresholds, so that it does not flutter.
  void trigger(game::PadButton b, SDL_GamepadAxis a, bool& down) {
    down = axis(a) > (down ? 0.2f : 0.3f);
    pad_.button(b, down);
  }

  static game::PadButton translate(SDL_GamepadButton b) {
    using game::PadButton;
    switch (b) {
      case SDL_GAMEPAD_BUTTON_SOUTH: return PadButton::A;
      case SDL_GAMEPAD_BUTTON_EAST: return PadButton::B;
      case SDL_GAMEPAD_BUTTON_WEST: return PadButton::X;
      case SDL_GAMEPAD_BUTTON_NORTH: return PadButton::Y;
      case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return PadButton::LB;
      case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return PadButton::RB;
      case SDL_GAMEPAD_BUTTON_START: return PadButton::Start;
      case SDL_GAMEPAD_BUTTON_BACK: return PadButton::Back;
      case SDL_GAMEPAD_BUTTON_DPAD_UP: return PadButton::Up;
      case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return PadButton::Down;
      case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return PadButton::Left;
      case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return PadButton::Right;
      default: return PadButton::Count;
    }
  }

  game::Pad& pad_;
  SDL_Gamepad* device_ = nullptr;
  bool left_ = false, right_ = false;
};
