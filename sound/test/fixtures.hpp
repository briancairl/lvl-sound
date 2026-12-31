/**
 * @copyright 2026-present Brian Cairl
 *
 * @file fixtures.hpp
 */
#pragma once

// C++ Standard Library
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <numbers>
#include <string_view>
#include <vector>

// GTest
#include <gtest/gtest.h>

// LVL
#include "lvl/sound/memory.hpp"
#include "lvl/sound/song.hpp"

namespace lvl::sound::test
{

using Bytes = std::vector<std::byte>;

struct Memory
{
  explicit Memory(std::size_t size = std::size_t{8} << 20) : bytes(size), arena{bytes} {}

  Bytes bytes;
  Arena arena;
};

inline void put(Bytes& out, std::uint32_t value, int size, bool big_endian = false)
{
  for (int i = 0; i < size; ++i)
  {
    out.push_back(static_cast<std::byte>(value >> (8 * (big_endian ? size - 1 - i : i)) & 0xFFU));
  }
}

inline void put(Bytes& out, std::string_view text, std::size_t size)
{
  for (std::size_t i = 0; i < size; ++i)
  {
    out.push_back(static_cast<std::byte>(i < text.size() ? text[i] : '\0'));
  }
}

inline void put(Bytes& out, const Bytes& more) { out.insert(out.end(), more.begin(), more.end()); }

inline Bytes chunk(std::string_view id, const Bytes& contents)
{
  Bytes out;
  put(out, id, 4);
  put(out, static_cast<std::uint32_t>(contents.size()), 4);
  put(out, contents);
  if (contents.size() % 2 != 0)
  {
    out.push_back(std::byte{0});
  }
  return out;
}

/// A soundfont of one looped sine, sampled at A4, as bank 0's programs 0 ("Sine") and 5 ("Other") and the drum kit 0
///
/// <code>vorbis</code> is the same sine in an Ogg file, which makes it an SF3
inline Bytes make_soundfont(std::uint32_t instrument = 0, std::uint32_t sample = 0, const Bytes& vorbis = {})
{
  // 441 Hz is 100 samples a cycle
  constexpr int kCycle = 100;
  constexpr int kSamples = 40 * kCycle;
  Bytes smpl;
  for (int i = 0; i < kSamples; ++i)
  {
    const double s = std::sin(2.0 * std::numbers::pi * i / kCycle);
    put(smpl, static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(16000.0 * s))), 2);
  }
  for (int i = 0; i < 46; ++i)
  {
    put(smpl, 0, 2);
  }

  if (!vorbis.empty())
  {
    smpl = vorbis;
  }

  Bytes phdr;
  const auto preset = [&phdr](std::string_view name, std::uint32_t program, std::uint32_t bank, std::uint32_t bag) {
    put(phdr, name, 20);
    put(phdr, program, 2);
    put(phdr, bank, 2);
    put(phdr, bag, 2);
    put(phdr, 0, 4);
    put(phdr, 0, 4);
    put(phdr, 0, 4);
  };
  preset("Sine", 0, 0, 0);
  preset("Other", 5, 0, 1);
  preset("Kit", 0, 128, 2);
  preset("EOP", 0, 0, 3);

  Bytes pbag;
  Bytes pgen;
  for (std::uint32_t i = 0; i < 3; ++i)
  {
    put(pbag, i, 2);
    put(pbag, 0, 2);
    put(pgen, 41, 2);
    put(pgen, instrument, 2);
  }
  put(pbag, 3, 2);
  put(pbag, 0, 2);
  put(pgen, 0, 4);

  Bytes inst;
  put(inst, "Sine", 20);
  put(inst, 0, 2);
  put(inst, "EOI", 20);
  put(inst, 1, 2);

  Bytes ibag;
  put(ibag, 0, 4);
  put(ibag, 2, 2);
  put(ibag, 0, 2);

  Bytes igen;
  // Loops for as long as it is held, then plays the sample
  put(igen, 54, 2);
  put(igen, 1, 2);
  put(igen, 53, 2);
  put(igen, sample, 2);
  put(igen, 0, 4);

  Bytes shdr;
  put(shdr, "Sine", 20);
  put(shdr, 0, 4);
  put(shdr, vorbis.empty() ? kSamples : static_cast<std::uint32_t>(vorbis.size()), 4);
  put(shdr, 10 * kCycle, 4);
  put(shdr, 30 * kCycle, 4);
  put(shdr, 44100, 4);
  put(shdr, 69, 1);
  put(shdr, 0, 1);
  put(shdr, 0, 2);
  put(shdr, vorbis.empty() ? 1 : 0x11, 2);
  put(shdr, "EOS", 46);

  const Bytes mod(10);
  Bytes sdta;
  put(sdta, "sdta", 4);
  put(sdta, chunk("smpl", smpl));
  Bytes pdta;
  put(pdta, "pdta", 4);
  put(pdta, chunk("phdr", phdr));
  put(pdta, chunk("pbag", pbag));
  put(pdta, chunk("pmod", mod));
  put(pdta, chunk("pgen", pgen));
  put(pdta, chunk("inst", inst));
  put(pdta, chunk("ibag", ibag));
  put(pdta, chunk("imod", mod));
  put(pdta, chunk("igen", igen));
  put(pdta, chunk("shdr", shdr));
  Bytes riff;
  put(riff, "sfbk", 4);
  put(riff, chunk("LIST", sdta));
  put(riff, chunk("LIST", pdta));
  return chunk("RIFF", riff);
}

inline Bytes bytes(std::initializer_list<int> values)
{
  Bytes out;
  for (const int v : values)
  {
    out.push_back(static_cast<std::byte>(v));
  }
  return out;
}

inline Bytes make_midi(std::initializer_list<Bytes> tracks, int format = 1, int division = 96)
{
  Bytes out;
  put(out, "MThd", 4);
  put(out, 6, 4, true);
  put(out, static_cast<std::uint32_t>(format), 2, true);
  put(out, static_cast<std::uint32_t>(tracks.size()), 2, true);
  put(out, static_cast<std::uint32_t>(division), 2, true);
  for (const Bytes& track : tracks)
  {
    put(out, "MTrk", 4);
    put(out, static_cast<std::uint32_t>(track.size()), 4, true);
    put(out, track);
  }
  return out;
}

/// Of one of the two channels
inline float peak(const std::vector<float>& sound, std::size_t from, std::size_t to, std::size_t channel = 0)
{
  float out = 0.0F;
  for (std::size_t i = from; i < to; ++i)
  {
    out = std::max(out, std::abs(sound[2 * i + channel]));
  }
  return out;
}

/// By how often it rises through zero
inline double frequency(const std::vector<float>& sound, std::size_t from, std::size_t to)
{
  int crossings = 0;
  std::size_t first = 0;
  std::size_t last = 0;
  for (std::size_t i = from + 1; i < to; ++i)
  {
    if (sound[2 * i - 2] < 0.0F and sound[2 * i] >= 0.0F)
    {
      first = crossings == 0 ? i : first;
      last = i;
      ++crossings;
    }
  }
  return crossings < 2 ? 0.0 : 44100.0 * (crossings - 1) / static_cast<double>(last - first);
}

/// One element wired to a speaker, both at full gain
inline std::size_t wire_to_speaker(Song& song, std::size_t element)
{
  const std::size_t s = add_element(song, ElementType::kSpeaker);
  EXPECT_TRUE(connect(song, element, s).ok());
  return s;
}

}  // namespace lvl::sound::test
