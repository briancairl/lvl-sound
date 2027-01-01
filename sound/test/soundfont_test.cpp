/**
 * @copyright 2026-present Brian Cairl
 *
 * @file soundfont_test.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <fstream>
#include <random>
#include <vector>

// GTest
#include <gtest/gtest.h>

// LVL
#include "fixtures.hpp"
#include "lvl/sound/soundfont.hpp"

using namespace lvl::sound;
using namespace lvl::sound::test;

namespace
{
struct SoundfontTest : testing::Test
{
  Bytes block = Bytes(std::size_t{4} << 20);
  Heap heap = make_heap(block);
  /// Which a font plays its samples from
  const Bytes good = make_soundfont();
  Soundfont font;
};

std::vector<float> render_for(Sampler& sampler, int frames)
{
  std::vector<float> out(2 * static_cast<std::size_t>(frames));
  render(sampler, out.data(), frames);
  return out;
}
}  // namespace

TEST_F(SoundfontTest, PlaysInTune)
{
  ASSERT_TRUE(load(font, good, heap).ok());
  EXPECT_EQ(preset_count(font), 3);
  EXPECT_STREQ(preset_name(font, 0, 5), "Other");
  EXPECT_STREQ(preset_name(font, 0, 6), "");
  Sampler sampler;
  ASSERT_TRUE(open(sampler, font, 1, 8).ok());
  ASSERT_TRUE(set_program(sampler, 0, 0, 0));
  // The sine is 441 Hz where its header says A4
  note_on(sampler, 0, 69, 127);
  const auto at = render_for(sampler, 8820);
  EXPECT_GT(peak(at, 4410, 8820), 0.05F);
  EXPECT_NEAR(frequency(at, 1000, 8820), 441.0, 1.0);
  set_tuning(sampler, 0, 12.0F);
  EXPECT_NEAR(frequency(render_for(sampler, 8820), 1000, 8820), 882.0, 2.0);
  note_off(sampler, 0, 69);
  render_for(sampler, 44100);
  EXPECT_EQ(active_voices(sampler), 0);
  close(sampler);
  unload(font);
  EXPECT_EQ(heap.used, 0U);
}

TEST_F(SoundfontTest, PlaysCompressedSamples)
{
  // ffmpeg -f lavfi -i sine=frequency=441:sample_rate=44100 -ac 1 -t 0.1 -c:a libvorbis sine.ogg
  std::ifstream in{"sound/test/data/sine.ogg", std::ios::binary};
  Bytes vorbis;
  for (char c = 0; in.get(c);)
  {
    vorbis.push_back(static_cast<std::byte>(c));
  }
  ASSERT_GT(vorbis.size(), 100U);
  const Bytes file = make_soundfont(0, 0, vorbis);
  const Status s = load(font, file, heap);
  ASSERT_TRUE(s.ok()) << s.message();
  Sampler sampler;
  ASSERT_TRUE(open(sampler, font, 1, 8).ok());
  note_on(sampler, 0, 69, 127);
  const auto sound = render_for(sampler, 8820);
  EXPECT_GT(peak(sound, 4410, 8820), 0.02F);
  EXPECT_NEAR(frequency(sound, 1000, 8820), 441.0, 1.0);
  close(sampler);
  unload(font);
  EXPECT_EQ(heap.used, 0U);

  // Its odd number of bytes is padded, as it should be. Not every file's is.
  ASSERT_EQ(vorbis.size() % 2, 1U);
  Bytes unpadded = file;
  const auto end = std::search(unpadded.begin(), unpadded.end(), vorbis.begin(), vorbis.end()) +
    static_cast<std::ptrdiff_t>(vorbis.size());
  ASSERT_EQ(*end, std::byte{0});
  unpadded.erase(end);
  // The sizes of the RIFF and of the list that the samples are in
  unpadded[4] = static_cast<std::byte>(std::to_integer<int>(unpadded[4]) - 1);
  unpadded[16] = static_cast<std::byte>(std::to_integer<int>(unpadded[16]) - 1);
  EXPECT_TRUE(load(font, unpadded, heap).ok());
  unload(font);

  Bytes past = file;
  const auto at = std::search(past.begin(), past.end(), vorbis.begin(), vorbis.end());
  ASSERT_NE(at, past.end());
  past[past.size() - 46 - 46 + 24 + 3] = std::byte{0x7F};
  EXPECT_FALSE(load(font, past, heap).ok()) << "a sample past the end of the file";
}

TEST_F(SoundfontTest, StaysWithinItsVoices)
{
  ASSERT_TRUE(load(font, good, heap).ok());
  Sampler sampler;
  ASSERT_TRUE(open(sampler, font, 16, 4).ok());
  const std::size_t used = heap.used;
  // Were any of this to allocate, it would be fatal: only opening and closing has a heap
  for (int i = 0; i < 100; ++i)
  {
    const int channel = i % 16;
    midi_program(sampler, channel, i % 128);
    set_program(sampler, channel, 128, i);
    midi_control(sampler, channel, i, i);
    set_pitch_bend(sampler, channel, 163 * i);
    note_on(sampler, channel, i, 100);
    render_for(sampler, 64);
    EXPECT_LE(active_voices(sampler), 4);
  }
  reset_controllers(sampler);
  silence_all(sampler);
  render_for(sampler, 4410);
  EXPECT_EQ(active_voices(sampler), 0);
  EXPECT_EQ(heap.used, used);
  close(sampler);
  unload(font);
}

TEST_F(SoundfontTest, FallsBackOnWhatThereIs)
{
  ASSERT_TRUE(load(font, good, heap).ok());
  Sampler sampler;
  ASSERT_TRUE(open(sampler, font, 1, 4).ok());
  EXPECT_TRUE(set_program(sampler, 0, 7, 5));
  EXPECT_TRUE(set_program(sampler, 0, kDrumBank, 40));
  EXPECT_FALSE(set_program(sampler, 0, 0, 40));
  close(sampler);
  unload(font);
}

TEST_F(SoundfontTest, RunsOutOfMemoryGracefully)
{
  const Bytes file = make_soundfont();
  std::size_t failures = 0;
  for (std::size_t size = 0; size < 60000; size += 128)
  {
    Heap small = make_heap(std::span{block}.first(size));
    if (Status s = load(font, file, small); !s.ok())
    {
      ++failures;
      EXPECT_NE(std::string_view{s.message()}.find("out of memory"), std::string_view::npos) << s.message();
      EXPECT_EQ(small.used, 0U);
      continue;
    }
    Sampler sampler;
    if (open(sampler, font, 16, 64).ok())
    {
      close(sampler);
    }
    unload(font);
    EXPECT_EQ(small.used, 0U);
  }
  EXPECT_GT(failures, 10U);
  EXPECT_LT(failures, 460U);
}

TEST_F(SoundfontTest, LeavesPlainSamplesInTheFile)
{
  const auto played = [&](std::span<const std::byte> file) {
    EXPECT_TRUE(load(font, file, heap).ok());
    Sampler sampler;
    EXPECT_TRUE(open(sampler, font, 1, 8).ok());
    note_on(sampler, 0, 69, 127);
    auto out = render_for(sampler, 8820);
    close(sampler);
    return out;
  };
  const auto in_place = played(good);
  // 0.1 s of them, as 16-bit ones, are 8820 bytes
  const std::size_t tables = heap.used;
  unload(font);
  // Not where a 16-bit number can be read from, so it is copied
  Bytes odd(good.size() + 1);
  std::copy(good.begin(), good.end(), odd.begin() + 1);
  EXPECT_EQ(played(std::span{odd}.subspan(1)), in_place);
  EXPECT_GT(heap.used, tables + 1000);
  unload(font);
}

TEST_F(SoundfontTest, RefusesWhatIsNotOne)
{
  EXPECT_FALSE(load(font, {}, heap).ok());
  EXPECT_FALSE(load(font, bytes({'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E'}), heap).ok());
  EXPECT_FALSE(load(font, make_soundfont(1, 0), heap).ok()) << "names an instrument that is not there";
  EXPECT_FALSE(load(font, make_soundfont(0, 1), heap).ok()) << "names a sample that is not there";
  Bytes cut = make_soundfont();
  cut.resize(cut.size() - 100);
  EXPECT_FALSE(load(font, cut, heap).ok());
  EXPECT_EQ(heap.used, 0U);
}

TEST_F(SoundfontTest, SurvivesDamage)
{
  std::mt19937 rng{11};
  int loaded = 0;
  for (int i = 0; i < 1500; ++i)
  {
    Bytes bad = good;
    // The tables are what follows the samples, all at the end
    const std::size_t from = i % 3 == 0 ? 0 : bad.size() - 700;
    for (int k = 0; k < 1 + i % 4; ++k)
    {
      bad[from + rng() % (bad.size() - from)] = static_cast<std::byte>(rng());
    }
    if (!load(font, bad, heap).ok())
    {
      EXPECT_EQ(heap.used, 0U);
      continue;
    }
    ++loaded;
    Sampler sampler;
    ASSERT_TRUE(open(sampler, font, 1, 8).ok());
    for (int p = 0; p < preset_count(font); ++p)
    {
      (void)preset_name(font, p);
    }
    for (const int pitch : {0, 60, 127})
    {
      note_on(sampler, 0, pitch, 100);
      render_for(sampler, 512);
    }
    close(sampler);
    unload(font);
    ASSERT_EQ(heap.used, 0U);
  }
  EXPECT_GT(loaded, 300);
}
