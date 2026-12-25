// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "game/capture.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace game {

namespace {

// Code, see docs/graphics.md.
constexpr uint32_t DRAW_MODEL = 0xBD98, FROM_SHIP = 0xAC7C, FROM_TITLE = 0xE454;  // and where it returns to
constexpr uint32_t MOVED_OBJECT = 0x9588;
constexpr uint32_t DRAW_GROUND = 0xA45C, DRAW_LIST = 0xCCD4, DRAW_TRIANGLES = 0xCED0;
constexpr uint32_t CLEAR = 0xCDDC, CLEAR_TOP = 0xCE2C, CLEAR_BOTTOM = 0xCE7C;
constexpr uint32_t CHANGE_BANK = 0xCD58, SAME_BANK = 0xCD98;
constexpr uint32_t DRAW_BARS = 0xC740, DRAW_RADAR = 0xBB68, DRAW_SCORE = 0xC934, DRAW_STATUS = 0xC7D0;

// Variables.
constexpr uint32_t R11 = 0x1FEC0;
constexpr uint32_t SHIP_MATRIX = R11 + 0xC, BOMB_MATRIX = R11 + 0x9C, DISH_MATRIX = R11 + 0xC0, RADAR_MATRIX = R11 + 0xE4,
                   MISSILE_MATRIX = R11 + 0x108, BUILDING_MATRIX = R11 + 0x12C;
constexpr uint32_t MODEL = R11 + 0x1D0, CAMERA = R11 + 0x210, PARTICLES = R11 + 0x600, MAP = R11 + 0x4400;
constexpr uint32_t DRAWN_BANK = 0xCA24, SECOND_BANK = 0x1FEC000;

// Tables.
constexpr uint32_t SINE = 0x11A90, BUILDINGS = 0xB89C, PAD_COLORS = 0xA674;
constexpr uint32_t DISH = 0x118AC, BOMB = 0xEF7C, MISSILE = 0x113E8;

constexpr uint32_t EYE_TO_CAMERA = 0x13000000;
constexpr uint32_t IS_MODEL = 0x40000, IS_MISSILE = 0x80000;  // particles
constexpr size_t MAX_PARTICLES = 0x1F0;
constexpr size_t KEPT = 8;     // pictures
constexpr double LONGEST = 15;  // frames; if a picture takes longer, the game stood still

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

// Triangles in the plane of an earlier one are painted over it.
void find_layers(Model& model) {
  auto plane = [&](const Face& f) {
    const Vec3 a = model.points[size_t(f.corner[0])];
    const Vec3 n = cross(model.points[size_t(f.corner[1])] - a, model.points[size_t(f.corner[2])] - a);
    const float length = std::sqrt(dot(n, n));
    return std::pair(length > 1e-6f ? n * (1 / length) : n, a);
  };
  for (size_t i = 0; i < model.faces.size(); ++i) {
    const auto [n, a] = plane(model.faces[i]);
    for (size_t k = 0; k < i; ++k) {
      const auto [m, b] = plane(model.faces[k]);
      const bool neighbors = model.faces[i].color == model.faces[k].color;
      if (std::abs(dot(n, m)) > 0.999f && std::abs(dot(n, a - b)) < 0.02f && !neighbors)
        model.faces[i].layer = std::max(model.faces[i].layer, model.faces[k].layer + 1);
    }
  }
}

}  // namespace

Capture::Capture(acorn::Machine& machine) : m_(machine) {
  m_.watch({DRAW_MODEL, MOVED_OBJECT, DRAW_GROUND, DRAW_LIST, DRAW_TRIANGLES, CLEAR, CLEAR_TOP, CLEAR_BOTTOM, CHANGE_BANK, SAME_BANK, DRAW_BARS,
            DRAW_RADAR, DRAW_SCORE, DRAW_STATUS},
           [this](uint32_t address) { called(address); });
}

void Capture::called(uint32_t address) {
  const uint32_t* r = m_.cpu.r;
  switch (address) {
    case DRAW_MODEL: {
      const uint32_t from = r[14] & arm::Cpu::PC_MASK;
      if (from != FROM_SHIP && from != FROM_TITLE) break;  // buildings are in the map, the others follow below
      if (from == FROM_TITLE) next_ = {};
      const Position eye = from == FROM_TITLE ? Position{} : Position{m_.memory.read32(CAMERA), m_.memory.read32(CAMERA + 4), m_.memory.read32(CAMERA + 8) - EYE_TO_CAMERA};
      object({eye.x + r[0], eye.y + r[1], eye.z + r[2]}, {}, r[3], true);
      found_ = true;
      break;
    }
    case MOVED_OBJECT:
      object({r[0], r[1], r[2]}, Vec3{float(int32_t(r[3])), float(int32_t(r[4])), float(int32_t(r[5]))} * (1 / TILE), r[9]);
      break;
    case DRAW_GROUND:
      next_.ground = found_ = true;
      [[fallthrough]];
    case DRAW_LIST: case DRAW_TRIANGLES: case CLEAR_BOTTOM:
      m_.memory.layer = 0;
      break;
    case CLEAR: case CLEAR_TOP:
      m_.memory.layer = 0;
      banks_[size_t(drawn_bank())] = nullptr;
      break;
    case DRAW_BARS: case DRAW_RADAR: case DRAW_SCORE: case DRAW_STATUS:
      m_.memory.layer = 1;
      break;
    case CHANGE_BANK:
      if (found_) finish();
      [[fallthrough]];
    case SAME_BANK:
      next_ = {};
      found_ = false;
      break;
    default: break;
  }
}

int Capture::drawn_bank() { return m_.memory.read32(DRAWN_BANK) >= SECOND_BANK; }

void Capture::object(Position at, Vec3 speed, uint32_t matrix_address, bool ship) {
  if (const Model* mesh = model(m_.memory.read32(MODEL))) next_.objects.push_back({mesh, at, speed, matrix(matrix_address), ship});
}

// The picture is complete.
void Capture::finish() {
  if (next_.ground) {
    if (world_.heights.empty()) read_world();
    next_.eye = position(CAMERA);
    next_.eye.z -= EYE_TO_CAMERA;
    next_.turning = {matrix(BUILDING_MATRIX), matrix(RADAR_MATRIX), matrix(DISH_MATRIX)};
    const auto begin = m_.memory.ram.begin() + MAP;
    next_.map = std::make_shared<const std::vector<uint8_t>>(begin, begin + World::SIZE * World::SIZE);
    uint32_t p = PARTICLES;
    for (size_t i = 0; i < MAX_PARTICLES; ++i, p += 0x20) {
      const uint32_t kind = m_.memory.read32(p + 0x1C);
      if (!kind) break;
      const Vec3 speed = vector(p + 0xC, TILE);
      if (kind & IS_MODEL) {
        const bool missile = kind & IS_MISSILE;
        if (const Model* mesh = model(missile ? MISSILE : BOMB)) next_.objects.push_back({mesh, position(p), speed, matrix(missile ? MISSILE_MATRIX : BOMB_MATRIX), false});
      } else {
        next_.particles.push_back({position(p), speed, m_.color(uint8_t(kind))});
      }
    }
  }
  auto shot = std::make_shared<Shot>();
  shot->scene = std::move(next_);
  shot->time = m_.now();
  if (!last_.empty() && shot->time - last_.back()->time >= LONGEST) last_.clear();
  last_.push_back(shot);
  if (last_.size() > KEPT) last_.pop_front();
  // Pictures take different times. The delay is that of the slowest of the last ones,
  // so that the next is there when it is needed, and changes too slowly to be seen.
  double slowest = 0;
  for (size_t i = 1; i < last_.size(); ++i) slowest = std::max(slowest, last_[i]->time - last_[i - 1]->time);
  delay_ = last_.size() < 3 ? slowest : delay_ + std::clamp(slowest - delay_, -0.1, 0.1);
  banks_[size_t(drawn_bank())] = shot;
}

std::optional<Scene> Capture::scene(double time, bool motion) const {
  const Shot* shot = banks_[size_t(m_.shown_bank())].get();
  if (!shot) return std::nullopt;
  if (!motion || shot != last_.back().get()) return shot->scene;
  time -= delay_;
  size_t next = 0;
  while (next + 1 < last_.size() && last_[next]->time < time) ++next;
  if (next == 0) return last_[0]->scene;
  const double start = last_[next - 1]->time, length = std::max(last_[next]->time - start, 0.01);
  return between(last_[next - 1]->scene, last_[next]->scene, float(std::clamp((time - start) / length, 0.0, 1.0)));
}

// ---- the game's data --------------------------------------------------------

Position Capture::position(uint32_t a) { return {m_.memory.read32(a), m_.memory.read32(a + 4), m_.memory.read32(a + 8)}; }

Vec3 Capture::vector(uint32_t a, float one) {
  auto number = [&](uint32_t at) { return float(int32_t(m_.memory.read32(at))) / one; };
  return {number(a), number(a + 4), number(a + 8)};
}

Matrix Capture::matrix(uint32_t a) { return {vector(a, 0x1p31f), vector(a + 12, 0x1p31f), vector(a + 24, 0x1p31f)}; }

const Model* Capture::model(uint32_t address) {
  if (address < 0x8000 || address >= arm::Memory::RAM_SIZE) return nullptr;
  // The game turns the shadow of its ship on and off.
  const std::pair key(address, m_.memory.read8(address + 0xC));
  if (const auto it = models_.find(key); it != models_.end()) return it->second.get();
  auto out = std::make_unique<Model>();
  const uint32_t points = m_.memory.read32(address), faces = m_.memory.read32(address + 4), flags = key.second;
  if (!points || points > 64 || !faces || faces > 64) return nullptr;
  out->turns = flags & 1;
  out->shadow = flags & 2;
  for (uint32_t i = 0; i < points; ++i) out->points.push_back(vector(address + 0x10 + 12 * i, TILE));
  uint32_t p = address + m_.memory.read32(address + 8);
  for (uint32_t i = 0; i < faces; ++i, p += 28) {
    Face f;
    f.normal = vector(p, 0x1p31f);
    for (uint32_t k = 0; k < 3; ++k) {
      const uint32_t corner = m_.memory.read32(p + 12 + 4 * k);
      if (corner >= points) return nullptr;
      f.corner[k] = int(corner);
    }
    const uint32_t color = m_.memory.read32(p + 24);
    f.color = {uint8_t(color >> 8 & 15), uint8_t(color >> 4 & 15), uint8_t(color & 15)};
    out->faces.push_back(f);
  }
  find_layers(*out);
  return (models_[key] = std::move(out)).get();
}

// The game computes the landscape from sines each time (&A8FC).
void Capture::read_world() {
  auto sine = [this](uint32_t angle, int shift) { return int32_t(m_.memory.read32(SINE + (angle >> 22) * 4)) >> shift; };
  world_.heights.resize(size_t(World::SIZE * World::SIZE));
  for (uint32_t zi = 0; zi < World::SIZE; ++zi)
    for (uint32_t xi = 0; xi < World::SIZE; ++xi) {
      const uint32_t x = xi << 24, z = zi << 24;
      const int32_t sum = sine(x - 2 * z, 7) + sine(3 * x + z, 7) + sine(3 * z - 2 * x, 7) + sine(4 * x - 5 * z, 8) + sine(2 * z - 5 * x, 8) +
                          sine(6 * x + 5 * z, 8) + sine(11 * x + 7 * z, 9) + sine(9 * x + 19 * z, 9);
      const bool pad = xi < 8 && zi < 8;
      world_.heights[zi * World::SIZE + xi] = pad ? 0x4200000 : uint32_t(std::min(0x5200000 - sum, int32_t(SEA)));
    }
  for (uint32_t i = 0; i < 64; ++i) world_.buildings[i] = model(m_.memory.read32(BUILDINGS + 4 * i));
  world_.dish = model(DISH);
  for (uint32_t i = 0; i < world_.pad.size(); ++i) world_.pad[i] = uint16_t(m_.memory.read32(PAD_COLORS + 4 * i));
}

}  // namespace game
