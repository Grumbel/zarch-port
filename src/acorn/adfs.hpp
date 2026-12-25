// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Reads files from an Acorn ADFS E format disk (800 KB).
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace acorn {

struct File {
  std::string path;  // directories are separated by '/'
  uint32_t load = 0, exec = 0;
  std::vector<uint8_t> data;
};

class AdfsDisk {
public:
  explicit AdfsDisk(std::vector<uint8_t> image);

  bool valid() const { return valid_; }
  const std::vector<File>& files() const { return files_; }

private:
  bool read_map();
  void read_directory(const std::vector<uint8_t>& block, const std::string& path, int depth);
  std::vector<uint8_t> read(uint32_t indirect_address, size_t length) const;

  std::vector<uint8_t> image_;
  std::map<uint32_t, std::vector<std::pair<size_t, size_t>>> fragments_;
  std::vector<File> files_;
  bool valid_ = false;
};

}  // namespace acorn
