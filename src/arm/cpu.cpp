// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "arm/cpu.hpp"

#include <algorithm>
#include <bit>

namespace arm {

namespace {

// Cycles in units of 125 ns. A sequential access takes one, any other two; MEMC
// ends a sequence at every multiple of 16 bytes.
constexpr int S = 1, N = 2, I = 1;
inline int sequential(uint32_t address) { return address & 0xC ? S : N; }

}  // namespace

bool Cpu::condition(uint32_t op) const {
  switch (op >> 28) {
    case 0x0: return z;
    case 0x1: return !z;
    case 0x2: return c;
    case 0x3: return !c;
    case 0x4: return n;
    case 0x5: return !n;
    case 0x6: return v;
    case 0x7: return !v;
    case 0x8: return c && !z;
    case 0x9: return !c || z;
    case 0xA: return n == v;
    case 0xB: return n != v;
    case 0xC: return !z && n == v;
    case 0xD: return z || n != v;
    case 0xE: return true;
    default: return false;
  }
}

void Cpu::jump(uint32_t to) {
  r[15] = to & PC_MASK;
  cycles += N + sequential(r[15] + 4);
}

bool Cpu::step() {
  const uint32_t at = r[15], op = mem_.read32(at), pc = at + 8;
  r[15] = (at + 4) & PC_MASK;
  cycles += sequential(at);
  if (!condition(op)) return true;
  switch (op >> 25 & 7) {
    case 0:
      if ((op & 0x90) == 0x90) {
        if ((op & 0x0FC000F0) == 0x90) { multiply(op); return true; }
        break;
      }
      [[fallthrough]];
    case 1:
      data_processing(op, pc);
      return true;
    case 3:
      if (op & 0x10) break;
      [[fallthrough]];
    case 2:
      single_transfer(op, pc);
      return true;
    case 4:
      block_transfer(op, pc);
      return true;
    case 5: {
      if (op & 1u << 24) r[14] = r[15] | psr();
      jump(pc + uint32_t(int32_t(op << 8) >> 6));
      return true;
    }
    case 7:
      if (!(op & 1u << 24)) break;
      if (os_.swi(op & 0xFFFFFF)) {
        cycles += N + S;
        return true;
      }
      r[15] = at;
      return false;
    default:
      break;
  }
  r[15] = at;
  undefined = true;
  return false;
}

// The second operand if it is a register.
uint32_t Cpu::shift(uint32_t op, uint32_t pc, bool& carry) {
  const unsigned type = op >> 5 & 3;
  unsigned amount;
  uint32_t value;
  if (op & 0x10) {
    amount = base(op >> 8 & 15, pc) & 0xFF;
    value = reg(op & 15, pc + 4);
    cycles += I;
    if (!amount) return value;
  } else {
    amount = op >> 7 & 31;
    value = reg(op & 15, pc);
    if (!amount) {
      if (type == 0) return value;
      if (type == 3) {  // RRX
        const uint32_t result = value >> 1 | uint32_t(c) << 31;
        carry = value & 1;
        return result;
      }
      amount = 32;
    }
  }
  switch (type) {
    case 0:
      carry = amount <= 32 && (value >> (32 - amount) & 1);
      return amount < 32 ? value << amount : 0;
    case 1:
      carry = amount <= 32 && (value >> (amount - 1) & 1);
      return amount < 32 ? value >> amount : 0;
    case 2:
      if (amount > 31) { carry = value >> 31; return uint32_t(int32_t(value) >> 31); }
      carry = value >> (amount - 1) & 1;
      return uint32_t(int32_t(value) >> amount);
    default:
      value = std::rotr(value, int(amount & 31));
      carry = value >> 31;
      return value;
  }
}

void Cpu::data_processing(uint32_t op, uint32_t pc) {
  bool carry = c;
  uint32_t b;
  const bool by_register = !(op & 1u << 25) && op & 0x10;
  if (op & 1u << 25) {
    const int rotate = int(op >> 7 & 30);
    b = std::rotr(op & 0xFF, rotate);
    if (rotate) carry = b >> 31;
  } else {
    b = shift(op, pc, carry);
  }
  const uint32_t a = base(op >> 16 & 15, by_register ? pc + 4 : pc);
  const unsigned rd = op >> 12 & 15, code = op >> 21 & 15;
  bool overflow = v;
  uint32_t result;
  auto add = [&](uint32_t x, uint32_t y, bool in) {
    const uint64_t sum = uint64_t(x) + y + in;
    result = uint32_t(sum);
    carry = sum >> 32;
    overflow = (~(x ^ y) & (x ^ result)) >> 31;
  };
  switch (code) {
    case 0x0: case 0x8: result = a & b; break;
    case 0x1: case 0x9: result = a ^ b; break;
    case 0x2: case 0xA: add(a, ~b, true); break;
    case 0x3: add(b, ~a, true); break;
    case 0x4: case 0xB: add(a, b, false); break;
    case 0x5: add(a, b, c); break;
    case 0x6: add(a, ~b, c); break;
    case 0x7: add(b, ~a, c); break;
    case 0xC: result = a | b; break;
    case 0xD: result = b; break;
    case 0xE: result = a & ~b; break;
    default: result = ~b; break;
  }
  const bool set = op & 1u << 20, test = code >= 0x8 && code <= 0xB;
  if (set) {
    if (rd == 15) {  // the flags come from the result: MOVS PC,R14 and TEQP
      set_psr(result);
    } else {
      n = result >> 31;
      z = !result;
      c = carry;
      v = overflow;
    }
  }
  if (test) return;
  if (rd == 15) jump(result);
  else r[rd] = result;
}

void Cpu::multiply(uint32_t op) {
  const unsigned rd = op >> 16 & 15;
  const uint32_t rs = r[op >> 8 & 15];
  uint32_t result = r[op & 15] * rs;
  if (op & 1u << 21) result += r[op >> 12 & 15];
  if (rd != 15) r[rd] = result;
  if (op & 1u << 20) { n = result >> 31; z = !result; }
  // Booth's algorithm, two bits at a time until the rest is zero.
  cycles += I * std::max(1, (33 - std::countl_zero(rs)) / 2);
}

void Cpu::single_transfer(uint32_t op, uint32_t pc) {
  bool carry = c;
  const unsigned rn = op >> 16 & 15, rd = op >> 12 & 15;
  uint32_t offset = op & 1u << 25 ? shift(op, pc, carry) : op & 0xFFF;
  if (!(op & 1u << 23)) offset = 0 - offset;
  const bool pre = op & 1u << 24, byte = op & 1u << 22;
  const uint32_t from = base(rn, pc), moved = from + offset, address = pre ? moved : from;
  const bool writeback = (!pre || op & 1u << 21) && rn != 15;
  if (op & 1u << 20) {
    uint32_t value;
    if (byte) value = mem_.read8(address);
    else value = std::rotr(mem_.read32(address), int(address & 3) * 8);
    if (writeback) r[rn] = moved;
    cycles += N + I;
    if (rd == 15) jump(value);
    else r[rd] = value;
  } else {
    const uint32_t value = reg(rd, pc + 4);
    if (byte) mem_.write8(address, uint8_t(value));
    else mem_.write32(address, value);
    if (writeback) r[rn] = moved;
    cycles += N + (N - S);
  }
}

void Cpu::block_transfer(uint32_t op, uint32_t pc) {
  const unsigned rn = op >> 16 & 15, list = op & 0xFFFF;
  const uint32_t size = uint32_t(std::popcount(list)) * 4, from = base(rn, pc);
  const bool up = op & 1u << 23, pre = op & 1u << 24;
  const uint32_t moved = up ? from + size : from - size;
  uint32_t address = (up ? from : moved) + (pre == up ? 4 : 0);
  const bool writeback = op & 1u << 21 && rn != 15;
  bool first = true;
  auto time = [&] {
    cycles += first ? N : sequential(address);
    first = false;
  };
  if (op & 1u << 20) {
    if (writeback) r[rn] = moved;
    for (unsigned i = 0; i < 15; ++i)
      if (list >> i & 1) {
        time();
        r[i] = mem_.read32(address);
        address += 4;
      }
    cycles += I;
    if (list & 0x8000) {
      time();
      const uint32_t value = mem_.read32(address);
      if (op & 1u << 22) set_psr(value);
      jump(value);
    }
  } else {
    for (unsigned i = 0; i < 16; ++i)
      if (list >> i & 1) {
        time();
        const bool was_first = !(list & ((1u << i) - 1));
        mem_.write32(address, i == rn && !was_first && writeback ? moved : reg(i, pc + 4));
        address += 4;
      }
    if (writeback) r[rn] = moved;
    cycles += N - S;
  }
}

}  // namespace arm
