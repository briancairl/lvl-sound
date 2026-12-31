/**
 * @copyright 2026-present Brian Cairl
 *
 * @file midi.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <tuple>

// LVL
#include "lvl/sound/assert.hpp"
#include "lvl/sound/midi.hpp"
#include "lvl/sound/soundfont.hpp"

namespace lvl::sound
{
namespace
{
/// Reads forward through a file, and says so once it has gone past the end
struct Cursor
{
  std::span<const std::byte> bytes;
  std::size_t at = 0;
  bool overrun = false;

  std::uint32_t byte()
  {
    if (at >= bytes.size())
    {
      overrun = true;
      return 0;
    }
    return std::to_integer<std::uint32_t>(bytes[at++]);
  }

  std::uint32_t big_endian(int count)
  {
    std::uint32_t v = 0;
    while (count-- > 0)
    {
      v = v << 8 | byte();
    }
    return v;
  }

  /// Seven bits a byte, up to four of them
  std::uint32_t variable()
  {
    std::uint32_t v = 0;
    for (int i = 0; i < 4; ++i)
    {
      const std::uint32_t b = byte();
      v = v << 7 | (b & 0x7FU);
      if ((b & 0x80U) == 0)
      {
        return v;
      }
    }
    overrun = true;
    return 0;
  }

  std::span<const std::byte> take(std::size_t count)
  {
    if (count > bytes.size() - at)
    {
      overrun = true;
      at = bytes.size();
      return {};
    }
    const auto out = bytes.subspan(at, count);
    at += count;
    return out;
  }
};

[[nodiscard]] bool is(std::span<const std::byte> b, const char* id)
{
  return b.size() == 4 and std::memcmp(b.data(), id, 4) == 0;
}

/// Goes through a file twice, to count what is in it and then to keep it
struct Counter
{
  std::size_t events = 0;
  std::size_t tempos = 0;
  std::size_t tracks = 0;

  void track() { ++tracks; }
  void name(std::string_view) {}
  void event(const MidiEvent&) { ++events; }
  void tempo(const MidiTempo&) { ++tempos; }
  void meter(std::int32_t) {}
  void end(std::int32_t) {}
};

struct Keeper
{
  MidiFile* midi;
  std::size_t events = 0;
  std::size_t tempos = 0;
  std::size_t tracks = 0;
  bool metered = false;

  void track() { ++tracks; }
  void name(std::string_view s)
  {
    if (!midi->tracks[tracks - 1].empty())
    {
      return;
    }
    // Of no known encoding, so only what is the same in all of them is kept
    std::array<char, Name::kCapacity> text;
    const std::size_t size = std::min(s.size(), text.size());
    std::transform(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(size), text.begin(), [](char c) {
      return c >= ' ' and c <= '~' ? c : '?';
    });
    midi->tracks[tracks - 1].assign({text.data(), size});
  }
  void event(MidiEvent e)
  {
    e.order = static_cast<std::uint32_t>(events);
    e.track = static_cast<std::uint16_t>(tracks - 1);
    midi->events[events++] = e;
  }
  void tempo(const MidiTempo& t) { midi->tempos[tempos++] = t; }
  void meter(std::int32_t beats)
  {
    if (!metered)
    {
      midi->beats_per_bar = beats;
      metered = true;
    }
  }
  void end(std::int32_t tick) { midi->length = std::max(midi->length, tick); }
};

template <typename Visitor> Status scan_track(std::span<const std::byte> bytes, Visitor& visitor)
{
  Cursor in{bytes};
  std::int64_t tick = 0;
  std::uint32_t status = 0;
  while (in.at < bytes.size())
  {
    tick += in.variable();
    if (tick > kMaxTicks)
    {
      return Status::error("the MIDI file is too long");
    }
    std::uint32_t first = in.byte();
    if (first == 0xFF)
    {
      const std::uint32_t type = in.byte();
      const auto data = in.take(in.variable());
      const auto at = [&data](std::size_t i) { return std::to_integer<std::uint32_t>(data[i]); };
      if (type == 0x2F)
      {
        break;
      }
      if (type == 0x03)
      {
        visitor.name({reinterpret_cast<const char*>(data.data()), data.size()});
      }
      else if (type == 0x51 and data.size() == 3)
      {
        const std::uint32_t beat = at(0) << 16 | at(1) << 8 | at(2);
        if (beat == 0)
        {
          return Status::error("the MIDI file has a tempo of no length");
        }
        visitor.tempo({static_cast<std::int32_t>(tick), beat});
      }
      else if (type == 0x58 and data.size() >= 2 and at(0) > 0 and at(1) < 8)
      {
        // Beats are quarter notes, whatever the meter counts in
        visitor.meter(static_cast<std::int32_t>(std::max(1U, at(0) * 4 >> at(1))));
      }
      status = 0;
      continue;
    }
    if (first == 0xF0 or first == 0xF7)
    {
      in.take(in.variable());
      status = 0;
      continue;
    }
    if ((first & 0x80U) != 0)
    {
      status = first;
      first = in.byte();
    }
    if (in.overrun)
    {
      break;
    }
    if (status < 0x80 or status >= 0xF0 or (first & 0x80U) != 0)
    {
      return Status::error("the MIDI file is damaged");
    }
    const std::uint32_t kind = status >> 4;
    const std::uint32_t second = kind == 0xC or kind == 0xD ? 0 : in.byte();
    MidiEvent e{
      .tick = static_cast<std::int32_t>(tick),
      .channel = static_cast<std::uint8_t>(status & 0xFU),
      .a = static_cast<std::uint8_t>(first),
      .b = static_cast<std::uint8_t>(second & 0x7FU)};
    switch (kind)
    {
    case 0x8:
      e.type = MidiEventType::kNoteOff;
      break;
    case 0x9:
      e.type = e.b == 0 ? MidiEventType::kNoteOff : MidiEventType::kNoteOn;
      break;
    case 0xB:
      e.type = MidiEventType::kControl;
      break;
    case 0xC:
      e.type = MidiEventType::kProgram;
      break;
    case 0xE:
      e.type = MidiEventType::kPitchBend;
      break;
    default:  // the pressure on a key, which a soundfont has no use for
      continue;
    }
    if (!in.overrun)
    {
      visitor.event(e);
    }
  }
  if (in.overrun)
  {
    return Status::error("the MIDI file is cut short");
  }
  visitor.end(static_cast<std::int32_t>(tick));
  return {};
}

template <typename Visitor> Status scan(std::span<const std::byte> file, std::int32_t& ticks_per_beat, Visitor& visitor)
{
  Cursor in{file};
  if (!is(in.take(4), "MThd"))
  {
    return Status::error("not a MIDI file");
  }
  Cursor header{in.take(in.big_endian(4))};
  const std::uint32_t format = header.big_endian(2);
  const std::uint32_t tracks = header.big_endian(2);
  const std::uint32_t division = header.big_endian(2);
  if (in.overrun or header.overrun)
  {
    return Status::error("the MIDI file is cut short");
  }
  if (format > 1)
  {
    return Status::error("the MIDI file is of format %u, and only 0 and 1 can be read", format);
  }
  if ((division & 0x8000U) != 0 or division == 0)
  {
    return Status::error("the MIDI file keeps time in frames rather than beats");
  }
  ticks_per_beat = static_cast<std::int32_t>(division);
  for (std::uint32_t t = 0; t < tracks;)
  {
    const auto id = in.take(4);
    const auto bytes = in.take(in.big_endian(4));
    if (in.overrun)
    {
      return Status::error("the MIDI file is cut short");
    }
    if (!is(id, "MTrk"))
    {
      continue;
    }
    ++t;
    visitor.track();
    if (Status s = scan_track(bytes, visitor); !s.ok())
    {
      return s;
    }
  }
  return {};
}
}  // namespace

Status read_midi(MidiFile& midi, std::span<const std::byte> file, Arena& arena)
{
  midi = MidiFile{};
  Counter count;
  if (Status s = scan(file, midi.ticks_per_beat, count); !s.ok())
  {
    return s;
  }
  if (
    !allocate(arena, count.events, midi.events) or !allocate(arena, count.tempos, midi.tempos) or
    !allocate(arena, count.tracks, midi.tracks))
  {
    return Status::error("no memory for the MIDI file's %zu events", count.events);
  }
  Keeper keep{.midi = &midi};
  if (Status s = scan(file, midi.ticks_per_beat, keep); !s.ok())
  {
    return s;
  }
  std::ranges::sort(midi.events, {}, [](const MidiEvent& e) { return std::tie(e.tick, e.order); });
  // Those of one tick are all but always alike, and the file's order decides only between them
  std::ranges::sort(midi.tempos, {}, &MidiTempo::tick);
  return {};
}

namespace
{
constexpr std::uint8_t kBankControl = 0;
constexpr std::uint8_t kVolumeControl = 7;
constexpr std::uint8_t kPanControl = 10;
constexpr std::uint8_t kSustainControl = 64;

[[nodiscard]] std::int32_t rescale(std::int32_t tick, std::int32_t ticks_per_beat)
{
  return static_cast<std::int32_t>(
    std::min<std::int64_t>(kMaxTicks, (std::int64_t{tick} * kTicksPerBeat + ticks_per_beat / 2) / ticks_per_beat));
}

/// Writes the notes of one channel of one track to the end of the song's table, and gives how many. Fails by giving
/// one more than there is room for.
std::size_t gather_notes(const MidiFile& midi, std::uint16_t track, std::uint8_t channel, std::span<Note> out)
{
  std::size_t count = 0;
  // Where the note that is held at each pitch is in <code>out</code>
  constexpr std::size_t kNone = ~std::size_t{0};
  std::array<std::size_t, 128> held;
  held.fill(kNone);
  const auto end = [&](std::uint8_t pitch, std::int32_t tick) {
    if (held[pitch] != kNone)
    {
      Note& n = out[held[pitch]];
      n.length = std::max(1, tick - n.start);
      held[pitch] = kNone;
    }
  };
  for (const MidiEvent& e : midi.events)
  {
    if (e.track != track or e.channel != channel)
    {
      continue;
    }
    const std::int32_t tick = rescale(e.tick, midi.ticks_per_beat);
    if (e.type == MidiEventType::kNoteOff)
    {
      end(e.a, tick);
    }
    else if (e.type == MidiEventType::kNoteOn)
    {
      end(e.a, tick);
      if (count == out.size())
      {
        return count + 1;
      }
      held[e.a] = count;
      out[count++] = Note{.start = tick, .length = 1, .pitch = e.a, .velocity = e.b};
    }
  }
  for (std::size_t p = 0; p < held.size(); ++p)
  {
    end(static_cast<std::uint8_t>(p), rescale(midi.length, midi.ticks_per_beat));
  }
  return count;
}
}  // namespace

Status import_midi(Song& song, const MidiFile& midi, MidiImport& report)
{
  clear(song);
  report = MidiImport{};
  if (!midi.tempos.empty())
  {
    song.bpm = std::clamp(60e6F / static_cast<float>(midi.tempos.front().beat), 20.0F, 400.0F);
    report.tempo_changes = midi.tempos.size() - 1;
  }
  song.beats_per_bar = std::clamp(midi.beats_per_bar, 1, 16);
  const std::int32_t bar = song.beats_per_bar * kTicksPerBeat;
  const std::int32_t length = std::max(1, (rescale(midi.length, midi.ticks_per_beat) + bar - 1) / bar) * bar;

  const std::size_t speaker = add_element(song, ElementType::kSpeaker);
  float row = 0.0F;
  for (std::size_t t = 0; t < midi.tracks.size(); ++t)
  {
    for (std::uint8_t channel = 0; channel < kMidiChannels; ++channel)
    {
      bool sounding = false;
      int bank = channel == kMidiDrumChannel ? kDrumBank : 0;
      int program = 0;
      int volume = 100;
      int pan = 64;
      const auto track = static_cast<std::uint16_t>(t);
      for (const MidiEvent& e : midi.events)
      {
        // A channel may be set up by a track other than the one with its notes
        if (e.channel != channel or (e.track != track and sounding))
        {
          continue;
        }
        switch (e.type)
        {
        case MidiEventType::kNoteOn:
          sounding = sounding or e.track == track;
          break;
        case MidiEventType::kNoteOff:
          break;
        case MidiEventType::kPitchBend:
          report.pitch_bends += e.track == track ? 1 : 0;
          break;
        case MidiEventType::kProgram:
          (sounding ? static_cast<void>(++report.controls) : static_cast<void>(program = e.a));
          break;
        case MidiEventType::kControl:
          if (sounding or e.a == kSustainControl)
          {
            report.controls += e.track == track ? 1 : 0;
          }
          else if (e.a == kBankControl and channel != kMidiDrumChannel)
          {
            bank = e.b;
          }
          else if (e.a == kVolumeControl)
          {
            volume = e.b;
          }
          else if (e.a == kPanControl)
          {
            pan = e.b;
          }
          break;
        }
      }
      if (!sounding)
      {
        continue;
      }
      if (song.element_count + 2 > kMaxElements)
      {
        ++report.lanes;
        continue;
      }
      const std::size_t roll = add_element(song, ElementType::kPianoRoll);
      const std::size_t instrument = add_element(song, ElementType::kSoundfont);
      song.elements[roll].x = 0.0F;
      song.elements[instrument].x = 1.0F;
      song.elements[roll].y = song.elements[instrument].y = row;
      row += 1.0F;
      if (!midi.tracks[t].empty())
      {
        char name[Name::kCapacity + 1];
        std::snprintf(name, sizeof(name), "%.36s %d", midi.tracks[t].c_str(), channel + 1);
        if (find_element(song, name) == kNoElement)
        {
          song.elements[roll].name = name;
        }
      }
      auto& p = song.elements[instrument].params;
      p[soundfont::kBank] = clamp_param(ElementType::kSoundfont, soundfont::kBank, static_cast<float>(bank));
      p[soundfont::kProgram] = static_cast<float>(program);
      p[soundfont::kPan] = std::clamp((static_cast<float>(pan) - 64.0F) / 63.0F, -1.0F, 1.0F);
      const float loud = static_cast<float>(volume) / 127.0F;
      p[soundfont::kGain] = loud * loud;
      LVL_SOUND_ASSERT(
        connect(song, roll, instrument).ok() and connect(song, instrument, speaker).ok(), "wires of a lane");

      // Gathered where they are to stay, past those of the lanes before
      const auto free = song.notes.subspan(song.note_count);
      const std::size_t count = gather_notes(midi, track, channel, free);
      if (count > free.size())
      {
        return Status::error("the MIDI file has more than the %zu notes there is room for", song.notes.size());
      }
      if (Status s = commit_notes(song, 0, roll, count, length); !s.ok())
      {
        return s;
      }
      report.notes += count;
    }
  }
  song.elements[speaker].x = 2.0F;
  return {};
}

}  // namespace lvl::sound
