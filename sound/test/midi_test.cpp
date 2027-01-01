/**
 * @copyright 2026-present Brian Cairl
 *
 * @file midi_test.cpp
 */

// C++ Standard Library
#include <random>
#include <vector>

// GTest
#include <gtest/gtest.h>

// LVL
#include "fixtures.hpp"
#include "lvl/sound/midi_player.hpp"

using namespace lvl::sound;
using namespace lvl::sound::test;

namespace
{
/// Two beats at 120 a minute and then two at 60, in 3/4, with a note on each of two channels and running status
Bytes example()
{
  return make_midi(
    {bytes({0,    0xFF, 0x03, 4,    'T',  'i',  'm',  0xE9, 0,    0xFF, 0x58, 4,    3,    2, 24,   8,    0, 0xFF,
            0x51, 3,    7,    0xA1, 0x20, 0x81, 0x40, 0xFF, 0x51, 3,    0x0F, 0x42, 0x40, 0, 0xFF, 0x2F, 0}),
     bytes({0,  0xFF, 0x03, 4,    'L', 'e', 'a',  'd',  0,    0xC0, 5,  0,  0xB0, 7,    127, 0, 0xB0,
            10, 0,    0,    0x90, 69,  100, 0x60, 69,   0,    0,    72, 90, 0x60, 72,   0,   0, 0xE0,
            0,  0x50, 0,    0x99, 36,  80,  0x81, 0x40, 0x89, 36,   0,  0,  0xFF, 0x2F, 0})});
}

struct MidiTest : testing::Test
{
  Memory memory;
  MidiFile midi;
};
}  // namespace

TEST_F(MidiTest, ReadsEventsInOrder)
{
  ASSERT_TRUE(read_midi(midi, example(), memory.arena).ok());
  EXPECT_EQ(midi.ticks_per_beat, 96);
  EXPECT_EQ(midi.beats_per_bar, 3);
  EXPECT_EQ(midi.length, 384);
  ASSERT_EQ(midi.tempos.size(), 2U);
  EXPECT_EQ(midi.tempos[0].beat, 500000U);
  EXPECT_EQ(midi.tempos[1].tick, 192);
  EXPECT_EQ(midi.tempos[1].beat, 1000000U);
  ASSERT_EQ(midi.tracks.size(), 2U);
  EXPECT_EQ(midi.tracks[0].view(), "Tim?");
  EXPECT_EQ(midi.tracks[1].view(), "Lead");
  ASSERT_EQ(midi.events.size(), 10U);
  EXPECT_EQ(midi.events[0].type, MidiEventType::kProgram);
  EXPECT_EQ(midi.events[3].type, MidiEventType::kNoteOn);
  EXPECT_EQ(midi.events[4].type, MidiEventType::kNoteOff) << "a note with no velocity is the end of one";
  EXPECT_EQ(midi.events[4].tick, 96);
  EXPECT_EQ(midi.events[5].a, 72) << "running status";
}

TEST_F(MidiTest, MakesASongToEdit)
{
  ASSERT_TRUE(read_midi(midi, example(), memory.arena).ok());
  Song song;
  ASSERT_TRUE(create(song, memory.arena, 8).ok());
  MidiImport report;
  ASSERT_TRUE(import_midi(song, midi, report).ok());
  EXPECT_FLOAT_EQ(song.bpm, 120.0F);
  EXPECT_EQ(song.beats_per_bar, 3);
  EXPECT_EQ(song.element_count, 5U) << "a speaker, and a roll and an instrument for each channel";
  EXPECT_EQ(song.wire_count, 4U);
  EXPECT_EQ(report.notes, 3U);
  EXPECT_EQ(report.tempo_changes, 1U);
  EXPECT_EQ(report.pitch_bends, 1U);
  EXPECT_EQ(report.lanes, 0U);
  const std::size_t lead = find_element(song, "Lead 1");
  const std::size_t kit = find_element(song, "Lead 10");
  ASSERT_NE(lead, kNoElement);
  ASSERT_NE(kit, kNoElement);
  ASSERT_EQ(notes_of(song, 0, lead).size(), 2U);
  EXPECT_EQ(notes_of(song, 0, lead)[0], (Note{0, 480, 69, 100}));
  EXPECT_EQ(notes_of(song, 0, lead)[1], (Note{480, 480, 72, 90}));
  EXPECT_EQ(notes_of(song, 0, kit)[0], (Note{960, 960, 36, 80}));
  EXPECT_EQ(song.parts[0][lead].clip.length, 2 * 3 * 480) << "whole bars";
  EXPECT_EQ(song.elements[lead + 1].params[soundfont::kProgram], 5.0F);
  EXPECT_EQ(song.elements[lead + 1].params[soundfont::kGain], 1.0F);
  EXPECT_EQ(song.elements[lead + 1].params[soundfont::kPan], -1.0F);
  EXPECT_EQ(song.elements[kit + 1].params[soundfont::kBank], 128.0F);

  Song small;
  ASSERT_TRUE(create(small, memory.arena, 2).ok());
  EXPECT_FALSE(import_midi(small, midi, report).ok());
}

TEST_F(MidiTest, RefusesWhatItCannotRead)
{
  EXPECT_FALSE(read_midi(midi, {}, memory.arena).ok());
  EXPECT_FALSE(read_midi(midi, bytes({'R', 'I', 'F', 'F'}), memory.arena).ok());
  EXPECT_FALSE(read_midi(midi, make_midi({}, 2), memory.arena).ok());
  EXPECT_FALSE(read_midi(midi, make_midi({}, 1, 0xE728), memory.arena).ok()) << "time in frames";
  EXPECT_FALSE(read_midi(midi, make_midi({}, 1, 0), memory.arena).ok());
  EXPECT_FALSE(read_midi(midi, make_midi({bytes({0, 60, 100})}), memory.arena).ok()) << "no status to run on";
  EXPECT_FALSE(read_midi(midi, make_midi({bytes({0, 0x90, 60})}), memory.arena).ok());
  EXPECT_FALSE(read_midi(midi, make_midi({bytes({0, 0xFF, 0x51, 3, 0, 0, 0})}), memory.arena).ok());
  Arena none;
  EXPECT_FALSE(read_midi(midi, example(), none).ok());
}

TEST_F(MidiTest, SurvivesDamage)
{
  const Bytes good = example();
  Song song;
  ASSERT_TRUE(create(song, memory.arena, 64).ok());
  const std::size_t used = memory.arena.used;
  std::mt19937 rng{3};
  for (int i = 0; i < 20000; ++i)
  {
    Bytes bad = good;
    for (int k = 0; k < 1 + i % 3; ++k)
    {
      bad[rng() % bad.size()] = static_cast<std::byte>(rng());
    }
    bad.resize(i % 5 == 0 ? rng() % bad.size() : bad.size());
    memory.arena.used = used;
    if (read_midi(midi, bad, memory.arena).ok())
    {
      MidiImport report;
      (void)import_midi(song, midi, report);
    }
  }
}

TEST_F(MidiTest, PlaysAtTheTemposOfTheFile)
{
  Bytes block(std::size_t{4} << 20);
  Heap heap = make_heap(block);
  Soundfont font;
  const Bytes font_file = make_soundfont();
  ASSERT_TRUE(load(font, font_file, heap).ok());
  ASSERT_TRUE(read_midi(midi, example(), memory.arena).ok());
  MidiPlayer player;
  ASSERT_TRUE(open(player, midi, font).ok());
  player.loop = false;
  // A beat of A4 and one of C5, then a drum of two beats at half the tempo
  std::vector<float> sound(2 * 44100 * 4);
  render(player, sound);
  EXPECT_NEAR(frequency(sound, 2000, 20000), 441.0, 1.0);
  EXPECT_NEAR(frequency(sound, 26000, 43000), 441.0 * std::exp2(3.0 / 12.0), 2.0);
  EXPECT_GT(peak(sound, 44100 * 5 / 2, 44100 * 3), 0.01F) << "the drum goes on for two seconds";
  EXPECT_EQ(peak(sound, 44100 * 7 / 2, 44100 * 4), 0.0F);
  EXPECT_TRUE(finished(player));

  // However it is cut up, it sounds the same
  rewind(player);
  std::vector<float> pieces(sound.size());
  for (std::size_t at = 0, n = 2; at < pieces.size(); at += n)
  {
    n = std::min(pieces.size() - at, n * 3 % 1998 + 2);
    render(player, std::span{pieces}.subspan(at, n));
  }
  EXPECT_NEAR(frequency(pieces, 26000, 43000), 441.0 * std::exp2(3.0 / 12.0), 2.0);
  EXPECT_NEAR(peak(pieces, 2000, 20000), peak(sound, 2000, 20000), 0.01F);

  player.level = 100.0F;
  rewind(player);
  std::vector<float> loud(2 * 22050);
  render(player, loud);
  EXPECT_GT(peak(loud, 0, 22050), 0.9F);
  EXPECT_LE(peak(loud, 0, 22050), 1.0F);
  player.level = 0.5F;

  // Skipped to the second beat, it plays that
  player.loop = true;
  rewind(player);
  skip(player, 22050);
  std::vector<float> rest(2 * 22050);
  render(player, rest);
  EXPECT_NEAR(frequency(rest, 2000, 20000), 441.0 * std::exp2(3.0 / 12.0), 2.0);
  // It loops at the end of its second bar: one second, then four beats at 60
  rewind(player);
  skip(player, 44100 * 5 + 10);
  EXPECT_LT(player.tick, 1.0);
  EXPECT_GT(player.tick, 0.0);
  close(player);
  unload(font);
  EXPECT_EQ(heap.used, 0U);
}
