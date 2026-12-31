/**
 * @copyright 2026-present Brian Cairl
 *
 * @file memory.hpp
 *
 * Memory is the caller's: nothing here takes any from the system.
 */
#pragma once

// C++ Standard Library
#include <cstddef>
#include <memory>
#include <span>
#include <type_traits>

namespace lvl::sound
{

/// Hands out a block front to back
struct Arena
{
  std::span<std::byte> block;
  std::size_t used = 0;
};

/// Null if there is no room
[[nodiscard]] void* allocate_bytes(Arena& arena, std::size_t size, std::size_t alignment);

/// Room for <code>count</code> default-constructed values. False if there is none.
template <typename T> [[nodiscard]] bool allocate(Arena& arena, std::size_t count, std::span<T>& out)
{
  static_assert(std::is_trivially_destructible_v<T>);
  out = {};
  if (count == 0)
  {
    return true;
  }
  if (count > arena.block.size() / sizeof(T))
  {
    return false;
  }
  auto* const p = static_cast<T*>(allocate_bytes(arena, count * sizeof(T), alignof(T)));
  if (p == nullptr)
  {
    return false;
  }
  std::uninitialized_value_construct_n(p, count);
  out = {p, count};
  return true;
}

/// A block which can be allocated from and freed to in any order, for libraries that need a heap
struct Heap
{
  struct Chunk;

  Chunk* first = nullptr;
  std::size_t used = 0;
  std::size_t peak = 0;
};

[[nodiscard]] Heap make_heap(std::span<std::byte> block);

[[nodiscard]] void* heap_allocate(Heap& heap, std::size_t size);
/// Null, leaving <code>p</code> as it was, if there is no room
[[nodiscard]] void* heap_resize(Heap& heap, void* p, std::size_t size);
void heap_free(Heap& heap, void* p);

}  // namespace lvl::sound
