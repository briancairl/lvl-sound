/**
 * @copyright 2026-present Brian Cairl
 *
 * @file midi.hpp
 */
#pragma once

// C++ Standard Library
#include <cstddef>
#include <cstdint>
#include <span>

// LVL
#include "lvl/sound/memory.hpp"
#include "lvl/sound/name.hpp"
#include "lvl/sound/song.hpp"
#include "lvl/sound/status.hpp"

namespace lvl::sound
{

enum class MidiEventType : std::uint8_t
{
  kNoteOff,
  kNoteOn,
  kControl,
  kProgram,
  /// <code>a</code> is its low 7 bits and <code>b</code> its high ones
  kPitchBend
};

struct MidiEvent
{
  std::int32_t tick = 0;
  /// Its place in the file, by which events of one tick are kept in order
  std::uint32_t order = 0;
  std::uint16_t track = 0;
  MidiEventType type = MidiEventType::kNoteOn;
  std::uint8_t channel = 0;
  /// The pitch, controller or program
  std::uint8_t a = 0;
  /// The velocity or value
  std::uint8_t b = 0;
};

struct MidiTempo
{
  std::int32_t tick = 0;
  /// In microseconds
  std::uint32_t beat = 500000;
};

/// A MIDI file in the order it plays, with nothing about its bars and tracks lost
struct MidiFile
{
  std::int32_t ticks_per_beat = kTicksPerBeat;
  std::int32_t beats_per_bar = 4;
  /// To the end of its longest track
  std::int32_t length = 0;
  std::span<MidiEvent> events;
  std::span<MidiTempo> tempos;
  /// Names of its tracks, empty for one without
  std::span<Name> tracks;
};

/// Reads a standard MIDI file, of format 0 or 1
Status read_midi(MidiFile& midi, std::span<const std::byte> file, Arena& arena);

/// What a song has no place for, or was not the same
struct MidiImport
{
  std::size_t notes = 0;
  /// Past the first
  std::size_t tempo_changes = 0;
  std::size_t pitch_bends = 0;
  /// Volume, pan and program changes after a lane's first note, and sustain pedals
  std::size_t controls = 0;
  /// Tracks and channels that there were no elements left for
  std::size_t lanes = 0;
};

/**
 * @brief Makes a song to edit of a MIDI file: a piano roll and a soundfont instrument for each channel of each track
 *
 * What was in <code>song</code> is replaced. To hear the file as it is, use a <code>MidiPlayer</code>.
 */
Status import_midi(Song& song, const MidiFile& midi, MidiImport& report);

}  // namespace lvl::sound
