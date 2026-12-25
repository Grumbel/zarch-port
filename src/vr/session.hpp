// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// A headset through OpenXR. The current OpenGL context is shared with the runtime.
#pragma once

#include "render/renderer.hpp"

#include <functional>
#include <memory>
#include <string>

namespace vr {

class Session {
public:
  Session();
  ~Session();
  // Empty, or why it does not work.
  std::string open();

  // Waits until the headset wants the next picture and calls draw(eye, texture,
  // format) for each eye. False, without waiting, while the headset is not in use.
  using Draw = std::function<bool(const render::Headset&, unsigned texture, unsigned format)>;
  bool frame(const Draw& draw);
  bool ended() const;  // the runtime has quit or failed
  const std::string& error() const;

  // Makes the place and heading of the head at the next picture those of the seat.
  void recenter();

private:
  struct Xr;
  std::unique_ptr<Xr> xr_;
};

}  // namespace vr
