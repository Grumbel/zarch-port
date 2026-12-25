// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Draws a scene and over it the emulated picture. OpenGL 3.3 core or OpenGL ES 3.0;
// the context belongs to the caller and has to be current.
#pragma once

#include "render/mesh.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace render {

struct Picture {
  const uint32_t* pixels = nullptr;  // ARGB, 320 x 256; alpha is 0 where the scene is seen
  bool smooth = false;
  const game::Scene* scene = nullptr;  // or none
  const game::World* world = nullptr;
  int rows = 9;  // of tiles to the far edge; more than the original's 9 also fill the width
};

class Renderer {
public:
  Renderer();
  ~Renderer();
  // Empty, or why it does not work.
  std::string init();

  void draw(const Picture& picture, int width, int height);  // of the output
  std::vector<uint32_t> read_pixels(int width, int height);  // XRGB

private:
  struct Gl;
  std::unique_ptr<Gl> gl_;
  std::vector<Vertex> mesh_;
};

}  // namespace render
