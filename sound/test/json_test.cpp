/**
 * @copyright 2026-present Brian Cairl
 *
 * @file json_test.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <array>
#include <map>
#include <string>
#include <vector>

// GTest
#include <gtest/gtest.h>

// nlohmann
#include <nlohmann/json.hpp>

// LVL
#include "fixtures.hpp"
#include "lvl/sound/json.hpp"

using namespace lvl::sound;
using namespace lvl::sound::test;
using nlohmann::json;

namespace
{
/// As lvl and the game have theirs: strings and all from an allocator of their own
std::size_t Allocated = 0;
template <typename T> struct Counting
{
  using value_type = T;
  Counting() = default;
  template <typename U> Counting(const Counting<U>&) {}
  T* allocate(std::size_t n)
  {
    Allocated += n * sizeof(T);
    return std::allocator<T>{}.allocate(n);
  }
  void deallocate(T* p, std::size_t n) { std::allocator<T>{}.deallocate(p, n); }
  friend bool operator==(const Counting&, const Counting&) { return true; }
};
using CountingString = std::basic_string<char, std::char_traits<char>, Counting<char>>;
using CountingJson =
  nlohmann::basic_json<std::map, std::vector, CountingString, bool, std::int64_t, std::uint64_t, double, Counting>;

struct JsonTest : testing::Test
{
  void SetUp() override
  {
    ASSERT_TRUE(create(song, memory.arena, 32).ok());
    ASSERT_TRUE(create(back, memory.arena, 32).ok());
  }

  void fill()
  {
    song.name = "Test tones";
    song.bpm = 97.3F;
    song.beats_per_bar = 3;
    song.key = {10, Scale::kDorian};
    song.seed = 4000000000U;
    song.one_shot = true;
    song.length = 960;
    song.variants = 3;
    song.vary_pitch = 0.7F;
    song.vary_level = 0.1F;
    const std::size_t drums = add_element(song, ElementType::kDrums);
    const std::size_t z = add_element(song, ElementType::kPianoRoll);
    const std::size_t a = add_element(song, ElementType::kPianoRoll);
    const std::size_t osc = add_element(song, ElementType::kOscillator);
    const std::size_t out = add_element(song, ElementType::kSpeaker);
    // In a JSON object, which is sorted, the other way round from the song
    song.elements[z].name = "z";
    song.elements[a].name = "a \"quoted\"";
    song.elements[osc].params[oscillator::kCutoff] = 0.35F;
    song.elements[osc].x = -1.5F;
    ASSERT_TRUE(connect(song, z, osc).ok());
    ASSERT_TRUE(connect(song, a, osc).ok());
    ASSERT_TRUE(connect(song, osc, out).ok());
    ASSERT_TRUE(connect(song, drums, out).ok());
    set_step(song.parts[0][drums].pattern, ElementType::kDrums, 0, 0, true);
    set_step(song.parts[0][drums].pattern, ElementType::kDrums, 20, 3, true);
    ASSERT_TRUE(set_notes(song, 0, z, std::array{Note{.start = 1}, Note{.start = 2, .pitch = 3}}, 961).ok());
    ASSERT_TRUE(set_notes(song, 0, a, std::array{Note{.start = 5, .velocity = 1}}, 480).ok());
    ASSERT_TRUE(add_scene(song, "OTHER").ok());
    ASSERT_TRUE(set_notes(song, 1, a, std::array{Note{.start = 6}}, 480).ok());
    song.parts[1][osc].muted = true;
  }

  Memory memory;
  Song song;
  Song back;
};
}  // namespace

TEST_F(JsonTest, RoundTrips)
{
  fill();
  std::string text;
  print(to_json<json>(song), text);
  const Status s = from_json(json::parse(text), back);
  ASSERT_TRUE(s.ok()) << s.message();
  std::string again;
  print(to_json<json>(back), again);
  EXPECT_EQ(text, again);
  EXPECT_EQ(back.bpm, song.bpm);
  EXPECT_EQ(back.seed, song.seed);
  EXPECT_EQ(back.key, song.key);
  EXPECT_EQ(back.elements[3].params, song.elements[3].params);
  EXPECT_EQ(back.elements[3].x, -1.5F);
  EXPECT_EQ(back.parts[0][0].pattern, song.parts[0][0].pattern);
  ASSERT_EQ(notes_of(back, 0, 1).size(), 2U);
  EXPECT_EQ(notes_of(back, 0, 1)[1], notes_of(song, 0, 1)[1]);
  EXPECT_EQ(notes_of(back, 1, 2)[0].start, 6);
  EXPECT_TRUE(back.parts[1][3].muted);
  EXPECT_NE(text.find("97.3,"), std::string::npos) << text;
  EXPECT_NE(text.find("\"x..................."), std::string::npos) << text;
  EXPECT_NE(text.find("[2, 480, 3, 100]") == std::string::npos ? text.find("[2,480,3,100]") : 0, std::string::npos);
}

TEST_F(JsonTest, WorksWithSomeoneElsesJson)
{
  fill();
  Allocated = 0;
  const auto j = to_json<CountingJson>(song);
  EXPECT_GT(Allocated, 0U);
  CountingString text;
  print(j, text);
  ASSERT_TRUE(from_json(j, back).ok());
  EXPECT_EQ(json::parse(text.begin(), text.end()), to_json<json>(back));
}

TEST_F(JsonTest, SignalsAndWhatTheyDoRoundTrip)
{
  fill();
  EXPECT_EQ(to_json<json>(song)["version"], 1) << "as it always was, while there is nothing new in it";
  EXPECT_FALSE(to_json<json>(song).contains("modulations"));
  EXPECT_FALSE(to_json<json>(song).contains("scene_rules"));

  const std::size_t walk = add_element(song, ElementType::kRandomWalk);
  EXPECT_EQ(to_json<json>(song)["version"], 2);
  ASSERT_TRUE(set_modulation(
                song,
                {.signal = GameSignal::kWind,
                 .element = static_cast<std::uint8_t>(walk),
                 .param = random_walk::kBeats,
                 .from = 4.0F,
                 .to = 0.7F})
                .ok());
  const std::size_t scene = song.scene_count;
  ASSERT_TRUE(add_scene(song, "STORM").ok());
  ASSERT_TRUE(
    add_scene_rule(
      song, {.signal = GameSignal::kSeason, .scene = static_cast<std::uint8_t>(scene), .from = 0.75F, .to = 0.25F})
      .ok());
  const json j = to_json<json>(song);
  const Status s = from_json(j, back);
  ASSERT_TRUE(s.ok()) << s.message();
  EXPECT_EQ(to_json<json>(back), j);
  ASSERT_EQ(back.modulation_count, 1U);
  EXPECT_EQ(back.modulations[0], song.modulations[0]);
  ASSERT_EQ(back.scene_rule_count, 1U);
  EXPECT_EQ(back.scene_rules[0], song.scene_rules[0]);

  const auto refused = [&](const char* list, const char* key, const json& value) {
    json bad = j;
    bad[list][0][key] = value;
    const Status status = from_json(bad, back);
    EXPECT_FALSE(status.ok()) << list << " " << key << " " << value;
    EXPECT_EQ(back.element_count, 0U);
  };
  refused("modulations", "signal", "thunder");
  refused("modulations", "element", "nobody");
  refused("modulations", "param", "nothing");
  refused("modulations", "param", "seed");
  refused("modulations", "to", 9.0);
  refused("modulations", "from", "much");
  refused("scene_rules", "signal", 3);
  refused("scene_rules", "scene", "nowhere");
  refused("scene_rules", "to", 1.5);
  json twice = j;
  twice["modulations"].push_back(j["modulations"][0]);
  EXPECT_FALSE(from_json(twice, back).ok());
}

TEST_F(JsonTest, EffectsOnPitchRoundTripAndTakeANewerReader)
{
  fill();
  const std::size_t vibrato = add_element(song, ElementType::kVibrato);
  song.elements[vibrato].params[vibrato::kDepth] = 1.25F;
  EXPECT_EQ(to_json<json>(song)["version"], 3);
  remove_element(song, vibrato);
  EXPECT_EQ(to_json<json>(song)["version"], 1);
  const std::size_t pitch = add_element(song, ElementType::kPitch);
  song.elements[pitch].params = {-7.5F, 2.0F, 0.5F, pitch::kSquare, 0.25F};
  (void)add_element(song, ElementType::kRandomWalk);
  const json j = to_json<json>(song);
  EXPECT_EQ(j["version"], 3) << "whatever comes after it";
  const Status s = from_json(j, back);
  ASSERT_TRUE(s.ok()) << s.message();
  EXPECT_EQ(to_json<json>(back), j);
  EXPECT_EQ(back.elements[pitch].type, ElementType::kPitch);
  EXPECT_EQ(back.elements[pitch].params, song.elements[pitch].params);
}

TEST_F(JsonTest, WavesAndCurvesRoundTripAndTakeANewerReader)
{
  fill();
  const std::size_t osc = find_element(song, "oscillator");
  const std::size_t out = find_element(song, "speaker");
  const json plain = to_json<json>(song);
  EXPECT_EQ(plain["version"], 1);
  EXPECT_FALSE(plain.contains("waves"));
  const auto element = [](std::size_t e) { return static_cast<std::uint8_t>(e); };
  ASSERT_TRUE(
    set_wave(
      song,
      {.element = element(osc), .param = oscillator::kCutoff, .shape = pitch::kRandom, .amount = -0.3F, .beats = 1.1F})
      .ok());
  EXPECT_EQ(to_json<json>(song)["version"], 4);
  ASSERT_TRUE(set_wave(song, {.element = element(out), .param = speaker::kPan, .amount = 2.0F}).ok());
  // In another order than they are kept in, or than they are in the file
  const auto points = std::array{CurvePoint{0, -0.7F}, CurvePoint{480, 0.0F}, CurvePoint{480, 0.1F}};
  ASSERT_TRUE(set_curve(song, 1, out, speaker::kGain, points, 960).ok());
  ASSERT_TRUE(set_curve(song, 0, osc, oscillator::kPan, std::array{CurvePoint{7, 0.25F}}, 77).ok());
  ASSERT_TRUE(set_curve(song, 0, osc, oscillator::kAttack, points, 480).ok());
  ASSERT_TRUE(set_modulation(song, {.element = element(out), .param = speaker::kPan, .from = -1.0F, .to = 0.5F}).ok());

  std::string text;
  print(to_json<json>(song), text);
  const Status s = from_json(json::parse(text), back);
  ASSERT_TRUE(s.ok()) << s.message();
  std::string again;
  print(to_json<json>(back), again);
  EXPECT_EQ(text, again);
  EXPECT_TRUE(std::ranges::equal(back.all_waves(), song.all_waves()));
  ASSERT_EQ(back.curve_count, 3U);
  for (const ParamCurve& c : song.all_curves())
  {
    const ParamCurve* const other = find_curve(back, c.scene, c.element, c.param);
    ASSERT_NE(other, nullptr);
    EXPECT_EQ(other->length, c.length);
    EXPECT_TRUE(std::ranges::equal(points_of(back, *other), points_of(song, c)));
  }
  EXPECT_NE(text.find("[480,0.1]"), std::string::npos) << text;

  EXPECT_TRUE(remove_wave(song, osc, oscillator::kCutoff));
  EXPECT_TRUE(remove_wave(song, out, speaker::kPan));
  EXPECT_EQ(to_json<json>(song)["version"], 4) << "for its curves";
  while (song.curve_count > 0)
  {
    const ParamCurve c = song.curves[0];
    EXPECT_TRUE(remove_curve(song, c.scene, c.element, c.param));
  }
  EXPECT_TRUE(remove_modulation(song, out, speaker::kPan));
  EXPECT_EQ(to_json<json>(song), plain);
}

TEST_F(JsonTest, SecondCurvesRoundTripAndTakeANewerReader)
{
  fill();
  const std::size_t out = find_element(song, "speaker");
  const auto day = std::array{CurvePoint{0, -0.5F}, CurvePoint{480, 0.0F}};
  const auto night = std::array{CurvePoint{0, 0.1F}, CurvePoint{100, -0.2F}, CurvePoint{900, 0.0F}};
  ASSERT_TRUE(set_curve(song, 1, out, speaker::kGain, day, 480).ok());
  ASSERT_TRUE(set_curve(song, 1, out, speaker::kPan, day, 480).ok());
  const json without = to_json<json>(song);
  EXPECT_EQ(without["version"], 4) << "as one with a curve was before there were second ones";
  ASSERT_TRUE(set_curve(song, 1, out, speaker::kGain, night, 960, GameSignal::kCold).ok());

  const json j = to_json<json>(song);
  EXPECT_EQ(j["version"], 5);
  const std::string at = "/scenes/1/parts/speaker/curves/gain/second";
  EXPECT_EQ(j.at(json::json_pointer{at + "/signal"}), "cold");
  const Status s = from_json(j, back);
  ASSERT_TRUE(s.ok()) << s.message();
  EXPECT_EQ(to_json<json>(back), j);
  const ParamCurve* const second = find_curve(back, 1, out, speaker::kGain, true);
  ASSERT_NE(second, nullptr);
  EXPECT_EQ(second->signal, GameSignal::kCold);
  EXPECT_EQ(second->length, 960);
  EXPECT_TRUE(std::ranges::equal(points_of(back, *second), night));
  EXPECT_TRUE(std::ranges::equal(points_of(back, *find_curve(back, 1, out, speaker::kGain)), day));

  const auto expect = [&](const std::string& pointer, const json& value, const char* why) {
    json bad = j;
    bad[json::json_pointer{pointer}] = value;
    const Status s = from_json(bad, back);
    EXPECT_FALSE(s.ok()) << pointer;
    EXPECT_NE(std::string{s.message()}.find(why), std::string::npos) << s.message();
    EXPECT_EQ(back.curve_count, 0U);
  };
  expect(at, 1, "second");
  expect(at + "/signal", "moon", "moon");
  expect(at + "/signal", 1, "signal");
  expect(at + "/points", json::array(), "needs a point");
  expect(at + "/length", 0, "length");

  EXPECT_TRUE(remove_curve(song, 1, out, speaker::kGain, true));
  EXPECT_EQ(to_json<json>(song), without);
}

TEST_F(JsonTest, SaysWhatIsWrongWithWavesAndCurves)
{
  fill();
  const std::size_t osc = find_element(song, "oscillator");
  ASSERT_TRUE(
    set_wave(song, {.element = static_cast<std::uint8_t>(osc), .param = oscillator::kPan, .amount = 1.0F}).ok());
  ASSERT_TRUE(set_curve(song, 0, osc, oscillator::kGain, std::array{CurvePoint{0, 0.5F}}, 480).ok());
  const json good = to_json<json>(song);
  const auto expect = [&](const std::string& pointer, const json& value, const char* why) {
    json bad = good;
    bad[json::json_pointer{pointer}] = value;
    const Status s = from_json(bad, back);
    EXPECT_FALSE(s.ok()) << pointer;
    EXPECT_NE(std::string{s.message()}.find(why), std::string::npos) << s.message();
    EXPECT_EQ(back.element_count, 0U);
    EXPECT_EQ(back.wave_count, 0U);
    EXPECT_EQ(back.curve_count, 0U);
    EXPECT_EQ(back.curve_point_count, 0U);
  };
  expect("/waves", 1, "waves");
  expect("/waves/0", 1, "waves");
  expect("/waves/0/element", "nobody", "nobody");
  expect("/waves/0/param", "wobble", "wobble");
  expect("/waves/0/param", "shape", "nothing can drive");
  expect("/waves/0/shape", "zigzag", "shape");
  expect("/waves/0/amount", 2.5, "amount");
  expect("/waves/0/amount", nullptr, "amount");
  expect("/waves/0/beats", 0, "beats");
  expect("/waves/0/beats", 1000, "beats");
  expect("/waves/1", good["waves"][0], "two waves");
  const std::string curves = "/scenes/0/parts/oscillator/curves";
  expect(curves, 1, "curves");
  expect(curves + "/wobble", good[json::json_pointer{curves + "/gain"}], "wobble");
  expect(curves + "/shape", good[json::json_pointer{curves + "/gain"}], "nothing can drive");
  expect(curves + "/gain", 1, "curves");
  expect(curves + "/gain", json::object({{"length", 480}}), "points");
  expect(curves + "/gain", json::object({{"points", json::array()}}), "length");
  expect(curves + "/gain/length", 0, "length");
  expect(curves + "/gain/points", 1, "points");
  expect(curves + "/gain/points", json::array(), "needs a point");
  expect(curves + "/gain/points/0", json::array({1}), "tick");
  expect(curves + "/gain/points/0/0", -1, "tick");
  expect(curves + "/gain/points/0/0", 0.5, "tick");
  expect(curves + "/gain/points/0/1", 1.5, "gain");
  json many = json::array();
  for (std::size_t i = 0; i <= kMaxCurvePoints; ++i)
  {
    many.push_back({i, 0});
  }
  expect(curves + "/gain/points", many, "at most");
}

TEST_F(JsonTest, SaysWhatIsWrong)
{
  fill();
  const json good = to_json<json>(song);
  const auto expect = [&](const char* pointer, const json& value, const char* why) {
    json bad = good;
    bad[json::json_pointer{pointer}] = value;
    const Status s = from_json(bad, back);
    EXPECT_FALSE(s.ok()) << pointer;
    EXPECT_NE(std::string{s.message()}.find(why), std::string::npos) << s.message();
    EXPECT_EQ(back.element_count, 0U);
  };
  expect("/format", "lvl-level", "format");
  expect("/version", kSongVersion + 1, "version 6");
  expect("/version", "1", "version");
  expect("/name", std::string(60, 'n'), "name");
  expect("/bpm", 0, "bpm");
  expect("/bpm", nullptr, "bpm");
  expect("/beats_per_bar", 2.5, "whole");
  expect("/seed", -1, "seed");
  expect("/key/scale", "blue", "scale");
  expect("/one_shot/variants", 0, "variants");
  expect("/elements", 3, "elements");
  expect("/elements/0", 3, "elements");
  expect("/elements/0/type", "kazoo", "kazoo");
  expect("/elements/0/name", "z", "'z'");
  expect("/elements/0/name", "", "name");
  expect("/elements/3/params/wobble", 1, "wobble");
  expect("/elements/3/params/cutoff", 2, "cutoff");
  expect("/elements/3/params/shape", 1.5, "shape");
  expect("/elements/3/position", json::array({1}), "position");
  expect("/wires/0", json::array({"z"}), "wire");
  expect("/wires/0", json::array({"z", "nobody"}), "nobody");
  expect("/wires/0", json::array({"speaker", "z"}), "speaker");
  expect("/scenes/1/name", "MAIN", "MAIN");
  expect("/scenes/0/parts/nobody", json::object(), "nobody");
  expect("/scenes/0/parts/drums/steps/0", "x-x", "step");
  expect("/scenes/0/parts/drums/steps/0", std::string(33, '.'), "32");
  expect("/scenes/0/parts/drums/steps/4", "x", "rows");
  expect("/scenes/0/parts/drums/muted", 1, "muted");
  expect("/scenes/0/parts/z/length", 0, "length");
  expect("/scenes/0/parts/z/notes/0", json::array({0, 1, 2}), "note");
  expect("/scenes/0/parts/z/notes/0/2", 128, "pitch");
  expect("/scenes/0/parts/speaker/notes", json::array({json::array({0, 1, 2, 3})}), "piano roll");
  EXPECT_FALSE(from_json(json{}, back).ok());
  EXPECT_FALSE(from_json(json::array(), back).ok());

  json many = good;
  for (int i = 0; i < 40; ++i)
  {
    many["scenes"][0]["parts"]["z"]["notes"].push_back({i, 1, 60, 100});
  }
  EXPECT_NE(std::string{from_json(many, back).message()}.find("room"), std::string::npos);
}
