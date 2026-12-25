// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "acorn/machine.hpp"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <utility>

namespace acorn {

namespace {

// 8 MHz, less what the video chip takes from memory: in mode 13 it fetches 20
// times 16 bytes in each of the 256 lines, at 5 cycles each.
constexpr double CYCLES_PER_US = 8.0 - 256.0 * 20 * 5 / Machine::FRAME_US;

// Rough times of the operating system's calls, in cycles.
constexpr int CALL_TIME = 200, WRITE_TIME = 900;
constexpr int INTERRUPT_TIME = 1000;  // clock and vertical sync, per frame

constexpr uint32_t BANK_SELECT_CURRENT = 0;

}  // namespace

Machine::Machine() : cpu(memory, *this), vdu_(memory.screen, memory.layers) {
  // BGGR from the upper half of the pixel, the rest from the standard palette:
  // blue, red and two bits for all colors.
  for (uint32_t i = 0; i < 256; ++i) {
    const uint32_t tint = i & 3;
    const uint32_t r = tint | (i >> 2 & 1) << 2 | (i >> 4 & 1) << 3;
    const uint32_t g = tint | (i >> 5 & 3) << 2;
    const uint32_t b = tint | (i >> 3 & 1) << 2 | (i >> 7 & 1) << 3;
    palette_[i] = 0xFF000000 | r * 17 << 16 | g * 17 << 8 | b * 17;
  }
}

void Machine::start(const std::vector<uint8_t>& program, uint32_t load, uint32_t exec) {
  std::copy_n(program.begin(), std::min<size_t>(program.size(), arm::Memory::RAM_SIZE - load), memory.ram.begin() + load);
  memory.write32(0, 0xEF000011);  // OS_Exit, should the program return
  cpu.r[13] = arm::Memory::RAM_SIZE;
  cpu.r[14] = 0;
  cpu.r[15] = exec;
}

void Machine::halt(const std::string& why) {
  halted_ = true;
  message_ = why;
}

void Machine::log(const char* format, ...) {
  char text[200];
  va_list args;
  va_start(args, format);
  vsnprintf(text, sizeof text, format, args);
  va_end(args);
  log_.push_back(text);
}

std::vector<std::string> Machine::take_log() { return std::exchange(log_, {}); }

std::string Machine::state() const {
  std::string out;
  char text[40];
  for (int i = 0; i < 16; ++i) {
    snprintf(text, sizeof text, "r%-2d %08x%s", i, cpu.r[i], i % 4 == 3 ? "\n" : "  ");
    out += text;
  }
  snprintf(text, sizeof text, "psr %08x\n", cpu.psr());
  return out + text;
}

// ---- time -------------------------------------------------------------------

void Machine::run_frame() {
  audio_.clear();
  cpu.cycles += INTERRUPT_TIME;
  time_us_ = 0;
  while (time_us_ < FRAME_US) {
    const int next = std::min(FRAME_US, sound_due_us_);
    run_cpu(next - time_us_);
    time_us_ = next;
    if (time_us_ == sound_due_us_) {
      int16_t buffer[Sound::BUFFER];
      cpu.cycles += sound_.fill(buffer);
      audio_.insert(audio_.end(), std::begin(buffer), std::end(buffer));
      sound_due_us_ += Sound::BUFFER * Sound::PERIOD;
    }
  }
  sound_due_us_ -= FRAME_US;
  ++frame_;
}

void Machine::run_cpu(double microseconds) {
  cycle_budget_ += microseconds * CYCLES_PER_US * cpu_speed_;
  const int64_t end = int64_t(cycle_budget_);
  slice_us_ = microseconds;
  slice_end_ = end;
  while (!halted_ && cpu.cycles < end) {
    if (!watched_.empty() && cpu.r[15] < arm::Memory::RAM_SIZE && watched_[cpu.r[15] / 4]) on_watch_(cpu.r[15]);
    if (cpu.step()) continue;
    if (!cpu.undefined) { cpu.cycles = end; break; }  // a call that waits
    char text[80];
    snprintf(text, sizeof text, "undefined instruction %08x at %x", memory.read32(cpu.r[15]), cpu.r[15]);
    halt(text);
  }
  cycle_budget_ -= double(end);
  cpu.cycles -= end;
  slice_us_ = 0;
  slice_end_ = cpu.cycles;
}

double Machine::now() const {
  const double left = double(slice_end_ - cpu.cycles) / (CYCLES_PER_US * cpu_speed_);
  return double(frame_) + std::clamp((time_us_ + slice_us_ - left) / FRAME_US, 0.0, 1.0);
}

void Machine::watch(const std::vector<uint32_t>& addresses, std::function<void(uint32_t)> call) {
  watched_.assign(arm::Memory::RAM_SIZE / 4, 0);
  for (uint32_t a : addresses) watched_[a / 4] = 1;
  on_watch_ = std::move(call);
}

// ---- input ------------------------------------------------------------------

void Machine::key(int inkey, bool down) {
  if (inkey < 0 && inkey > -128) pressed_[size_t(inkey + 256)] = down;
}

void Machine::type(uint8_t character) {
  if (character == ESCAPE) { escape_ = true; typed_.clear(); }
  else if (typed_.size() < 255) typed_.push_back(character);
}

void Machine::mouse_move(double dx, double dy) {
  mouse_x_ = std::clamp(mouse_x_ + dx, 0.0, 1279.0);
  mouse_y_ = std::clamp(mouse_y_ + dy, 0.0, 1023.0);
}

void Machine::mouse_from_center(double dx, double dy) {
  constexpr double CENTER = 512;
  mouse_x_ = std::clamp(CENTER + dx, 0.0, 1279.0);
  mouse_y_ = std::clamp(CENTER + dy, 0.0, 1023.0);
}

void Machine::level_mouse(double distance) {
  const double dx = mouse_x_ - 512, dy = mouse_y_ - 512, length = std::hypot(dx, dy);
  if (length > 0) mouse_from_center(dx / length * distance, dy / length * distance);
}

void Machine::mouse_button(Button button, bool down, Source source) {
  uint32_t& b = buttons_[source];
  b = down ? b | button : b & ~uint32_t(button);
}

// ---- picture ----------------------------------------------------------------

void Machine::render(uint32_t* out, bool transparent) const {
  // Zarch shows a bank when it is complete and then draws the other one. The
  // original switched with the next vertical sync, and until then drawing was
  // visible as flicker; here the complete one is always shown.
  const uint8_t* from = &memory.screen[size_t(vdu_.show_bank * Vdu::BANK)];
  const uint8_t* layer = &memory.layers[size_t(vdu_.show_bank * Vdu::BANK)];
  for (int i = 0; i < Vdu::BANK; ++i) out[i] = transparent && !layer[i] ? 0 : palette_[from[i]];
  if (reading_line_ && vdu_.text_mode() && frame_ / 16 % 2 == 0)
    std::fill_n(out + (vdu_.row() * 8 + 7) * WIDTH + vdu_.column() * 8, 8, 0xFFFFFFFF);
}

// ---- operating system -------------------------------------------------------

bool Machine::swi(uint32_t number) {
  uint32_t* r = cpu.r;
  const uint32_t call = number & ~0x20000u;  // the bit says to return errors
  cpu.cycles += CALL_TIME;
  cpu.v = false;
  switch (call) {
    case 0x00:  // OS_WriteC
      cpu.cycles += WRITE_TIME;
      vdu_.write(uint8_t(r[0]));
      if (vdu_.unsupported) {
        log("VDU %d is not supported in this form (from %x)", vdu_.last_unsupported, r[15] - 4);
        vdu_.unsupported = 0;
      }
      return true;
    case 0x06: return os_byte();
    case 0x07:  // OS_Word
      if ((r[0] & 0xFF) == 21 && memory.read8(r[1]) == 3) {  // set the mouse's position
        auto coordinate = [&](uint32_t at) { return double(int16_t(memory.read8(at) | memory.read8(at + 1) << 8)); };
        mouse_x_ = coordinate(r[1] + 1);
        mouse_y_ = coordinate(r[1] + 3);
      } else {
        log("OS_Word %d,%d is not supported", int(r[0] & 0xFF), memory.read8(r[1]));
      }
      return true;
    case 0x0E: return read_line();
    case 0x11:
      halt("the program has ended");
      return true;
    case 0x1C:  // OS_Mouse
      r[0] = uint32_t(int32_t(mouse_x_));
      r[1] = uint32_t(int32_t(mouse_y_));
      r[2] = buttons_[MOUSE] | buttons_[PAD];
      r[3] = uint32_t(frame_ * 2);
      return true;
    case 0x28: {  // OS_BinaryToDecimal
      char text[16];
      const uint32_t length = uint32_t(snprintf(text, sizeof text, "%d", int32_t(r[0])));
      if (length > r[2]) { cpu.v = true; return true; }
      for (uint32_t i = 0; i < length; ++i) memory.write8(r[1] + i, uint8_t(text[i]));
      r[2] = length;
      return true;
    }
    case 0x40140:  // Sound_Configure; only the number of channels can be changed
      if (r[1] || r[2]) log("Sound_Configure %d, %d, %d is not supported", r[0], r[1], r[2]);
      if (r[0]) sound_.configure(int(r[0]));
      return true;
    case 0x40185: sound_.attach(int(r[0]), int(r[1])); return true;
    case 0x40189: sound_.control(int(r[0]), int32_t(r[1]), int32_t(r[2]), r[3]); return true;
    default:
      if (!logged_[number & 0xFF]) log("SWI %x at %x is not supported", number, r[15] - 4);
      logged_[number & 0xFF] = true;
      return true;
  }
}

bool Machine::os_byte() {
  uint32_t* r = cpu.r;
  const uint8_t x = uint8_t(r[1]), y = uint8_t(r[2]);
  switch (r[0] & 0xFF) {
    case 4:    // what the cursor keys do
    case 200:  // what Escape and Break do
      return true;
    case 15: typed_.clear(); return true;
    case 19:  // wait for the vertical sync
      if (!waiting_) { waiting_ = true; wait_until_ = frame_ + 1; }
      if (frame_ < wait_until_) return false;
      waiting_ = false;
      return true;
    case 112: if (x != BANK_SELECT_CURRENT) vdu_.write_bank = (x - 1) & 1; return true;
    case 113: if (x != BANK_SELECT_CURRENT) vdu_.show_bank = (x - 1) & 1; return true;
    case 126:  // acknowledge Escape
      r[1] = escape_ ? 0xFF : 0;
      escape_ = false;
      return true;
    case 129:
      if (y & 0x80) {
        r[1] = r[2] = pressed_[x] ? 0xFF : 0;
        return true;
      }
      return read_key(uint32_t(x | y << 8));
    default:
      if (!logged_[r[0] & 0xFF]) log("OS_Byte %d,%d,%d is not supported", int(r[0] & 0xFF), x, y);
      logged_[r[0] & 0xFF] = true;
      return true;
  }
}

bool Machine::read_key(uint32_t centiseconds) {
  uint32_t* r = cpu.r;
  if (!waiting_) { waiting_ = true; wait_until_ = frame_ + (centiseconds + 1) / 2; }
  if (escape_) {
    r[2] = ESCAPE;
    cpu.c = true;
  } else if (!typed_.empty()) {
    r[1] = typed_.front();
    r[2] = 0;
    cpu.c = false;
    typed_.pop_front();
  } else if (frame_ < wait_until_) {
    return false;
  } else {
    r[1] = r[2] = 0xFF;
    cpu.c = true;
  }
  waiting_ = false;
  return true;
}

bool Machine::read_line() {
  uint32_t* r = cpu.r;
  if (!reading_line_) { reading_line_ = true; line_length_ = 0; line_last_ = 0; }
  const uint32_t buffer = r[0] & 0x03FFFFFF;
  while (!escape_ && !typed_.empty()) {
    const uint8_t c = typed_.front();
    typed_.pop_front();
    if (c == 13 || c == 10) {
      memory.write8(buffer + line_length_, 13);
      vdu_.write(10);
      vdu_.write(13);
      r[1] = line_length_;
      cpu.c = reading_line_ = false;
      return true;
    }
    if (c == 8 || c == 127) {
      if (line_length_) { --line_length_; vdu_.write(127); }
    } else if (c == 21) {
      for (; line_length_; --line_length_) vdu_.write(127);
    } else if (c >= uint8_t(r[2]) && c <= uint8_t(r[3]) && line_length_ < r[1]) {
      memory.write8(buffer + line_length_++, c);
      vdu_.write(c);
    }
  }
  line_last_ = line_length_ ? memory.read8(buffer + line_length_ - 1) : 0;
  if (!escape_) return false;
  r[1] = line_length_;
  cpu.c = true;
  reading_line_ = false;
  return true;
}

}  // namespace acorn
