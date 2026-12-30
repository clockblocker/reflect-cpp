#ifndef RFL_INTERNAL_FLOAT_TO_STRING_HPP_
#define RFL_INTERNAL_FLOAT_TO_STRING_HPP_

#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>

#if !defined(__cpp_lib_to_chars) || defined(_LIBCPP_VERSION)
#include <locale>
#include <sstream>

#include "parse_float.hpp"
#endif

namespace rfl::internal {

/// By default, pad ordinary values to six fractional digits without losing
/// significant digits. A decimal point distinguishes YAML floats from ints.
template <class T, bool Pad = true>
  requires std::is_floating_point_v<T>
std::string float_to_string(const T _value) {
  if (std::isnan(_value)) return "nan";
  if (std::isinf(_value)) return _value < 0 ? "-inf" : "inf";

  std::string text;
#if defined(_LIBCPP_VERSION) || !defined(__cpp_lib_to_chars)
  // Some libc++ versions narrow long double to double in to_chars.
  // Older Apple deployment targets lack floating-point to_chars entirely.
#if defined(_LIBCPP_VERSION) && _LIBCPP_VERSION >= 14000 &&     \
    (!defined(__APPLE__) ||                                     \
     (defined(__ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__) && \
      __ENVIRONMENT_MAC_OS_X_VERSION_MIN_REQUIRED__ >= 130300))
  constexpr bool use_stream = std::is_same_v<T, long double>;
#else
  constexpr bool use_stream = true;
#endif
  if constexpr (use_stream) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    for (int digits = std::numeric_limits<T>::digits10;; ++digits) {
      stream.str("");
      stream.precision(digits);
      stream << _value;
      text = stream.str();
      T decoded;
      if (digits == std::numeric_limits<T>::max_digits10 ||
          (parse_float(text, decoded) && decoded == _value)) {
        break;
      }
    }
  } else
#endif
  {
    const auto magnitude = std::abs(_value);
    const bool fixed =
        magnitude == 0 || (magnitude >= T(1e-6) && magnitude < T(1e15));
    // Fixed output has at most 15 integer digits or five leading fractional
    // zeros. Scientific output needs only the significand and exponent.
    char buffer[std::numeric_limits<T>::max_digits10 + 24];
    const auto result = std::to_chars(
        buffer, buffer + sizeof(buffer), _value,
        fixed ? std::chars_format::fixed : std::chars_format::scientific);
    if (result.ec != std::errc{}) {
      throw std::runtime_error("Could not format floating-point value.");
    }
    text.assign(buffer, result.ptr);
  }
  const auto dot = text.find('.');
  const auto exponent = text.find('e');
  if (exponent != std::string::npos) {
    if (dot == std::string::npos) text.insert(exponent, ".0");
  } else if (dot == std::string::npos) {
    text += Pad ? ".000000" : ".0";
  } else if (Pad && text.size() < dot + 7) {
    text.resize(dot + 7, '0');
  }
  return text;
}

}  // namespace rfl::internal

#endif
