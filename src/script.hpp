// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Scripted input for automated runs, one event per line:
//   <frame> <command> [args]      "+N" counts from the previous event
//   key <SDL scancode name, "_" for space> [down|up|tap]
//   mouse <dx> <dy> (units of 1/1280 of the width, right and up)
//   button left|middle|right <0|1>
//   stick <x> <y> (the gamepad's, -1 to 1: right, down; kept until changed)
//   pad <button> <0|1> (a b x y lb rb lt rt start back up down left right)
//   view <file.ppm> (what OpenGL draws in the window; shot: what the original draws)
//   eyes <file.ppm> <yaw> <pitch> <x> <y> <z> (what a headset shows, without one;
//     degrees to the right and up, meters right, down, forward)
//   headset <file.ppm> (the next picture for an eye of the real one)
//   tile <cm> (size of the land in a headset)
//   shot <file.ppm>   quit
//   regs (print the processor's state)
//   ram <file> (write the memory)
//   poke <address> <word> (hexadecimal)
#pragma once

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

struct ScriptEvent {
  uint64_t frame;
  std::string cmd;
  std::vector<std::string> args;
};

inline bool load_script(const std::string& path, std::vector<ScriptEvent>& events) {
  std::ifstream in(path);
  if (!in) return false;
  std::string line;
  uint64_t last = 0;
  while (std::getline(in, line)) {
    std::istringstream ss(line);
    std::string at, arg;
    if (!(ss >> at) || at[0] == '#') continue;
    ScriptEvent e;
    ss >> e.cmd;
    e.frame = at[0] == '+' ? last + std::strtoull(at.c_str() + 1, nullptr, 10)
                           : std::strtoull(at.c_str(), nullptr, 10);
    last = e.frame;
    while (ss >> arg) e.args.push_back(arg);
    events.push_back(e);
  }
  return true;
}
