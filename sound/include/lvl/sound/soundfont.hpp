/**
 * @copyright 2026-present Brian Cairl
 *
 * @file soundfont.hpp
 *
 * SF2 and SF3 soundfonts, by TinySoundFont. All it allocates comes from the font's heap, and it allocates only
 * when loading a font and when opening and closing samplers, never when playing.
 */
#pragma once

// C++ Standard Library
#include <cstddef>
#include <span>

// LVL
#include "lvl/sound/memory.hpp"
#include "lvl/sound/status.hpp"

/// TinySoundFont's
struct tsf;

namespace lvl::sound
{

inline constexpr int kSampleRate = 44100;
inline constexpr int kMidiChannels = 16;
/// The channel that plays drum kits
inline constexpr int kMidiDrumChannel = 9;
/// The bank that has them
inline constexpr int kDrumBank = 128;

struct Soundfont
{
  tsf* font = nullptr;
  Heap* heap = nullptr;
};

/**
 * @brief Reads an SF2 or SF3 file
 *
 * <code>file</code> has to stay as it is until the font is unloaded: the samples of an SF2 are played from there, and
 * only its tables are in <code>heap</code>. An SF3 is compressed, and decoded into <code>heap</code> at some ten times
 * its size.
 */
Status load(Soundfont& font, std::span<const std::byte> file, Heap& heap);

/// Its samplers have to be closed first
void unload(Soundfont& font);

[[nodiscard]] int preset_count(const Soundfont& font);
[[nodiscard]] const char* preset_name(const Soundfont& font, int preset);
/// Empty if it has none there
[[nodiscard]] const char* preset_name(const Soundfont& font, int bank, int program);

/// Plays a font's instruments, one on each of its channels
struct Sampler
{
  tsf* font = nullptr;
  Heap* heap = nullptr;
  int channels = 0;
};

/// <code>voices</code> is how many samples may sound at once: a note may take several
Status open(Sampler& sampler, const Soundfont& font, int channels, int voices);
void close(Sampler& sampler);

/// Falls back on the same program of bank 0, or on the first kit for a drum kit. False, changing nothing, if the font
/// does not have that either.
bool set_program(Sampler& sampler, int channel, int bank, int program);
/// As a MIDI file asks for one: from the bank its controllers chose, and from the drum kits on the drum channel
bool midi_program(Sampler& sampler, int channel, int program);
void midi_control(Sampler& sampler, int channel, int controller, int value);
/// 0 to 16383, with 8192 the middle
void set_pitch_bend(Sampler& sampler, int channel, int value);
/// In semitones
void set_tuning(Sampler& sampler, int channel, float semitones);

void note_on(Sampler& sampler, int channel, int pitch, int velocity);
void note_off(Sampler& sampler, int channel, int pitch);
/// Every channel, letting notes ring out or cutting them off
void release_all(Sampler& sampler);
void silence_all(Sampler& sampler);
/// Every channel as it was when opened, but for its program
void reset_controllers(Sampler& sampler);

[[nodiscard]] int active_voices(const Sampler& sampler);

/// Adds to <code>out</code>, which is left and right in turn
void render(Sampler& sampler, float* out, int frames);

}  // namespace lvl::sound
