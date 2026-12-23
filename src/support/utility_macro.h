#pragma once

#include <type_traits>
#include <utility>

// offset of struct member
#define OFFSETOF(TYPE, ELEMENT) ((size_t)&(((TYPE *)0)->ELEMENT))

// assert
#include <assert.h>
#define ASSERT(X)

// Field extraction and insertion. Enums (Shift, AddrMode, ...) are handled
// through std::to_underlying instead of relying on implicit conversion.
namespace dobby {
namespace detail {
template <typename T> constexpr auto bit_value(T value) {
  if constexpr (std::is_enum_v<T>)
    return std::to_underlying(value);
  else
    return value;
}
} // namespace detail

template <typename T> [[nodiscard]] constexpr auto LeftShift(T value, unsigned width, unsigned offset) {
  const auto raw = detail::bit_value(value);
  using U = decltype(raw);
  return static_cast<U>((raw & ((U{1} << width) - 1)) << offset);
}

template <typename T> [[nodiscard]] constexpr auto RightShift(T value, unsigned width, unsigned offset) {
  const auto raw = detail::bit_value(value);
  using U = decltype(raw);
  return static_cast<U>((raw >> offset) & ((U{1} << width) - 1));
}
} // namespace dobby

// align
#ifndef ALIGN
#define ALIGN ALIGN_FLOOR
#endif
#define ALIGN_FLOOR(address, range) ((addr_t)address & ~((addr_t)range - 1))
#define ALIGN_CEIL(address, range) (((addr_t)address + (addr_t)range - 1) & ~((addr_t)range - 1))

// borrow from gdb, refer: binutils-gdb/gdb/arch/arm.h
#define submask(x) ((1L << ((x) + 1)) - 1)
#define bits(obj, st, fn) (((obj) >> (st)) & submask((fn) - (st)))
#define bit(obj, st) (((obj) >> (st)) & 1)
#define sbits(obj, st, fn) ((long)(bits(obj, st, fn) | ((long)bit(obj, fn) * ~submask(fn - st))))

// make it easy
#define set_bit(obj, st, bit) obj = (((~(1 << st)) & obj) | (bit << st))
#define set_bits(obj, st, fn, bits) obj = (((~(submask(fn - st) << st)) & obj) | (bits << st))

// definition to expand macro then apply to pragma message
// #pragma message(VAR_NAME_VALUE(HOST_OS_IOS))
#define VALUE_TO_STRING(x) #x
#define VALUE(x) VALUE_TO_STRING(x)
#define VAR_NAME_VALUE(var) #var "=" VALUE(var)

// format print
#ifdef __LP64__
#define __PRI_64_prefix "l"
#define __PRI_PTR_prefix "l"
#else
#define __PRI_64_prefix "ll"
#define __PRI_PTR_prefix
#endif
#define PRIxPTR __PRI_PTR_prefix "x" /* uintptr_t */

// deprecated declared
#if defined(__GNUC__) || defined(__clang__)
#define DEPRECATED __attribute__((deprecated))
#elif defined(_MSC_VER)
#define DEPRECATED __declspec(deprecated)
#else
#pragma message("WARNING: You need to implement DEPRECATED for this compiler")
#define DEPRECATED
#endif

// export method
#if defined(_WIN32)
#define PUBLIC
#else
#define PUBLIC __attribute__((visibility("default")))
#define INTERNAL __attribute__((visibility("internal")))
#endif