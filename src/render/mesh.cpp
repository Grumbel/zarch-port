// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "render/mesh.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace render {

namespace {

using game::Vec3;

struct Color { uint8_t r, g, b; };

// The colors of the screen: two bits of each, and two that all have in common.
std::array<int, 3> on_screen(std::array<int, 3> c) {
  const int common = ((c[1] | c[2]) & 3) | (c[0] & 7), low = common & 3;
  return {(c[0] & 8) | (common & 4) | low, (c[1] & 12) | low, (c[2] & 12) | low};
}

// The game adds whole steps of light; here it goes smoothly from one to the next.
Color lit(std::array<int, 3> base, float light) {
  light = std::clamp(light, 0.0f, 15.0f);
  const int step = int(light);
  auto at = [&](int n) { return on_screen({std::min(base[0] + n, 15), std::min(base[1] + n, 15), std::min(base[2] + n, 15)}); };
  const auto a = at(step), b = at(step + 1);
  auto mix = [&](size_t i) { return uint8_t(std::lround((float(a[i]) + float(b[i] - a[i]) * (light - float(step))) * 17)); };
  return {mix(0), mix(1), mix(2)};
}

// A convex polygon, seen from above, cut to where a * x + b * z >= c.
using Polygon = std::vector<Vec3>;
void cut(Polygon& p, float a, float b, float c) {
  static thread_local Polygon out;
  out.clear();
  for (size_t i = 0; i < p.size(); ++i) {
    const Vec3 &u = p[i], &v = p[(i + 1) % p.size()];
    const float du = a * u.x + b * u.z - c, dv = a * v.x + b * v.z - c;
    if (du >= 0) out.push_back(u);
    if ((du >= 0) != (dv >= 0)) out.push_back(u + (v - u) * (du / (du - dv)));
  }
  p.swap(out);
}

class Builder {
public:
  Builder(const game::Scene& scene, const game::World& world, const Extent& extent, std::vector<Vertex>& out)
      : scene_(scene), world_(world), e_(extent), out_(out), x_(float(scene.eye.x & 0xFFFFFF) / game::TILE), z_(float(scene.eye.z & 0xFFFFFF) / game::TILE) {}

  void build() {
    if (scene_.ground) {
      ground();
      buildings();
      for (const game::Particle& p : scene_.particles) particle(p);
    }
    for (const game::Object& o : scene_.objects) {
      const Vec3 at = o.at - scene_.eye;
      if (!scene_.ground || (at.z > e_.near_edge && at.z < e_.far_edge && std::abs(at.x) < e_.side + 0.5f)) object(*o.model, at, o.rotation);
    }
  }

private:
  static constexpr float SHADOWS_END = 70;  // farther ones are too flat to be seen
  static constexpr float GROUND = 0, SHADOW = 1, THINGS = 2;

  // Corners of the tiles, counted from the one below the eye.
  Vec3 corner(int x, int z) const {
    const uint32_t y = world_.height(int(scene_.eye.x >> 24) + x, int(scene_.eye.z >> 24) + z);
    return {float(x) - x_, float(int32_t(y - scene_.eye.y)) / game::TILE, float(z) - z_};
  }
  int first_x() const { return int(std::floor(x_ - e_.side)); }
  int last_x() const { return int(std::ceil(x_ + e_.side)) - 1; }
  int first_z() const { return int(std::floor(z_ + e_.near_edge)); }
  int last_z() const { return int(std::ceil(z_ + e_.far_edge)) - 1; }

  // Tiles of a row that can be seen.
  std::pair<int, int> columns(int z) const {
    if (e_.spread == 0) return {first_x(), last_x()};
    const float side = std::min(e_.side, e_.spread * std::max(float(z + 1) - z_, 0.0f) + 2);
    return {int(std::floor(x_ - side)), int(std::ceil(x_ + side)) - 1};
  }

  // Distance for the light: around the ship as in the original, from there on it
  // always gets as dark at the far edge as there.
  float distance(float z) const {
    constexpr float NEAREST = 9, SHIP = 14, FARTHEST = 18;
    if (z <= SHIP || e_.far_edge <= FARTHEST) return std::clamp(z, NEAREST, FARTHEST);
    return SHIP + (z - SHIP) * (FARTHEST - SHIP) / (e_.far_edge - SHIP);
  }

  void cut_to_extent(Polygon& p) const {
    cut(p, 1, 0, -e_.side);
    cut(p, -1, 0, -e_.side);
    cut(p, 0, 1, e_.near_edge);
    cut(p, 0, -1, -e_.far_edge);
  }

  void vertex(Vec3 at, float layer, Color c) { out_.push_back({at, layer, {c.r, c.g, c.b, 255}}); }
  void polygon(const Polygon& p, float layer, Color c) {
    for (size_t i = 2; i < p.size(); ++i) {
      vertex(p[0], layer, c);
      vertex(p[i - 1], layer, c);
      vertex(p[i], layer, c);
    }
  }

  // ---- landscape ------------------------------------------------------------

  Color tile_color(int x, int z) const {
    const int right = (int(scene_.eye.x >> 24) + x + 1) & 255, near = (int(scene_.eye.z >> 24) + z) & 255;
    const uint32_t before = world_.height(right - 1, near), y = world_.height(right, near);
    int color;
    if (right < 9 && ((near + 1) & 255) < 9) {
      color = world_.pad[size_t(right + 8 * ((near + 1) & 255))];
    } else {
      color = int(y & 0x440) + ((*scene_.map)[size_t(near * 256 + right)] & 0x20 ? 0x400 : 0x40);
      if (y > 0x5200000) color = 0x880;  // beach
      if (y == game::SEA && before == game::SEA) color = 4;
    }
    const float slope = float(int32_t(std::max(before, y) - y) >> 22);
    const float front = float(z) - z_;
    return lit({color >> 8 & 15, color >> 4 & 15, color & 15}, std::max(0.0f, 17.5f - distance(front)) + slope);
  }

  void ground() {
    for (int z = first_z(); z <= last_z(); ++z) {
      const auto [first, last] = columns(z);
      Vec3 nr = corner(first, z), fr = corner(first, z + 1);
      for (int x = first; x <= last; ++x) {
        const Vec3 nl = nr, fl = fr;
        nr = corner(x + 1, z);
        fr = corner(x + 1, z + 1);
        const Color c = tile_color(x, z);
        const bool inside = nl.x >= -e_.side && nr.x <= e_.side && nl.z >= e_.near_edge && fl.z <= e_.far_edge;
        for (const auto& t : {std::array{nl, nr, fr}, std::array{nl, fr, fl}}) {
          polygon_.assign(t.begin(), t.end());
          if (!inside) cut_to_extent(polygon_);
          polygon(polygon_, GROUND, c);
        }
      }
    }
  }

  // The height below a place that is inside of a tile or at its edge.
  float below(Vec3 p, int x, int z, bool right) const {
    const float u = p.x + x_ - float(x), v = p.z + z_ - float(z);
    const float nl = corner(x, z).y, fr = corner(x + 1, z + 1).y;
    if (right) { const float nr = corner(x + 1, z).y; return nl + u * (nr - nl) + v * (fr - nr); }
    const float fl = corner(x, z + 1).y;
    return nl + v * (fl - nl) + u * (fr - fl);
  }

  // Straight down onto the ground.
  void shadow(Vec3 a, Vec3 b, Vec3 c) {
    const auto [left, right] = std::minmax({a.x, b.x, c.x});
    const auto [near, far] = std::minmax({a.z, b.z, c.z});
    const int x0 = std::max(first_x(), int(std::floor(left + x_))), x1 = std::min(last_x(), int(std::floor(right + x_)));
    const int z0 = std::max(first_z(), int(std::floor(near + z_))), z1 = std::min(last_z(), int(std::floor(far + z_)));
    for (int z = z0; z <= z1; ++z)
      for (int x = x0; x <= x1; ++x) {
        const float tx = float(x) - x_, tz = float(z) - z_;
        for (const bool half : {false, true}) {
          polygon_ = {a, b, c};
          cut(polygon_, 1, 0, tx);
          cut(polygon_, -1, 0, -tx - 1);
          cut(polygon_, 0, 1, tz);
          cut(polygon_, 0, -1, -tz - 1);
          const float s = half ? 1.0f : -1.0f;
          cut(polygon_, s, -s, s * (tx - tz));
          cut_to_extent(polygon_);
          for (Vec3& p : polygon_) p.y = below(p, x, z, half);
          polygon(polygon_, SHADOW, {0, 0, 0});
        }
      }
  }

  // ---- things ---------------------------------------------------------------

  void object(const game::Model& model, Vec3 at, const game::Matrix& rotation) {
    points_.clear();
    for (const Vec3& p : model.points) points_.push_back(at + (model.turns ? rotation * p : p));
    for (const game::Face& f : model.faces) {
      const Vec3 normal = model.turns ? rotation * f.normal : f.normal;
      const Vec3 a = points_[size_t(f.corner[0])], b = points_[size_t(f.corner[1])], c = points_[size_t(f.corner[2])];
      if (model.shadow && scene_.ground && at.z < SHADOWS_END && (!model.turns || normal.y <= 0)) shadow(a, b, c);
      if (model.turns && !e_.all_sides && dot(normal, a) > 0) continue;
      const float light = (1 - normal.y) * 8 + std::clamp(-normal.x * 8, 0.0f, 1.0f) - distance(at.z) / 2;
      const Color color = lit({f.color[0], f.color[1], f.color[2]}, light);
      for (const Vec3& p : {a, b, c}) vertex(p, THINGS + float(f.layer), color);
    }
  }

  void buildings() {
    const std::vector<uint8_t>& map = *scene_.map;
    for (int z = first_z(); z <= last_z() + 1; ++z) {
      const auto [first, last] = columns(z);
      for (int x = first; x <= last + 1; ++x) {
        const uint8_t kind = map[size_t(((int(scene_.eye.z >> 24) + z) & 255) * 256 + ((int(scene_.eye.x >> 24) + x) & 255))];
        if (!(kind & 0x1F)) continue;
        Vec3 at = corner(x, z);
        if (at.x <= -e_.side || at.x > e_.side || at.z <= e_.near_edge || at.z > e_.far_edge) continue;
        const bool radar = (kind & 0x1F) == 0xB;
        if (const game::Model* model = world_.buildings[kind & 0x3F]) object(*model, at, scene_.turning[radar ? 1 : 0]);
        if (!radar || !world_.dish) continue;
        at.y -= 1.5f;
        object(*world_.dish, at, scene_.turning[2]);
      }
    }
  }

  void particle(const game::Particle& p) {
    constexpr float WIDTH = 0.055f, HEIGHT = 0.045f;  // half of it; about what the original's pixels cover
    const Vec3 at = p.at - scene_.eye;
    if (std::abs(at.x) >= e_.side - WIDTH || at.z <= e_.near_edge + WIDTH || at.z >= e_.far_edge - WIDTH) return;
    const Color c{uint8_t(p.color >> 16), uint8_t(p.color >> 8), uint8_t(p.color)};
    Vec3 across{1, 0, 0}, along{0, 1, 0};
    if (e_.all_sides) {
      const Vec3 way = at - e_.viewer;
      const float flat = std::hypot(way.x, way.z), length = std::sqrt(dot(way, way));
      if (flat > 1e-3f) {
        across = {way.z / flat, 0, -way.x / flat};
        along = Vec3{-way.x * way.y / flat, flat, -way.z * way.y / flat} * (1 / length);
      }
    }
    quad(at, across * WIDTH, along * HEIGHT, THINGS, c);
    const Vec3 a{at.x - WIDTH, 0, at.z - WIDTH}, b{at.x + WIDTH, 0, at.z - WIDTH}, d{at.x - WIDTH, 0, at.z + WIDTH}, e{at.x + WIDTH, 0, at.z + WIDTH};
    shadow(a, b, d);
    shadow(b, d, e);
  }

  void quad(Vec3 at, Vec3 across, Vec3 along, float layer, Color c) {
    polygon({at - across - along, at + across - along, at + across + along, at - across + along}, layer, c);
  }

  const game::Scene& scene_;
  const game::World& world_;
  const Extent& e_;
  std::vector<Vertex>& out_;
  const float x_, z_;  // of the eye in its tile
  Polygon polygon_;
  std::vector<Vec3> points_;
};

}  // namespace

void build(const game::Scene& scene, const game::World& world, const Extent& extent, std::vector<Vertex>& out) {
  out.clear();
  Builder(scene, world, extent, out).build();
}

}  // namespace render
