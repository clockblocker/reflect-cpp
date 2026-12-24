#ifndef RFL_INTERNAL_DECIMAL_INT64_HPP_
#define RFL_INTERNAL_DECIMAL_INT64_HPP_

#include <charconv>
#include <string>
#include <string_view>
#include <system_error>

namespace rfl::internal {

template <class T>
bool parse_decimal_int64(std::string_view text, T& out) noexcept {
  // from_chars checks the sign, digits and range, but permits padded zeroes.
  if (text.empty() || text.size() > 20 ||
      (text.size() > 1 && (text[0] == '0' || text.starts_with("-0"))))
    return false;
  const auto end = text.data() + text.size();
  T value{};
  const auto [ptr, ec] = std::from_chars(text.data(), end, value);
  if (ec != std::errc{} || ptr != end) return false;
  out = value;
  return true;
}

template <class T>
std::string format_decimal_int64(T value) {
  char buf[20];  // Both UINT64_MAX and signed INT64_MIN fit in 20 bytes.
  return std::string(buf, std::to_chars(buf, buf + sizeof(buf), value).ptr);
}

}  // namespace rfl::internal

#endif
