/**
 * @copyright 2026-present Brian Cairl
 *
 * @file denormals.hpp
 */
#pragma once

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

namespace lvl::sound
{

/// While it exists, this thread takes denormal floats for zero. Echoes and filters dying away are full of them, and
/// arithmetic on them is many times slower.
class FlushDenormals
{
public:
#if defined(__SSE__)
  FlushDenormals() : before_{_mm_getcsr()} { _mm_setcsr(before_ | 0x8040U); }
  ~FlushDenormals() { _mm_setcsr(before_); }
#else
  FlushDenormals() {}
  ~FlushDenormals() {}
#endif
  FlushDenormals(const FlushDenormals&) = delete;
  FlushDenormals& operator=(const FlushDenormals&) = delete;

private:
#if defined(__SSE__)
  unsigned before_;
#endif
};

}  // namespace lvl::sound
