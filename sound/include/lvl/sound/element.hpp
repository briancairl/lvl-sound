/**
 * @copyright 2026-present Brian Cairl
 *
 * @file element.hpp
 *
 * What a song is wired together from. Every type is a row in one table: what it takes and gives, its
 * parameters and its pattern. Files and editors work from the table, not from the type.
 */
#pragma once

// C++ Standard Library
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace lvl::sound
{

enum class ElementType : std::uint8_t
{
  kSequencer,
  kPianoRoll,
  kRandomWalk,
  kEuclidean,
  kDrone,
  kArpeggiator,
  kDrums,
  kOscillator,
  kSoundfont,
  kDelay,
  kReverb,
  kVibrato,
  kPitch,
  kSpeaker,
  _kN
};

/// What travels along a wire
enum class SignalKind : std::uint8_t
{
  kNone,
  kNotes,
  kAudio
};

struct ParamDesc
{
  const char* name;
  float min;
  float max;
  float init;
  /// Between the values worth choosing from; 1 is for whole numbers only
  float step;
  /// Whether it is a choice, which going from one value to another would go through others of: nothing may drive it
  bool fixed = false;
};

inline constexpr std::size_t kMaxParams = 11;
inline constexpr int kMaxSteps = 32;
inline constexpr int kMaxRows = 8;

struct ElementDesc
{
  /// As files name it
  const char* name;
  const char* label;
  SignalKind input;
  SignalKind output;
  std::span<const ParamDesc> params;
  /// Of its step pattern; no rows for an element without one
  int rows;
  int steps;
  /// Whether several rows may sound on one step
  bool polyphonic;
};

[[nodiscard]] const ElementDesc& describe(ElementType type);

/// <code>_kN</code> if there is no such type
[[nodiscard]] ElementType find_element_type(std::string_view name);

/// Index of a parameter, or -1
[[nodiscard]] int find_param(ElementType type, std::string_view name);

using Params = std::array<float, kMaxParams>;

[[nodiscard]] Params default_params(ElementType type);

/// The nearest value that the parameter may have
[[nodiscard]] float clamp_param(ElementType type, std::size_t param, float value);

/// Steps of a loop, each a bit mask of the rows that sound
struct Pattern
{
  std::array<std::uint8_t, kMaxSteps> steps = {};

  [[nodiscard]] constexpr bool test(int step, int row) const
  {
    return ((steps[static_cast<std::size_t>(step)] >> row) & 1U) != 0;
  }
  [[nodiscard]] constexpr bool empty() const { return *this == Pattern{}; }

  friend constexpr bool operator==(const Pattern&, const Pattern&) = default;
};

/// Turns a cell on or off, silencing the step's other rows if the element plays one at a time
void set_step(Pattern& pattern, ElementType type, int step, int row, bool on);

// Indices of the parameters, in the order of the table
namespace sequencer
{
enum : std::size_t
{
  kRate,
  kOctave,
  kGate,
  kLength,
  kVelocity
};
}
namespace piano_roll
{
enum : std::size_t
{
  kTranspose,
  kVelocity
};
}
namespace random_walk
{
enum : std::size_t
{
  kBeats,
  kOctave,
  kRange,
  kLeap,
  kChance,
  kGate,
  kVelocity,
  kRepeat,
  kSeed
};
}
namespace euclidean
{
enum : std::size_t
{
  kRate,
  kSteps,
  kHits,
  kTurn,
  kOctave,
  kDegree,
  kGate,
  kVelocity
};
}
namespace drone
{
enum : std::size_t
{
  kBeats,
  kOctave,
  kVoices,
  kSpread,
  kDrift,
  kVelocity,
  kSeed
};
}
namespace arpeggiator
{
enum : std::size_t
{
  kRate,
  kOrder,
  kOctaves,
  kGate,
  kVelocity,
  kSeed
};
/// What <code>kOrder</code> may be
enum Order
{
  kUp,
  kDown,
  kUpAndDown,
  kRandom
};
}
namespace drums
{
enum : std::size_t
{
  kRate,
  kTone,
  kDecay,
  kGain,
  kLength
};
}
namespace oscillator
{
enum : std::size_t
{
  kShape,
  kAttack,
  kDecay,
  kSustain,
  kRelease,
  kCutoff,
  kDetune,
  kSweep,
  kSweepTime,
  kPan,
  kGain
};
}
namespace soundfont
{
enum : std::size_t
{
  kBank,
  kProgram,
  kPan,
  kGain
};
}
namespace delay
{
enum : std::size_t
{
  kBeats,
  kFeedback,
  kMix
};
}
namespace reverb
{
enum : std::size_t
{
  kSize,
  kDamping,
  kMix
};
}
namespace vibrato
{
enum : std::size_t
{
  kRate,
  kDepth,
  kMix
};
}
namespace pitch
{
enum : std::size_t
{
  kShift,
  kDepth,
  kBeats,
  kShape,
  kMix
};
/// What <code>kShape</code> may be: how it goes <code>kDepth</code> up and down in the course of <code>kBeats</code>
enum Shape
{
  kSine,
  kTriangle,
  kRise,
  kFall,
  kSquare,
  /// Somewhere else each time
  kRandom
};
/// As files name them
inline constexpr std::array<const char*, 6> kShapeNames{"sine", "triangle", "rise", "fall", "square", "random"};
}
namespace speaker
{
enum : std::size_t
{
  kPan,
  kGain
};
}

}  // namespace lvl::sound
