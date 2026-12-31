/**
 * @copyright 2026-present Brian Cairl
 *
 * @file dynamics_test.cpp
 *
 * What a game's signals do to a song, and the elements that write notes by themselves
 */

// C++ Standard Library
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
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

struct Heard
{
  /// In sixteenths of a beat
  std::int64_t at = 0;
  int pitch = 0;
  int velocity = 0;
  /// In beats
  double length = 0.0;

  friend bool operator==(const Heard&, const Heard&) = default;
};

struct DynamicsTest : testing::Test
{
  void SetUp() override { ASSERT_TRUE(create(song, memory.arena, 64).ok()); }
  void TearDown() override { close(player); }

  void start()
  {
    close(player);
    const Status s = open(player, song, nullptr, memory.arena);
    ASSERT_TRUE(s.ok()) << s.message();
  }

  std::vector<float> play(std::size_t frames)
  {
    std::vector<float> out(2 * frames);
    render(player, out);
    return out;
  }

  /// Plays on for some beats, and gives the notes that an element puts out
  std::vector<Heard> listen(std::size_t element, double for_beats)
  {
    const double per_beat = 60.0 * kSecond / static_cast<double>(song.bpm);
    std::vector<Heard> out;
    std::array<float, 2 * kBlockSize> block = {};
    for (const double end = beats(player) + for_beats; beats(player) < end;)
    {
      const double from = beats(player);
      render(player, block);
      const Signal& signal = player.signals[element];
      for (const Onset& n : std::span{signal.notes}.first(signal.note_count))
      {
        out.push_back({std::llround(16.0 * (from + n.offset / per_beat)), n.pitch, n.velocity, n.duration / per_beat});
      }
    }
    return out;
  }

  void tell(GameSignal signal, float value)
  {
    signals[static_cast<std::size_t>(signal)] = value;
    set_signals(player, signals);
  }

  /// An oscillator that drones, of a plain sine
  void make_drone()
  {
    instrument = add_element(song, ElementType::kOscillator);
    song.elements[instrument].params[oscillator::kShape] = 0.0F;
    song.elements[instrument].params[oscillator::kDetune] = 0.0F;
    speaker = wire_to_speaker(song, instrument);
  }

  Memory memory;
  Song song;
  Player player;
  GameSignals signals = default_game_signals();
  std::size_t instrument = 0;
  std::size_t speaker = 0;
};

[[nodiscard]] std::vector<std::int64_t> times(const std::vector<Heard>& notes)
{
  std::vector<std::int64_t> out;
  std::ranges::transform(notes, std::back_inserter(out), &Heard::at);
  return out;
}

[[nodiscard]] std::vector<int> pitches(const std::vector<Heard>& notes)
{
  std::vector<int> out;
  std::ranges::transform(notes, std::back_inserter(out), &Heard::pitch);
  return out;
}
}  // namespace

TEST(GameSignals, AreFoundByName)
{
  for (std::size_t i = 0; i < kGameSignalCount; ++i)
  {
    EXPECT_EQ(find_game_signal(kGameSignals[i].name), static_cast<GameSignal>(i));
  }
  EXPECT_EQ(find_game_signal("Rain"), GameSignal::_kN);
  EXPECT_EQ(default_game_signals()[static_cast<std::size_t>(GameSignal::kDaylight)], 1.0F);
}

TEST_F(DynamicsTest, SignalsDriveParameters)
{
  make_drone();
  ASSERT_TRUE(set_modulation(
                song,
                {.signal = GameSignal::kRain,
                 .element = static_cast<std::uint8_t>(speaker),
                 .param = speaker::kGain,
                 .from = 0.0F,
                 .to = 0.5F})
                .ok());
  start();
  EXPECT_EQ(peak(play(kSecond), 0, kSecond), 0.0F);
  tell(GameSignal::kRain, 1.0F);
  const auto rising = play(3 * kSecond);
  EXPECT_LT(peak(rising, 0, 1000), 0.02F) << "it does not jump";
  float before = 0.0F;
  for (std::size_t at = 0; at < 2 * kSecond; at += kSecond / 4)
  {
    const float now = peak(rising, at, at + kSecond / 4);
    EXPECT_GE(now, before - 1e-3F);
    before = now;
  }
  const float full = peak(rising, 2 * kSecond, 3 * kSecond);

  // As loud as with the parameter itself at that
  song.modulation_count = 0;
  song.elements[speaker].params[speaker::kGain] = 0.5F;
  start();
  EXPECT_NEAR(peak(play(3 * kSecond), 2 * kSecond, 3 * kSecond), full, 1e-3F);
}

TEST_F(DynamicsTest, WhatIsSaidBeforeItPlaysIsSoAtOnce)
{
  make_drone();
  ASSERT_TRUE(
    set_modulation(
      song, {.element = static_cast<std::uint8_t>(speaker), .param = speaker::kGain, .from = 1.0F, .to = 0.0F})
      .ok());
  start();
  tell(GameSignal::kRain, 1.0F);
  EXPECT_EQ(peak(play(kSecond), 0, kSecond), 0.0F);
  skip(player, kSecond);
  tell(GameSignal::kRain, 0.0F);
  play(1);
  EXPECT_EQ(player.now[static_cast<std::size_t>(GameSignal::kRain)], 0.0F) << "nor after it could not be heard";
}

TEST_F(DynamicsTest, SignalsAreKeptWithinTheirRange)
{
  make_drone();
  start();
  tell(GameSignal::kWind, 7.0F);
  tell(GameSignal::kCold, -1.0F);
  tell(GameSignal::kDanger, std::numeric_limits<float>::quiet_NaN());
  play(100);
  EXPECT_EQ(player.now[static_cast<std::size_t>(GameSignal::kWind)], 1.0F);
  EXPECT_EQ(player.now[static_cast<std::size_t>(GameSignal::kCold)], 0.0F);
  EXPECT_EQ(player.now[static_cast<std::size_t>(GameSignal::kDanger)], 0.0F);
}

TEST_F(DynamicsTest, WholeParametersStayWhole)
{
  const std::size_t rhythm = add_element(song, ElementType::kEuclidean);
  song.elements[rhythm].params[euclidean::kRate] = 1.0F;
  song.elements[rhythm].params[euclidean::kSteps] = 4.0F;
  ASSERT_TRUE(set_modulation(
                song,
                {.signal = GameSignal::kDanger,
                 .element = static_cast<std::uint8_t>(rhythm),
                 .param = euclidean::kHits,
                 .from = 0.0F,
                 .to = 4.0F})
                .ok());
  start();
  EXPECT_TRUE(listen(rhythm, 8).empty());
  tell(GameSignal::kDanger, 0.6F);
  listen(rhythm, 8);
  EXPECT_EQ(listen(rhythm, 8).size(), 4U) << "2.4 of 4, over two rounds";
}

TEST_F(DynamicsTest, OnlyWhatCanBeDrivenIs)
{
  const std::size_t echo = add_element(song, ElementType::kDelay);
  const auto e = static_cast<std::uint8_t>(echo);
  EXPECT_FALSE(set_modulation(song, {.element = e, .param = delay::kBeats, .from = 1.0F, .to = 2.0F}).ok());
  EXPECT_FALSE(set_modulation(song, {.element = e, .param = delay::kMix, .from = 0.0F, .to = 1.5F}).ok());
  EXPECT_FALSE(set_modulation(song, {.element = e, .param = 3}).ok());
  EXPECT_FALSE(set_modulation(song, {.element = 1, .param = 0}).ok());
  EXPECT_FALSE(
    set_modulation(song, {.element = e, .param = delay::kMix, .to = std::numeric_limits<float>::quiet_NaN()}).ok());
  EXPECT_EQ(song.modulation_count, 0U);

  ASSERT_TRUE(set_modulation(song, {.element = e, .param = delay::kMix}).ok());
  ASSERT_TRUE(set_modulation(song, {.element = e, .param = delay::kFeedback, .to = 0.5F}).ok());
  ASSERT_TRUE(set_modulation(song, {.signal = GameSignal::kCold, .element = e, .param = delay::kMix}).ok());
  EXPECT_EQ(song.modulation_count, 2U) << "one for each parameter";
  EXPECT_EQ(find_modulation(song, echo, delay::kMix)->signal, GameSignal::kCold);
  EXPECT_TRUE(remove_modulation(song, echo, delay::kMix));
  EXPECT_FALSE(remove_modulation(song, echo, delay::kMix));
  EXPECT_EQ(song.modulations[0].param, delay::kFeedback);
}

TEST_F(DynamicsTest, ModulationsAndRulesFollowWhatTheyAreFor)
{
  const std::size_t a = add_element(song, ElementType::kDelay);
  const std::size_t b = add_element(song, ElementType::kDelay);
  const std::size_t c = add_element(song, ElementType::kDelay);
  for (const std::size_t e : {a, b, c})
  {
    ASSERT_TRUE(set_modulation(song, {.element = static_cast<std::uint8_t>(e), .param = delay::kMix}).ok());
  }
  ASSERT_TRUE(
    set_modulation(song, {.element = static_cast<std::uint8_t>(b), .param = delay::kFeedback, .to = 0.1F}).ok());
  remove_element(song, b);
  ASSERT_EQ(song.modulation_count, 2U);
  EXPECT_EQ(song.modulations[0].element, 0);
  EXPECT_EQ(song.modulations[1].element, 1);

  ASSERT_TRUE(add_scene(song, "B").ok());
  ASSERT_TRUE(add_scene(song, "C").ok());
  EXPECT_FALSE(add_scene_rule(song, {.scene = 3}).ok());
  EXPECT_FALSE(add_scene_rule(song, {.scene = 1, .to = 1.5F}).ok());
  for (const std::uint8_t s : {1, 2, 0})
  {
    ASSERT_TRUE(add_scene_rule(song, {.scene = s}).ok());
  }
  remove_scene(song, 1);
  ASSERT_EQ(song.scene_rule_count, 2U);
  EXPECT_EQ(song.scene_rules[0].scene, 1) << "C, which has moved up";
  EXPECT_EQ(song.scene_rules[1].scene, 0);
  remove_scene_rule(song, 0);
  EXPECT_EQ(song.scene_rules[0].scene, 0);
}

TEST_F(DynamicsTest, RulesChooseTheSceneAtTheBar)
{
  make_drone();
  ASSERT_TRUE(add_scene(song, "CALM").ok());
  ASSERT_TRUE(add_scene(song, "FIGHT").ok());
  ASSERT_TRUE(add_scene_rule(song, {.signal = GameSignal::kDanger, .scene = 2, .from = 0.5F, .to = 1.0F}).ok());
  ASSERT_TRUE(add_scene_rule(song, {.signal = GameSignal::kDanger, .scene = 1, .from = 0.0F, .to = 0.1F}).ok());
  start();
  play(100);
  EXPECT_EQ(player.scene, 1U) << "from the start";
  tell(GameSignal::kDanger, 0.8F);
  EXPECT_EQ(next_scene(player), 2U);
  play(kSecond);
  EXPECT_EQ(player.scene, 1U) << "a bar takes two seconds";
  play(kSecond);
  EXPECT_EQ(player.scene, 2U);

  // Just outside, it stays. It would not have begun there.
  tell(GameSignal::kDanger, 0.48F);
  play(2 * kSecond);
  EXPECT_EQ(player.scene, 2U);
  tell(GameSignal::kDanger, 0.3F);
  play(2 * kSecond);
  EXPECT_EQ(player.scene, 0U) << "neither holds";
  tell(GameSignal::kDanger, 0.48F);
  play(2 * kSecond);
  EXPECT_EQ(player.scene, 0U);

  // It is also looked at while it cannot be heard
  tell(GameSignal::kDanger, 1.0F);
  skip(player, 2 * kSecond);
  EXPECT_EQ(player.scene, 2U);

  // A rule comes before what is queued, unless they are not to be followed
  queue_scene(player, 1);
  play(2 * kSecond);
  EXPECT_EQ(player.scene, 2U);
  player.follow_rules = false;
  play(2 * kSecond);
  EXPECT_EQ(player.scene, 1U);
}

TEST(SceneRules, MayGoRoundTheYear)
{
  const SceneRule autumn_and_winter{.signal = GameSignal::kSeason, .from = 0.75F, .to = 0.25F};
  EXPECT_TRUE(holds(autumn_and_winter, 0.9F));
  EXPECT_TRUE(holds(autumn_and_winter, 0.0F));
  EXPECT_FALSE(holds(autumn_and_winter, 0.5F));
  EXPECT_FALSE(holds(autumn_and_winter, 0.27F));
  EXPECT_TRUE(holds(autumn_and_winter, 0.27F, 0.03F));
}

TEST_F(DynamicsTest, WhatWritesNotesNeedsASeedOfItsOwn)
{
  const std::size_t a = add_element(song, ElementType::kRandomWalk);
  const std::size_t b = add_element(song, ElementType::kRandomWalk);
  start();
  const auto one = listen(a, 64);
  rewind(player);
  const auto other = listen(b, 64);
  EXPECT_NE(one, other);
  rewind(player);
  EXPECT_EQ(listen(a, 64), one) << "and is the same each time";
  song.seed = 2;
  rewind(player);
  EXPECT_NE(listen(a, 64), one);
}

TEST_F(DynamicsTest, ARandomWalkStaysInKeyAndInRange)
{
  const std::size_t walk = add_element(song, ElementType::kRandomWalk);
  Params& p = song.elements[walk].params;
  song.key = {2, Scale::kDorian};
  p[random_walk::kBeats] = 0.5F;
  p[random_walk::kRange] = 9.0F;
  p[random_walk::kLeap] = 3.0F;
  p[random_walk::kChance] = 1.0F;
  start();
  const auto notes = listen(walk, 255.9);
  EXPECT_EQ(notes.size(), 512U);
  std::vector<int> scale;
  for (int d = 0; d <= 9; ++d)
  {
    scale.push_back(degree_to_pitch(d, 4, song.key));
  }
  std::set<int> heard;
  for (std::size_t i = 0; i < notes.size(); ++i)
  {
    const auto at = std::ranges::find(scale, notes[i].pitch) - scale.begin();
    ASSERT_LT(at, 10) << notes[i].pitch;
    heard.insert(notes[i].pitch);
    if (i > 0)
    {
      const auto before = std::ranges::find(scale, notes[i - 1].pitch) - scale.begin();
      EXPECT_LE(std::abs(at - before), 3);
    }
  }
  EXPECT_EQ(heard.size(), 10U) << "it gets everywhere";

  p[random_walk::kChance] = 0.5F;
  rewind(player);
  const auto fewer = listen(walk, 255.9);
  EXPECT_NEAR(static_cast<double>(fewer.size()), 256.0, 48.0);
  for (const Heard& n : fewer)
  {
    EXPECT_EQ(n, notes[static_cast<std::size_t>(n.at / 8)]) << "the same walk, with some of it left out";
  }
}

TEST_F(DynamicsTest, ARandomWalkRepeats)
{
  const std::size_t walk = add_element(song, ElementType::kRandomWalk);
  song.elements[walk].params[random_walk::kRepeat] = 8.0F;
  song.elements[walk].params[random_walk::kSeed] = 5.0F;
  start();
  const auto all = pitches(listen(walk, 15.9));
  ASSERT_GE(all.size(), 4U);
  ASSERT_EQ(all.size() % 2, 0U);
  const auto half = static_cast<std::ptrdiff_t>(all.size() / 2);
  EXPECT_TRUE(std::equal(all.begin(), all.begin() + half, all.begin() + half));
}

TEST_F(DynamicsTest, NotesAreTheSameFromWhereverItIsPlayed)
{
  const std::size_t walk = add_element(song, ElementType::kRandomWalk);
  const std::size_t drone = add_element(song, ElementType::kDrone);
  const std::size_t arp = add_element(song, ElementType::kArpeggiator);
  song.elements[drone].params[drone::kDrift] = 6.0F;
  song.elements[drone].params[drone::kBeats] = 4.0F;
  song.elements[arp].params[arpeggiator::kOrder] = arpeggiator::kRandom;
  ASSERT_TRUE(connect(song, drone, arp).ok());
  for (const std::size_t e : {walk, drone, arp})
  {
    start();
    listen(e, 40);
    const auto on = listen(e, 24);
    rewind(player);
    // To the block that begins with the fortieth beat, or right after
    skip(player, static_cast<std::size_t>(std::ceil(40.0 * 22050.0 / kBlockSize)) * kBlockSize);
    const auto from_there = listen(e, 24);
    EXPECT_FALSE(on.empty());
    // A drone that began before it is not heard until the next, and an arpeggio neither
    const auto later = [](std::vector<Heard> notes) {
      std::erase_if(notes, [](const Heard& n) { return n.at < 16 * 44 or n.at >= 16 * 60; });
      return notes;
    };
    EXPECT_EQ(later(on), later(from_there));
  }
}

TEST_F(DynamicsTest, HitsAreSpreadEvenly)
{
  const std::size_t rhythm = add_element(song, ElementType::kEuclidean);
  Params& p = song.elements[rhythm].params;
  p[euclidean::kRate] = 1.0F;
  const auto played = [&](int hits, int steps, int turn) {
    p[euclidean::kHits] = static_cast<float>(hits);
    p[euclidean::kSteps] = static_cast<float>(steps);
    p[euclidean::kTurn] = static_cast<float>(turn);
    rewind(player);
    std::vector<std::int64_t> at = times(listen(rhythm, steps - 0.01));
    std::ranges::for_each(at, [](std::int64_t& t) { t /= 16; });
    return at;
  };
  start();
  EXPECT_EQ(played(4, 16, 0), (std::vector<std::int64_t>{0, 4, 8, 12}));
  EXPECT_EQ(played(3, 8, 0), (std::vector<std::int64_t>{0, 3, 6}));
  EXPECT_EQ(played(3, 8, 3), (std::vector<std::int64_t>{0, 3, 5}));
  EXPECT_EQ(played(5, 8, 0).size(), 5U);
  EXPECT_EQ(played(0, 8, 0).size(), 0U);
  EXPECT_EQ(played(32, 8, 0).size(), 8U) << "no more than there are steps";
}

TEST_F(DynamicsTest, ADroneIsHeldUntilTheNext)
{
  const std::size_t drone = add_element(song, ElementType::kDrone);
  Params& p = song.elements[drone].params;
  song.key = {0, Scale::kMajor};
  p[drone::kBeats] = 4.0F;
  p[drone::kVoices] = 3.0F;
  p[drone::kSpread] = 2.0F;
  start();
  const auto notes = listen(drone, 7.9);
  ASSERT_EQ(notes.size(), 6U);
  EXPECT_EQ(pitches(notes), (std::vector<int>{36, 40, 43, 36, 40, 43}));
  EXPECT_EQ(notes[3].at, 64);
  EXPECT_NEAR(notes[0].length, 4.0, 0.01);
}

TEST_F(DynamicsTest, AnArpeggioGoesThroughWhatIsHeld)
{
  const std::size_t roll = add_element(song, ElementType::kPianoRoll);
  const std::size_t arp = add_element(song, ElementType::kArpeggiator);
  ASSERT_TRUE(connect(song, roll, arp).ok());
  // Not in order, and the second chord as the first is let go, after three steps
  const std::array notes{
    Note{.start = 0, .length = 720, .pitch = 67},
    Note{.start = 0, .length = 720, .pitch = 60},
    Note{.start = 0, .length = 720, .pitch = 64, .velocity = 50},
    Note{.start = 720, .length = 480, .pitch = 62},
    Note{.start = 720, .length = 480, .pitch = 65}};
  ASSERT_TRUE(set_notes(song, 0, roll, notes, 1920).ok());
  Params& p = song.elements[arp].params;
  start();
  const auto played = listen(arp, 3.9);
  EXPECT_EQ(pitches(played), (std::vector<int>{60, 64, 67, 62, 65}));
  EXPECT_EQ(times(played), (std::vector<std::int64_t>{0, 8, 16, 24, 32}));
  EXPECT_EQ(played[1].velocity, 50);

  p[arpeggiator::kOrder] = arpeggiator::kDown;
  rewind(player);
  EXPECT_EQ(pitches(listen(arp, 3.9)), (std::vector<int>{67, 64, 60, 65, 62}));

  p[arpeggiator::kOrder] = arpeggiator::kUpAndDown;
  p[arpeggiator::kRate] = 4.0F;
  rewind(player);
  EXPECT_EQ(pitches(listen(arp, 1.45)), (std::vector<int>{60, 64, 67, 64, 60, 64}));

  p[arpeggiator::kOrder] = arpeggiator::kUp;
  p[arpeggiator::kOctaves] = 2.0F;
  rewind(player);
  EXPECT_EQ(pitches(listen(arp, 1.45)), (std::vector<int>{60, 64, 67, 72, 76, 79}));

  song.parts[0][arp].muted = true;
  rewind(player);
  EXPECT_TRUE(listen(arp, 4).empty());
}

TEST_F(DynamicsTest, AnArpeggioOfNothingIsSilent)
{
  const std::size_t arp = add_element(song, ElementType::kArpeggiator);
  start();
  EXPECT_TRUE(listen(arp, 8).empty());
}

TEST_F(DynamicsTest, EachVariantOfAOneShotHasNotesOfItsOwn)
{
  const std::size_t walk = add_element(song, ElementType::kRandomWalk);
  song.elements[walk].params[random_walk::kBeats] = 0.25F;
  song.elements[walk].params[random_walk::kChance] = 1.0F;
  song.one_shot = true;
  song.length = 8 * kTicksPerBeat;
  song.variants = 2;
  start();
  const auto first = listen(walk, 8);
  set_variant(player, 1);
  EXPECT_NE(listen(walk, 8), first);
  set_variant(player, 0);
  EXPECT_EQ(listen(walk, 8), first);
}

TEST_F(DynamicsTest, SoundsTheSameHoweverItIsAskedFor)
{
  const std::size_t walk = add_element(song, ElementType::kRandomWalk);
  const std::size_t drone = add_element(song, ElementType::kDrone);
  const std::size_t arp = add_element(song, ElementType::kArpeggiator);
  instrument = add_element(song, ElementType::kOscillator);
  song.elements[walk].params[random_walk::kBeats] = 0.25F;
  ASSERT_TRUE(connect(song, walk, instrument).ok());
  ASSERT_TRUE(connect(song, drone, arp).ok());
  ASSERT_TRUE(connect(song, arp, instrument).ok());
  wire_to_speaker(song, instrument);
  ASSERT_TRUE(
    set_modulation(song, {.element = static_cast<std::uint8_t>(instrument), .param = oscillator::kCutoff}).ok());
  start();
  tell(GameSignal::kRain, 0.7F);
  const auto whole = play(2 * kSecond);
  rewind(player);
  std::vector<float> pieces(whole.size());
  for (std::size_t at = 0, n = 2; at < pieces.size(); at += n)
  {
    n = std::min(pieces.size() - at, n * 5 % 1398 + 2);
    render(player, std::span{pieces}.subspan(at, n));
  }
  EXPECT_EQ(whole, pieces);
  EXPECT_GT(peak(whole, 0, 2 * kSecond), 0.05F);
}
