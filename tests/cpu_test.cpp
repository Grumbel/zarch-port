// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What is special about the ARM2: the flags in R15, and unaligned loads.
#include "arm/cpu.hpp"

#include <cstdio>
#include <initializer_list>

namespace {

struct NoCalls : arm::SwiHandler {
  bool swi(uint32_t) override { return true; }
};

struct Run {
  arm::Memory memory;
  NoCalls calls;
  arm::Cpu cpu{memory, calls};

  void operator()(std::initializer_list<uint32_t> code) {
    uint32_t at = 0x8000;
    for (uint32_t op : code) { memory.write32(at, op); at += 4; }
    cpu.r[15] = 0x8000;
    for (size_t i = 0; i < code.size(); ++i) cpu.step();
  }
};

int failures = 0;

void expect(const char* what, uint32_t is, uint32_t should) {
  if (is == should) return;
  printf("%s: %08x instead of %08x\n", what, is, should);
  ++failures;
}

}  // namespace

int main() {
  { Run t; t.cpu.set_psr(0xA0000000); t({0xEB000000}); expect("BL saves the flags", t.cpu.r[14], 0xA0008004); expect("BL", t.cpu.r[15], 0x8008); }
  { Run t; t.cpu.r[14] = 0x60009000; t({0xE1B0F00E}); expect("MOVS PC,R14", t.cpu.r[15], 0x9000); expect("its flags", t.cpu.psr(), 0x60000000); }
  { Run t; t.cpu.set_psr(0x80000000); t.cpu.r[14] = 0x60009000; t({0xE1A0F00E}); expect("MOV PC,R14", t.cpu.r[15], 0x9000); expect("its flags", t.cpu.psr(), 0x80000000); }
  { Run t; t({0xE33FF20F}); expect("TEQP PC,#&F0000000", t.cpu.psr(), 0xF0000000); }
  { Run t; t.cpu.set_psr(0x10000000); t({0xE1A0000F}); expect("MOV R0,PC", t.cpu.r[0], 0x10008008); }
  { Run t; t.cpu.set_psr(0x10000000); t({0xE28F0000}); expect("ADR R0", t.cpu.r[0], 0x8008); }
  { Run t; t.cpu.set_psr(0x20000000); t.cpu.r[13] = 0x9000; t({0xE92D8000}); expect("STM of PC", t.memory.read32(0x8FFC), 0x2000800C); }
  { Run t; t.cpu.r[13] = 0x9000; t.memory.write32(0x9000, 0xC0008100); t({0xE8FD8000}); expect("LDM of PC^", t.cpu.r[15], 0x8100); expect("its flags", t.cpu.psr(), 0xC0000000); }
  { Run t; t.cpu.r[1] = 0x9001; t.memory.write32(0x9000, 0x11223344); t({0xE5910000}); expect("unaligned LDR", t.cpu.r[0], 0x44112233); }
  { Run t; t.cpu.r[1] = 0x9003; t.cpu.r[0] = 0x11223344; t({0xE5810000}); expect("unaligned STR", t.memory.read32(0x9000), 0x11223344); }
  { Run t; t.cpu.r[0] = 0x9000; t.cpu.r[1] = 5; t({0xE8A00003}); expect("STM with the base first", t.memory.read32(0x9000), 0x9000); expect("its writeback", t.cpu.r[0], 0x9008); }
  { Run t; t.cpu.r[1] = 0x9000; t({0xE8A10003}); expect("STM with the base second", t.memory.read32(0x9004), 0x9008); }
  if (!failures) printf("ok\n");
  return failures ? 1 : 0;
}
