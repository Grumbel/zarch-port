// SPDX-FileCopyrightText: 1987-1996 Acorn Computers Ltd
// SPDX-FileCopyrightText: 2026 Ingo Ruhnke <grumbel@gmail.com>
// SPDX-License-Identifier: Apache-2.0

#include "acorn/sound.hpp"

#include <algorithm>
#include <bit>
#include <cmath>

namespace acorn {

namespace {

// Flags of a channel.
constexpr uint8_t GATE_OFF = 0x80, GATE_ON = 0x40, UPDATE = 0x20, ACTIVE = 0x08, FLUSH_PENDING = 3, FORCE_FLUSH = 2;

constexpr uint32_t FOREVER = 0x7FFFFFFF;
constexpr int32_t MASTER_PITCH = 0xAAB0 - 0x4000;

// WaveSynth-Beep: segments of the envelope. Low 7 bits: final volume, bit 7:
// downwards, bit 8: count waves instead of samples, from bit 9: length.
struct Segment { uint32_t shape; int next; };
constexpr int ATTACK = 0, RELEASE = 3, DEAD = 4;
constexpr Segment BEEP_SEGMENTS[] = {
  {0x7F + (1 << 9), 1},     // attack
  {0xF0 + (31 << 9), 2},    // decay
  {0x80 + (500 << 9), 4},   // sustain
  {0x80 + (1 << 9), 4},     // release
  {0, 0},                   // dead
};

// The first half of its wave; the other is the same with the sign (bit 0) set.
constexpr uint8_t BEEP_WAVE[128] = {
  0x40,0x68,0x80,0x8C,0x9A,0xA2,0xA8,0xAE,0xB6,0xBC,0xC0,0xC4,0xC6,0xCA,0xCC,0xD0,
  0xD2,0xD4,0xD8,0xDA,0xDE,0xE0,0xE0,0xE2,0xE4,0xE4,0xE6,0xE8,0xE8,0xEA,0xEA,0xEC,
  0xEE,0xEE,0xF0,0xF0,0xF2,0xF2,0xF4,0xF4,0xF4,0xF6,0xF6,0xF8,0xF8,0xF8,0xFA,0xFA,
  0xFA,0xFC,0xFC,0xFC,0xFC,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,
  0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFE,0xFC,0xFC,0xFC,0xFC,0xFA,
  0xFA,0xFA,0xF8,0xF8,0xF8,0xF6,0xF6,0xF4,0xF4,0xF4,0xF2,0xF2,0xF0,0xF0,0xEE,0xEE,
  0xEC,0xEA,0xEA,0xE8,0xE8,0xE6,0xE4,0xE4,0xE2,0xE0,0xE0,0xDE,0xDA,0xD8,0xD4,0xD2,
  0xD0,0xCC,0xCA,0xC6,0xC4,0xC0,0xBC,0xB6,0xAE,0xA8,0xA2,0x9A,0x8C,0x80,0x68,0x40,
};

int32_t asr(int32_t v, int n) { return v >> n; }

// Adds the lower half to the upper one; true if that overflows as a signed number.
bool advance(uint32_t& acc) {
  const uint32_t step = acc << 16, sum = acc + step;
  const bool overflow = (~(acc ^ step) & (acc ^ sum)) >> 31;
  acc = sum;
  return overflow;
}

}  // namespace

Sound::Sound() {
  // 0CCCSSSS above the sign: ((16 + SSSS) << CCC) - 16.
  for (int i = 0; i < 256; ++i) {
    const int value = ((16 + (i >> 1 & 15)) << (i >> 5)) - 16;
    linear_[size_t(i)] = int16_t(i & 1 ? -value : value);
  }
  size_t up = 1, down = log_.size();
  int value = 0;
  for (int bytes = 1; up < down; bytes *= 2)
    for (int step = 0; step < 16 && up < down; ++step) {
      value = std::min(value + 2, 0xFE);
      for (int i = 0; i < bytes && up < down; ++i) {
        log_[up++] = uint8_t(value);
        log_[--down] = uint8_t(value | 1);
      }
    }
  for (Channel& ch : channel_) ch.flags = FLUSH_PENDING;
  channel_[0].voice = BEEP;
}

void Sound::configure(int channels) {
  channels_ = int(std::bit_ceil(unsigned(std::clamp(channels, 1, CHANNELS))));
  for (Channel& ch : channel_) ch.flags = uint8_t((ch.flags & ~1) | FORCE_FLUSH);
}

void Sound::attach(int channel, int voice) {
  if (channel < 1 || channel > CHANNELS || voice < 0 || voice >= VOICES) return;
  channel_[size_t(channel - 1)].voice = uint8_t(voice);
}

void Sound::control(int channel, int32_t amplitude, int32_t pitch, uint32_t duration) {
  channel = channel & 15;
  if (channel < 1 || channel > CHANNELS) return;
  Channel& ch = channel_[size_t(channel - 1)];
  const uint32_t kind = uint32_t(amplitude) >> 8 & 0xFF;
  uint32_t amp = uint32_t(amplitude);
  if (kind == 0 || kind == 0xFF) {  // 0 to -15 as on the BBC Micro
    const int32_t bbc = int16_t(amplitude);
    if (bbc > 0) return;
    amp = bbc ? (uint32_t(bbc - 1) & 15) << 2 ^ 0x7F : 0;
  } else if (kind != 1) {
    return;
  }
  ch.amplitude = amp & 0x7F;

  if (pitch < 0x8000) {
    if (pitch < 256) pitch = int32_t(uint32_t(pitch) * (65536 * 4096 / 48) >> 16) + 0x4000 - 53 * 4096 / 48;
    const uint32_t p = uint32_t(pitch + MASTER_PITCH);
    const double fraction = std::exp2(double(p >> 4 & 0xFF) / 256) * (1 << 30);
    const uint32_t octave = (p >> 12 & 0xFF) ^ 0x1F;
    pitch = octave < 32 ? int32_t(uint32_t(fraction) >> octave) : 0;
  }
  ch.pitch = (ch.pitch & 0xFFFF0000) | (uint32_t(pitch) & 0xFFFF);

  if (duration == 0xFF) ch.duration = FOREVER;
  else if (duration) ch.duration = duration * 5;  // from 1/20 s to buffers
  ch.flags &= 0x1F;
  if (!(amp & 0x7F)) ch.flags |= GATE_OFF;
  ch.flags |= amp & 0x80 ? UPDATE : GATE_ON;
}

int Sound::fill(int16_t* out) {
  std::array<int32_t, BUFFER> mix{};
  cost_ = 500;
  for (int i = 0; i < channels_; ++i) {
    Channel& ch = channel_[size_t(i)];
    if (ch.flags < ACTIVE || ch.voice == NONE) {
      if (ch.voice == NONE && ch.flags >= ACTIVE) ch.flags = FORCE_FLUSH;
      if (ch.flags & FLUSH_PENDING) --ch.flags;
      continue;
    }
    // Of several requests the most important one.
    const uint8_t entry = ch.flags & GATE_OFF ? GATE_OFF : ch.flags & GATE_ON ? GATE_ON : ACTIVE;
    Buffer buffer{};
    const uint8_t state = ch.voice == BEEP ? beep(ch, entry, buffer) : drum(ch, drum_[size_t(i)], i, entry, buffer);
    if (ch.flags & GATE_OFF) ch.flags &= uint8_t(~GATE_OFF);
    else if (ch.flags & GATE_ON) ch.flags &= uint8_t(~(GATE_ON | FLUSH_PENDING));
    else ch.flags = 0;
    ch.flags |= state;
    for (size_t s = 0; s < BUFFER; ++s) mix[s] += linear_[buffer[s]];
  }
  // The channels are played in turns, so each has its share of the time.
  constexpr int LOUDEST = (31 << 7) - 16;
  for (size_t s = 0; s < BUFFER; ++s) out[s] = int16_t(mix[s] * 32767 / (LOUDEST * channels_));
  return cost_;
}

// ---- WaveSynth-Beep ---------------------------------------------------------

// At the end of a wave: false if the note has ended.
bool Sound::beep_next(Channel& ch) {
  const uint32_t target = ch.segment & 0x7F;
  if (const uint32_t shape = ch.segment & 0xFF; shape != 0 && shape != 0xFF) {
    const int step = shape & 0x80 ? -1 : 1;
    ch.level += uint32_t(step);
    if (int32_t(ch.level - target) * step <= 0) {
      ch.segment = BEEP_SEGMENTS[ch.descriptor].shape;
      return true;
    }
  }
  ch.descriptor = BEEP_SEGMENTS[ch.descriptor].next;
  if (ch.descriptor == DEAD) return false;
  ch.segment = BEEP_SEGMENTS[ch.descriptor].shape;
  ch.level = target;
  return true;
}

uint8_t Sound::beep(Channel& ch, uint8_t entry, Buffer& out) {
  auto start = [&ch](int descriptor) {
    ch.descriptor = descriptor;
    ch.segment = BEEP_SEGMENTS[descriptor].shape;
  };
  uint32_t note = 127 - ch.amplitude;  // attenuation
  const bool ended = int32_t(ch.duration) <= 0;
  if (entry == GATE_ON) {
    ch.level = 0;
    start(ended ? RELEASE : ATTACK);
  } else if (entry == GATE_OFF) {
    if (!(ch.flags & ACTIVE)) note = 127;
    ch.duration = 0;
    ch.level = 0;
    start(RELEASE);
  } else if (ch.duration == 0) {
    ch.level &= 0x7F;
    start(RELEASE);
  }

  cost_ += BUFFER * 24;
  for (size_t at = 0; at < out.size(); ++at) {
    if (at % 4 == 0 && !(ch.segment & 0x100)) {
      ch.segment -= 0x200;
      const uint32_t shape = ch.segment & 0xFF;
      if (int32_t(ch.segment) < 0 && shape != 0 && shape != 0xFF) {
        const int32_t target = shape & 0x7F, step = shape & 0x80 ? -1 : 1;
        ch.level += uint32_t(step);
        if ((int32_t(ch.level) - target) * step > 0) ch.level = uint32_t(target);  // wait for the end of the wave
        else ch.segment = BEEP_SEGMENTS[ch.descriptor].shape;
      }
    }
    const uint32_t index = ch.pitch >> 24;
    const int sample = BEEP_WAVE[index & 127] | int(index >> 7);
    const int attenuation = int((note + 127 - (ch.level & 0x7F)) & 0xFF) * 2;
    out[at] = uint8_t(std::max(sample - attenuation, 0));
    const uint32_t before = ch.pitch;
    ch.pitch += ch.pitch << 16;
    if (ch.pitch < before) {
      if (ch.segment & 0x100) ch.segment -= 0x200;
      if (int32_t(ch.segment) < 0 && !beep_next(ch)) {
        ch.pitch = 0;
        return FORCE_FLUSH;
      }
    }
  }
  if (--ch.duration == 0) {
    ch.level &= 0x7F;
    start(RELEASE);
    ch.segment -= 0x200;
    --ch.duration;  // negative during the release
  }
  return ACTIVE;
}

// ---- Percussion -------------------------------------------------------------

// Fills the delay line with noise of one volume.
void Sound::noise(Drum& d) {
  uint32_t low = d.seed_low, high = d.seed_high;
  for (size_t at = 0; at < d.line.size();) {
    const uint32_t mixed = (low >> 1 | high << 31) ^ low << 12;
    high = high * 2 + (low & 1);
    low = mixed ^ mixed >> 20;
    for (int bit = 0; bit < 32; ++bit)
      if (at < d.line.size()) d.line[at++] = low >> bit & 1 ? d.amplitude : -d.amplitude;
  }
  d.seed_low = low;
  d.seed_high = high;
}

// Smooths the line, negates samples at random and makes the wave from it.
void Sound::filter(Drum& d, int shift) {
  auto smooth = [shift](int32_t before, int32_t here, int32_t after) {
    return int32_t(uint32_t(asr(before, shift)) + uint32_t(asr(after, shift)) - uint32_t(asr(here, shift - 1)) + uint32_t(here));
  };
  constexpr size_t LENGTH = 128;
  d.line[LENGTH + 1] = smooth(d.line[0], d.line[1], d.line[2]);
  int32_t before = d.line[0];
  d.line[0] = d.line[LENGTH];
  for (size_t i = 1; i <= LENGTH; ++i) {
    const int32_t here = d.line[i];
    int32_t value = smooth(before, here, d.line[i + 1]);
    before = here;
    const bool negate = d.seed_low >> 31;
    d.seed_low <<= 1;
    if (negate) {
      d.seed_low ^= 0x1D872B41;
      value = int32_t(0 - uint32_t(value));
    }
    d.line[i] = value;
    d.wave[i - 1] = log_[uint32_t(value) >> 19];
  }
  cost_ += 32 * 78;
}

uint8_t Sound::drum(Channel& ch, Drum& d, int index, uint8_t entry, Buffer& out) {
  const int shift = ch.voice == SOFT ? 3 : ch.voice == MEDIUM ? 4 : ch.voice == SNARE ? 5 : 6;
  if (entry == GATE_OFF) {
    ch.duration = 0;
    return FORCE_FLUSH;
  }
  if (entry == GATE_ON) {
    const uint32_t tempo = (0x68DB8 * uint32_t(PERIOD)) >> 14;  // passes 65536 in 1/100 s
    const uint32_t span = uint32_t(BUFFER * channels_ - index);
    d.count = int32_t((tempo * ch.duration * span >> std::countr_zero(unsigned(channels_)) >> 18) & 0xFFF);
    const uint32_t evolution = tempo * 0xD055;
    d.tempo = tempo;
    d.evolution = ((evolution >> 16) + (evolution >> 15 & 1) + 0xFF000000) | 0x00FF0000;
    const uint32_t linear = (((ch.amplitude & 15u) + 16) << 20 << (ch.amplitude >> 4)) - 0x01000000;
    d.amplitude = int32_t(linear >> 1);
    d.phase = (d.phase & 0xFFFF0000) | (d.evolution & 0xFFFF) >> 2;
    d.seed_low = d.seed_high = 0xAAAAAAAA;
    noise(d);
    filter(d, shift);
    cost_ += 1500;
    return ACTIVE;  // the first buffer is silent
  }
  cost_ += BUFFER * 12;
  for (size_t at = 0; at < out.size(); at += 4) {
    if (advance(d.tempo)) {
      if (--d.count < 0) return FORCE_FLUSH;
    } else if (advance(d.evolution)) {
      filter(d, shift);
    }
    for (size_t i = 0; i < 4; ++i) {
      d.phase += d.phase << 16;
      out[at + i] = d.wave[d.phase >> 25];
    }
  }
  return ACTIVE;
}

}  // namespace acorn
