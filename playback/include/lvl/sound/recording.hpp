/**
 * @copyright 2026-present Brian Cairl
 *
 * @file recording.hpp
 *
 * Recorded sounds: Ogg Vorbis, WAV, FLAC and MP3, out of memory that has the file as it is on disk.
 *
 * Either decoded as it plays, which suits what is long, or all at once, which suits what is short and heard often.
 */
#pragma once

// C++ Standard Library
#include <cstddef>
#include <cstdint>
#include <span>

// LVL
#include "lvl/sound/memory.hpp"
#include "lvl/sound/status.hpp"

namespace lvl::sound
{

/// One that is decoded as it plays, in stereo and at kSampleRate whatever its file has. Its insides are
/// recording.cpp's.
struct Recording;

/// <code>file</code> is read from for as long as it is open. It and <code>heap</code> have to outlive it.
[[nodiscard]] Status open(Recording*& recording, std::span<const std::byte> file, Heap& heap);

/// Does nothing with null
void close(Recording*& recording);

/**
 * @brief Decodes the next of it into <code>frames</code>, left and right in turn, in place of what is there
 *
 * Takes no memory. Gives how many values that was, which is less than asked for only at its end, and there never if it
 * is to loop: it goes on from its start, with nothing to be heard of that.
 */
[[nodiscard]] std::size_t read(Recording& recording, std::span<float> frames, bool loop);

/// To its start
void rewind(Recording& recording);

/// One that is decoded, as its file has it
struct Samples
{
  /// Each channel's in turn
  std::span<std::int16_t> values;
  std::uint32_t channels = 0;
  std::uint32_t sample_rate = 0;

  [[nodiscard]] std::size_t frames() const { return channels == 0 ? 0 : values.size() / channels; }
};

/// All of it, with <code>values</code> to be given back to <code>heap</code>. More than two channels are made into two.
/// <code>file</code> is done with afterwards.
[[nodiscard]] Status decode(Samples& samples, std::span<const std::byte> file, Heap& heap);

/// Gives back what decode took
void release(Samples& samples, Heap& heap);

}  // namespace lvl::sound
