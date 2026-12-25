// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// Built without OpenXR.
#include "vr/session.hpp"

namespace vr {

struct Session::Xr { std::string error; };
Session::Session() : xr_(std::make_unique<Xr>()) {}
Session::~Session() = default;
std::string Session::open() { return "this zarch was built without OpenXR"; }
bool Session::frame(const Draw&) { return false; }
bool Session::ended() const { return true; }
const std::string& Session::error() const { return xr_->error; }
void Session::recenter() {}

}  // namespace vr
