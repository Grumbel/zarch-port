// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "acorn/vdu.hpp"

#include "acorn/font.hpp"

#include <algorithm>

namespace acorn {

namespace {

constexpr int UNITS = 4;  // of the graphics coordinates per pixel

int parameters(uint8_t code) {
  switch (code) {
    case 1: case 17: case 22: return 1;
    case 18: case 31: return 2;
    case 19: case 25: return 5;
    case 28: case 29: return 4;
    case 24: return 8;
    case 23: return 9;
    default: return 0;
  }
}

// Color 0-63 (BBGGRR) to the bits of a pixel; the tint is left as it is.
uint8_t with_color(uint8_t pixel, uint8_t c) {
  return uint8_t((pixel & 3) | (c & 1) << 2 | (c >> 1 & 1) << 4 | (c >> 2 & 1) << 5 | (c >> 3 & 1) << 6 | (c >> 4 & 1) << 3 | (c >> 5 & 1) << 7);
}

int16_t coordinate(const uint8_t* p) { return int16_t(p[0] | p[1] << 8); }

}  // namespace

Vdu::Vdu(std::vector<uint8_t>& screen, std::vector<uint8_t>& layers) : screen_(screen), layers_(layers) {
  for (size_t i = 0; i < std::size(SYSTEM_FONT); ++i) std::copy_n(SYSTEM_FONT[i], 8, font_[i + 32].begin());
}

void Vdu::write(uint8_t c) {
  if (!wanted_) {
    if (c >= 32) { character(c); return; }
    queue_[0] = c;
    queued_ = 1;
    wanted_ = parameters(c);
    if (wanted_) return;
  } else {
    queue_[queued_++] = c;
    if (--wanted_) return;
  }
  execute(queue_);
}

void Vdu::execute(const uint8_t* q) {
  switch (q[0]) {
    case 0: case 1: case 2: case 3: case 6: case 7: case 27: break;
    case 4: at_graphics_ = false; break;
    case 5: at_graphics_ = true; break;
    case 8:
      if (at_graphics_) gx_ -= 8 * UNITS;
      else if (x_ > 0) --x_;
      else if (y_ > 0) { --y_; x_ = COLUMNS - 1; }
      break;
    case 9:
      if (at_graphics_) gx_ += 8 * UNITS;
      else if (++x_ == COLUMNS) { x_ = 0; line_down(); }
      break;
    case 10:
      if (at_graphics_) gy_ -= 8 * UNITS;
      else line_down();
      break;
    case 11:
      if (at_graphics_) gy_ += 8 * UNITS;
      else if (y_ > 0) --y_;
      break;
    case 13:
      if (at_graphics_) gx_ = 0;
      else x_ = 0;
      break;
    case 12: case 16:
      fill(row_pointer(0), BANK, q[0] == 16 || at_graphics_ ? graphics_back_ : text_back_);
      if (q[0] == 16) break;
      [[fallthrough]];
    case 30:
      if (at_graphics_) { gx_ = 0; gy_ = HEIGHT * UNITS - 1; }
      else x_ = y_ = 0;
      break;
    case 31:
      if (at_graphics_) { gx_ = q[1] * 8 * UNITS; gy_ = HEIGHT * UNITS - 1 - q[2] * 8 * UNITS; }
      else if (q[1] < COLUMNS && q[2] < ROWS) { x_ = q[1]; y_ = q[2]; }
      break;
    case 17: {
      uint8_t& color = q[1] & 0x80 ? text_back_ : text_;
      color = with_color(color, q[1]);
      break;
    }
    case 18: {
      if (q[1]) { ++unsupported; last_unsupported = 18; }
      uint8_t& color = q[2] & 0x80 ? graphics_back_ : graphics_;
      color = with_color(color, q[2]);
      break;
    }
    case 20: text_ = graphics_ = 0xFF; text_back_ = graphics_back_ = 0; break;
    case 22: set_mode(q[1]); break;
    case 23: define(q); break;
    case 25:
      if ((q[1] & ~7) != 0 || (q[1] & 3) != 0) { ++unsupported; last_unsupported = 25; }
      gx_ = coordinate(q + 2) + (q[1] & 4 ? 0 : gx_);
      gy_ = coordinate(q + 4) + (q[1] & 4 ? 0 : gy_);
      break;
    default: ++unsupported; last_unsupported = q[0]; break;
  }
}

void Vdu::set_mode(uint8_t mode) {
  if ((mode & 0x7F) != 13) { ++unsupported; last_unsupported = 22; }
  write_bank = show_bank = mode >> 7;
  text_ = graphics_ = 0xFF;
  text_back_ = graphics_back_ = 0;
  at_graphics_ = false;
  x_ = y_ = gx_ = gy_ = 0;
  fill(row_pointer(0), BANK, 0);
}

void Vdu::define(const uint8_t* q) {
  if (q[1] >= 32) { std::copy_n(q + 2, 8, font_[q[1]].begin()); return; }
  if (q[1] == 1) return;  // the cursor on or off; it is only shown while a line is typed
  if (q[1] == 17 && q[2] < 4) {
    uint8_t& color = q[2] == 0 ? text_ : q[2] == 1 ? text_back_ : q[2] == 2 ? graphics_ : graphics_back_;
    color = uint8_t((color & ~3) | q[3] >> 6);
    return;
  }
  ++unsupported;
  last_unsupported = 23;
}

void Vdu::line_down() {
  if (y_ < ROWS - 1) { ++y_; return; }
  uint8_t* top = row_pointer(0);
  std::copy(top + 8 * WIDTH, top + BANK, top);
  uint8_t* layer = &layers_[size_t(top - screen_.data())];
  std::copy(layer + 8 * WIDTH, layer + BANK, layer);
  fill(top + BANK - 8 * WIDTH, 8 * WIDTH, text_back_);
}

void Vdu::character(uint8_t c) {
  if (at_graphics_) {
    const int px = gx_ >> 2, py = HEIGHT - 1 - (gy_ >> 2);
    if (c == 127) {
      gx_ -= 8 * UNITS;
      for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
          if (px - 8 + x >= 0 && px - 8 + x < WIDTH && py + y >= 0 && py + y < HEIGHT) put(row_pointer(py + y) + px - 8 + x, graphics_back_);
      return;
    }
    draw(c, px, py, graphics_, -1);
    gx_ += 8 * UNITS;
    return;
  }
  if (c == 127) {
    execute(reinterpret_cast<const uint8_t*>("\x08"));
    draw(' ', x_ * 8, y_ * 8, text_, text_back_);
    return;
  }
  draw(c, x_ * 8, y_ * 8, text_, text_back_);
  if (++x_ == COLUMNS) { x_ = 0; line_down(); }
}

void Vdu::draw(uint8_t c, int px, int py, uint8_t color, int background) {
  for (int y = 0; y < 8; ++y) {
    if (py + y < 0 || py + y >= HEIGHT) continue;
    uint8_t* row = row_pointer(py + y);
    for (int x = 0; x < 8; ++x) {
      if (px + x < 0 || px + x >= WIDTH) continue;
      if (font_[c][size_t(y)] << x & 0x80) put(row + px + x, color);
      else if (background >= 0) put(row + px + x, uint8_t(background));
    }
  }
}

}  // namespace acorn
