#ifndef DOBBY_SUPPORT_UNALIGNED_H
#define DOBBY_SUPPORT_UNALIGNED_H

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <span>
#include <type_traits>

#include "support/cpp26.h"

namespace dobby {

// Code buffers are byte-addressed, and instruction words are often read or
// written at offsets that are not naturally aligned. Reinterpreting those bytes
// as T is undefined behavior (alignment and strict aliasing); going through a
// byte array with std::bit_cast is the defined equivalent.
template <typename T> [[nodiscard]] T load_unaligned(std::span<const std::byte> bytes) {
  static_assert(std::is_trivially_copyable_v<T>, "unaligned access requires a trivially copyable type");
  const size_t size = bytes.size();
  DOBBY_ASSUME(size >= sizeof(T));
  std::array<std::byte, sizeof(T)> value{};
  std::ranges::copy(bytes.first<sizeof(T)>(), value.begin());
  return std::bit_cast<T>(value);
}

template <typename T> void store_unaligned(std::span<std::byte> bytes, T value) {
  static_assert(std::is_trivially_copyable_v<T>, "unaligned access requires a trivially copyable type");
  const size_t size = bytes.size();
  DOBBY_ASSUME(size >= sizeof(T));
  const auto encoded = std::bit_cast<std::array<std::byte, sizeof(T)>>(value);
  std::ranges::copy(encoded, bytes.begin());
}

} // namespace dobby

#endif