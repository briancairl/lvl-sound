/**
 * @copyright 2026-present Brian Cairl
 *
 * @file assert.hpp
 */
#pragma once

// C++ Standard Library
#include <cstdio>
#include <cstdlib>

/// Aborts, saying why, if something is wrong with the program. What can be wrong with a file is a
/// <code>Status</code> instead.
#define LVL_SOUND_ASSERT(cond, why)                                                                                    \
  do                                                                                                                   \
  {                                                                                                                    \
    if (!(cond))                                                                                                       \
    {                                                                                                                  \
      std::fprintf(stderr, "%s:%d: assertion failed: %s: %s\n", __FILE__, __LINE__, #cond, why);                       \
      std::abort();                                                                                                    \
    }                                                                                                                  \
  } while (false)
