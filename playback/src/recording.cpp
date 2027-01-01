/**
 * @copyright 2026-present Brian Cairl
 *
 * @file recording.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <new>

// miniaudio (its implementation is in miniaudio.cpp)
#include <miniaudio.h>

// LVL
#include "lvl/sound/recording.hpp"
#include "lvl/sound/soundfont.hpp"
#include "vorbis_heap.hpp"

namespace lvl::sound
{

struct Recording
{
  ma_decoder decoder;
  Heap* heap = nullptr;
};

namespace
{

// miniaudio's way of taking memory

void* decoder_malloc(std::size_t size, void* heap) { return heap_allocate(*static_cast<Heap*>(heap), size); }

void* decoder_realloc(void* p, std::size_t size, void* heap) { return heap_resize(*static_cast<Heap*>(heap), p, size); }

void decoder_free(void* p, void* heap)
{
  if (p != nullptr)
  {
    heap_free(*static_cast<Heap*>(heap), p);
  }
}

/// With nothing for the format, channels or rate that the file is to be given as they are in it
[[nodiscard]] ma_result open_decoder(
  ma_decoder& decoder,
  std::span<const std::byte> file,
  Heap& heap,
  ma_format format,
  ma_uint32 channels,
  ma_uint32 rate)
{
  ma_decoder_config config = ma_decoder_config_init(format, channels, rate);
  config.allocationCallbacks = {&heap, decoder_malloc, decoder_realloc, decoder_free};
  const UseVorbisHeap use{heap};
  return ma_decoder_init_memory(file.data(), file.size(), &config, &decoder);
}

void close_decoder(ma_decoder& decoder, Heap& heap)
{
  const UseVorbisHeap use{heap};
  ma_decoder_uninit(&decoder);
}

[[nodiscard]] Status cannot_play(ma_result result)
{
  return result == MA_OUT_OF_MEMORY ? Status::error("there is no room to play it in")
                                    : Status::error("is no recording that can be played");
}

}  // namespace

Status open(Recording*& recording, std::span<const std::byte> file, Heap& heap)
{
  recording = nullptr;
  void* const block = heap_allocate(heap, sizeof(Recording));
  if (block == nullptr)
  {
    return cannot_play(MA_OUT_OF_MEMORY);
  }
  auto* const r = ::new (block) Recording{};
  r->heap = &heap;
  if (const auto result = open_decoder(r->decoder, file, heap, ma_format_f32, 2, static_cast<ma_uint32>(kSampleRate));
      result != MA_SUCCESS)
  {
    heap_free(heap, block);
    return cannot_play(result);
  }
  recording = r;
  return {};
}

void close(Recording*& recording)
{
  if (recording != nullptr)
  {
    Heap& heap = *recording->heap;
    close_decoder(recording->decoder, heap);
    heap_free(heap, recording);
    recording = nullptr;
  }
}

std::size_t read(Recording& recording, std::span<float> frames, bool loop)
{
  const std::size_t wanted = frames.size() / 2;
  std::size_t done = 0;
  bool is_at_start = false;
  while (done < wanted)
  {
    ma_uint64 got = 0;
    ma_decoder_read_pcm_frames(&recording.decoder, frames.data() + 2 * done, wanted - done, &got);
    done += static_cast<std::size_t>(got);
    // One with nothing in it would be gone round for ever
    if (done == wanted or !loop or (is_at_start and got == 0))
    {
      break;
    }
    // Behind the back of what changes its rate, which goes on from the last of it to the first as if they were next to
    // each other. Seeking the decoder itself would have it start afresh, and that can be heard.
    ma_data_source_seek_to_pcm_frame(recording.decoder.pBackend, 0);
    is_at_start = true;
  }
  return 2 * done;
}

void rewind(Recording& recording) { ma_decoder_seek_to_pcm_frame(&recording.decoder, 0); }

Status decode(Samples& samples, std::span<const std::byte> file, Heap& heap)
{
  samples = {};
  ma_decoder decoder;
  if (const auto result = open_decoder(decoder, file, heap, ma_format_s16, 0, 0); result != MA_SUCCESS)
  {
    return cannot_play(result);
  }
  const ma_uint32 channels = std::min<ma_uint32>(decoder.outputChannels, 2);
  const ma_uint32 rate = decoder.outputSampleRate;
  if (channels != decoder.outputChannels)
  {
    close_decoder(decoder, heap);
    if (const auto result = open_decoder(decoder, file, heap, ma_format_s16, channels, 0); result != MA_SUCCESS)
    {
      return cannot_play(result);
    }
  }

  ma_uint64 length = 0;
  ma_decoder_get_length_in_pcm_frames(&decoder, &length);
  const std::size_t size = static_cast<std::size_t>(length) * channels;
  auto* const values =
    size == 0 ? nullptr : static_cast<std::int16_t*>(heap_allocate(heap, size * sizeof(std::int16_t)));
  ma_uint64 got = 0;
  if (values != nullptr)
  {
    ma_decoder_read_pcm_frames(&decoder, values, length, &got);
  }
  close_decoder(decoder, heap);
  if (got == 0)
  {
    if (values != nullptr)
    {
      heap_free(heap, values);
    }
    return cannot_play(size != 0 and values == nullptr ? MA_OUT_OF_MEMORY : MA_INVALID_FILE);
  }
  samples = {{values, static_cast<std::size_t>(got) * channels}, channels, rate};
  return {};
}

void release(Samples& samples, Heap& heap)
{
  if (!samples.values.empty())
  {
    heap_free(heap, samples.values.data());
  }
  samples = {};
}

}  // namespace lvl::sound
