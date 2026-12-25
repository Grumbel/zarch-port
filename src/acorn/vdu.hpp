// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// The VDU drivers of RISC OS, as far as Zarch uses them: text in mode 13
// (320x256, 256 colors), at the text or the graphics cursor.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace acorn {

class Vdu {
public:
  static constexpr int WIDTH = 320, HEIGHT = 256, BANK = WIDTH * HEIGHT;

  // Marks what it draws with 1 in `layers`, which is as large as the screen.
  Vdu(std::vector<uint8_t>& screen, std::vector<uint8_t>& layers);

  void write(uint8_t c);

  // Screen banks, 0 or 1.
  int write_bank = 0, show_bank = 0;

  bool text_mode() const { return !at_graphics_; }
  int column() const { return x_; }
  int row() const { return y_; }
  uint64_t unsupported = 0;  // codes that had no effect here but would on the original
  uint8_t last_unsupported = 0;

private:
  static constexpr int COLUMNS = WIDTH / 8, ROWS = HEIGHT / 8;

  void execute(const uint8_t* q);
  void character(uint8_t c);
  void draw(uint8_t c, int px, int py, uint8_t color, int background);
  void line_down();
  void define(const uint8_t* q);
  void set_mode(uint8_t mode);
  uint8_t* row_pointer(int py) { return &screen_[size_t(write_bank * BANK + py * WIDTH)]; }

  void put(uint8_t* at, uint8_t color) { *at = color; layers_[size_t(at - screen_.data())] = 1; }
  void fill(uint8_t* at, int count, uint8_t color) { for (int i = 0; i < count; ++i) put(at + i, color); }

  std::vector<uint8_t>& screen_;
  std::vector<uint8_t>& layers_;
  std::array<std::array<uint8_t, 8>, 256> font_{};
  uint8_t queue_[10] = {};
  int queued_ = 0, wanted_ = 0;
  bool at_graphics_ = false;
  int x_ = 0, y_ = 0;    // text cursor
  int gx_ = 0, gy_ = 0;  // graphics cursor, in units of 1/1280 of the width
  uint8_t text_ = 0xFF, text_back_ = 0, graphics_ = 0xFF, graphics_back_ = 0;
};

}  // namespace acorn
