// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs random instructions here and in Unicorn, and compares registers, flags
// and memory. R15 as an operand is left out, it differs between ARM2 and later.
#include "arm/cpu.hpp"

#include <unicorn/unicorn.h>

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

namespace {

struct NoCalls : arm::SwiHandler {
  bool swi(uint32_t) override { return true; }
};

constexpr uint32_t CODE = 0x8000, DATA = 0x20000, DATA_SIZE = 0x4000;
std::mt19937 rng(1987);

uint32_t random_value() {
  constexpr uint32_t EDGES[] = {0, 1, 31, 32, 33, 255, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF};
  const uint32_t v = uint32_t(rng());
  return rng() % 3 ? v : EDGES[v % std::size(EDGES)];
}

// An instruction without R15, or 0.
uint32_t random_instruction(int& kind, unsigned& base) {
  uint32_t op = uint32_t(rng());
  auto field = [&op](int at) { return op >> at & 15; };
  if (field(28) == 15) op &= 0x7FFFFFFF;
  kind = int(rng() % 8);
  base = field(16);
  if (field(16) == 15 || field(12) == 15) return 0;
  if (kind < 4) {  // data processing
    op = (op & 0xF3FFFFFF);
    const unsigned code = op >> 21 & 15;
    if (code >= 8 && code <= 11) op = (op | 1u << 20) & ~0xF000u;
    if (code == 13 || code == 15) op &= ~0xF0000u;
    if (!(op & 1u << 25)) {
      if (field(0) == 15) return 0;
      if (op & 0x10) { op &= ~0x80u; if (field(8) == 15) return 0; }
    }
    return op;
  }
  if (kind == 4) {  // MUL, MLA
    op = (op & 0xF03FFF0F) | 0x90;
    if (field(0) == 15 || field(8) == 15 || field(0) == field(16)) return 0;
    if (!(op & 1u << 21)) op &= ~0xF000u;
    return op;
  }
  if (kind < 7) {  // LDR, STR
    op = (op & 0xF1FFFFFF) | 0x04000000;
    if (!(op & 1u << 24)) op &= ~(1u << 21);
    if (op & 1u << 25) { if (field(0) == 15 || field(0) == field(16)) return 0; op &= ~0x10u; }
    if (field(12) == field(16) && (!(op & 1u << 24) || op & 1u << 21)) return 0;
    return op;
  }
  op = (op & 0xF1BF7FFF) | 0x08000000;  // LDM, STM
  const uint32_t list = op & 0xFFFF;
  if (!list) return 0;
  if (op & 1u << 21 && list >> field(16) & 1) return 0;
  return op;
}

void check(uc_err e) {
  if (e == UC_ERR_OK) return;
  fprintf(stderr, "unicorn: %s\n", uc_strerror(e));
  exit(2);
}

}  // namespace

int main(int argc, char** argv) {
  const long count = argc > 1 ? std::atol(argv[1]) : 200000;
  uc_engine* uc;
  check(uc_open(UC_ARCH_ARM, UC_MODE_ARM, &uc));
  check(uc_mem_map(uc, 0, 0x100000, UC_PROT_ALL));
  arm::Memory memory;
  NoCalls calls;
  arm::Cpu cpu(memory, calls);
  long tested = 0;
  int failures = 0;
  while (tested < count && failures < 10) {
    int kind;
    unsigned base;
    const uint32_t op = random_instruction(kind, base);
    if (!op) continue;
    for (int i = 0; i < 15; ++i) cpu.r[i] = random_value();
    if (kind >= 5) {
      cpu.r[base] = DATA + 0x2000 + uint32_t(rng() % 256) * 4;
      if (kind < 7) {
        if (op & 1u << 25) cpu.r[op & 15] = uint32_t(rng() % 512) << (rng() % 4);
        // Only aligned words within the data.
        arm::Cpu probe = cpu;
        uint32_t offset = op & 0xFFF;
        if (op & 1u << 25) {
          probe.r[15] = CODE;
          memory.write32(CODE, 0xE1A00000 | (op & 0xFEF));  // MOV R0, the operand
          probe.step();
          offset = probe.r[0];
        }
        const uint32_t address = op & 1u << 24 ? cpu.r[base] + (op & 1u << 23 ? offset : 0 - offset) : cpu.r[base];
        if (address < DATA || address >= DATA + DATA_SIZE - 4) continue;
        if (!(op & 1u << 22) && address & 3) continue;
      }
    }
    cpu.r[15] = CODE;
    cpu.set_psr(uint32_t(rng()));
    uint32_t cpsr = cpu.psr() | 0x10;
    check(uc_reg_write(uc, UC_ARM_REG_CPSR, &cpsr));
    int ids[15];
    void* values[15];
    uint32_t theirs[15], before[15];
    std::memcpy(before, cpu.r, sizeof before);
    for (int i = 0; i < 15; ++i) {
      ids[i] = i < 13 ? UC_ARM_REG_R0 + i : i == 13 ? UC_ARM_REG_SP : UC_ARM_REG_LR;
      theirs[i] = cpu.r[i];
      values[i] = &theirs[i];
    }
    check(uc_reg_write_batch(uc, ids, values, 15));
    for (uint32_t a = DATA; a < DATA + DATA_SIZE && tested % 1000 == 0; a += 4) memory.write32(a, uint32_t(rng()));
    if (tested % 1000 == 0) check(uc_mem_write(uc, DATA, &memory.ram[DATA], DATA_SIZE));
    memory.write32(CODE, op);
    check(uc_mem_write(uc, CODE, &memory.ram[CODE], 4));
    check(uc_ctl_remove_cache(uc, CODE, CODE + 4));
    const uint32_t flags = cpu.psr();
    cpu.step();
    if (const uc_err e = uc_emu_start(uc, CODE, CODE + 4, 0, 1); e != UC_ERR_OK) { printf("%08x: unicorn: %s\n", op, uc_strerror(e)); ++failures; continue; }
    check(uc_reg_read_batch(uc, ids, values, 15));
    check(uc_reg_read(uc, UC_ARM_REG_CPSR, &cpsr));
    ++tested;
    // MUL leaves the carry undefined on the ARM2.
    bool same = !cpu.undefined && (cpsr & 0xF0000000) == cpu.psr() && !std::memcmp(theirs, cpu.r, sizeof theirs);
    if (kind >= 5) {
      std::vector<uint8_t> data(DATA_SIZE);
      check(uc_mem_read(uc, DATA, data.data(), DATA_SIZE));
      same = same && !std::memcmp(data.data(), &memory.ram[DATA], DATA_SIZE);
    }
    if (same) continue;
    ++failures;
    printf("%08x: flags %x -> %x, should be %x%s\n", op, flags >> 28, cpu.psr() >> 28, cpsr >> 28, cpu.undefined ? " (undefined)" : "");
    for (int i = 0; i < 15; ++i)
      if (theirs[i] != cpu.r[i]) printf("  r%d %08x -> %08x, should be %08x\n", i, before[i], cpu.r[i], theirs[i]);
    cpu.undefined = false;
  }
  uc_close(uc);
  printf("%ld instructions, %d wrong\n", tested, failures);
  return failures ? 1 : 0;
}
