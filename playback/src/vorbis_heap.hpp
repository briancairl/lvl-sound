/**
 * @copyright 2026-present Brian Cairl
 *
 * @file vorbis_heap.hpp
 *
 * Where stb_vorbis takes its memory from, which has no way of being told: miniaudio opens it without passing its own
 * allocator on.
 */
#pragma once

// LVL
#include "lvl/sound/memory.hpp"

namespace lvl::sound
{

/// While it exists, what this thread opens and closes is in <code>heap</code>. Allocating at any other time asserts.
class UseVorbisHeap
{
public:
  explicit UseVorbisHeap(Heap& heap);
  ~UseVorbisHeap();
  UseVorbisHeap(const UseVorbisHeap&) = delete;
  UseVorbisHeap& operator=(const UseVorbisHeap&) = delete;
};

}  // namespace lvl::sound
