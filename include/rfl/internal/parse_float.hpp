#ifndef RFL_INTERNAL_PARSE_FLOAT_HPP_
#define RFL_INTERNAL_PARSE_FLOAT_HPP_

#include <locale.h>
#ifdef __APPLE__
#include <xlocale.h>
#endif

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <string>
#include <type_traits>

namespace rfl::internal {

/// Parse in the target precision with a dot decimal separator, including on
/// systems without floating-point from_chars. ERANGE also occurs for valid
/// subnormals, which std::stod would reject.
template <class T>
  requires std::is_floating_point_v<T>
bool parse_float(const std::string& _str, T& _value) noexcept {
#ifndef __APPLE__
  const auto* first = _str.data();
  const auto* last = first + _str.size();
  if constexpr (requires { std::from_chars(first, last, _value); }) {
    const auto result = std::from_chars(first, last, _value);
    if (result.ec == std::errc{} && result.ptr == last) return true;
  }
#endif

  // Also accept the leading whitespace, plus sign and hex notation that
  // strtod accepts but from_chars doesn't.
  char* end = nullptr;
#ifdef _WIN32
  const auto loc = _create_locale(LC_NUMERIC, "C");
  if (!loc) return false;
  errno = 0;
  if constexpr (std::is_same_v<T, float>) {
    _value = _strtof_l(_str.c_str(), &end, loc);
  } else {
    _value = static_cast<T>(_strtod_l(_str.c_str(), &end, loc));
  }
  const int err = errno;
  _free_locale(loc);
#else
  const auto loc = newlocale(LC_NUMERIC_MASK, "C", nullptr);
  if (!loc) return false;
  errno = 0;
  if constexpr (std::is_same_v<T, float>) {
    _value = strtof_l(_str.c_str(), &end, loc);
  } else if constexpr (std::is_same_v<T, double>) {
    _value = strtod_l(_str.c_str(), &end, loc);
  } else {
    _value = strtold_l(_str.c_str(), &end, loc);
  }
  const int err = errno;
  freelocale(loc);
#endif
  return end != _str.c_str() && end == _str.c_str() + _str.size() &&
         (err != ERANGE || (_value != 0 && std::isfinite(_value)));
}

}  // namespace rfl::internal

#endif
