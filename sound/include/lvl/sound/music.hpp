/**
 * @copyright 2026-present Brian Cairl
 *
 * @file music.hpp
 */
#pragma once

// C++ Standard Library
#include <array>
#include <cstdint>

namespace lvl::sound
{

/// Time is counted in these, so that a song keeps its rhythm at any tempo
inline constexpr std::int32_t kTicksPerBeat = 480;

enum class Scale : std::uint8_t
{
  kMajor,
  kMinor,
  kPentatonic,
  kDorian,
  kPhrygian,
  _kN
};

/// As files name them
inline constexpr std::array kScaleNames{"major", "minor", "pentatonic", "dorian", "phrygian"};
inline constexpr std::array kPitchNames{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static_assert(kScaleNames.size() == static_cast<std::size_t>(Scale::_kN));

struct Key
{
  /// Semitones above C
  std::uint8_t root = 0;
  Scale scale = Scale::kMinor;

  friend constexpr bool operator==(const Key&, const Key&) = default;
};

/// Of a MIDI pitch, which need not be a whole one
[[nodiscard]] float pitch_to_hz(float pitch);

[[nodiscard]] bool in_key(int pitch, const Key& key);

/// MIDI pitch of the <code>degree</code>-th step of the scale from the root in <code>octave</code>, climbing through
/// further octaves
[[nodiscard]] int degree_to_pitch(int degree, int octave, const Key& key);

}  // namespace lvl::sound
