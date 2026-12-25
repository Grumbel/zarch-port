// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// A virtual gamepad through SDL to the mouse that the game sees.
#include "gamepad.hpp"

#include <cstdio>

namespace {

struct Mouse { int x, y; unsigned buttons; };

Mouse mouse(acorn::Machine& m) {
  m.memory.write32(0x8000, 0xEF00001C);  // SWI OS_Mouse
  m.cpu.r[15] = 0x8000;
  m.cpu.step();
  return {int(m.cpu.r[0]), int(m.cpu.r[1]), m.cpu.r[2]};
}

int failures = 0;

void expect(const char* what, Mouse is, Mouse should) {
  if (std::abs(is.x - should.x) <= 1 && std::abs(is.y - should.y) <= 1 && is.buttons == should.buttons) return;
  printf("%s: %d,%d,%u instead of %d,%d,%u\n", what, is.x, is.y, is.buttons, should.x, should.y, should.buttons);
  ++failures;
}

}  // namespace

int main() {
  // Real gamepads are left out.
  SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x1987/0x1987");
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  if (!SDL_Init(SDL_INIT_GAMEPAD)) { printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
  SDL_VirtualJoystickDesc desc;
  SDL_INIT_INTERFACE(&desc);
  desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
  desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  desc.vendor_id = desc.product_id = 0x1987;
  desc.name = "Test";
  const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
  SDL_Joystick* joystick = SDL_OpenJoystick(id);
  if (!joystick) { printf("virtual joystick: %s\n", SDL_GetError()); return 1; }

  {
    acorn::Machine machine;
    game::Pad pad(machine);
    Gamepad gamepad(pad);
    auto update = [&] {
      SDL_UpdateJoysticks();
      SDL_Event e;
      while (SDL_PollEvent(&e))
        gamepad.event(e);
      gamepad.poll();
      pad.frame();
      return mouse(machine);
    };
    auto axis = [&](SDL_GamepadAxis a, float v) { SDL_SetJoystickVirtualAxis(joystick, a, Sint16(v * 32767)); };
    auto button = [&](SDL_GamepadButton b, bool down) { SDL_SetJoystickVirtualButton(joystick, b, down); };

    axis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -1);
    axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -1);
    const Mouse start = update();
    expect("untouched", start, {640, 512, 0});
    axis(SDL_GAMEPAD_AXIS_LEFTX, 1);
    expect("right: 90 degrees", update(), {512 + 255, 512, 0});
    axis(SDL_GAMEPAD_AXIS_LEFTX, 0.1f);
    expect("let go: level, to the right", update(), {512 + 28, 512, 0});
    machine.mouse_move(20, 30);
    expect("the mouse moves on", update(), {560, 542, 0});
    axis(SDL_GAMEPAD_AXIS_LEFTX, 0);
    axis(SDL_GAMEPAD_AXIS_LEFTY, -1);
    pad.set_tilt(180);
    expect("ahead: 180 degrees", update(), {512, 1023, 0});
    axis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 1);
    expect("thrust", update(), {512, 1023, 4});
    button(SDL_GAMEPAD_BUTTON_SOUTH, true);
    expect("and fire", update(), {512, 1023, 5});
    button(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true);
    update();
    button(SDL_GAMEPAD_BUTTON_SOUTH, false);
    expect("two buttons fire", update(), {512, 1023, 5});
    SDL_CloseJoystick(joystick);
    SDL_DetachVirtualJoystick(id);
    expect("unplugged", update(), {512, 540, 0});
  }
  SDL_Quit();
  if (!failures) printf("ok\n");
  return failures ? 1 : 0;
}
