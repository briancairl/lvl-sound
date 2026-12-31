/**
 * @copyright 2026-present Brian Cairl
 *
 * @file status.hpp
 */
#pragma once

// C++ Standard Library
#include <array>
#include <cstdarg>
#include <cstdio>

namespace lvl::sound
{

/// Whether something worked, and what to tell the user if it did not
class [[nodiscard]] Status
{
public:
  Status() = default;

  [[gnu::format(printf, 1, 2)]] static Status error(const char* format, ...)
  {
    Status s;
    s.ok_ = false;
    std::va_list args;
    va_start(args, format);
    std::vsnprintf(s.message_.data(), s.message_.size(), format, args);
    va_end(args);
    return s;
  }

  [[nodiscard]] bool ok() const { return ok_; }
  [[nodiscard]] const char* message() const { return message_.data(); }

private:
  bool ok_ = true;
  std::array<char, 240> message_ = {};
};

}  // namespace lvl::sound
