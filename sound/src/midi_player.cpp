/**
 * @copyright 2026-present Brian Cairl
 *
 * @file midi_player.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// LVL
#include "lvl/sound/denormals.hpp"
#include "lvl/sound/midi_player.hpp"

namespace lvl::sound
{
namespace
{
constexpr std::size_t kChunk = 64;

void set_beat(MidiPlayer& player, std::uint32_t microseconds)
{
  player.samples_per_tick =
    static_cast<double>(microseconds) * 1e-6 * kSampleRate / static_cast<double>(player.midi->ticks_per_beat);
}

/// Where it loops: at the end of a bar, and never at once
[[nodiscard]] double end_of(const MidiFile& midi)
{
  const std::int64_t bar = std::int64_t{midi.beats_per_bar} * midi.ticks_per_beat;
  return static_cast<double>(std::max<std::int64_t>(1, (midi.length + bar - 1) / bar) * bar);
}

/// Back to the start of the file, leaving what is sounding
void restart(MidiPlayer& player)
{
  player.tick = 0.0;
  player.event = 0;
  player.tempo = 0;
  set_beat(player, MidiTempo{}.beat);
  reset_controllers(player.sampler);
  for (int c = 0; c < kMidiChannels; ++c)
  {
    midi_program(player.sampler, c, 0);
  }
}

void play(MidiPlayer& player, const MidiEvent& e, bool silent)
{
  switch (e.type)
  {
  case MidiEventType::kNoteOn:
    if (!silent)
    {
      note_on(player.sampler, e.channel, e.a, e.b);
    }
    break;
  case MidiEventType::kNoteOff:
    note_off(player.sampler, e.channel, e.a);
    break;
  case MidiEventType::kControl:
    midi_control(player.sampler, e.channel, e.a, e.b);
    break;
  case MidiEventType::kProgram:
    midi_program(player.sampler, e.channel, e.a);
    break;
  case MidiEventType::kPitchBend:
    set_pitch_bend(player.sampler, e.channel, e.b << 7 | e.a);
    break;
  }
}

/// Plays what is due, and gives the samples until something next is, from 1 to <code>most</code>
[[nodiscard]] std::size_t advance_to_next(MidiPlayer& player, std::size_t most, bool silent)
{
  const MidiFile& midi = *player.midi;
  const double end = end_of(midi);
  // Half a sample early is on time
  const auto due = [&player](double tick) { return (tick - player.tick) * player.samples_per_tick < 0.5; };
  if (player.loop and due(end))
  {
    const double over = std::max(0.0, player.tick - end);
    release_all(player.sampler);
    restart(player);
    player.tick = over;
  }
  while (player.tempo < midi.tempos.size() and due(midi.tempos[player.tempo].tick))
  {
    set_beat(player, midi.tempos[player.tempo++].beat);
  }
  while (player.event < midi.events.size() and due(midi.events[player.event].tick))
  {
    play(player, midi.events[player.event++], silent);
  }
  double next = player.loop ? end : player.tick + static_cast<double>(most) / player.samples_per_tick;
  if (player.tempo < midi.tempos.size())
  {
    next = std::min<double>(next, midi.tempos[player.tempo].tick);
  }
  if (player.event < midi.events.size())
  {
    next = std::min<double>(next, midi.events[player.event].tick);
  }
  const double samples = std::round((next - player.tick) * player.samples_per_tick);
  return static_cast<std::size_t>(std::clamp(samples, 1.0, static_cast<double>(most)));
}
}  // namespace

Status open(MidiPlayer& player, const MidiFile& midi, const Soundfont& font, int voices)
{
  player = MidiPlayer{.midi = &midi};
  if (Status s = open(player.sampler, font, kMidiChannels, voices); !s.ok())
  {
    return s;
  }
  restart(player);
  return {};
}

void close(MidiPlayer& player)
{
  close(player.sampler);
  player = MidiPlayer{};
}

void render(MidiPlayer& player, std::span<float> out, float gain)
{
  const FlushDenormals flush;
  player.skipping = false;
  for (std::size_t frames = out.size() / 2, at = 0; at < frames;)
  {
    const std::size_t n = advance_to_next(player, std::min(frames - at, kChunk), false);
    std::array<float, 2 * kChunk> mix = {};
    render(player.sampler, mix.data(), static_cast<int>(n));
    for (std::size_t i = 0; i < 2 * n; ++i)
    {
      out[2 * at + i] += gain * std::tanh(player.level * mix[i]);
    }
    player.tick += static_cast<double>(n) / player.samples_per_tick;
    at += n;
  }
}

void skip(MidiPlayer& player, std::size_t frames)
{
  if (!player.skipping)
  {
    silence_all(player.sampler);
    player.skipping = true;
  }
  while (frames > 0)
  {
    const std::size_t n = advance_to_next(player, frames, true);
    player.tick += static_cast<double>(n) / player.samples_per_tick;
    frames -= n;
  }
}

void rewind(MidiPlayer& player)
{
  silence_all(player.sampler);
  restart(player);
}

bool finished(const MidiPlayer& player)
{
  return !player.loop and player.event == player.midi->events.size() and active_voices(player.sampler) == 0;
}

}  // namespace lvl::sound
