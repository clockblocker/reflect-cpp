#ifndef RFL_INTERNAL_PARSE_FLOAT_C_LOCALE_HPP_
#define RFL_INTERNAL_PARSE_FLOAT_C_LOCALE_HPP_

#include <cerrno>
#include <charconv>
#include <clocale>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>

#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__DragonFly__)
#include <xlocale.h>
#elif !defined(_WIN32)
#include <locale.h>
#endif

#include "exceptions.hpp"

namespace rfl::internal {

inline bool is_ascii_float_space(const char _c) noexcept {
  return _c == ' ' || _c == '\t' || _c == '\n' || _c == '\r' || _c == '\f' ||
         _c == '\v';
}

inline bool is_hex_float_prefix(std::string_view _sv) noexcept {
  if (!_sv.empty() && (_sv[0] == '-' || _sv[0] == '+')) {
    _sv.remove_prefix(1U);
  }
  return _sv.size() >= 2U && _sv[0] == '0' &&
         (_sv[1] == 'x' || _sv[1] == 'X');
}

#if defined(_WIN32)
// Process-lifetime C locale handle (intentionally not freed during static
// teardown to prevent static-destruction-order UAF).
inline _locale_t get_cached_c_locale() noexcept {
  static const _locale_t kLoc = _create_locale(LC_NUMERIC, "C");
  return kLoc;
}
#else
// Process-lifetime POSIX/Darwin C locale handle (intentionally not freed
// during static teardown to prevent static-destruction-order UAF).
inline locale_t get_cached_c_locale() noexcept {
  static const locale_t kLoc =
      ::newlocale(LC_NUMERIC_MASK, "C", static_cast<locale_t>(0));
  return kLoc;
}
#endif

/// Safely narrows a `double` produced by `_strtod_l` to `float` without
/// executing ISO C++ `[conv.double]` float-cast-overflow UB on finite values
/// outside `[-FLT_MAX, FLT_MAX]`. Sets `_err = ERANGE` on overflow to infinity
/// or complete underflow to zero, while preserving explicit `±inf`, `nan`,
/// `-0.0`, and non-zero subnormals. Exposed unconditionally for unit testing.
inline float narrow_double_to_float_checked(const double _d,
                                            int& _err) noexcept {
  constexpr double kFltMax =
      static_cast<double>((std::numeric_limits<float>::max)());
  constexpr double kFltOverflowThreshold = 0x1.ffffffp+127;
  constexpr double kDblMax = (std::numeric_limits<double>::max)();
  const double abs_d = _d < 0.0 ? -_d : _d;
  if (abs_d >= kFltOverflowThreshold && abs_d <= kDblMax) {
    _err = ERANGE;
    return _d < 0.0 ? -std::numeric_limits<float>::infinity()
                    : std::numeric_limits<float>::infinity();
  }
  if (abs_d > kFltMax && abs_d <= kDblMax) {
    return _d < 0.0 ? -(std::numeric_limits<float>::max)()
                    : (std::numeric_limits<float>::max)();
  }
  const float val = static_cast<float>(_d);
  if (_err == 0 && _d != 0.0 && val == 0.0f) {
    _err = ERANGE;
  }
  return val;
}

/// Locale-independent floating-point parser backed by a process-cached C
/// `locale_t` and `strto*_l`. Used as the portable fallback on toolchains
/// without floating-point `std::from_chars` (e.g., Apple libc++) and exposed
/// for direct unit testing on all platforms.
template <class T>
  requires std::is_floating_point_v<T>
inline bool parse_float_strto_c_locale(const std::string_view _sv,
                                       T& _out) noexcept {
  if (_sv.empty() || is_ascii_float_space(_sv.front()) ||
      is_hex_float_prefix(_sv)) {
    return false;
  }
  const std::size_t n = _sv.size();
  char stack_buf[128];
  std::string heap_buf;
  const char* cstr = stack_buf;
  if (n < sizeof(stack_buf)) {
    std::memcpy(stack_buf, _sv.data(), n);
    stack_buf[n] = '\0';
  } else {
#if RFL_HAS_EXCEPTIONS
    try {
      heap_buf.assign(_sv.data(), n);
    } catch (...) {
      return false;
    }
#else
    heap_buf.assign(_sv.data(), n);
#endif
    cstr = heap_buf.c_str();
  }

  const int saved_errno = errno;
  const auto loc = get_cached_c_locale();
  if (!loc) {
    errno = saved_errno;
    return false;
  }

  errno = 0;
  char* end = nullptr;
  T val{};
#if defined(_WIN32)
  if constexpr (std::is_same_v<T, float>) {
#if defined(_MSC_VER) || defined(_UCRT)
    val = _strtof_l(cstr, &end, loc);
#else
    const double d = _strtod_l(cstr, &end, loc);
    int narrow_err = errno;
    val = narrow_double_to_float_checked(d, narrow_err);
    errno = narrow_err;
#endif
  } else if constexpr (sizeof(T) == sizeof(double)) {
    val = static_cast<T>(_strtod_l(cstr, &end, loc));
  } else {
#if defined(_MSC_VER) || defined(_UCRT)
    val = static_cast<T>(_strtold_l(cstr, &end, loc));
#else
    val = static_cast<T>(_strtod_l(cstr, &end, loc));
#endif
  }
#else
  if constexpr (std::is_same_v<T, float>) {
    val = ::strtof_l(cstr, &end, loc);
  } else if constexpr (std::is_same_v<T, long double>) {
    val = ::strtold_l(cstr, &end, loc);
  } else {
    val = static_cast<T>(::strtod_l(cstr, &end, loc));
  }
#endif
  const int parse_errno = errno;
  errno = saved_errno;

  if (end == cstr || end != cstr + n) {
    return false;
  }
  // POSIX/Darwin strto*_l set errno = ERANGE on valid gradual underflow to a
  // finite non-zero subnormal; reject only overflow (|val| > 1, safe even under
  // -ffinite-math-only where std::isfinite may be folded) or underflow all the
  // way to zero (val == 0), preserving explicit inf/nan tokens (errno == 0).
  if (parse_errno == ERANGE &&
      (val == T{0} || val > T{1} || val < T{-1})) {
    return false;
  }
  _out = val;
  return true;
}

/// Parses a floating-point value from `_sv` strictly under the C locale
/// (independent of process `LC_NUMERIC`). Prefers `std::from_chars` where
/// available and falls back to the process-cached C-locale `strto*_l`.
/// Accepts an optional leading `+`; rejects empty input, leading/trailing
/// whitespace or junk, embedded NULs, hex floats, and out-of-range
/// overflow/underflow.
template <class T>
  requires std::is_floating_point_v<T>
inline bool parse_float_c_locale(const std::string_view _sv, T& _out) noexcept {
  if (_sv.empty() || is_ascii_float_space(_sv.front())) {
    return false;
  }
  std::string_view sv = _sv;
  if (sv.size() >= 2U && sv[0] == '+' && sv[1] != '-' && sv[1] != '+' &&
      !is_ascii_float_space(sv[1])) {
    sv.remove_prefix(1U);
  }
#if defined(__cpp_lib_to_chars) && __cpp_lib_to_chars >= 201611L && \
    !defined(__APPLE__)
  constexpr bool has_fp_from_chars =
      requires(const char* b, const char* e, T& v) { std::from_chars(b, e, v); };
#else
  constexpr bool has_fp_from_chars = false;
#endif
  if constexpr (has_fp_from_chars) {
    T val{};
    const auto [ptr, ec] =
        std::from_chars(sv.data(), sv.data() + sv.size(), val);
    if (ec != std::errc{} || ptr != sv.data() + sv.size()) {
      return false;
    }
    _out = val;
    return true;
  } else {
    return parse_float_strto_c_locale<T>(sv, _out);
  }
}

}  // namespace rfl::internal

#endif
