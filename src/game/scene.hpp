// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// What Zarch shows in 3D at one moment. The axes are the game's: x to the right,
// y down, z forward. The world is a torus of 256 x 256 tiles; its positions are 32
// bits with 2^24 for a tile. Everything else is in tiles.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace game {

struct Vec3 {
  float x = 0, y = 0, z = 0;
};
inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float f) { return {a.x * f, a.y * f, a.z * f}; }
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

struct Position {
  uint32_t x = 0, y = 0, z = 0;
};
constexpr float TILE = 1 << 24;
inline Vec3 operator-(Position a, Position b) {
  return {float(int32_t(a.x - b.x)) / TILE, float(int32_t(a.y - b.y)) / TILE, float(int32_t(a.z - b.z)) / TILE};
}
Position operator+(Position a, Vec3 b);

struct Matrix {
  Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};  // the rows
};
inline Vec3 operator*(const Matrix& m, Vec3 v) { return {dot(m.x, v), dot(m.y, v), dot(m.z, v)}; }

inline Matrix transposed(const Matrix& m) { return {{m.x.x, m.y.x, m.z.x}, {m.x.y, m.y.y, m.z.y}, {m.x.z, m.y.z, m.z.z}}; }
inline Matrix operator*(const Matrix& a, const Matrix& b) {
  const Matrix t = transposed(b);
  return {t * a.x, t * a.y, t * a.z};
}

struct Face {
  Vec3 normal;
  std::array<int, 3> corner{};
  std::array<uint8_t, 3> color{};  // 0 to 15
  int layer = 0;  // over how many others in the same plane it lies
};
struct Model {
  std::vector<Vec3> points;
  std::vector<Face> faces;
  bool turns = false;   // otherwise it is not rotated and seen from all sides
  bool shadow = false;
};

struct Object {
  const Model* model = nullptr;
  Position at;
  Vec3 speed;  // per picture of the game
  Matrix rotation;
  bool ship = false;  // the camera follows it
};
struct Particle {
  Position at;
  Vec3 speed;
  uint32_t color = 0;  // XRGB
};

// What does not change, or only with the map.
struct World {
  static constexpr int SIZE = 256;  // tiles
  std::vector<uint32_t> heights;    // of the corners, y, by z * SIZE + x
  std::array<const Model*, 64> buildings{};  // by the lower bits of the map
  const Model* dish = nullptr;               // over a radar
  std::array<uint16_t, 80> pad{};            // colors of the landing pad

  uint32_t height(int x, int z) const { return heights[size_t((z & 255) * SIZE + (x & 255))]; }
};
constexpr uint32_t SEA = 0x5600000;

struct Scene {
  Position eye;
  bool ground = false;  // not in the title
  std::vector<Object> objects;
  std::vector<Particle> particles;
  std::array<Matrix, 3> turning;  // buildings, radars, their dishes
  std::shared_ptr<const std::vector<uint8_t>> map;
};

// Between two pictures of the game; part is from 0 to 1.
Scene between(const Scene& from, const Scene& to, float part);

}  // namespace game
