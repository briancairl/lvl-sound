/**
 * @copyright 2026-present Brian Cairl
 *
 * @file memory_test.cpp
 */

// C++ Standard Library
#include <cstdint>
#include <cstring>
#include <random>
#include <vector>

// GTest
#include <gtest/gtest.h>

// LVL
#include "lvl/sound/memory.hpp"

using namespace lvl::sound;

TEST(Arena, AlignsAndRunsOut)
{
  std::vector<std::byte> block(64);
  Arena arena{block};
  std::span<char> c;
  std::span<double> d;
  ASSERT_TRUE(allocate(arena, 1, c));
  ASSERT_TRUE(allocate(arena, 2, d));
  EXPECT_EQ(reinterpret_cast<std::uintptr_t>(d.data()) % alignof(double), 0U);
  EXPECT_FALSE(allocate(arena, 8, d));
  EXPECT_TRUE(d.empty());
  EXPECT_FALSE(allocate(arena, SIZE_MAX / 2, d));
}

TEST(Heap, GivesBackAllOfWhatWasFreed)
{
  std::vector<std::byte> block(1 << 16);
  Heap heap = make_heap(block);
  void* const all = heap_allocate(heap, 60000);
  ASSERT_NE(all, nullptr);
  EXPECT_EQ(heap_allocate(heap, 10000), nullptr);
  heap_free(heap, all);

  std::mt19937 rng{7};
  struct Held
  {
    unsigned char* p;
    std::size_t size;
    unsigned char mark;
  };
  std::vector<Held> held;
  for (int i = 0; i < 20000; ++i)
  {
    if (held.empty() or rng() % 2 == 0)
    {
      const std::size_t size = rng() % 700;
      if (auto* const p = static_cast<unsigned char*>(heap_allocate(heap, size)); p != nullptr)
      {
        const auto mark = static_cast<unsigned char>(rng());
        std::memset(p, mark, size);
        held.push_back({p, size, mark});
      }
      continue;
    }
    const std::size_t at = rng() % held.size();
    Held& h = held[at];
    if (rng() % 3 == 0)
    {
      const std::size_t size = rng() % 1500;
      if (auto* const p = static_cast<unsigned char*>(heap_resize(heap, h.p, size)); p != nullptr)
      {
        for (std::size_t k = 0; k < std::min(size, h.size); ++k)
        {
          ASSERT_EQ(p[k], h.mark);
        }
        std::memset(p, h.mark, size);
        h.p = p;
        h.size = size;
      }
      continue;
    }
    for (std::size_t k = 0; k < h.size; ++k)
    {
      ASSERT_EQ(h.p[k], h.mark);
    }
    heap_free(heap, h.p);
    h = held.back();
    held.pop_back();
  }
  for (const Held& h : held)
  {
    heap_free(heap, h.p);
  }
  EXPECT_EQ(heap.used, 0U);
  EXPECT_NE(heap_allocate(heap, 60000), nullptr);
}

TEST(Heap, NothingIsStillSomewhere)
{
  std::vector<std::byte> block(1024);
  Heap heap = make_heap(block);
  EXPECT_NE(heap_allocate(heap, 0), nullptr);
  Heap none = make_heap({});
  EXPECT_EQ(heap_allocate(none, 0), nullptr);
}

TEST(HeapDeathTest, NoticesWhatIsFreedTwice)
{
  std::vector<std::byte> block(1024);
  Heap heap = make_heap(block);
  void* const p = heap_allocate(heap, 8);
  void* const q = heap_allocate(heap, 8);
  (void)q;
  heap_free(heap, p);
  EXPECT_DEATH(heap_free(heap, p), "freed twice");
}
