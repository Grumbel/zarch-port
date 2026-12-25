// SPDX-FileCopyrightText: 1987-1996 Acorn Computers Ltd
// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The sound system of RISC OS: channels with the voices WaveSynth-Beep and
// Percussion. A translation to C++ of the ARM code in the RISC OS sources
// (HWSupport/Sound: Sound1, Voices/WaveSynth, Voices/Percussion).
#pragma once

#include <array>
#include <cstdint>
#include <memory>

namespace acorn {

class Sound {
public:
  static constexpr int CHANNELS = 8;
  static constexpr int BUFFER = 208;  // samples per channel
  static constexpr int PERIOD = 48;   // microseconds between them
  // In the order in which the modules install them.
  enum Voice { NONE, BEEP, SOFT, MEDIUM, SNARE, NOISE, VOICES };

  Sound();

  // Sound_Configure, Sound_AttachVoice and Sound_Control; channels count from 1.
  void configure(int channels);
  void attach(int channel, int voice);
  void control(int channel, int32_t amplitude, int32_t pitch, uint32_t duration);

  // Makes the next buffer. Returns the time this took on the original, in
  // cycles of its processor.
  int fill(int16_t* out);

private:
  struct Channel {
    uint8_t amplitude = 0, voice = NONE, flags = 0;
    uint32_t pitch = 0;     // phase in the upper half, increment in the lower
    uint32_t duration = 0;  // in buffers
    uint32_t segment = 0, level = 0;  // WaveSynth: rest of the segment, its volume
    int descriptor = 0;
  };
  struct Drum {
    uint32_t phase = 0, tempo = 0, evolution = 0;
    int32_t amplitude = 0, count = 0;
    uint32_t seed_low = 0, seed_high = 0;
    std::array<int32_t, 130> line{};  // [0] is the sample before the first
    std::array<uint8_t, 128> wave{};
  };
  using Buffer = std::array<uint8_t, BUFFER>;

  uint8_t beep(Channel& ch, uint8_t entry, Buffer& out);
  bool beep_next(Channel& ch);
  uint8_t drum(Channel& ch, Drum& drum, int index, uint8_t entry, Buffer& out);
  void noise(Drum& drum);
  void filter(Drum& drum, int shift);

  int channels_ = 1;
  std::array<Channel, CHANNELS> channel_;
  std::array<Drum, CHANNELS> drum_;
  std::array<uint8_t, 8192> log_{};     // linear to logarithmic, by the upper 13 bits
  std::array<int16_t, 256> linear_{};  // and back
  int cost_ = 0;
};

}  // namespace acorn
