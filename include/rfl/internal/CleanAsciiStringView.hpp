#ifndef RFL_INTERNAL_CLEAN_ASCII_STRING_VIEW_HPP_
#define RFL_INTERNAL_CLEAN_ASCII_STRING_VIEW_HPP_

#include <string_view>

namespace rfl::internal {

/// Compile-time-verified clean ASCII string slice (`0x20 <= c < 0x7F`,
/// excluding `"`, `\`, and `/`) immune to JSON unicode/slash escaping.
struct CleanAsciiStringView {
  std::string_view sv;
};

constexpr bool is_clean_ascii_json_sv(const std::string_view _sv) noexcept {
  for (const char ch : _sv) {
    const unsigned char c = static_cast<unsigned char>(ch);
    if (c < 0x20U || c >= 0x7FU || c == '"' || c == '\\' || c == '/') {
      return false;
    }
  }
  return true;
}

}  // namespace rfl::internal

#endif
