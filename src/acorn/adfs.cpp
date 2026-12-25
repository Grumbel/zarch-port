// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "acorn/adfs.hpp"

#include <algorithm>
#include <cstring>

namespace acorn {

namespace {

constexpr size_t IMAGE_SIZE = 800 * 1024, SECTOR = 1024, ROOT = 0x800, DIRECTORY = 2048;
constexpr unsigned ID_BITS = 15, UNIT = 128;  // bits of a fragment's name, bytes per bit of the map

uint32_t word(const uint8_t* p) { return uint32_t(p[0] | p[1] << 8 | p[2] << 16) | uint32_t(p[3]) << 24; }

}  // namespace

AdfsDisk::AdfsDisk(std::vector<uint8_t> image) : image_(std::move(image)) {
  if (image_.size() != IMAGE_SIZE || image_[4] != 10 || image_[8] != ID_BITS || image_[9] != 7) return;
  if (std::memcmp(&image_[ROOT + 1], "Nick", 4) != 0 || !read_map()) return;
  valid_ = true;
  read_directory({image_.begin() + ROOT, image_.begin() + ROOT + DIRECTORY}, "", 0);
}

// The map has a bit for each unit of the disk. A fragment begins with its name
// and ends with the next bit that is set.
bool AdfsDisk::read_map() {
  auto bit = [this](size_t i) { return image_[0x40 + i / 8] >> (i % 8) & 1; };
  const size_t bits = image_.size() / UNIT, limit = (SECTOR - 0x40) * 8;
  for (size_t at = 0; at < bits;) {
    uint32_t id = 0;
    for (unsigned i = 0; i < ID_BITS; ++i) id |= uint32_t(bit(at + i)) << i;
    size_t end = at + ID_BITS;
    while (end < limit && !bit(end)) ++end;
    if (end >= limit) return false;
    fragments_[id].push_back({at * UNIT, (end + 1 - at) * UNIT});
    at = end + 1;
  }
  return true;
}

std::vector<uint8_t> AdfsDisk::read(uint32_t indirect_address, size_t length) const {
  std::vector<uint8_t> out;
  const auto found = fragments_.find(indirect_address >> 8);
  if (found == fragments_.end()) return out;
  size_t skip = indirect_address & 0xFF ? ((indirect_address & 0xFF) - 1) * SECTOR : 0;
  for (auto [start, size] : found->second) {
    const size_t skipped = std::min(skip, size);
    skip -= skipped;
    start += skipped;
    size = std::min(size - skipped, length - out.size());
    if (start + size > image_.size()) break;
    out.insert(out.end(), image_.begin() + long(start), image_.begin() + long(start + size));
  }
  return out;
}

void AdfsDisk::read_directory(const std::vector<uint8_t>& block, const std::string& path, int depth) {
  constexpr size_t ENTRY = 26, NAME = 10;
  if (block.size() != DIRECTORY || depth > 8) return;
  for (size_t at = 5; at + ENTRY <= block.size() && block[at]; at += ENTRY) {
    const uint8_t* e = &block[at];
    std::string name;
    for (size_t i = 0; i < NAME && (e[i] & 0x7F) >= ' '; ++i) name += char(e[i] & 0x7F);
    const uint32_t address = word(e + 21) >> 8;
    if (e[25] & 8) {
      read_directory(read(address, DIRECTORY), path + name + "/", depth + 1);
      continue;
    }
    files_.push_back({path + name, word(e + 10), word(e + 14), read(address, std::min<size_t>(word(e + 18), image_.size()))});
  }
}

}  // namespace acorn
