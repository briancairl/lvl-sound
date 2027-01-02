/**
 * @copyright 2026-present Brian Cairl
 *
 * @file song_test.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <array>
#include <limits>
#include <tuple>
#include <utility>
#include <vector>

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

namespace
{
/// The curves have to be in order and span the table of points, whatever was done to them
void expect_curves_packed(const Song& song)
{
  std::size_t next = 0;
  for (std::size_t i = 0; i < song.curve_count; ++i)
  {
    const ParamCurve& c = song.curves[i];
    ASSERT_EQ(c.first, next);
    ASSERT_GT(c.count, 0U);
    next += c.count;
    ASSERT_LT(c.scene, song.scene_count);
    ASSERT_LT(c.element, song.element_count);
    if (i > 0)
    {
      const ParamCurve& last = song.curves[i - 1];
      const auto key = [](const ParamCurve& k) { return std::tuple(k.scene, k.element, k.param, k.second); };
      ASSERT_LT(key(last), key(c));
    }
    ASSERT_TRUE(!c.second or find_curve(song, c.scene, c.element, c.param) != nullptr);
  }
  EXPECT_EQ(next, song.curve_point_count);
}

/// What the first point of a curve is, and how many there are
std::pair<float, std::size_t> curve(const Song& song, std::size_t scene, std::size_t element, std::size_t param)
{
  const ParamCurve* const c = find_curve(song, scene, element, param);
  return c == nullptr ? std::pair{-99.0F, std::size_t{0}}
                      : std::pair{points_of(song, *c)[0].value, std::size_t{c->count}};
}
}  // namespace

TEST_F(SongTest, CurvesStayPackedAndGoWithTheirElementsAndScenes)
{
  const std::size_t a = add_element(song, ElementType::kOscillator);
  const std::size_t b = add_element(song, ElementType::kSpeaker);
  const std::size_t c = add_element(song, ElementType::kReverb);
  ASSERT_TRUE(add_scene(song, "B").ok());
  const auto add = [&](std::size_t scene, std::size_t element, std::size_t param, float value, std::size_t count) {
    std::vector<CurvePoint> points(count, CurvePoint{.value = value});
    const Status s = set_curve(song, scene, element, param, points, 480);
    ASSERT_TRUE(s.ok()) << s.message();
    expect_curves_packed(song);
  };
  add(1, c, reverb::kMix, 0.1F, 3);
  add(0, b, speaker::kGain, 0.2F, 2);
  add(1, a, oscillator::kGain, 0.3F, 1);
  add(0, c, reverb::kSize, 0.4F, 4);
  add(0, b, speaker::kPan, 0.5F, 5);
  // Longer, then shorter than what it replaces
  add(0, b, speaker::kGain, 0.6F, 7);
  add(0, c, reverb::kSize, 0.7F, 1);
  EXPECT_EQ(song.curve_count, 5U);
  EXPECT_EQ(curve(song, 1, c, reverb::kMix), std::pair(0.1F, std::size_t{3}));
  EXPECT_EQ(curve(song, 0, b, speaker::kGain), std::pair(0.6F, std::size_t{7}));
  EXPECT_EQ(curve(song, 0, b, speaker::kPan), std::pair(0.5F, std::size_t{5}));
  EXPECT_EQ(curve(song, 0, c, reverb::kSize), std::pair(0.7F, std::size_t{1}));

  // A scene like another has the same curves, of its own
  ASSERT_TRUE(add_scene(song, "C", std::array<std::size_t, 1>{0}.data()).ok());
  expect_curves_packed(song);
  EXPECT_EQ(song.curve_count, 8U);
  EXPECT_EQ(curve(song, 2, b, speaker::kGain), std::pair(0.6F, std::size_t{7}));
  EXPECT_TRUE(remove_curve(song, 0, b, speaker::kGain));
  EXPECT_FALSE(remove_curve(song, 0, b, speaker::kGain));
  expect_curves_packed(song);
  EXPECT_EQ(curve(song, 2, b, speaker::kGain), std::pair(0.6F, std::size_t{7}));

  ASSERT_TRUE(set_wave(song, {.element = static_cast<std::uint8_t>(a), .param = oscillator::kGain}).ok());
  ASSERT_TRUE(set_wave(song, {.element = static_cast<std::uint8_t>(c), .param = reverb::kMix, .amount = 0.5F}).ok());
  remove_element(song, a);
  expect_curves_packed(song);
  EXPECT_EQ(song.wave_count, 1U);
  ASSERT_NE(find_wave(song, c - 1, reverb::kMix), nullptr);
  EXPECT_EQ(find_wave(song, c - 1, reverb::kMix)->amount, 0.5F);
  EXPECT_EQ(curve(song, 1, c - 1, reverb::kMix), std::pair(0.1F, std::size_t{3}));
  EXPECT_EQ(curve(song, 2, b - 1, speaker::kPan), std::pair(0.5F, std::size_t{5}));

  remove_scene(song, 0);
  expect_curves_packed(song);
  EXPECT_EQ(curve(song, 0, c - 1, reverb::kMix), std::pair(0.1F, std::size_t{3}));
  EXPECT_EQ(curve(song, 1, b - 1, speaker::kGain), std::pair(0.6F, std::size_t{7}));
  EXPECT_EQ(song.curve_count, 4U);

  Song other;
  ASSERT_TRUE(create(other, memory.arena, 16).ok());
  ASSERT_TRUE(copy(song, other).ok());
  clear(song);
  EXPECT_EQ(song.curve_count, 0U);
  EXPECT_EQ(curve(other, 1, b - 1, speaker::kGain), std::pair(0.6F, std::size_t{7}));
}

TEST_F(SongTest, ASecondCurveGoesWithTheFirst)
{
  (void)add_element(song, ElementType::kOscillator);
  const std::size_t e = add_element(song, ElementType::kSpeaker);
  const auto low = std::array{CurvePoint{0, -0.4F}, CurvePoint{100, 0.0F}};
  const auto high = std::array{CurvePoint{0, 0.4F}};
  EXPECT_FALSE(set_curve(song, 0, e, speaker::kGain, high, 480, GameSignal::kRain).ok()) << "of what?";
  EXPECT_FALSE(set_curve_signal(song, 0, e, speaker::kGain, GameSignal::kRain));
  ASSERT_TRUE(set_curve(song, 0, e, speaker::kGain, low, 200).ok());
  ASSERT_TRUE(set_curve(song, 0, e, speaker::kPan, high, 200).ok());
  ASSERT_TRUE(set_curve(song, 0, e, speaker::kGain, high, 480, GameSignal::kRain).ok());
  EXPECT_EQ(song.curve_count, 3U);
  expect_curves_packed(song);

  // As far from the one to the other as the signal is
  const ParamCurve* first = find_curve(song, 0, e, speaker::kGain);
  GameSignals signals = default_game_signals();
  const auto at = [&](float rain, double tick) {
    signals[static_cast<std::size_t>(GameSignal::kRain)] = rain;
    return curve_at(song, *first, tick, signals);
  };
  EXPECT_FLOAT_EQ(at(0.0F, 50), -0.2F);
  EXPECT_FLOAT_EQ(at(1.0F, 50), 0.4F);
  EXPECT_FLOAT_EQ(at(0.5F, 50), 0.1F);
  EXPECT_FLOAT_EQ(at(0.25F, 250), -0.05F) << "each goes by its own length";
  EXPECT_TRUE(set_curve_signal(song, 0, e, speaker::kGain, GameSignal::kWind));
  EXPECT_FLOAT_EQ(at(1.0F, 50), -0.2F) << "another signal has it now";
  EXPECT_FLOAT_EQ(curve_at(song, *find_curve(song, 0, e, speaker::kPan), 50, signals), 0.4F);

  // A first that is replaced keeps its second
  ASSERT_TRUE(set_curve(song, 0, e, speaker::kGain, high, 480).ok());
  ASSERT_NE(find_curve(song, 0, e, speaker::kGain, true), nullptr);
  ASSERT_TRUE(set_curve(song, 0, e, speaker::kGain, low, 480, GameSignal::kCold).ok());
  EXPECT_EQ(find_curve(song, 0, e, speaker::kGain, true)->signal, GameSignal::kCold);
  EXPECT_EQ(song.curve_count, 3U);
  expect_curves_packed(song);

  const std::size_t like = 0;
  ASSERT_TRUE(add_scene(song, "B", &like).ok());
  EXPECT_EQ(song.curve_count, 6U);
  expect_curves_packed(song);
  EXPECT_TRUE(remove_curve(song, 0, e, speaker::kGain, true));
  EXPECT_FALSE(remove_curve(song, 0, e, speaker::kGain, true));
  ASSERT_NE(find_curve(song, 0, e, speaker::kGain), nullptr);
  EXPECT_TRUE(remove_curve(song, 1, e, speaker::kGain)) << "and the second with it";
  EXPECT_EQ(song.curve_count, 3U);
  expect_curves_packed(song);
  remove_element(song, 0);
  EXPECT_EQ(song.curve_count, 3U);
  expect_curves_packed(song);
}

TEST_F(SongTest, CurvesPutTheirPointsInOrderAndGoInLines)
{
  const std::size_t e = add_element(song, ElementType::kSpeaker);
  const auto points =
    std::array{CurvePoint{300, 0.5F}, CurvePoint{100, 0.0F}, CurvePoint{200, 1.0F}, CurvePoint{200, -1.0F}};
  ASSERT_TRUE(set_curve(song, 0, e, speaker::kGain, points, 400).ok());
  const ParamCurve& c = *find_curve(song, 0, e, speaker::kGain);
  const auto expected =
    std::array{CurvePoint{100, 0.0F}, CurvePoint{200, 1.0F}, CurvePoint{200, -1.0F}, CurvePoint{300, 0.5F}};
  EXPECT_TRUE(std::ranges::equal(points_of(song, c), expected));
  for (const double loop : {0.0, 400.0, 4000.0})
  {
    EXPECT_FLOAT_EQ(curve_at(song, c, loop), 0.0F);
    EXPECT_FLOAT_EQ(curve_at(song, c, loop + 150), 0.5F);
    EXPECT_FLOAT_EQ(curve_at(song, c, loop + 199.5), 0.995F);
    EXPECT_FLOAT_EQ(curve_at(song, c, loop + 200), -1.0F);
    EXPECT_FLOAT_EQ(curve_at(song, c, loop + 250), -0.25F);
    EXPECT_FLOAT_EQ(curve_at(song, c, loop + 399.9), 0.5F);
  }
  // One that ends stays at its end
  song.one_shot = true;
  song.length = 400;
  EXPECT_FLOAT_EQ(curve_at(song, c, 100), 0.0F);
  EXPECT_FLOAT_EQ(curve_at(song, c, 400), 0.5F);
  EXPECT_FLOAT_EQ(curve_at(song, c, 550), 0.5F);
  song.length = 550;
  EXPECT_FLOAT_EQ(curve_at(song, c, 9999), 0.5F) << "a loop and a part of one in";
}

TEST_F(SongTest, RefusesWavesAndCurvesThatCannotBe)
{
  const auto osc = static_cast<std::uint8_t>(add_element(song, ElementType::kOscillator));
  const auto nan = std::numeric_limits<float>::quiet_NaN();
  const ParamWave good{.element = osc, .param = oscillator::kPan, .amount = 2.0F};
  const auto refused = [&](auto change) {
    ParamWave w = good;
    change(w);
    EXPECT_FALSE(set_wave(song, w).ok());
    EXPECT_EQ(song.wave_count, 0U);
  };
  refused([](ParamWave& w) { w.element = 1; });
  refused([](ParamWave& w) { w.param = 11; });
  refused([](ParamWave& w) { w.param = oscillator::kShape; });
  refused([](ParamWave& w) { w.amount = 2.1F; });
  refused([&](ParamWave& w) { w.amount = nan; });
  refused([](ParamWave& w) { w.beats = 0.0F; });
  refused([&](ParamWave& w) { w.beats = nan; });
  refused([](ParamWave& w) { w.beats = 257.0F; });
  ASSERT_TRUE(set_wave(song, good).ok());
  ParamWave other = good;
  other.shape = pitch::kFall;
  ASSERT_TRUE(set_wave(song, other).ok()) << "in place of the first";
  EXPECT_EQ(song.wave_count, 1U);
  EXPECT_EQ(*find_wave(song, osc, oscillator::kPan), other);
  EXPECT_TRUE(remove_wave(song, osc, oscillator::kPan));
  EXPECT_FALSE(remove_wave(song, osc, oscillator::kPan));

  const auto one = std::array{CurvePoint{0, 1.0F}};
  ASSERT_TRUE(set_curve(song, 0, osc, oscillator::kPan, one, 480).ok());
  const auto curve_refused =
    [&](std::size_t e, std::size_t p, std::span<const CurvePoint> points, std::int32_t length) {
      EXPECT_FALSE(set_curve(song, 0, e, p, points, length).ok());
      EXPECT_EQ(curve(song, 0, osc, oscillator::kPan), std::pair(1.0F, std::size_t{1}));
      expect_curves_packed(song);
    };
  curve_refused(1, 0, one, 480);
  curve_refused(osc, 11, one, 480);
  curve_refused(osc, oscillator::kShape, one, 480);
  curve_refused(osc, oscillator::kPan, {}, 480);
  curve_refused(osc, oscillator::kPan, one, 0);
  curve_refused(osc, oscillator::kPan, std::array{CurvePoint{-1, 0.0F}}, 480);
  curve_refused(osc, oscillator::kPan, std::array{CurvePoint{0, -2.1F}}, 480);
  curve_refused(osc, oscillator::kPan, std::array{CurvePoint{0, nan}}, 480);
  curve_refused(osc, oscillator::kGain, std::vector<CurvePoint>(kMaxCurvePoints), 480);

  // All the room there is, in place of what had some of it
  ASSERT_TRUE(set_curve(song, 0, osc, oscillator::kPan, std::vector<CurvePoint>(kMaxCurvePoints), 480).ok());
  EXPECT_FALSE(set_curve(song, 0, osc, oscillator::kGain, one, 480).ok());
  const std::size_t like = 0;
  EXPECT_FALSE(add_scene(song, "B", &like).ok());
  EXPECT_EQ(song.scene_count, 1U);
  ASSERT_TRUE(add_scene(song, "B").ok()) << "an empty one takes none";
  expect_curves_packed(song);
}
