/**
 * @copyright 2026-present Brian Cairl
 *
 * @file pitch_test.cpp
 *
 * The effects that change the pitch of what they are given
 */

// C++ Standard Library
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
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

/// How high it is, wave by wave: where each begins, in samples, and its frequency
struct Wave
{
  double at;
  double hz;
};

std::vector<Wave> waves(const std::vector<float>& sound, std::size_t from, std::size_t to)
{
  std::vector<Wave> out;
  double last = -1.0;
  for (std::size_t i = from + 1; i < to; ++i)
  {
    const double a = sound[2 * i - 2];
    const double b = sound[2 * i];
    if (a < 0.0 and b >= 0.0)
    {
      const double at = static_cast<double>(i) - b / (b - a);
      if (last >= 0.0)
      {
        out.push_back({last, static_cast<double>(kSecond) / (at - last)});
      }
      last = at;
    }
  }
  return out;
}

/// The furthest that it goes from one sample to the next, which a click is a lot of
float steepest(const std::vector<float>& sound, std::size_t from, std::size_t to)
{
  float out = 0.0F;
  for (std::size_t i = from + 1; i < to; ++i)
  {
    out = std::max(out, std::abs(sound[2 * i] - sound[2 * i - 2]));
  }
  return out;
}

/// As loud as the quietest of every so many samples
float quietest(const std::vector<float>& sound, std::size_t from, std::size_t to)
{
  constexpr std::size_t kPiece = 400;
  float out = 1e9F;
  for (std::size_t i = from; i + kPiece <= to; i += kPiece)
  {
    out = std::min(out, peak(sound, i, i + kPiece));
  }
  return out;
}

double up(double hz, double semitones) { return hz * std::exp2(semitones / 12.0); }

struct PitchTest : testing::Test
{
  void SetUp() override { ASSERT_TRUE(create(song, memory.arena, 64).ok()); }
  void TearDown() override { close(player); }

  /// A sine that is held, of A4 unless told otherwise, through the effect
  void make(ElementType type, std::uint8_t note = 69)
  {
    const std::size_t roll = add_element(song, ElementType::kPianoRoll);
    instrument = add_element(song, ElementType::kOscillator);
    auto& p = song.elements[instrument].params;
    p[oscillator::kShape] = 0.0F;
    p[oscillator::kCutoff] = 1.0F;
    p[oscillator::kDetune] = 0.0F;
    p[oscillator::kSustain] = 1.0F;
    p[oscillator::kGain] = 0.3F;
    effect = add_element(song, type);
    ASSERT_TRUE(connect(song, roll, instrument).ok());
    ASSERT_TRUE(connect(song, instrument, effect).ok());
    (void)wire_to_speaker(song, effect);
    // For as long as any of the tests
    ASSERT_TRUE(
      set_notes(song, 0, roll, std::array{Note{.length = 100 * kTicksPerBeat, .pitch = note}}, 100 * kTicksPerBeat)
        .ok());
  }

  [[nodiscard]] float& param(std::size_t p) { return song.elements[effect].params[p]; }

  void start()
  {
    const Status s = open(player, song, nullptr, memory.arena);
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
  std::size_t instrument = 0;
  std::size_t effect = 0;
};
}  // namespace

TEST_F(PitchTest, VibratoGoesAsFarUpAsItIsDeepAndAsOftenAsItIsFast)
{
  make(ElementType::kVibrato);
  param(vibrato::kRate) = 5.0F;
  param(vibrato::kDepth) = 1.0F;
  start();
  const auto sound = play(3 * kSecond);
  const auto all = waves(sound, kSecond, 3 * kSecond);
  const auto [low, high] = std::ranges::minmax(all, {}, &Wave::hz);
  EXPECT_NEAR(high.hz, up(440.0, 1.0), 1.0);
  EXPECT_NEAR(low.hz, 880.0 - up(440.0, 1.0), 1.0);
  EXPECT_NEAR(frequency(sound, kSecond, 3 * kSecond), 440.0, 0.5) << "and is where it was on the whole";
  int rises = 0;
  for (std::size_t i = 1; i < all.size(); ++i)
  {
    rises += all[i - 1].hz < 440.0 and all[i].hz >= 440.0 ? 1 : 0;
  }
  EXPECT_NEAR(rises, 10, 1);
  EXPECT_GT(quietest(sound, kSecond, 3 * kSecond), 0.95F * peak(sound, kSecond, 3 * kSecond));
}

TEST_F(PitchTest, VibratoTakesItsSlowestAndDeepest)
{
  make(ElementType::kVibrato);
  param(vibrato::kRate) = 0.5F;
  param(vibrato::kDepth) = 2.0F;
  start();
  const auto sound = play(5 * kSecond);
  const auto high = std::ranges::max(waves(sound, kSecond, 5 * kSecond), {}, &Wave::hz);
  EXPECT_NEAR(high.hz, up(440.0, 2.0), 1.0);
  const auto loud = peak(sound, kSecond, 5 * kSecond);
  EXPECT_LT(steepest(sound, kSecond, 5 * kSecond), loud * 2.0F * std::numbers::pi_v<float> * 500.0F / kSecond);
}

TEST_F(PitchTest, VibratoOfNoDepthIsTheSoundItself)
{
  make(ElementType::kVibrato);
  param(vibrato::kDepth) = 0.0F;
  start();
  const auto with = play(kSecond);
  close(player);
  param(vibrato::kMix) = 0.0F;
  start();
  const auto without = play(kSecond);
  // Two samples later
  for (std::size_t i = 0; i < with.size() - 4; ++i)
  {
    ASSERT_NEAR(with[i + 4], without[i], 1e-5F) << i;
  }
}

TEST_F(PitchTest, VibratoIsChangedWhileItPlaysWithNoClick)
{
  make(ElementType::kVibrato);
  start();
  (void)play(kSecond);
  param(vibrato::kDepth) = 2.0F;
  param(vibrato::kRate) = 1.0F;
  auto sound = play(kSecond);
  param(vibrato::kDepth) = 0.0F;
  const auto after = play(kSecond);
  sound.insert(sound.end(), after.begin(), after.end());
  EXPECT_LT(steepest(sound, 0, 2 * kSecond), 0.15F * peak(sound, 0, 2 * kSecond)) << "440 Hz goes 0.063 of it";
}

TEST_F(PitchTest, ShiftsBySemitones)
{
  for (const std::uint8_t note : {45, 69, 88})
  {
    for (const float shift : {-24.0F, -12.0F, -7.0F, -0.5F, 0.3F, 1.0F, 7.0F, 12.0F, 24.0F})
    {
      SCOPED_TRACE(testing::Message() << "note " << int{note} << " by " << shift);
      ASSERT_TRUE(create(song, memory.arena, 64).ok());
      make(ElementType::kPitch, note);
      param(pitch::kShift) = shift;
      param(pitch::kDepth) = 0.0F;
      start();
      const auto sound = play(3 * kSecond);
      const double hz = up(440.0, static_cast<double>(shift) + note - 69.0);
      EXPECT_NEAR(frequency(sound, kSecond, 3 * kSecond), hz, 0.004 * hz);
      // As loud as it was, all along, and with no clicks
      const float loud = peak(sound, kSecond, 3 * kSecond);
      if (hz > 220.0)
      {
        EXPECT_GT(quietest(sound, kSecond, 3 * kSecond), 0.9F * loud);
      }
      EXPECT_LT(
        steepest(sound, kSecond, 3 * kSecond),
        loud * 1.3F * 2.0F * std::numbers::pi_v<float> * static_cast<float>(hz) / static_cast<float>(kSecond));
      close(player);
      memory.arena = Arena{memory.bytes};
    }
  }
}

TEST_F(PitchTest, GoesUpAndDownWithTheBeat)
{
  make(ElementType::kPitch);
  param(pitch::kDepth) = 2.0F;
  // A second up and a second down
  param(pitch::kBeats) = 4.0F;
  param(pitch::kShape) = pitch::kSquare;
  start();
  const auto sound = play(4 * kSecond);
  for (const std::size_t at : {0, 2})
  {
    EXPECT_NEAR(frequency(sound, at * kSecond + 4000, (at + 1) * kSecond - 1000), up(440.0, 2.0), 2.0);
    EXPECT_NEAR(frequency(sound, (at + 1) * kSecond + 4000, (at + 2) * kSecond - 1000), up(440.0, -2.0), 2.0);
  }
}

TEST_F(PitchTest, EachShapeGoesItsOwnWay)
{
  make(ElementType::kPitch);
  param(pitch::kDepth) = 12.0F;
  param(pitch::kBeats) = 4.0F;
  start();
  // Semitones up, as it is an eighth and five eighths of the way through
  const auto expect = [&](pitch::Shape shape, double first, double second) {
    SCOPED_TRACE(static_cast<int>(shape));
    param(pitch::kShape) = static_cast<float>(shape);
    rewind(player);
    const auto sound = play(2 * kSecond);
    EXPECT_NEAR(frequency(sound, 10525, 11525), up(440.0, first), 0.03 * up(440.0, first));
    EXPECT_NEAR(frequency(sound, 54625, 55625), up(440.0, second), 0.03 * up(440.0, second));
  };
  expect(pitch::kSine, 12.0 * std::numbers::sqrt2 / 2.0, -12.0 * std::numbers::sqrt2 / 2.0);
  expect(pitch::kTriangle, 6.0, -6.0);
  expect(pitch::kRise, -9.0, 3.0);
  expect(pitch::kFall, 9.0, -3.0);
  expect(pitch::kSquare, 12.0, -12.0);
}

TEST_F(PitchTest, RandomIsSomewhereElseEachTimeAndTheSameEachTimeItIsPlayed)
{
  make(ElementType::kPitch);
  param(pitch::kDepth) = 12.0F;
  param(pitch::kBeats) = 1.0F;
  param(pitch::kShape) = pitch::kRandom;
  // Struck on every beat, as a note that is skipped over is not heard
  ASSERT_TRUE(set_notes(song, 0, 0, std::array{Note{.pitch = 69}}, kTicksPerBeat).ok());
  start();
  const auto once = play(4 * kSecond);
  rewind(player);
  set_variant(player, 0);
  const auto again = play(4 * kSecond);
  EXPECT_EQ(once, again);
  std::vector<double> heard;
  for (std::size_t beat = 0; beat < 8; ++beat)
  {
    heard.push_back(frequency(once, beat * 22050 + 3000, (beat + 1) * 22050 - 500));
  }
  const auto [low, high] = std::ranges::minmax(heard);
  EXPECT_GT(high, 1.3 * low);
  EXPECT_GT(low, up(440.0, -12.1));
  EXPECT_LT(high, up(440.0, 12.1));
  // From wherever it is played
  rewind(player);
  skip(player, 2 * kSecond);
  EXPECT_NEAR(frequency(play(22050), 3000, 21550), heard[4], 0.01 * heard[4]);
}

TEST_F(PitchTest, FollowsASignalAndComesBackToTheSoundItself)
{
  make(ElementType::kPitch);
  param(pitch::kDepth) = 0.0F;
  ASSERT_TRUE(set_modulation(
                song,
                {.signal = GameSignal::kDanger,
                 .element = static_cast<std::uint8_t>(effect),
                 .param = pitch::kShift,
                 .from = 0.0F,
                 .to = -5.0F})
                .ok());
  start();
  const auto still = play(kSecond);
  GameSignals signals = default_game_signals();
  signals[static_cast<std::size_t>(GameSignal::kDanger)] = 1.0F;
  set_signals(player, signals);
  (void)play(3 * kSecond);
  EXPECT_NEAR(frequency(play(kSecond), 0, kSecond), up(440.0, -5.0), 2.0);
  signals[static_cast<std::size_t>(GameSignal::kDanger)] = 0.0F;
  set_signals(player, signals);
  (void)play(4 * kSecond);
  const auto back = play(kSecond);
  EXPECT_NEAR(frequency(back, 0, kSecond), 440.0, 0.2);
  EXPECT_NEAR(quietest(back, 0, kSecond), quietest(still, kSecond / 2, kSecond), 0.01F) << "with no echo over it";
}

TEST_F(PitchTest, TakesNoisesAndChordsAndStaysAsLoud)
{
  make(ElementType::kPitch);
  auto& p = song.elements[instrument].params;
  p[oscillator::kShape] = 2.0F;
  ASSERT_TRUE(
    set_notes(
      song,
      0,
      0,
      std::array{
        Note{.length = 9600, .pitch = 45}, Note{.length = 9600, .pitch = 64}, Note{.length = 9600, .pitch = 73}},
      9600)
      .ok());
  const std::size_t drums = add_element(song, ElementType::kDrums);
  ASSERT_TRUE(connect(song, drums, effect).ok());
  song.parts[0][drums].pattern.steps = {1, 4, 2, 4, 1, 8, 2, 5};
  param(pitch::kShift) = 5.0F;
  param(pitch::kDepth) = 12.0F;
  param(pitch::kBeats) = 0.25F;
  start();
  const auto sound = play(5 * kSecond);
  EXPECT_TRUE(std::ranges::all_of(sound, [](float s) { return std::abs(s) <= 1.0F; }));
  EXPECT_GT(quietest(sound, kSecond, 5 * kSecond), 0.02F);
}

TEST_F(PitchTest, AOneShotThroughBothEnds)
{
  make(ElementType::kPitch);
  const std::size_t vibrato = add_element(song, ElementType::kVibrato);
  ASSERT_TRUE(connect(song, instrument, vibrato).ok());
  ASSERT_TRUE(connect(song, vibrato, effect).ok());
  song.one_shot = true;
  song.length = 240;
  ASSERT_TRUE(set_notes(song, 0, 0, std::array{Note{.length = 240, .pitch = 69}}, 240).ok());
  std::vector<std::byte> exact(player_bytes(song));
  Arena arena{exact};
  ASSERT_TRUE(open(player, song, nullptr, arena).ok());
  std::vector<float> first(2 * 4 * kSecond);
  const std::size_t frames = render_one_shot(player, 0, first);
  EXPECT_TRUE(finished(player));
  EXPECT_GT(frames, 11025U);
  EXPECT_LT(frames, kSecond);
  std::vector<float> again(first.size());
  EXPECT_EQ(render_one_shot(player, 0, again), frames);
  EXPECT_EQ(first, again);
  // Before its memory goes
  close(player);
}
