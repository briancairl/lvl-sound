/**
 * @copyright 2026-present Brian Cairl
 *
 * @file song_test.cpp
 */

// C++ Standard Library
#include <array>

// GTest
#include <gtest/gtest.h>

// LVL
#include "fixtures.hpp"
#include "lvl/sound/music.hpp"

using namespace lvl::sound;
using namespace lvl::sound::test;

namespace
{
struct SongTest : testing::Test
{
  void SetUp() override { ASSERT_TRUE(create(song, memory.arena, 16).ok()); }

  Memory memory;
  Song song;
};

/// The clips have to span the table in order, whatever was done to them
void expect_packed(const Song& song)
{
  std::size_t next = 0;
  for (const auto& parts : song.parts)
  {
    for (const Part& part : parts)
    {
      ASSERT_EQ(part.clip.first, next);
      next += part.clip.count;
    }
  }
  EXPECT_EQ(next, song.note_count);
}
}  // namespace

TEST(Music, ScalesAndPitches)
{
  EXPECT_FLOAT_EQ(pitch_to_hz(69.0F), 440.0F);
  EXPECT_FLOAT_EQ(pitch_to_hz(81.0F), 880.0F);
  EXPECT_EQ(degree_to_pitch(0, 4, {0, Scale::kMajor}), 60);
  EXPECT_EQ(degree_to_pitch(7, 4, {0, Scale::kMajor}), 72);
  EXPECT_EQ(degree_to_pitch(5, 4, {9, Scale::kPentatonic}), 81);
  EXPECT_TRUE(in_key(63, {0, Scale::kMinor}));
  EXPECT_FALSE(in_key(64, {0, Scale::kMinor}));
  EXPECT_TRUE(in_key(11, {0, Scale::kMajor}));
}

TEST(Elements, DefaultsAreWithinTheirRanges)
{
  for (std::size_t t = 0; t < static_cast<std::size_t>(ElementType::_kN); ++t)
  {
    const auto type = static_cast<ElementType>(t);
    const ElementDesc& desc = describe(type);
    EXPECT_EQ(find_element_type(desc.name), type);
    ASSERT_LE(desc.params.size(), kMaxParams);
    for (std::size_t p = 0; p < desc.params.size(); ++p)
    {
      EXPECT_EQ(clamp_param(type, p, desc.params[p].init), desc.params[p].init) << desc.name;
      EXPECT_EQ(find_param(type, desc.params[p].name), static_cast<int>(p));
    }
  }
  EXPECT_EQ(find_element_type("kazoo"), ElementType::_kN);
  EXPECT_EQ(find_param(ElementType::kSpeaker, "kazoo"), -1);
}

TEST(Elements, StepsOfOneVoiceReplaceEachOther)
{
  Pattern p;
  set_step(p, ElementType::kSequencer, 3, 1, true);
  set_step(p, ElementType::kSequencer, 3, 5, true);
  EXPECT_FALSE(p.test(3, 1));
  EXPECT_TRUE(p.test(3, 5));
  Pattern d;
  set_step(d, ElementType::kDrums, 0, 0, true);
  set_step(d, ElementType::kDrums, 0, 2, true);
  set_step(d, ElementType::kDrums, 0, 4, true);
  EXPECT_EQ(d.steps[0], 0b101);
}

TEST_F(SongTest, NamesAreItsOwn)
{
  EXPECT_EQ(add_element(song, ElementType::kPianoRoll), 0U);
  EXPECT_EQ(add_element(song, ElementType::kPianoRoll), 1U);
  EXPECT_EQ(song.elements[0].name.view(), "piano_roll");
  EXPECT_EQ(song.elements[1].name.view(), "piano_roll 2");
  while (add_element(song, ElementType::kSpeaker) != kNoElement)
  {
  }
  EXPECT_EQ(song.element_count, kMaxElements);
}

TEST_F(SongTest, WiresOnlyWhatFits)
{
  const std::size_t roll = add_element(song, ElementType::kPianoRoll);
  const std::size_t osc = add_element(song, ElementType::kOscillator);
  const std::size_t a = add_element(song, ElementType::kDelay);
  const std::size_t b = add_element(song, ElementType::kReverb);
  const std::size_t out = add_element(song, ElementType::kSpeaker);
  EXPECT_TRUE(connect(song, roll, osc).ok());
  EXPECT_TRUE(connect(song, osc, a).ok());
  EXPECT_TRUE(connect(song, a, b).ok());
  EXPECT_TRUE(connect(song, b, out).ok());
  EXPECT_FALSE(connect(song, roll, out).ok());
  EXPECT_FALSE(connect(song, out, a).ok());
  EXPECT_FALSE(connect(song, a, b).ok());
  EXPECT_FALSE(connect(song, b, a).ok());
  EXPECT_FALSE(connect(song, a, a).ok());
  EXPECT_TRUE(disconnect(song, a, b));
  EXPECT_FALSE(disconnect(song, a, b));
  EXPECT_TRUE(connect(song, b, a).ok());
}

TEST_F(SongTest, NotesStayPacked)
{
  const std::size_t a = add_element(song, ElementType::kPianoRoll);
  const std::size_t b = add_element(song, ElementType::kPianoRoll);
  const std::size_t c = add_element(song, ElementType::kPianoRoll);
  const std::array three{Note{.start = 960}, Note{.start = 0, .pitch = 64}, Note{.start = 0, .pitch = 60}};
  const std::array one{Note{.start = 7, .pitch = 1}};
  ASSERT_TRUE(set_notes(song, 0, c, three, 1920).ok());
  ASSERT_TRUE(set_notes(song, 0, a, one, 480).ok());
  ASSERT_TRUE(set_notes(song, 0, b, three, 960).ok());
  expect_packed(song);
  EXPECT_EQ(notes_of(song, 0, a)[0].pitch, 1);
  EXPECT_EQ(notes_of(song, 0, c)[0].pitch, 60);
  EXPECT_EQ(notes_of(song, 0, c)[2].start, 960);

  const std::size_t main = 0;
  ASSERT_TRUE(add_scene(song, "B", &main).ok());
  expect_packed(song);
  EXPECT_EQ(song.note_count, 14U);
  EXPECT_FALSE(add_scene(song, "C", &main).ok()) << "there is room for 16 notes";
  EXPECT_FALSE(add_scene(song, "B").ok());
  EXPECT_FALSE(set_notes(song, 1, a, std::array<Note, 4>{}, 480).ok());
  expect_packed(song);
  ASSERT_TRUE(set_notes(song, 1, a, {}, 480).ok());
  EXPECT_EQ(notes_of(song, 0, a).size(), 1U);

  remove_element(song, a);
  expect_packed(song);
  EXPECT_EQ(song.element_count, 2U);
  EXPECT_EQ(song.elements[1].name.view(), "piano_roll 3");
  EXPECT_EQ(notes_of(song, 0, 1).size(), 3U);
  EXPECT_EQ(notes_of(song, 1, 1).size(), 3U);
  EXPECT_EQ(notes_of(song, 0, 1)[2].start, 960);
  EXPECT_EQ(song.parts[0][1].clip.length, 1920);

  remove_scene(song, 0);
  expect_packed(song);
  EXPECT_EQ(song.scene_count, 1U);
  EXPECT_EQ(song.scenes[0].view(), "B");
  EXPECT_EQ(notes_of(song, 0, 0)[1].pitch, 64);
  remove_scene(song, 0);
  EXPECT_EQ(song.scene_count, 1U);
}

TEST_F(SongTest, RemovingAnElementMovesItsWires)
{
  const std::size_t osc = add_element(song, ElementType::kOscillator);
  const std::size_t gone = add_element(song, ElementType::kDelay);
  const std::size_t reverb = add_element(song, ElementType::kReverb);
  const std::size_t out = add_element(song, ElementType::kSpeaker);
  ASSERT_TRUE(connect(song, osc, gone).ok());
  ASSERT_TRUE(connect(song, gone, out).ok());
  ASSERT_TRUE(connect(song, osc, reverb).ok());
  ASSERT_TRUE(connect(song, reverb, out).ok());
  song.parts[0][reverb].muted = true;
  remove_element(song, gone);
  ASSERT_EQ(song.wire_count, 2U);
  EXPECT_EQ(song.wires[0], (Wire{0, 1}));
  EXPECT_EQ(song.wires[1], (Wire{1, 2}));
  EXPECT_TRUE(song.parts[0][1].muted);
  EXPECT_FALSE(song.parts[0][2].muted);
}

TEST_F(SongTest, RefusesNotesThatCannotBePlayed)
{
  const std::size_t roll = add_element(song, ElementType::kPianoRoll);
  const std::size_t out = add_element(song, ElementType::kSpeaker);
  EXPECT_FALSE(set_notes(song, 0, out, {}, 480).ok());
  EXPECT_FALSE(set_notes(song, 0, roll, {}, 0).ok());
  for (const Note& bad :
       {Note{.start = -1}, Note{.length = 0}, Note{.pitch = 128}, Note{.velocity = 0}, Note{.velocity = 128}})
  {
    EXPECT_FALSE(set_notes(song, 0, roll, std::array{bad}, 480).ok());
  }
  EXPECT_EQ(song.note_count, 0U);
}

TEST_F(SongTest, CopiesItsNotes)
{
  const std::size_t roll = add_element(song, ElementType::kPianoRoll);
  ASSERT_TRUE(set_notes(song, 0, roll, std::array{Note{.pitch = 1}, Note{.pitch = 2}}, 480).ok());
  Song other;
  ASSERT_TRUE(create(other, memory.arena, 2).ok());
  ASSERT_TRUE(copy(song, other).ok());
  ASSERT_TRUE(set_notes(song, 0, roll, {}, 480).ok());
  EXPECT_EQ(notes_of(other, 0, roll)[1].pitch, 2);
  Song small;
  ASSERT_TRUE(create(small, memory.arena, 1).ok());
  EXPECT_FALSE(copy(other, small).ok());
}
