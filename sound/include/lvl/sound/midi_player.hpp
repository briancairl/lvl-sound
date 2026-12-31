/**
 * @copyright 2026-present Brian Cairl
 *
 * @file midi_player.hpp
 *
 * Plays MIDI files as they are: every tempo change, pitch bend and controller that a song to edit has no place for.
 * The same rules hold as for <code>Player</code>.
 */
#pragma once

// C++ Standard Library
#include <cstddef>
#include <span>

// LVL
#include "lvl/sound/midi.hpp"
#include "lvl/sound/soundfont.hpp"
#include "lvl/sound/status.hpp"

namespace lvl::sound
{

struct MidiPlayer
{
  const MidiFile* midi = nullptr;
  Sampler sampler;
  double tick = 0.0;
  /// The next event and tempo to come
  std::size_t event = 0;
  std::size_t tempo = 0;
  double samples_per_tick = 1.0;
  /// Starts again at its end, or at the end of the bar that is in
  bool loop = true;
  /// Before it is kept from getting too loud, as a song's speakers do. A full orchestra needs the room.
  float level = 0.5F;
  bool skipping = false;
};

Status open(MidiPlayer& player, const MidiFile& midi, const Soundfont& font, int voices = 96);
void close(MidiPlayer& player);

/// Adds the next of the file to <code>out</code>, which is left and right in turn, <code>gain</code> times as loud
void render(MidiPlayer& player, std::span<float> out, float gain = 1.0F);

/// Moves on without rendering: no notes are played, but instruments and controllers change as they would have
void skip(MidiPlayer& player, std::size_t frames);

void rewind(MidiPlayer& player);

/// Whether one that does not loop has rung out
[[nodiscard]] bool finished(const MidiPlayer& player);

}  // namespace lvl::sound
