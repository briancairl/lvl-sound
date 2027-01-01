/**
 * @copyright 2026-present Brian Cairl
 *
 * @file playback_test.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <numbers>
#include <thread>
#include <vector>

// GTest
#include <gtest/gtest.h>

// LVL
#include "lvl/sound/device.hpp"
#include "lvl/sound/player.hpp"
#include "lvl/sound/recording.hpp"

using namespace lvl::sound;  // NOLINT

namespace
{

using Bytes = std::vector<std::byte>;

void put(Bytes& out, std::uint32_t value, int size)
{
  for (int i = 0; i < size; ++i)
  {
    out.push_back(static_cast<std::byte>(value >> (8 * i) & 0xFFU));
  }
}

void put(Bytes& out, const char (&text)[5])
{
  std::transform(text, text + 4, std::back_inserter(out), [](char c) { return static_cast<std::byte>(c); });
}

/// A WAV file of a sine of half of full scale, a whole number of times round, with each channel quieter than the last
Bytes make_wav(int cycles, std::uint32_t frames, std::uint32_t rate, std::uint32_t channels)
{
  Bytes data;
  for (std::uint32_t i = 0; i < frames; ++i)
  {
    const double s = 16384.0 * std::sin(2.0 * std::numbers::pi * cycles * i / frames);
    for (std::uint32_t c = 0; c < channels; ++c)
    {
      put(data, static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(s / (c + 1)))), 2);
    }
  }
  Bytes out;
  put(out, "RIFF");
  put(out, static_cast<std::uint32_t>(36 + data.size()), 4);
  put(out, "WAVE");
  put(out, "fmt ");
  put(out, 16, 4);
  put(out, 1, 2);
  put(out, channels, 2);
  put(out, rate, 4);
  put(out, rate * 2 * channels, 4);
  put(out, 2 * channels, 2);
  put(out, 16, 2);
  put(out, "data");
  put(out, static_cast<std::uint32_t>(data.size()), 4);
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

Bytes read_file(const char* path)
{
  std::ifstream file{path, std::ios::binary};
  const std::vector<char> text{std::istreambuf_iterator<char>{file}, {}};
  Bytes out(text.size());
  std::transform(text.begin(), text.end(), out.begin(), [](char c) { return static_cast<std::byte>(c); });
  return out;
}

struct RecordingTest : ::testing::Test
{
  Bytes block = Bytes(std::size_t{4} << 20);
  Heap heap = make_heap(block);

  /// What is not given back of files that cannot be opened
  std::size_t lost = 0;

  void TearDown() override { EXPECT_LE(heap.used, lost) << "what was taken was not given back"; }

  /// The most that one value of the left channel is from the one before it
  static float steepest(const std::vector<float>& sound)
  {
    float step = 0.0F;
    for (std::size_t i = 2; i < sound.size(); i += 2)
    {
      step = std::max(step, std::abs(sound[i] - sound[i - 2]));
    }
    return step;
  }
};

TEST_F(RecordingTest, IsInStereoAtTheRateOfEverythingElse)
{
  // A second of 480 Hz
  const Bytes wav = make_wav(480, 48000, 48000, 1);
  Recording* recording = nullptr;
  const Status s = open(recording, wav, heap);
  ASSERT_TRUE(s.ok()) << s.message();
  std::vector<float> sound(2 * 44100);
  const std::size_t used = heap.used;
  // All of it, but for what the filter of the resampler holds back
  EXPECT_NEAR(static_cast<double>(read(*recording, sound, false)), static_cast<double>(sound.size()), 64.0);
  EXPECT_EQ(heap.used, used) << "playing should take no memory";
  int crossings = 0;
  for (std::size_t i = 2; i < sound.size(); i += 2)
  {
    ASSERT_EQ(sound[i], sound[i + 1]);
    crossings += static_cast<int>(sound[i - 2] < 0.0F and sound[i] >= 0.0F);
  }
  EXPECT_NEAR(crossings, 480, 1);
  EXPECT_NEAR(*std::max_element(sound.begin(), sound.end()), 0.5F, 0.01F);
  EXPECT_EQ(read(*recording, sound, false), 0U);
  rewind(*recording);
  EXPECT_GT(read(*recording, sound, false), 0U);
  close(recording);
  EXPECT_EQ(recording, nullptr);
  close(recording);
}

TEST_F(RecordingTest, GoesRoundWithNothingToHearOfIt)
{
  for (const std::uint32_t rate : {44100U, 48000U, 22050U})
  {
    // A tenth of a second, which ends where it begins
    const Bytes wav = make_wav(20, rate / 10, rate, 2);
    Recording* recording = nullptr;
    ASSERT_TRUE(open(recording, wav, heap).ok());
    std::vector<float> sound(2 * 44100);
    // Once it has begun, which is from nothing
    static_cast<void>(read(*recording, std::span{sound}.first(200), true));
    ASSERT_EQ(read(*recording, sound, true), sound.size());
    // No steeper than the sine itself: 2 pi 200 / 44100 of its height
    EXPECT_LT(steepest(sound), 1.1F * 0.5F * 0.0285F) << rate;
    close(recording);
  }
}

TEST_F(RecordingTest, IsDecodedAsItsFileHasIt)
{
  Samples samples;
  ASSERT_TRUE(decode(samples, make_wav(10, 1000, 22050, 1), heap).ok());
  EXPECT_EQ(samples.channels, 1U);
  EXPECT_EQ(samples.sample_rate, 22050U);
  EXPECT_EQ(samples.frames(), 1000U);
  EXPECT_EQ(samples.values[25], 16384);
  release(samples, heap);
  EXPECT_EQ(samples.frames(), 0U);

  // More than two are made into two
  ASSERT_TRUE(decode(samples, make_wav(10, 1000, 48000, 4), heap).ok());
  EXPECT_EQ(samples.channels, 2U);
  EXPECT_EQ(samples.frames(), 1000U);
  release(samples, heap);

  const Bytes ogg = read_file("sound/test/data/sine.ogg");
  ASSERT_TRUE(decode(samples, ogg, heap).ok());
  EXPECT_GT(samples.frames(), 1000U);
  EXPECT_GT(*std::max_element(samples.values.begin(), samples.values.end()), 3000);
  release(samples, heap);
}

TEST_F(RecordingTest, OggPlaysAsItIsDecoded)
{
  const Bytes ogg = read_file("sound/test/data/sine.ogg");
  Samples samples;
  ASSERT_TRUE(decode(samples, ogg, heap).ok());
  Recording* recording = nullptr;
  ASSERT_TRUE(open(recording, ogg, heap).ok());
  const std::size_t used = heap.used;
  std::vector<float> sound(2 * samples.frames() * 44100 / samples.sample_rate);
  // Again and again: what it takes is taken once
  for (int i = 0; i < 20; ++i)
  {
    ASSERT_EQ(read(*recording, sound, true), sound.size());
  }
  EXPECT_EQ(heap.used, used);
  const float loudest = static_cast<float>(*std::max_element(samples.values.begin(), samples.values.end())) / 32768.0F;
  EXPECT_NEAR(*std::max_element(sound.begin(), sound.end()), loudest, 0.05F);
  // From its start again, which takes nothing more either: a game does it while it plays
  std::vector<float> again(sound.size());
  rewind(*recording);
  ASSERT_EQ(read(*recording, sound, true), sound.size());
  rewind(*recording);
  ASSERT_EQ(read(*recording, again, true), again.size());
  EXPECT_EQ(sound, again);
  EXPECT_EQ(heap.used, used);
  close(recording);
  release(samples, heap);
}

TEST_F(RecordingTest, SaysWhatIsWrong)
{
  // Of a few that are cut off in the middle of their headers, by stb_vorbis
  constexpr std::size_t kLost = 256;
  const Bytes junk(5000, std::byte{7});
  Recording* recording = nullptr;
  Samples samples;
  EXPECT_FALSE(open(recording, junk, heap).ok());
  EXPECT_EQ(recording, nullptr);
  EXPECT_FALSE(decode(samples, junk, heap).ok());
  EXPECT_FALSE(decode(samples, {}, heap).ok());
  EXPECT_FALSE(decode(samples, make_wav(1, 0, 44100, 2), heap).ok()) << "there is nothing in it";

  // Cut off anywhere, it plays what there is of it or nothing
  const Bytes ogg = read_file("sound/test/data/sine.ogg");
  for (std::size_t size = 0; size < ogg.size(); size += 97)
  {
    const std::size_t used = heap.used;
    if (open(recording, std::span{ogg}.first(size), heap).ok())
    {
      std::vector<float> sound(4000);
      static_cast<void>(read(*recording, sound, true));
      close(recording);
    }
    if (decode(samples, std::span{ogg}.first(size), heap).ok())
    {
      release(samples, heap);
    }
    EXPECT_LE(heap.used - used, kLost) << size;
  }

  // And for want of room, wherever that comes to an end
  for (std::size_t size = 256; size < (std::size_t{1} << 20); size += size / 3)
  {
    Heap small = make_heap(std::span{block}.last(size));
    if (open(recording, ogg, small).ok())
    {
      close(recording);
    }
    if (decode(samples, ogg, small).ok())
    {
      release(samples, small);
    }
    EXPECT_LE(small.used, kLost) << size;
  }
  lost = heap.used;
}

TEST(Device, AsksForSoundUntilItIsStopped)
{
  Bytes block(device_bytes());
  Arena arena{block};
  std::atomic<std::size_t> asked = 0;
  Device* const device = make_device(
    arena,
    DeviceMode::kSilent,
    [](void* user, std::span<float> frames) {
      std::fill(frames.begin(), frames.end(), 0.0F);
      *static_cast<std::atomic<std::size_t>*>(user) += frames.size() / 2;
    },
    &asked);
  ASSERT_NE(device, nullptr);
  EXPECT_EQ(make_device(arena, DeviceMode::kSilent, nullptr, nullptr), nullptr) << "there is room for one";
  EXPECT_FALSE(is_running(*device));
  for (int i = 0; i < 3; ++i)
  {
    const std::size_t before = asked;
    ASSERT_TRUE(start(*device)) << problem(*device);
    ASSERT_TRUE(start(*device));
    std::this_thread::sleep_for(std::chrono::milliseconds{200});
    stop(*device);
    EXPECT_FALSE(is_running(*device));
    const std::size_t after = asked;
    EXPECT_GT(after, before + kSampleRate / 20);
    std::this_thread::sleep_for(std::chrono::milliseconds{50});
    EXPECT_EQ(asked, after);
  }
  close(*device);
  close(*device);
  EXPECT_STREQ(problem(*device), "");
}

}  // namespace
