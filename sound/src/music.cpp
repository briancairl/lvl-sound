/**
 * @copyright 2026-present Brian Cairl
 *
 * @file music.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <cmath>
#include <span>

// LVL
#include "lvl/sound/music.hpp"

namespace lvl::sound
{
namespace
{
constexpr std::array kMajor{0, 2, 4, 5, 7, 9, 11};
constexpr std::array kMinor{0, 2, 3, 5, 7, 8, 10};
constexpr std::array kPentatonic{0, 3, 5, 7, 10};
constexpr std::array kDorian{0, 2, 3, 5, 7, 9, 10};
constexpr std::array kPhrygian{0, 1, 3, 5, 7, 8, 10};

[[nodiscard]] std::span<const int> intervals(Scale scale)
{
  switch (scale)
  {
  case Scale::kMinor:
    return kMinor;
  case Scale::kPentatonic:
    return kPentatonic;
  case Scale::kDorian:
    return kDorian;
  case Scale::kPhrygian:
    return kPhrygian;
  case Scale::kMajor:
  case Scale::_kN:
    break;
  }
  return kMajor;
}
}  // namespace

float pitch_to_hz(float pitch) { return 440.0F * std::exp2((pitch - 69.0F) / 12.0F); }

bool in_key(int pitch, const Key& key)
{
  const int interval = ((pitch - key.root) % 12 + 12) % 12;
  return std::ranges::count(intervals(key.scale), interval) > 0;
}

int degree_to_pitch(int degree, int octave, const Key& key)
{
  const auto steps = intervals(key.scale);
  const int n = static_cast<int>(steps.size());
  return 12 * (octave + 1 + degree / n) + key.root + steps[static_cast<std::size_t>(degree % n)];
}

}  // namespace lvl::sound
