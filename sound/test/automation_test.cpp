/**
 * @copyright 2026-present Brian Cairl
 *
 * @file automation_test.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <array>
#include <cmath>
#include <span>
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
/// At the 120 beats a minute of these songs
constexpr std::size_t kBeat = kSecond / 2;

struct AutomationTest : testing::Test
{
  void SetUp() override
  {
    ASSERT_TRUE(create(song, memory.arena, 64).ok());
    roll = add_element(song, ElementType::kPianoRoll);
    instrument = add_element(song, ElementType::kOscillator);
    out = add_element(song, ElementType::kSpeaker);
    auto& p = song.elements[instrument].params;
    p[oscillator::kShape] = 0.0F;
    p[oscillator::kCutoff] = 1.0F;
    p[oscillator::kDetune] = 0.0F;
    p[oscillator::kSustain] = 1.0F;
    p[oscillator::kGain] = 0.2F;
    song.elements[out].params[speaker::kGain] = 0.5F;
    ASSERT_TRUE(connect(song, roll, instrument).ok());
    ASSERT_TRUE(connect(song, instrument, out).ok());
    hold(0);
  }
  void TearDown() override { close(player); }

  /// A sine of 880 Hz, for as long as the song is played
  void hold(std::size_t scene)
  {
    ASSERT_TRUE(
      set_notes(song, scene, roll, std::array{Note{.length = kMaxTicks, .pitch = 81, .velocity = 127}}, kMaxTicks)
        .ok());
  }

  void wave(std::size_t element, std::size_t param, pitch::Shape shape, float amount, float length)
  {
    const Status s = set_wave(
      song,
      {.element = static_cast<std::uint8_t>(element),
       .param = static_cast<std::uint8_t>(param),
       .shape = shape,
       .amount = amount,
       .beats = length});
    ASSERT_TRUE(s.ok()) << s.message();
  }

  void
  curve(std::size_t scene, std::size_t element, std::size_t param, const std::vector<CurvePoint>& points, int length)
  {
    const Status s = set_curve(song, scene, element, param, points, length);
    ASSERT_TRUE(s.ok()) << s.message();
  }

  void start()
  {
    close(player);
    const Status s = open(player, song, nullptr, memory.arena);
    ASSERT_TRUE(s.ok()) << s.message();
  }

  std::vector<float> play(std::size_t frames)
  {
    std::vector<float> sound(2 * frames);
    render(player, sound);
    return sound;
  }

  /// How loud it is at a beat, as a part of how loud it is with the speaker's gain at 1. Quiet enough that the speaker
  /// does not bend it much.
  static float loud(const std::vector<float>& sound, double beat)
  {
    const auto at = static_cast<std::size_t>(beat * static_cast<double>(kBeat));
    return peak(sound, at - 50, at + 50) / 0.14F;
  }

  Memory memory{std::size_t{32} << 20};
  Song song;
  Player player;
  std::size_t roll = 0;
  std::size_t instrument = 0;
  std::size_t out = 0;
};

/// The most that it bends from one sample to the next, past what a sine of 880 Hz this loud does: a click is a lot
float sharpest(const std::vector<float>& sound, std::size_t from, std::size_t to)
{
  const double turn = 2.0 * std::cos(2.0 * 3.14159265358979 * 880.0 / static_cast<double>(kSecond));
  float worst = 0.0F;
  for (std::size_t i = from + 1; i + 1 < to; ++i)
  {
    const double bend = sound[2 * i - 2] + sound[2 * i + 2] - turn * sound[2 * i];
    worst = std::max(worst, static_cast<float>(std::abs(bend)));
  }
  return worst;
}
}  // namespace

TEST_F(AutomationTest, WavesHaveTheirShapesInTimeWithTheBeats)
{
  struct Expected
  {
    pitch::Shape shape;
    /// A quarter of the way through the wave, and so on
    std::array<float, 3> at;
  };
  for (const Expected& x :
       {Expected{pitch::kSine, {1.0F, 0.0F, -1.0F}},
        Expected{pitch::kTriangle, {1.0F, 0.0F, -1.0F}},
        Expected{pitch::kRise, {-0.5F, 0.0F, 0.5F}},
        Expected{pitch::kFall, {0.5F, 0.0F, -0.5F}},
        Expected{pitch::kSquare, {1.0F, -1.0F, -1.0F}}})
  {
    SCOPED_TRACE(pitch::kShapeNames[x.shape]);
    wave(out, speaker::kGain, x.shape, 0.4F, 2.0F);
    start();
    const auto sound = play(6 * kBeat);
    for (const double turn : {0.0, 1.0, 2.0})
    {
      EXPECT_NEAR(loud(sound, 2.0 * turn + 0.5), 0.5F + 0.4F * x.at[0], 0.02F);
      // After it has jumped, if that is what it does
      EXPECT_NEAR(loud(sound, 2.0 * turn + 1.05), 0.5F + 0.4F * (x.at[1] + (x.at[2] - x.at[1]) * 0.1F), 0.06F);
      EXPECT_NEAR(loud(sound, 2.0 * turn + 1.5), 0.5F + 0.4F * x.at[2], 0.02F);
    }
  }
  wave(out, speaker::kGain, pitch::kSine, -0.4F, 2.0F);
  start();
  EXPECT_NEAR(loud(play(2 * kBeat), 0.5), 0.1F, 0.02F) << "down first";
}

TEST_F(AutomationTest, RandomWavesAreTheSameEachTimeAndDifferFromEachOther)
{
  wave(out, speaker::kGain, pitch::kRandom, 0.4F, 1.0F);
  wave(out, speaker::kPan, pitch::kRandom, 1.0F, 1.0F);
  wave(instrument, oscillator::kPan, pitch::kRandom, 1.0F, 1.0F);
  start();
  const auto sound = play(16 * kBeat);
  std::vector<float> heard;
  for (int i = 0; i < 16; ++i)
  {
    const Params& p = player.states[out].was;
    heard.push_back(p[speaker::kGain]);
    EXPECT_NE(p[speaker::kGain] - 0.5F, 0.4F * p[speaker::kPan]);
    EXPECT_NE(p[speaker::kPan], player.states[instrument].was[oscillator::kPan]);
    (void)play(kBeat);
  }
  const auto [low, high] = std::ranges::minmax(heard);
  EXPECT_GT(high - low, 0.3F);
  EXPECT_GE(low, 0.1F);
  EXPECT_LE(high, 0.9F);
  rewind(player);
  EXPECT_EQ(play(16 * kBeat), sound);
  set_variant(player, 1);
  EXPECT_NE(play(16 * kBeat), sound);
}

TEST_F(AutomationTest, CurvesLoopAndChangeWithTheScene)
{
  ASSERT_TRUE(add_scene(song, "B").ok());
  hold(1);
  ASSERT_TRUE(add_scene(song, "C").ok());
  hold(2);
  curve(0, out, speaker::kGain, {{0, -0.4F}, {960, 0.4F}}, 960);
  curve(1, out, speaker::kGain, {{0, 0.3F}}, 480);
  start();
  const auto sound = play(4 * kBeat);
  for (const double loop : {0.0, 2.0})
  {
    EXPECT_NEAR(loud(sound, loop + 0.5), 0.3F, 0.02F);
    EXPECT_NEAR(loud(sound, loop + 1.0), 0.5F, 0.02F);
    EXPECT_NEAR(loud(sound, loop + 1.5), 0.7F, 0.02F);
  }
  (void)play(2 * kBeat);
  queue_scene(player, 1);
  const auto changing = play(6 * kBeat);
  EXPECT_NEAR(loud(changing, 1.5), 0.7F, 0.02F) << "until the bar is over";
  EXPECT_NEAR(loud(changing, 2.5), 0.8F, 0.02F);
  EXPECT_NEAR(loud(changing, 5.5), 0.8F, 0.02F);
  queue_scene(player, 2);
  (void)play(4 * kBeat);
  EXPECT_NEAR(loud(play(kBeat), 0.5), 0.5F, 0.02F) << "a scene with none is as it is set";
}

TEST_F(AutomationTest, AddsToWhatItIsSetToAndToWhatASignalHasItBe)
{
  wave(out, speaker::kGain, pitch::kSquare, 0.2F, 2.0F);
  curve(0, out, speaker::kGain, {{0, 0.1F}}, 480);
  start();
  const auto set = play(2 * kBeat);
  EXPECT_NEAR(loud(set, 0.5), 0.8F, 0.02F);
  EXPECT_NEAR(loud(set, 1.5), 0.4F, 0.02F);

  ASSERT_TRUE(set_modulation(
                song,
                {.signal = GameSignal::kDanger,
                 .element = static_cast<std::uint8_t>(out),
                 .param = speaker::kGain,
                 .from = 0.3F,
                 .to = 1.0F})
                .ok());
  start();
  const auto calm = play(2 * kBeat);
  EXPECT_NEAR(loud(calm, 0.5), 0.6F, 0.02F);
  EXPECT_NEAR(loud(calm, 1.5), 0.2F, 0.02F);
  GameSignals signals = default_game_signals();
  signals[static_cast<std::size_t>(GameSignal::kDanger)] = 1.0F;
  set_signals(player, signals);
  (void)play(6 * kBeat);
  const auto danger = play(2 * kBeat);
  EXPECT_NEAR(loud(danger, 0.5), 1.0F, 0.03F) << "and no more than it can be";
  EXPECT_NEAR(loud(danger, 1.5), 0.9F, 0.03F);
}

TEST_F(AutomationTest, ASignalTurnsACurveIntoItsSecond)
{
  // Comes up over two beats by night, and goes away over them by day
  curve(0, out, speaker::kGain, {{0, -0.4F}, {960, 0.4F}}, 960);
  ASSERT_TRUE(
    set_curve(
      song, 0, out, speaker::kGain, std::array{CurvePoint{0, 0.4F}, CurvePoint{960, -0.4F}}, 960, GameSignal::kDaylight)
      .ok());
  const auto at = [&](float daylight, float early, float late) {
    SCOPED_TRACE(daylight);
    GameSignals signals = default_game_signals();
    signals[static_cast<std::size_t>(GameSignal::kDaylight)] = daylight;
    start();
    set_signals(player, signals);
    const auto sound = play(2 * kBeat);
    EXPECT_NEAR(loud(sound, 0.5), early, 0.02F);
    EXPECT_NEAR(loud(sound, 1.5), late, 0.02F);
  };
  at(0.0F, 0.3F, 0.7F);
  at(1.0F, 0.7F, 0.3F);
  at(0.5F, 0.5F, 0.5F);
  at(0.25F, 0.4F, 0.6F);

  // From one to the other as it plays, without a click
  start();
  const float still = sharpest(play(2 * kBeat), kBeat / 4, 2 * kBeat - kBeat / 4);
  GameSignals night = default_game_signals();
  night[static_cast<std::size_t>(GameSignal::kDaylight)] = 0.0F;
  (void)play(kBeat / 2);
  set_signals(player, night);
  const auto changing = play(kBeat);
  EXPECT_LT(sharpest(changing, 0, kBeat), still + 0.01F);
  (void)play(16 * kBeat + kBeat / 2);
  const auto after = play(2 * kBeat);
  EXPECT_NEAR(loud(after, 0.5), 0.3F, 0.02F);
  EXPECT_NEAR(loud(after, 1.5), 0.7F, 0.02F);
}

TEST_F(AutomationTest, IsTheSameFromWhereverItIsPlayedAndHoweverItIsAskedFor)
{
  const std::size_t reverb = add_element(song, ElementType::kReverb);
  ASSERT_TRUE(connect(song, instrument, reverb).ok());
  ASSERT_TRUE(connect(song, reverb, out).ok());
  wave(out, speaker::kGain, pitch::kSine, 0.3F, 3.0F);
  wave(reverb, reverb::kMix, pitch::kRandom, 0.6F, 0.25F);
  curve(0, instrument, oscillator::kCutoff, {{0, -1.0F}, {700, 0.0F}}, 1000);
  start();
  const auto whole = play(8 * kBeat);
  rewind(player);
  std::vector<float> pieces(whole.size());
  for (std::size_t at = 0, n = 1; at < pieces.size() / 2; at += n, n = n % 300 + 37)
  {
    n = std::min(n, pieces.size() / 2 - at);
    render(player, std::span{pieces}.subspan(2 * at, 2 * n));
  }
  EXPECT_EQ(pieces, whole);

  const Params there = player.states[out].was;
  const float cutoff = player.states[instrument].was[oscillator::kCutoff];
  rewind(player);
  // All but the last of its blocks
  const std::size_t blocks = (8 * kBeat + kBlockSize - 1) / kBlockSize;
  skip(player, (blocks - 1) * kBlockSize);
  (void)play(1);
  EXPECT_NEAR(player.states[out].was[speaker::kGain], there[speaker::kGain], 0.005F);
  EXPECT_NEAR(player.states[instrument].was[oscillator::kCutoff], cutoff, 0.01F);
}

TEST_F(AutomationTest, JumpsWithoutAClick)
{
  start();
  const float still = sharpest(play(4 * kBeat), kBeat, 4 * kBeat);
  // As it would be if it jumped in between two samples
  const float click = 0.1F * 0.8F;
  const std::size_t reverb = add_element(song, ElementType::kReverb);
  const std::size_t delay = add_element(song, ElementType::kDelay);
  song.elements[reverb].params[reverb::kMix] = 0.5F;
  song.elements[delay].params[delay::kMix] = 0.5F;
  const auto jumps = [&](std::size_t element, std::size_t param, float amount) {
    SCOPED_TRACE(describe(song.elements[element].type).params[param].name);
    wave(element, param, pitch::kSquare, amount, 0.5F);
    start();
    const auto sound = play(4 * kBeat);
    EXPECT_LT(sharpest(sound, kBeat, 4 * kBeat), still + 0.05F * click);
    EXPECT_TRUE(remove_wave(song, element, param));
  };
  jumps(out, speaker::kGain, 0.5F);
  jumps(out, speaker::kPan, 1.0F);
  jumps(instrument, oscillator::kGain, 0.15F);
  jumps(instrument, oscillator::kPan, 1.0F);
  ASSERT_TRUE(disconnect(song, instrument, out));
  ASSERT_TRUE(connect(song, instrument, reverb).ok());
  ASSERT_TRUE(connect(song, reverb, delay).ok());
  ASSERT_TRUE(connect(song, delay, out).ok());
  jumps(reverb, reverb::kMix, 0.5F);
  jumps(reverb, reverb::kSize, 0.5F);
  jumps(delay, delay::kMix, 0.5F);
  jumps(delay, delay::kFeedback, 0.5F);

  // Nor when it is taken away while it plays
  wave(out, speaker::kGain, pitch::kSquare, 0.5F, 64.0F);
  start();
  (void)play(4 * kBeat);
  ASSERT_TRUE(remove_wave(song, out, speaker::kGain));
  EXPECT_LT(sharpest(play(kBeat), 0, kBeat), still + 0.05F * click);
  EXPECT_EQ(player.states[out].added, Params{});
  EXPECT_EQ(player.states[out].was[speaker::kGain], 0.5F);
}

TEST_F(AutomationTest, EasesIntoAJumpAndIsSoonThere)
{
  song.elements[instrument].params[oscillator::kCutoff] = 0.5F;
  wave(instrument, oscillator::kCutoff, pitch::kSquare, 0.4F, 2.0F);
  start();
  const auto now = [&] { return player.states[instrument].was[oscillator::kCutoff]; };
  (void)play(kBlockSize);
  EXPECT_FLOAT_EQ(now(), 0.9F) << "from the start, where there is nothing to jump from";
  (void)play(kBeat - 4 * kBlockSize);
  ASSERT_FLOAT_EQ(now(), 0.9F);
  float last = now();
  for (int i = 0; i < 16; ++i)
  {
    (void)play(kBlockSize);
    EXPECT_LE(now(), last);
    EXPECT_GT(now(), last - 0.5F * 0.8F);
    last = now();
  }
  EXPECT_NEAR(last, 0.1F, 0.005F);
}

TEST_F(AutomationTest, NotesGoByWhatThereIsAsTheyBegin)
{
  const std::size_t steps = add_element(song, ElementType::kSequencer);
  song.elements[steps].params[sequencer::kRate] = 1.0F;
  song.elements[steps].params[sequencer::kVelocity] = 0.5F;
  song.parts[0][steps].pattern.steps.fill(1);
  wave(steps, sequencer::kVelocity, pitch::kSquare, 0.25F, 2.0F);
  // A whole number: it goes up by one halfway through
  curve(0, steps, sequencer::kOctave, {{0, 0.0F}, {960, 1.0F}}, 1920);
  start();
  std::vector<std::pair<int, int>> heard;
  for (std::size_t i = 0; i < 8 * kBeat / kBlockSize; ++i)
  {
    (void)play(kBlockSize);
    const Signal& s = player.signals[steps];
    for (const Onset& n : std::span{s.notes}.first(s.note_count))
    {
      heard.emplace_back(n.pitch, n.velocity);
    }
  }
  const int low = degree_to_pitch(0, 3, song.key);
  const std::vector<std::pair<int, int>> bar{{low, 95}, {low + 12, 32}, {low + 12, 95}, {low + 12, 32}};
  ASSERT_EQ(heard.size(), 8U);
  for (std::size_t i = 0; i < heard.size(); ++i)
  {
    EXPECT_EQ(heard[i], bar[i % 4]) << "note " << i;
  }
}

TEST_F(AutomationTest, AOneShotFadesOutAndStaysOut)
{
  song.one_shot = true;
  song.length = 960;
  ASSERT_TRUE(set_notes(song, 0, roll, std::array{Note{.length = 960, .pitch = 81, .velocity = 127}}, 960).ok());
  song.elements[instrument].params[oscillator::kRelease] = 1.0F;
  curve(0, out, speaker::kGain, {{0, 0.0F}, {480, 0.5F}, {960, -0.5F}}, 960);
  start();
  std::vector<float> sound(2 * 8 * kBeat);
  const std::size_t frames = render_one_shot(player, 0, sound);
  EXPECT_TRUE(finished(player));
  EXPECT_NEAR(loud(sound, 1.0), 1.0F, 0.03F);
  EXPECT_NEAR(loud(sound, 1.5), 0.5F, 0.02F);
  EXPECT_LE(frames, 2 * kBeat + kSecond / 50) << "its release is not heard, as the curve does not begin again";
  std::vector<float> again(sound.size());
  EXPECT_EQ(render_one_shot(player, 0, again), frames);
  EXPECT_EQ(sound, again);
}
