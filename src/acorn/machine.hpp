// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// An Acorn Archimedes for one program: ARM2 with memory, and the part of
// RISC OS that Zarch calls. There is no ROM; the calls are done here.
#pragma once

#include "acorn/sound.hpp"
#include "acorn/vdu.hpp"
#include "arm/cpu.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <vector>

namespace acorn {

class Machine : private arm::SwiHandler {
public:
  static constexpr int WIDTH = Vdu::WIDTH, HEIGHT = Vdu::HEIGHT;
  static constexpr int FRAME_US = 20000;                             // 50 Hz
  static constexpr double AUDIO_RATE = 1e6 / Sound::PERIOD;          // mono
  enum Button { ADJUST = 1, MENU = 2, SELECT = 4 };                  // right, middle, left
  enum Source { MOUSE, PAD, SOURCES };  // a button is down if it is in any

  Machine();

  void start(const std::vector<uint8_t>& program, uint32_t load, uint32_t exec);
  void run_frame();

  // `inkey` is the key's (negative) number for INKEY, or 0; `character` what it
  // types, or 0.
  void key(int inkey, bool down);
  void type(uint8_t character);
  void mouse_move(double dx, double dy);  // units of 1/1280 of the width, right and up
  void mouse_from_center(double dx, double dy);  // the center for Zarch
  void level_mouse(double distance);  // the direction stays, the distance from there is set
  void mouse_button(Button button, bool down, Source source = MOUSE);

  bool reading_line() const { return reading_line_; }
  uint8_t last_of_line() const { return line_last_; }  // 0 if nothing is typed

  void set_cpu_speed(double times) { cpu_speed_ = times; }

  // XRGB pixels.
  void render(uint32_t* out) const { render(out, false); }
  const std::vector<int16_t>& audio() const { return audio_; }  // of the last frame

  uint32_t color(uint8_t pixel) const { return palette_[pixel]; }  // XRGB

  // The bank that is shown. Pixels of layer 0 become transparent (0) on demand.
  int shown_bank() const { return vdu_.show_bank; }
  void render(uint32_t* out, bool transparent) const;

  // Calls `call` before the instruction at one of these addresses is executed.
  void watch(const std::vector<uint32_t>& addresses, std::function<void(uint32_t)> call);

  uint64_t frame_count() const { return frame_; }
  double now() const;  // the same, with the part of the frame that has passed
  bool halted() const { return halted_; }
  const std::string& message() const { return message_; }  // why it halted
  std::string state() const;
  std::vector<std::string> take_log();

  arm::Memory memory;
  arm::Cpu cpu;

private:
  bool swi(uint32_t number) override;
  bool os_byte();
  bool read_key(uint32_t centiseconds);
  bool read_line();
  void log(const char* format, ...);
  void run_cpu(double microseconds);
  void halt(const std::string& why);

  static constexpr uint8_t ESCAPE = 27;

  Vdu vdu_;
  Sound sound_;
  std::array<uint32_t, 256> palette_;
  std::vector<int16_t> audio_;
  std::deque<uint8_t> typed_;
  std::array<bool, 256> pressed_{};
  std::array<bool, 256> logged_{};
  std::vector<std::string> log_;
  std::string message_;
  double mouse_x_ = 640, mouse_y_ = 512;
  std::array<uint32_t, SOURCES> buttons_{};
  double cpu_speed_ = 1, cycle_budget_ = 0;
  double slice_us_ = 0;  // what run_cpu() is doing, until the cycle slice_end_
  int64_t slice_end_ = 0;
  std::vector<uint8_t> watched_;  // by address / 4; empty if there is nothing
  std::function<void(uint32_t)> on_watch_;
  uint64_t frame_ = 0, wait_until_ = 0;
  int time_us_ = 0, sound_due_us_ = 0;  // within the frame
  uint32_t line_length_ = 0;
  uint8_t line_last_ = 0;
  bool waiting_ = false, reading_line_ = false, escape_ = false, halted_ = false;
};

}  // namespace acorn
