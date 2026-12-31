/**
 * @copyright 2026-present Brian Cairl
 *
 * @file memory.cpp
 */

// C++ Standard Library
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <new>

// LVL
#include "lvl/sound/assert.hpp"
#include "lvl/sound/memory.hpp"

namespace lvl::sound
{

struct alignas(std::max_align_t) Heap::Chunk
{
  std::size_t size;
  Chunk* prev;
  Chunk* next;
  bool free;

  [[nodiscard]] std::byte* data() { return reinterpret_cast<std::byte*>(this + 1); }
};

namespace
{
constexpr std::size_t kAlign = alignof(std::max_align_t);

[[nodiscard]] std::size_t rounded(std::size_t size)
{
  return (std::max<std::size_t>(size, 1) + kAlign - 1) / kAlign * kAlign;
}

[[nodiscard]] Heap::Chunk* chunk_of(void* p) { return static_cast<Heap::Chunk*>(p) - 1; }

/// Takes the chunk after this one into it
void merge_next(Heap::Chunk& c)
{
  Heap::Chunk* const n = c.next;
  c.size += sizeof(Heap::Chunk) + n->size;
  c.next = n->next;
  if (c.next != nullptr)
  {
    c.next->prev = &c;
  }
}

/// Cuts what a chunk has over <code>size</code> off as a free one
void split(Heap::Chunk& c, std::size_t size)
{
  if (c.size < size + sizeof(Heap::Chunk) + kAlign)
  {
    return;
  }
  auto* const rest = ::new (c.data() + size)
    Heap::Chunk{.size = c.size - size - sizeof(Heap::Chunk), .prev = &c, .next = c.next, .free = true};
  if (rest->next != nullptr)
  {
    rest->next->prev = rest;
  }
  c.next = rest;
  c.size = size;
  if (rest->next != nullptr and rest->next->free)
  {
    merge_next(*rest);
  }
}
}  // namespace

void* allocate_bytes(Arena& arena, std::size_t size, std::size_t alignment)
{
  const auto base = reinterpret_cast<std::uintptr_t>(arena.block.data());
  const std::size_t start = (base + arena.used + alignment - 1) / alignment * alignment - base;
  if (start > arena.block.size() or size > arena.block.size() - start)
  {
    return nullptr;
  }
  arena.used = start + size;
  return arena.block.data() + start;
}

Heap make_heap(std::span<std::byte> block)
{
  Heap heap;
  void* p = block.data();
  std::size_t space = block.size();
  if (std::align(kAlign, sizeof(Heap::Chunk) + kAlign, p, space) != nullptr)
  {
    heap.first = ::new (p) Heap::Chunk{
      .size = (space - sizeof(Heap::Chunk)) / kAlign * kAlign, .prev = nullptr, .next = nullptr, .free = true};
  }
  return heap;
}

void* heap_allocate(Heap& heap, std::size_t size)
{
  if (size > PTRDIFF_MAX)
  {
    return nullptr;
  }
  size = rounded(size);
  for (Heap::Chunk* c = heap.first; c != nullptr; c = c->next)
  {
    if (c->free and c->size >= size)
    {
      split(*c, size);
      c->free = false;
      heap.used += c->size;
      heap.peak = std::max(heap.peak, heap.used);
      return c->data();
    }
  }
  return nullptr;
}

void* heap_resize(Heap& heap, void* p, std::size_t size)
{
  if (p == nullptr)
  {
    return heap_allocate(heap, size);
  }
  if (size > PTRDIFF_MAX)
  {
    return nullptr;
  }
  Heap::Chunk& c = *chunk_of(p);
  const std::size_t before = c.size;
  size = rounded(size);
  if (size > c.size and c.next != nullptr and c.next->free and c.size + sizeof(Heap::Chunk) + c.next->size >= size)
  {
    merge_next(c);
  }
  if (size <= c.size)
  {
    split(c, size);
    heap.used += c.size - before;
    heap.peak = std::max(heap.peak, heap.used);
    return p;
  }
  void* const moved = heap_allocate(heap, size);
  if (moved != nullptr)
  {
    std::memcpy(moved, p, before);
    heap_free(heap, p);
  }
  return moved;
}

void heap_free(Heap& heap, void* p)
{
  if (p == nullptr)
  {
    return;
  }
  Heap::Chunk* c = chunk_of(p);
  LVL_SOUND_ASSERT(!c->free, "freed twice");
  c->free = true;
  heap.used -= c->size;
  if (c->next != nullptr and c->next->free)
  {
    merge_next(*c);
  }
  if (c->prev != nullptr and c->prev->free)
  {
    merge_next(*c->prev);
  }
}

}  // namespace lvl::sound
