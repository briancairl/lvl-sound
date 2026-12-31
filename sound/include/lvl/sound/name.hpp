/**
 * @copyright 2026-present Brian Cairl
 *
 * @file name.hpp
 */
#pragma once

// C++ Standard Library
#include <algorithm>
#include <array>
#include <cstddef>
#include <string_view>

namespace lvl::sound
{

/// A short string, held in place. What does not fit is cut off.
class Name
{
public:
  static constexpr std::size_t kCapacity = 47;

  constexpr Name() = default;
  constexpr Name(std::string_view s) { assign(s); }
  constexpr Name(const char* s) { assign(s); }

  constexpr void assign(std::string_view s)
  {
    size_ = std::min(s.size(), kCapacity);
    data_ = {};
    std::copy_n(s.data(), size_, data_.data());
  }

  [[nodiscard]] constexpr std::string_view view() const { return {data_.data(), size_}; }
  [[nodiscard]] constexpr const char* c_str() const { return data_.data(); }
  [[nodiscard]] constexpr bool empty() const { return size_ == 0; }

  friend constexpr bool operator==(const Name& a, std::string_view b) { return a.view() == b; }
  friend constexpr bool operator==(const Name& a, const Name& b) { return a.view() == b.view(); }

private:
  std::array<char, kCapacity + 1> data_ = {};
  std::size_t size_ = 0;
};

}  // namespace lvl::sound
