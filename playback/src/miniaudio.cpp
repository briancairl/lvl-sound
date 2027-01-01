/**
 * @copyright 2026-present Brian Cairl
 *
 * @file miniaudio.cpp
 *
 * The one translation unit that has miniaudio's implementation, and stb_vorbis's for it to read Ogg files with.
 */

// C++ Standard Library
#include <cassert>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <alloca.h>

// LVL
#include "lvl/sound/assert.hpp"
#include "vorbis_heap.hpp"

namespace lvl::sound
{
namespace
{
thread_local Heap* VorbisHeap = nullptr;

[[nodiscard]] void* vorbis_allocate(std::size_t size)
{
  LVL_SOUND_ASSERT(VorbisHeap != nullptr, "allocation while playing");
  return heap_allocate(*VorbisHeap, size);
}

[[nodiscard, maybe_unused]] void* vorbis_resize(void* p, std::size_t size)
{
  LVL_SOUND_ASSERT(VorbisHeap != nullptr, "allocation while playing");
  return heap_resize(*VorbisHeap, p, size);
}

void vorbis_free(void* p)
{
  if (p != nullptr)
  {
    LVL_SOUND_ASSERT(VorbisHeap != nullptr, "free while playing");
    heap_free(*VorbisHeap, p);
  }
}
}  // namespace

UseVorbisHeap::UseVorbisHeap(Heap& heap) { VorbisHeap = &heap; }
UseVorbisHeap::~UseVorbisHeap() { VorbisHeap = nullptr; }

}  // namespace lvl::sound

// Whoever uses this library may well have an stb_vorbis of its own, and //sound has, so this one goes by other names
#define stb_vorbis lvl_sound_playback_stb_vorbis
#define stb_vorbis_close lvl_sound_playback_stb_vorbis_close
#define stb_vorbis_comment lvl_sound_playback_stb_vorbis_comment
#define stb_vorbis_decode_filename lvl_sound_playback_stb_vorbis_decode_filename
#define stb_vorbis_decode_frame_pushdata lvl_sound_playback_stb_vorbis_decode_frame_pushdata
#define stb_vorbis_decode_memory lvl_sound_playback_stb_vorbis_decode_memory
#define stb_vorbis_flush_pushdata lvl_sound_playback_stb_vorbis_flush_pushdata
#define stb_vorbis_get_comment lvl_sound_playback_stb_vorbis_get_comment
#define stb_vorbis_get_error lvl_sound_playback_stb_vorbis_get_error
#define stb_vorbis_get_file_offset lvl_sound_playback_stb_vorbis_get_file_offset
#define stb_vorbis_get_frame_float lvl_sound_playback_stb_vorbis_get_frame_float
#define stb_vorbis_get_frame_short lvl_sound_playback_stb_vorbis_get_frame_short
#define stb_vorbis_get_frame_short_interleaved lvl_sound_playback_stb_vorbis_get_frame_short_interleaved
#define stb_vorbis_get_info lvl_sound_playback_stb_vorbis_get_info
#define stb_vorbis_get_sample_offset lvl_sound_playback_stb_vorbis_get_sample_offset
#define stb_vorbis_get_samples_float lvl_sound_playback_stb_vorbis_get_samples_float
#define stb_vorbis_get_samples_float_interleaved lvl_sound_playback_stb_vorbis_get_samples_float_interleaved
#define stb_vorbis_get_samples_short lvl_sound_playback_stb_vorbis_get_samples_short
#define stb_vorbis_get_samples_short_interleaved lvl_sound_playback_stb_vorbis_get_samples_short_interleaved
#define stb_vorbis_info lvl_sound_playback_stb_vorbis_info
#define stb_vorbis_open_file lvl_sound_playback_stb_vorbis_open_file
#define stb_vorbis_open_file_section lvl_sound_playback_stb_vorbis_open_file_section
#define stb_vorbis_open_filename lvl_sound_playback_stb_vorbis_open_filename
#define stb_vorbis_open_memory lvl_sound_playback_stb_vorbis_open_memory
#define stb_vorbis_open_pushdata lvl_sound_playback_stb_vorbis_open_pushdata
#define stb_vorbis_seek lvl_sound_playback_stb_vorbis_seek
#define stb_vorbis_seek_frame lvl_sound_playback_stb_vorbis_seek_frame
#define stb_vorbis_seek_start lvl_sound_playback_stb_vorbis_seek_start
#define stb_vorbis_stream_length_in_samples lvl_sound_playback_stb_vorbis_stream_length_in_samples
#define stb_vorbis_stream_length_in_seconds lvl_sound_playback_stb_vorbis_stream_length_in_seconds
#define stb_vorbis_alloc lvl_sound_playback_stb_vorbis_alloc

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-value"
#endif

// miniaudio reads Ogg files if it can see stb_vorbis when its implementation is compiled
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>  // NOLINT

#define MA_NO_ENCODING
#define MA_NO_ENGINE
#define MA_NO_GENERATION
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#undef STB_VORBIS_HEADER_ONLY
#define malloc(size) ::lvl::sound::vorbis_allocate(size)
#define realloc(p, size) ::lvl::sound::vorbis_resize(p, size)
#define free(p) ::lvl::sound::vorbis_free(p)
#include <stb_vorbis.c>  // NOLINT
#undef malloc
#undef realloc
#undef free

#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
