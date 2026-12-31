/**
 * @copyright 2026-present Brian Cairl
 *
 * @file game_signal.hpp
 *
 * What a game tells its music about what is happening in it: a few things it can measure, each from 0 to 1. A song says
 * what they do to it (<code>Modulation</code>, <code>SceneRule</code>), and a game only what they are.
 */
#pragma once

// C++ Standard Library
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace lvl::sound
{

enum class GameSignal : std::uint8_t
{
  /// 0 at midnight, 1 at noon, and 1 wherever there is no night
  kDaylight,
  /// How hard it is raining or snowing where the player is
  kRain,
  /// How hard the wind blows there
  kWind,
  /// 0 while it is as warm as it gets, 1 while it is as cold
  kCold,
  /// How much of the year has gone by. It begins with winter, and each season is a quarter of it.
  kSeason,
  /// How fast the player is going, 1 being as fast as they can
  kSpeed,
  /// How much of a threat there is to the player
  kDanger,
  _kN
};

inline constexpr std::size_t kGameSignalCount = static_cast<std::size_t>(GameSignal::_kN);

struct GameSignalDesc
{
  /// As files name it
  const char* name;
  const char* label;
  /// What it is until a game says
  float init;
};

inline constexpr std::array<GameSignalDesc, kGameSignalCount> kGameSignals{{
  {"daylight", "Daylight", 1.0F},
  {"rain", "Rain", 0.0F},
  {"wind", "Wind", 0.0F},
  {"cold", "Cold", 0.0F},
  {"season", "Season", 0.0F},
  {"speed", "Speed", 0.0F},
  {"danger", "Danger", 0.0F},
}};

[[nodiscard]] constexpr const GameSignalDesc& describe(GameSignal signal)
{
  return kGameSignals[static_cast<std::size_t>(signal)];
}

/// <code>_kN</code> if there is no such signal
[[nodiscard]] constexpr GameSignal find_game_signal(std::string_view name)
{
  std::size_t i = 0;
  while (i < kGameSignalCount and name != kGameSignals[i].name)
  {
    ++i;
  }
  return static_cast<GameSignal>(i);
}

/// The value of each
using GameSignals = std::array<float, kGameSignalCount>;

[[nodiscard]] constexpr GameSignals default_game_signals()
{
  GameSignals out = {};
  for (std::size_t i = 0; i < kGameSignalCount; ++i)
  {
    out[i] = kGameSignals[i].init;
  }
  return out;
}

}  // namespace lvl::sound
