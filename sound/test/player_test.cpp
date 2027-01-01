/**
 * @copyright 2026-present Brian Cairl
 *
 * @file player_test.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

// GTest
#include <gtest/gtest.h>

// LVL
#include "fixtures.hpp"
#include "lvl/sound/player.hpp"

using namespace lvl::sound;
using namespace lvl::sound::test;

namespace
{
constexpr std::size_t kSecond = 44100;

struct PlayerTest : testing::Test
{
  void SetUp() override { ASSERT_TRUE(create(song, memory.arena, 64).ok()); }
  void TearDown() override { close(player); }

  /// A piano roll into a plain sine into the speaker
  void make_sine()
  {
    roll = add_element(song, ElementType::kPianoRoll);
    instrument = add_element(song, ElementType::kOscillator);
    auto& p = song.elements[instrument].params;
    p[oscillator::kShape] = 0.0F;
    p[oscillator::kCutoff] = 1.0F;
    p[oscillator::kDetune] = 0.0F;
    p[oscillator::kRelease] = 0.02F;
    ASSERT_TRUE(connect(song, roll, instrument).ok());
    speaker = wire_to_speaker(song, instrument);
  }

  void start(const Soundfont* font = nullptr)
  {
    const Status s = open(player, song, font, memory.arena);
    ASSERT_TRUE(s.ok()) << s.message();
  }

  std::vector<float> play(std::size_t frames)
  {
    std::vector<float> out(2 * frames);
    render(player, out);
    return out;
  }

  Memory memory;
  Song song;
  Player player;
  std::size_t roll = 0;
  std::size_t instrument = 0;
  std::size_t speaker = 0;
};
}  // namespace

TEST_F(PlayerTest, PlaysNotesWhenAndAsHighAsTheyAre)
{
  make_sine();
  // At 120 beats a minute, A4 for the second beat of every four
  ASSERT_TRUE(set_notes(song, 0, roll, std::array{Note{.start = 480, .length = 480, .pitch = 69}}, 1920).ok());
  start();
  const auto sound = play(4 * kSecond);
  EXPECT_EQ(peak(sound, 0, 22000), 0.0F);
  EXPECT_GT(peak(sound, 22050, 24000), 0.05F);
  EXPECT_NEAR(frequency(sound, 24000, 44000), 440.0, 1.0);
  EXPECT_LT(peak(sound, 47000, 110000), 1e-3F);
  EXPECT_GT(peak(sound, 110250, 112000), 0.05F) << "and again after two seconds";
  EXPECT_NEAR(beats(player), 8.0, 0.01);
}

TEST_F(PlayerTest, SoundsTheSameHoweverItIsAskedFor)
{
  make_sine();
  const std::size_t drums = add_element(song, ElementType::kDrums);
  const std::size_t delay = add_element(song, ElementType::kDelay);
  const std::size_t reverb = add_element(song, ElementType::kReverb);
  ASSERT_TRUE(connect(song, drums, delay).ok());
  ASSERT_TRUE(connect(song, instrument, delay).ok());
  ASSERT_TRUE(connect(song, delay, reverb).ok());
  ASSERT_TRUE(connect(song, reverb, speaker).ok());
  song.parts[0][drums].pattern.steps = {1, 4, 2, 4, 1, 8, 2, 5};
  ASSERT_TRUE(set_notes(song, 0, roll, std::array{Note{}, Note{.start = 700, .pitch = 67}}, 1920).ok());
  start();
  const auto whole = play(kSecond);
  rewind(player);
  set_variant(player, 0);
  std::vector<float> pieces(whole.size());
  for (std::size_t at = 0, n = 2; at < pieces.size(); at += n)
  {
    n = std::min(pieces.size() - at, n * 5 % 1398 + 2);
    render(player, std::span{pieces}.subspan(at, n));
  }
  EXPECT_EQ(whole, pieces);
  EXPECT_GT(peak(whole, 0, kSecond), 0.1F);
  EXPECT_LE(peak(whole, 0, kSecond), 1.0F);
  EXPECT_EQ(player.dropped, 0U);
}

TEST_F(PlayerTest, ChangesSceneAtTheBar)
{
  make_sine();
  ASSERT_TRUE(add_scene(song, "B").ok());
  ASSERT_TRUE(set_notes(song, 1, roll, std::array{Note{.length = 1920, .pitch = 69}}, 1920).ok());
  start();
  play(1000);
  queue_scene(player, 1);
  const auto sound = play(3 * kSecond);
  EXPECT_EQ(player.scene, 1U);
  EXPECT_EQ(peak(sound, 0, 2 * kSecond - 1100), 0.0F);
  EXPECT_GT(peak(sound, 2 * kSecond, 3 * kSecond), 0.05F);

  rewind(player);
  queue_scene(player, 0);
  play(100);
  EXPECT_EQ(player.scene, 0U) << "at once at the start of a bar";
}

TEST_F(PlayerTest, SkippingKeepsItsPlace)
{
  make_sine();
  const std::array notes{Note{.length = 960, .pitch = 69}, Note{.start = 960, .length = 960, .pitch = 81}};
  ASSERT_TRUE(set_notes(song, 0, roll, notes, 1920).ok());
  start();
  play(10000);
  skip(player, 10 * kSecond + kSecond - 10000);
  EXPECT_NEAR(beats(player), 22.0, 0.01);
  EXPECT_NEAR(frequency(play(kSecond), 2000, 40000), 880.0, 1.0);
}

TEST_F(PlayerTest, MutedPartsAreSilent)
{
  make_sine();
  ASSERT_TRUE(set_notes(song, 0, roll, std::array{Note{.length = 1920}}, 1920).ok());
  song.parts[0][instrument].muted = true;
  start();
  EXPECT_EQ(peak(play(kSecond), 0, kSecond), 0.0F);
  song.parts[0][instrument].muted = false;
  song.parts[0][roll].muted = true;
  rewind(player);
  EXPECT_EQ(peak(play(kSecond), 0, kSecond), 0.0F);
}

TEST_F(PlayerTest, PansAndIsNeverTooLoud)
{
  make_sine();
  song.elements[speaker].params[speaker::kPan] = 1.0F;
  song.elements[speaker].params[speaker::kGain] = 1.0F;
  std::vector<Note> chord;
  for (std::uint8_t i = 0; i < 40; ++i)
  {
    chord.push_back({.length = 1920, .pitch = static_cast<std::uint8_t>(40 + i), .velocity = 127});
  }
  ASSERT_TRUE(set_notes(song, 0, roll, chord, 1920).ok());
  start();
  const auto sound = play(kSecond);
  EXPECT_EQ(peak(sound, 0, kSecond, 0), 0.0F);
  EXPECT_GT(peak(sound, 0, kSecond, 1), 0.5F);
  EXPECT_LE(peak(sound, 0, kSecond, 1), 1.0F);
  EXPECT_GT(player.dropped, 0U) << "more at once than there is room for";
}

TEST_F(PlayerTest, DronesWithNothingWiredToIt)
{
  instrument = add_element(song, ElementType::kOscillator);
  song.elements[instrument].params[oscillator::kShape] = 0.0F;
  song.elements[instrument].params[oscillator::kDetune] = 0.0F;
  song.key = {9, Scale::kMinor};
  wire_to_speaker(song, instrument);
  start();
  EXPECT_NEAR(frequency(play(2 * kSecond), kSecond, 2 * kSecond), 110.0, 1.0);
}

TEST_F(PlayerTest, EchoesOnTheBeat)
{
  const std::size_t drums = add_element(song, ElementType::kDrums);
  const std::size_t delay = add_element(song, ElementType::kDelay);
  ASSERT_TRUE(connect(song, drums, delay).ok());
  wire_to_speaker(song, delay);
  song.elements[drums].params[drums::kLength] = 32.0F;
  song.elements[drums].params[drums::kDecay] = 0.2F;
  song.elements[delay].params[delay::kBeats] = 1.0F;
  song.parts[0][drums].pattern.steps[0] = 2;
  start();
  const auto sound = play(kSecond);
  EXPECT_LT(peak(sound, 12000, 22000), 1e-3F);
  EXPECT_GT(peak(sound, 22050, 22600), 0.05F);
}

TEST_F(PlayerTest, OneShotsEndAndVary)
{
  make_sine();
  song.one_shot = true;
  song.length = 240;
  song.variants = 4;
  song.vary_pitch = 2.0F;
  song.vary_level = 0.5F;
  ASSERT_TRUE(set_notes(song, 0, roll, std::array{Note{.length = 240, .pitch = 69}}, 240).ok());
  start();
  std::vector<float> first(2 * 4 * kSecond);
  const std::size_t frames = render_one_shot(player, 0, first);
  EXPECT_TRUE(finished(player));
  // A quarter of a second, and then what it takes to die away
  EXPECT_GT(frames, 11025U);
  EXPECT_LT(frames, 13500U);
  EXPECT_NEAR(frequency(first, 1000, 10000), 440.0, 2.0);

  std::vector<float> other(first.size());
  bool varied = false;
  for (int v = 1; v < song.variants; ++v)
  {
    (void)render_one_shot(player, v, other);
    const double hz = frequency(other, 1000, 10000);
    EXPECT_GT(hz, 440.0 * std::exp2(-2.1 / 12.0));
    EXPECT_LT(hz, 440.0 * std::exp2(2.1 / 12.0));
    varied = varied or std::abs(hz - 440.0) > 5.0;
  }
  EXPECT_TRUE(varied);
  (void)render_one_shot(player, 0, other);
  EXPECT_EQ(first, other) << "each is always rendered alike";

  std::vector<float> brief(2 * 100);
  EXPECT_EQ(render_one_shot(player, 0, brief), 100U);
}

TEST_F(PlayerTest, PlaysASoundfont)
{
  Bytes block(std::size_t{4} << 20);
  Heap heap = make_heap(block);
  Soundfont font;
  const Bytes font_file = make_soundfont();
  ASSERT_TRUE(load(font, font_file, heap).ok());
  roll = add_element(song, ElementType::kPianoRoll);
  instrument = add_element(song, ElementType::kSoundfont);
  ASSERT_TRUE(connect(song, roll, instrument).ok());
  wire_to_speaker(song, instrument);
  ASSERT_TRUE(set_notes(song, 0, roll, std::array{Note{.start = 480, .pitch = 69, .velocity = 127}}, 1920).ok());
  start(&font);
  const auto sound = play(2 * kSecond);
  EXPECT_LT(peak(sound, 0, 22000), 1e-4F);
  EXPECT_NEAR(frequency(sound, 24000, 44000), 441.0, 1.0);
  EXPECT_LT(peak(sound, 60000, 80000), 1e-3F) << "let go after a beat";
  close(player);
  unload(font);
  EXPECT_EQ(heap.used, 0U);

  start(nullptr);
  EXPECT_EQ(peak(play(kSecond), 0, kSecond), 0.0F) << "silent without a font";
}

TEST_F(PlayerTest, NeedsNoMoreMemoryThanItSays)
{
  make_sine();
  const std::size_t delay = add_element(song, ElementType::kDelay);
  const std::size_t reverb = add_element(song, ElementType::kReverb);
  ASSERT_TRUE(connect(song, instrument, delay).ok());
  ASSERT_TRUE(connect(song, delay, reverb).ok());
  std::vector<std::byte> exact(player_bytes(song));
  Arena arena{exact};
  EXPECT_TRUE(open(player, song, nullptr, arena).ok());
  close(player);
  arena = Arena{std::span{exact}.first(exact.size() / 2)};
  EXPECT_FALSE(open(player, song, nullptr, arena).ok());
}

TEST(Samples, AreClampedNotWrapped)
{
  const std::array in{0.0F, 1.0F, -1.0F, 2.0F, -2.0F};
  std::array<std::int16_t, 5> out;
  to_samples(in, out);
  EXPECT_EQ(out, (std::array<std::int16_t, 5>{0, 32767, -32767, 32767, -32767}));
}
