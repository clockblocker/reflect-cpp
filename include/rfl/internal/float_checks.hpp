#ifndef RFL_INTERNAL_FLOAT_CHECKS_HPP_
#define RFL_INTERNAL_FLOAT_CHECKS_HPP_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

namespace rfl::internal {

/// Header-lightweight, `-ffinite-math-only`-safe, `FE_INVALID`-free finiteness
/// check (avoids pulling `<cmath>` into ubiquitous JSON/parsing headers).
template <class T>
constexpr bool is_finite_fp(const T _v) noexcept {
  static_assert(std::is_floating_point_v<T>);
  if constexpr (sizeof(T) == 4U && std::numeric_limits<T>::is_iec559 &&
                std::numeric_limits<T>::digits == 24 &&
                std::numeric_limits<T>::max_exponent == 128) {
    const auto bits = std::bit_cast<std::uint32_t>(_v);
    return (bits & 0x7f800000U) != 0x7f800000U;
  } else if constexpr (sizeof(T) == 8U && std::numeric_limits<T>::is_iec559 &&
                       std::numeric_limits<T>::digits == 53 &&
                       std::numeric_limits<T>::max_exponent == 1024) {
    const auto bits = std::bit_cast<std::uint64_t>(_v);
    return (bits & 0x7ff0000000000000ULL) != 0x7ff0000000000000ULL;
  } else if constexpr (sizeof(T) == 16U && std::numeric_limits<T>::is_iec559 &&
                       std::numeric_limits<T>::digits == 113 &&
                       std::numeric_limits<T>::max_exponent == 16384 &&
                       (std::endian::native == std::endian::little ||
                        std::endian::native == std::endian::big)) {
    const auto words = std::bit_cast<std::array<std::uint16_t, 8U>>(_v);
    constexpr std::size_t kExpIdx =
        (std::endian::native == std::endian::little) ? 7U : 0U;
    return (words[kExpIdx] & 0x7fffU) != 0x7fffU;
  } else if constexpr (std::numeric_limits<T>::is_iec559 &&
                       std::numeric_limits<T>::digits == 64 &&
                       std::numeric_limits<T>::max_exponent == 16384 &&
                       sizeof(T) >= 10U &&
                       std::endian::native == std::endian::little) {
    // x86 80-bit extended: inspect only the 2 non-padding sign+exponent bytes
    // at offset 8 (never reading uninitialized padding bytes).
    if (!std::is_constant_evaluated()) {
      std::uint16_t exp_word = 0U;
      std::memcpy(&exp_word,
                  reinterpret_cast<const unsigned char*>(&_v) + 8U,
                  sizeof(exp_word));
      return (exp_word & 0x7fffU) != 0x7fffU;
    }
    constexpr T kMax = (std::numeric_limits<T>::max)();
    return _v >= -kMax && _v <= kMax;
  } else {
    constexpr T kMax = (std::numeric_limits<T>::max)();
    return _v >= -kMax && _v <= kMax;
  }
}

/// Header-lightweight absolute value matching `std::fabs` sign-bit behavior
/// on `-0.0` (returns `+0.0`).
template <class T>
constexpr T fabs_fp(const T _v) noexcept {
  static_assert(std::is_floating_point_v<T>);
  return _v < T{0} ? -_v : (_v == T{0} ? T{0} : _v);
}

/// Exact floor for finite `long double` values already range-checked to
/// `|_v| < 2^53` (safe across both 64-bit binary64 and 80-bit/128-bit
/// `long double`, e.g., ISO-8601 seconds and sub-second nanoseconds).
constexpr long double floor_bounded_ld(const long double _v) noexcept {
  const auto i = static_cast<std::int64_t>(_v);
  const auto id = static_cast<long double>(i);
  return (_v < id) ? static_cast<long double>(i - 1) : id;
}

}  // namespace rfl::internal

#endif  // RFL_INTERNAL_FLOAT_CHECKS_HPP_
