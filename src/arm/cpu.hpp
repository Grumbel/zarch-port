// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// ARM2 in user mode: 26-bit program counter that shares R15 with the flags,
// timed for an 8 MHz machine with MEMC.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace arm {

// RAM from address 0, and the screen where the operating system maps it.
class Memory {
public:
  static constexpr uint32_t RAM_SIZE = 0x100000;
  static constexpr uint32_t SCREEN = 0x1FD8000, SCREEN_SIZE = 0x28000;

  Memory() : ram(RAM_SIZE), screen(SCREEN_SIZE), layers(SCREEN_SIZE) {}

  uint8_t read8(uint32_t a) { const uint8_t* p = at(a); return p ? *p : 0; }
  void write8(uint32_t a, uint8_t v) {
    if (uint8_t* p = at(a)) *p = v;
    mark(a, 1);
  }
  uint32_t read32(uint32_t a) {
    const uint8_t* p = at(a & ~3u);
    return p ? uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24 : 0;
  }
  void write32(uint32_t a, uint32_t v) {
    if (uint8_t* p = at(a & ~3u)) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); p[2] = uint8_t(v >> 16); p[3] = uint8_t(v >> 24); }
    mark(a & ~3u, 4);
  }

  std::vector<uint8_t> ram, screen;
  std::vector<uint8_t> layers;  // of each byte of the screen: `layer` when it was written
  uint8_t layer = 0;
  uint64_t faults = 0;      // accesses to neither of them
  uint32_t last_fault = 0;

private:
  void mark(uint32_t a, uint32_t n) {
    a = (a & 0x3FFFFFF) - SCREEN;
    if (a < SCREEN_SIZE) std::fill_n(&layers[a], n, layer);
  }

  uint8_t* at(uint32_t a) {
    a &= 0x3FFFFFF;
    if (a < RAM_SIZE) return &ram[a];
    if (a - SCREEN < SCREEN_SIZE) return &screen[a - SCREEN];
    ++faults;
    last_fault = a;
    return nullptr;
  }
};

class SwiHandler {
public:
  virtual ~SwiHandler() = default;
  // False: the call is not finished; it is made again by the next step().
  virtual bool swi(uint32_t number) = 0;
};

class Cpu {
public:
  static constexpr uint32_t PC_MASK = 0x03FFFFFC;

  Cpu(Memory& memory, SwiHandler& os) : mem_(memory), os_(os) {}

  // Executes one instruction. False: it is undefined, or a call that waits.
  bool step();

  uint32_t psr() const { return uint32_t(n) << 31 | uint32_t(z) << 30 | uint32_t(c) << 29 | uint32_t(v) << 28; }
  void set_psr(uint32_t f) { n = f >> 31; z = f >> 30 & 1; c = f >> 29 & 1; v = f >> 28 & 1; }

  uint32_t r[16] = {};  // r[15] is the address of the next instruction, without flags
  bool n = false, z = false, c = false, v = false;
  bool undefined = false;
  int64_t cycles = 0;

private:
  bool condition(uint32_t op) const;
  uint32_t reg(unsigned i, uint32_t pc) const { return i == 15 ? ((pc & PC_MASK) | psr()) : r[i]; }
  uint32_t base(unsigned i, uint32_t pc) const { return i == 15 ? (pc & PC_MASK) : r[i]; }
  uint32_t shift(uint32_t op, uint32_t pc, bool& carry);
  void jump(uint32_t to);
  void data_processing(uint32_t op, uint32_t pc);
  void multiply(uint32_t op);
  void single_transfer(uint32_t op, uint32_t pc);
  void block_transfer(uint32_t op, uint32_t pc);

  Memory& mem_;
  SwiHandler& os_;
};

}  // namespace arm
