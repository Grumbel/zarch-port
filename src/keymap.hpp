// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Host keyboard to the numbers of INKEY, and to characters.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>

inline int inkey_number(SDL_Scancode sc) {
  switch (sc) {
    case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return -1;
    case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return -2;
    case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: return -3;
    case SDL_SCANCODE_A: return -66; case SDL_SCANCODE_B: return -101;
    case SDL_SCANCODE_C: return -83; case SDL_SCANCODE_D: return -51;
    case SDL_SCANCODE_E: return -35; case SDL_SCANCODE_F: return -68;
    case SDL_SCANCODE_G: return -84; case SDL_SCANCODE_H: return -85;
    case SDL_SCANCODE_I: return -38; case SDL_SCANCODE_J: return -70;
    case SDL_SCANCODE_K: return -71; case SDL_SCANCODE_L: return -87;
    case SDL_SCANCODE_M: return -102; case SDL_SCANCODE_N: return -86;
    case SDL_SCANCODE_O: return -55; case SDL_SCANCODE_P: return -56;
    case SDL_SCANCODE_Q: return -17; case SDL_SCANCODE_R: return -52;
    case SDL_SCANCODE_S: return -82; case SDL_SCANCODE_T: return -36;
    case SDL_SCANCODE_U: return -54; case SDL_SCANCODE_V: return -100;
    case SDL_SCANCODE_W: return -34; case SDL_SCANCODE_X: return -67;
    case SDL_SCANCODE_Y: return -69; case SDL_SCANCODE_Z: return -98;
    case SDL_SCANCODE_SPACE: return -99; case SDL_SCANCODE_RETURN: return -74;
    case SDL_SCANCODE_ESCAPE: return -113;
    default: return 0;
  }
}

// What a key types with the host's keyboard layout, or 0.
inline uint8_t typed_character(SDL_Scancode sc, SDL_Keymod mod) {
  switch (sc) {
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return 13;
    case SDL_SCANCODE_BACKSPACE: case SDL_SCANCODE_DELETE: return 127;
    case SDL_SCANCODE_ESCAPE: return 27;
    default: break;
  }
  const SDL_Keycode k = SDL_GetKeyFromScancode(sc, mod, false);
  return k >= 32 && k < 127 ? uint8_t(k) : 0;
}
