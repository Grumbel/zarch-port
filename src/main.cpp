// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: GPL-3.0-or-later

// SDL3 front end.
#include "acorn/adfs.hpp"
#include "acorn/machine.hpp"
#include "game/pad.hpp"
#include "gamepad.hpp"
#include "keymap.hpp"
#include "script.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using acorn::Machine;

constexpr int AUDIO_RATE = int(Machine::AUDIO_RATE);
constexpr int RELEASE_AFTER = 6;  // frames until a scripted key goes up again

struct Options {
  std::string disk, script, wav;
  int scale = 3;
  long frames = -1;
  double cpu_speed = 1, mouse_speed = 1, stick_tilt = 90;
  bool fullscreen = false, headless = false, verbose = false, smooth = false;
};

void usage(FILE* out) {
  fprintf(out,
          "Usage: zarch [options] DISK\n"
          "\n"
          "DISK is an ADF image of the original disk of Zarch for the Acorn Archimedes.\n"
          "\n"
          "  --cpu-speed N      N times the speed of the original's processor (0.25-16,\n"
          "                     default 1). The game runs as fast as it can draw.\n"
          "  --mouse-speed N    N times the movement of the mouse (default 1)\n"
          "  --stick-tilt N     tilt of the ship with the gamepad's stick at its end, in degrees\n"
          "                     (20-180, default 90)\n"
          "  --scale N          window size, N x 320x256 (default 3)\n"
          "  --fullscreen       start in full screen (toggle: F11 or Alt+Return)\n"
          "  --smooth           smooth the enlarged picture\n"
          "\n"
          "Testing:\n"
          "  --headless         no window and no sound, as fast as possible\n"
          "  --script FILE      play back scripted input (see src/script.hpp)\n"
          "  --frames N         quit after N frames\n"
          "  --wav FILE         record the sound\n"
          "  --verbose          report what the emulation does not support\n");
}

bool parse(int argc, char** argv, Options& opt) {
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto value = [&] {
      if (++i < argc) return argv[i];
      fprintf(stderr, "zarch: %s needs a value\n", a.c_str());
      exit(2);
    };
    auto number = [&](double low, double high) {
      const char* text = value();
      char* end;
      const double v = std::strtod(text, &end);
      if (*text && !*end && v >= low && v <= high) return v;
      fprintf(stderr, "zarch: %s: %s is not a number from %g to %g\n", a.c_str(), text, low, high);
      exit(2);
    };
    if (a == "--help" || a == "-h") { usage(stdout); exit(0); }
    else if (a == "--cpu-speed") opt.cpu_speed = number(0.25, 16);
    else if (a == "--mouse-speed") opt.mouse_speed = number(0.01, 100);
    else if (a == "--stick-tilt") opt.stick_tilt = number(20, 180);
    else if (a == "--scale") opt.scale = int(number(1, 16));
    else if (a == "--fullscreen") opt.fullscreen = true;
    else if (a == "--smooth") opt.smooth = true;
    else if (a == "--headless") opt.headless = true;
    else if (a == "--script") opt.script = value();
    else if (a == "--frames") opt.frames = long(number(0, 1e9));
    else if (a == "--wav") opt.wav = value();
    else if (a == "--verbose") opt.verbose = true;
    else if (a.size() > 1 && a[0] == '-') { fprintf(stderr, "zarch: unknown option %s\n", a.c_str()); return false; }
    else if (opt.disk.empty()) opt.disk = a;
    else { fprintf(stderr, "zarch: more than one disk\n"); return false; }
  }
  if (opt.disk.empty()) { usage(stderr); return false; }
  return true;
}

bool load_game(const std::string& path, Machine& machine) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    fprintf(stderr, "zarch: cannot read %s\n", path.c_str());
    return false;
  }
  const acorn::AdfsDisk disk({std::istreambuf_iterator<char>(in), {}});
  if (!disk.valid()) {
    fprintf(stderr, "zarch: %s is not an image of an 800 KB Archimedes disk\n", path.c_str());
    return false;
  }
  for (const acorn::File& file : disk.files()) {
    if (file.path != "!Zarch/Zarch" || file.load != 0x8000 || file.exec < file.load || file.exec - file.load >= file.data.size()) continue;
    machine.start(file.data, file.load, file.exec);
    return true;
  }
  fprintf(stderr, "zarch: there is no Zarch on %s\n", path.c_str());
  return false;
}

class WavWriter {
public:
  bool open(const std::string& path) {
    out_.open(path, std::ios::binary);
    header();
    return bool(out_);
  }
  void add(const std::vector<int16_t>& samples) {
    if (!out_.is_open()) return;
    for (int16_t s : samples) put(uint16_t(s), 2);
    bytes_ += uint32_t(samples.size() * 2);
  }
  ~WavWriter() {
    if (!out_.is_open()) return;
    out_.seekp(0);
    header();
  }

private:
  void put(uint32_t v, int n) { for (; n; --n, v >>= 8) out_.put(char(v)); }
  void header() {
    out_ << "RIFF"; put(36 + bytes_, 4);
    out_ << "WAVEfmt "; put(16, 4); put(1, 2); put(1, 2);
    put(AUDIO_RATE, 4); put(AUDIO_RATE * 2, 4); put(2, 2); put(16, 2);
    out_ << "data"; put(bytes_, 4);
  }
  std::ofstream out_;
  uint32_t bytes_ = 0;
};

class Frontend {
public:
  Frontend(const Options& opt, Machine& machine) : opt_(opt), m_(machine), pad_(machine), gamepad_(std::make_unique<Gamepad>(pad_)), pixels_(Machine::WIDTH * Machine::HEIGHT) {}
  Frontend(const Frontend&) = delete;

  ~Frontend() {
    if (opt_.headless) return;
    gamepad_.reset();
    if (audio_) SDL_DestroyAudioStream(audio_);
    if (texture_) SDL_DestroyTexture(texture_);
    if (renderer_) SDL_DestroyRenderer(renderer_);
    if (window_) SDL_DestroyWindow(window_);
    SDL_Quit();
  }

  bool init() {
    if (!opt_.script.empty() && !load_script(opt_.script, script_)) {
      fprintf(stderr, "zarch: cannot read %s\n", opt_.script.c_str());
      return false;
    }
    if (!opt_.wav.empty() && !wav_.open(opt_.wav)) {
      fprintf(stderr, "zarch: cannot write %s\n", opt_.wav.c_str());
      return false;
    }
    m_.set_cpu_speed(opt_.cpu_speed);
    pad_.set_tilt(opt_.stick_tilt);
    if (opt_.headless) return true;

    SDL_SetAppMetadata("Zarch", nullptr, "zarch");
    if (!SDL_Init(SDL_INIT_VIDEO)) return sdl_error("SDL_Init");
    const SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (opt_.fullscreen ? SDL_WINDOW_FULLSCREEN : 0);
    window_ = SDL_CreateWindow("Zarch", Machine::WIDTH * opt_.scale, Machine::HEIGHT * opt_.scale, flags);
    if (!window_) return sdl_error("SDL_CreateWindow");
    renderer_ = SDL_CreateRenderer(window_, nullptr);
    if (!renderer_) return sdl_error("SDL_CreateRenderer");
    texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, Machine::WIDTH, Machine::HEIGHT);
    if (!texture_) return sdl_error("SDL_CreateTexture");
    SDL_SetTextureScaleMode(texture_, opt_.smooth ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
    SDL_SetRenderLogicalPresentation(renderer_, Machine::WIDTH, Machine::HEIGHT, SDL_LOGICAL_PRESENTATION_LETTERBOX);
    grab(opt_.fullscreen);
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) fprintf(stderr, "zarch: no gamepads: %s\n", SDL_GetError());

    const SDL_AudioSpec spec{SDL_AUDIO_S16, 1, AUDIO_RATE};
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) audio_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (audio_) SDL_ResumeAudioStreamDevice(audio_);
    else fprintf(stderr, "zarch: no sound: %s\n", SDL_GetError());
    next_frame_ = SDL_GetTicksNS();
    return true;
  }

  int run() {
    while (!quit_ && !m_.halted()) {
      run_script();
      if (!opt_.headless) {
        poll_events();
        gamepad_->poll();
      }
      if (quit_) break;
      pad_.frame();
      m_.run_frame();
      report();
      wav_.add(m_.audio());
      if (!opt_.headless) {
        present();
        play();
        pace();
      }
      if (opt_.frames >= 0 && m_.frame_count() >= uint64_t(opt_.frames)) break;
    }
    if (m_.halted()) fprintf(stderr, "zarch: %s\n%s", m_.message().c_str(), m_.state().c_str());
    return m_.halted() || failed_ ? 1 : 0;
  }

private:
  bool sdl_error(const char* what) {
    fprintf(stderr, "zarch: %s: %s\n", what, SDL_GetError());
    return false;
  }

  void report() {
    for (const std::string& line : m_.take_log())
      if (opt_.verbose) fprintf(stderr, "zarch: frame %llu: %s\n", static_cast<unsigned long long>(m_.frame_count()), line.c_str());
    if (opt_.verbose && m_.memory.faults != faults_) {
      fprintf(stderr, "zarch: frame %llu: %llu accesses outside of memory, last at %x\n", static_cast<unsigned long long>(m_.frame_count()),
              static_cast<unsigned long long>(m_.memory.faults - faults_), m_.memory.last_fault);
      faults_ = m_.memory.faults;
    }
  }

  // ---- output ---------------------------------------------------------------

  void present() {
    m_.render(pixels_.data());
    SDL_UpdateTexture(texture_, nullptr, pixels_.data(), Machine::WIDTH * int(sizeof pixels_[0]));
    SDL_SetRenderDrawColor(renderer_, 0, 0, 0, 255);
    SDL_RenderClear(renderer_);
    SDL_RenderTexture(renderer_, texture_, nullptr, nullptr);
    SDL_RenderPresent(renderer_);
  }

  void play() {
    if (!audio_) return;
    constexpr int BYTES_PER_MS = AUDIO_RATE * 2 / 1000;
    const int queued = SDL_GetAudioStreamQueued(audio_);
    if (queued > 120 * BYTES_PER_MS) return;  // the sound card is slower than the clock
    if (queued == 0) {  // start with a reserve
      const std::vector<int16_t> silence(size_t(40 * BYTES_PER_MS / 2));
      SDL_PutAudioStreamData(audio_, silence.data(), int(silence.size() * 2));
    }
    SDL_PutAudioStreamData(audio_, m_.audio().data(), int(m_.audio().size() * 2));
  }

  void pace() {
    next_frame_ += Machine::FRAME_US * 1000ull;
    const Uint64 now = SDL_GetTicksNS();
    if (now > next_frame_ + 100'000'000) next_frame_ = now;  // too slow: do not catch up
    else if (now < next_frame_) SDL_DelayPrecise(next_frame_ - now);
  }

  bool write_ppm(const std::string& path) {
    m_.render(pixels_.data());
    std::ofstream out(path, std::ios::binary);
    out << "P6\n" << Machine::WIDTH << " " << Machine::HEIGHT << "\n255\n";
    for (uint32_t c : pixels_) out.put(char(c >> 16)).put(char(c >> 8)).put(char(c));
    return bool(out.flush());
  }

  // ---- input ----------------------------------------------------------------

  void grab(bool on) {
    grabbed_ = on;
    SDL_SetWindowRelativeMouseMode(window_, on);
    SDL_SetWindowTitle(window_, on ? "Zarch (F12 releases the mouse)" : "Zarch (click to play)");
    if (!on) for (auto b : {Machine::ADJUST, Machine::MENU, Machine::SELECT}) m_.mouse_button(b, false);
  }

  void poll_events() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      switch (e.type) {
        case SDL_EVENT_QUIT: quit_ = true; break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
          grab(false);
          for (int n = -127; n < 0; ++n) m_.key(n, false);
          break;
        case SDL_EVENT_KEY_DOWN: key_down(e.key); break;
        case SDL_EVENT_KEY_UP: m_.key(inkey_number(e.key.scancode), false); break;
        case SDL_EVENT_MOUSE_MOTION:
          if (grabbed_) m_.mouse_move(e.motion.xrel * opt_.mouse_speed, -e.motion.yrel * opt_.mouse_speed);
          break;
        case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
          if (!grabbed_) { if (e.button.down) grab(true); break; }
          if (e.button.button == SDL_BUTTON_LEFT) m_.mouse_button(Machine::SELECT, e.button.down);
          if (e.button.button == SDL_BUTTON_MIDDLE) m_.mouse_button(Machine::MENU, e.button.down);
          if (e.button.button == SDL_BUTTON_RIGHT) m_.mouse_button(Machine::ADJUST, e.button.down);
          break;
        default: gamepad_->event(e); break;
      }
    }
  }

  void key_down(const SDL_KeyboardEvent& key) {
    if (key.scancode == SDL_SCANCODE_F11 || (key.scancode == SDL_SCANCODE_RETURN && key.mod & SDL_KMOD_ALT)) {
      if (!key.repeat) SDL_SetWindowFullscreen(window_, !(SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN));
      return;
    }
    if (key.scancode == SDL_SCANCODE_F12) { grab(false); return; }
    m_.key(inkey_number(key.scancode), true);
    if (const uint8_t c = typed_character(key.scancode, key.mod)) m_.type(c);
  }

  // ---- script ---------------------------------------------------------------

  void run_script() {
    const uint64_t now = m_.frame_count();
    for (auto it = releases_.begin(); it != releases_.end();)
      if (it->first <= now) { m_.key(it->second, false); it = releases_.erase(it); }
      else ++it;
    for (; script_pos_ < script_.size() && script_[script_pos_].frame <= now && !quit_; ++script_pos_)
      if (!run_command(script_[script_pos_])) {
        fprintf(stderr, "zarch: script: cannot do \"%s\" at frame %llu\n", script_[script_pos_].cmd.c_str(), static_cast<unsigned long long>(now));
        quit_ = failed_ = true;
      }
  }

  bool run_command(const ScriptEvent& e) {
    auto arg = [&e](size_t i) { return i < e.args.size() ? e.args[i] : std::string(); };
    auto number = [&arg](size_t i) { return std::atof(arg(i).c_str()); };
    if (e.cmd == "key") {
      std::string name = arg(0);
      std::replace(name.begin(), name.end(), '_', ' ');
      const SDL_Scancode sc = SDL_GetScancodeFromName(name.c_str());
      const int inkey = inkey_number(sc);
      if (sc == SDL_SCANCODE_UNKNOWN) return false;
      m_.key(inkey, arg(1) != "up");
      if (arg(1) != "up")
        if (const uint8_t c = typed_character(sc, SDL_KMOD_NONE)) m_.type(c);
      if (arg(1).empty() || arg(1) == "tap") releases_.push_back({m_.frame_count() + RELEASE_AFTER, inkey});
    } else if (e.cmd == "mouse") {
      m_.mouse_move(number(0), number(1));
    } else if (e.cmd == "button") {
      const auto button = arg(0) == "left" ? Machine::SELECT : arg(0) == "middle" ? Machine::MENU : Machine::ADJUST;
      m_.mouse_button(button, number(1) != 0);
    } else if (e.cmd == "stick") {
      pad_.stick(float(number(0)), float(number(1)));
    } else if (e.cmd == "pad") {
      const game::PadButton b = game::pad_button_by_name(arg(0));
      if (b == game::PadButton::Count) return false;
      pad_.button(b, number(1) != 0);
    } else if (e.cmd == "shot") {
      return write_ppm(arg(0));
    } else if (e.cmd == "ram") {
      std::ofstream out(arg(0), std::ios::binary);
      out.write(reinterpret_cast<const char*>(m_.memory.ram.data()), std::streamsize(m_.memory.ram.size()));
      return bool(out.flush());
    } else if (e.cmd == "poke") {
      m_.memory.write32(uint32_t(std::strtoul(arg(0).c_str(), nullptr, 16)), uint32_t(std::strtoul(arg(1).c_str(), nullptr, 16)));
    } else if (e.cmd == "regs") {
      printf("%s", m_.state().c_str());
    } else if (e.cmd == "quit") {
      quit_ = true;
    } else {
      return false;
    }
    return true;
  }

  const Options& opt_;
  Machine& m_;
  game::Pad pad_;
  std::unique_ptr<Gamepad> gamepad_;
  SDL_Window* window_ = nullptr;
  SDL_Renderer* renderer_ = nullptr;
  SDL_Texture* texture_ = nullptr;
  SDL_AudioStream* audio_ = nullptr;
  std::vector<uint32_t> pixels_;
  WavWriter wav_;
  std::vector<ScriptEvent> script_;
  std::vector<std::pair<uint64_t, int>> releases_;
  size_t script_pos_ = 0;
  Uint64 next_frame_ = 0;
  uint64_t faults_ = 0;
  bool grabbed_ = false, quit_ = false, failed_ = false;
};

}  // namespace

int main(int argc, char** argv) {
  Options opt;
  if (!parse(argc, argv, opt)) return 2;
  Machine machine;
  if (!load_game(opt.disk, machine)) return 1;
  Frontend frontend(opt, machine);
  return frontend.init() ? frontend.run() : 1;
}
