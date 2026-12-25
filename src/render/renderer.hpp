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

struct Rect { int x, y, w, h; };  // pixels of the emulated picture

struct Picture {
  const uint32_t* pixels = nullptr;  // ARGB, 320 x 256; alpha is 0 where the scene is seen
  bool smooth = false;
  const game::Scene* scene = nullptr;  // or none
  const game::World* world = nullptr;
  int rows = 9;  // of tiles to the far edge; more than the original's 9 also fill the width
};

// An eye in a headset. Rotation and position are relative to the seat, in meters;
// the axes are the game's: right, down, forward.
struct Eye {
  game::Matrix rotation;
  game::Vec3 position;
};
struct Headset {
  int width = 0, height = 0;
  float left = -1, right = 1, up = 1, down = -1;  // tangents of the angles of view
  Eye eye;
  bool second = false;  // of the same picture
  float tile = 0.08f;   // meters
  float raised = 0.15f; // the seat over the place of the game's camera, meters
};

class Renderer {
public:
  Renderer();
  ~Renderer();
  // Empty, or why it does not work.
  std::string init();

  void draw(const Picture& picture, int width, int height);  // of the output
  std::vector<uint32_t> read_pixels(int width, int height);  // XRGB

  // Draws into a texture; `format` is the texture's. The land is like a table before
  // the seat, or with more than 9 rows all around. False if it does not work.
  bool draw_headset(const Picture& picture, const Headset& view, unsigned texture, unsigned format);
  // Fills the window with what the first eye saw last.
  void mirror(int width, int height);
  unsigned make_texture(int width, int height);
  std::vector<uint32_t> read_texture(unsigned texture, int width, int height);

private:
  struct Gl;
  struct View;
  void draw_scene(const Picture& picture, const Extent& extent, const View& view, bool build_mesh);
  std::unique_ptr<Gl> gl_;
  std::vector<Vertex> mesh_;
};

}  // namespace render
