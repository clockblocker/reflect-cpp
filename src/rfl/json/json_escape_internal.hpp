#ifndef RFL_SRC_JSON_ESCAPE_INTERNAL_HPP_
#define RFL_SRC_JSON_ESCAPE_INTERNAL_HPP_

#include <cstddef>
#include <cstdint>
#include <string>

#include "rfl/internal/always_inline.hpp"

namespace rfl::json::detail {

RFL_ALWAYS_INLINE int hex_digit_val(const unsigned char _c) noexcept {
  if (_c >= '0' && _c <= '9') return _c - '0';
  if (_c >= 'a' && _c <= 'f') return _c - 'a' + 10;
  if (_c >= 'A' && _c <= 'F') return _c - 'A' + 10;
  return -1;
}

RFL_ALWAYS_INLINE bool parse_hex4(const char* const _p, const char* const _end,
                                  std::uint32_t& _out) noexcept {
  if (static_cast<std::size_t>(_end - _p) < 4U) return false;
  const int d0 = hex_digit_val(static_cast<unsigned char>(_p[0]));
  const int d1 = hex_digit_val(static_cast<unsigned char>(_p[1]));
  const int d2 = hex_digit_val(static_cast<unsigned char>(_p[2]));
  const int d3 = hex_digit_val(static_cast<unsigned char>(_p[3]));
  if ((d0 | d1 | d2 | d3) < 0) return false;
  _out = (static_cast<std::uint32_t>(d0) << 12) |
         (static_cast<std::uint32_t>(d1) << 8) |
         (static_cast<std::uint32_t>(d2) << 4) | static_cast<std::uint32_t>(d3);
  return true;
}

/// Parses 4 hex digits + optional UTF-16 low surrogate pair after `\u`,
/// advancing `_p` and storing the decoded Unicode scalar value in `_cp`.
inline bool parse_json_unicode_escape(const char*& _p, const char* const _end,
                                      std::uint32_t& _cp) noexcept {
  if (!parse_hex4(_p, _end, _cp)) return false;
  _p += 4;
  if (_cp >= 0xD800U && _cp <= 0xDBFFU) {
    if (static_cast<std::size_t>(_end - _p) < 6U || _p[0] != '\\' ||
        _p[1] != 'u') {
      return false;
    }
    std::uint32_t lo = 0U;
    if (!parse_hex4(_p + 2, _end, lo) || lo < 0xDC00U || lo > 0xDFFFU) {
      return false;
    }
    _p += 6;
    _cp = 0x10000U + (((_cp - 0xD800U) << 10) | (lo - 0xDC00U));
  } else if (_cp >= 0xDC00U && _cp <= 0xDFFFU) {
    return false;
  }
  return true;
}

RFL_ALWAYS_INLINE void append_utf8_scalar(std::string& _out,
                                          const std::uint32_t _cp) {
  if (_cp < 0x80U) {
    _out.push_back(static_cast<char>(_cp));
    return;
  }
  const int shift = _cp < 0x800U ? 6 : (_cp < 0x10000U ? 12 : 18);
  const unsigned lead = shift == 6 ? 0xC0U : (shift == 12 ? 0xE0U : 0xF0U);
  _out.push_back(static_cast<char>(lead | (_cp >> shift)));
  for (int i = shift - 6; i >= 0; i -= 6) {
    _out.push_back(static_cast<char>(0x80U | ((_cp >> i) & 0x3FU)));
  }
}

inline void append_canonical_escaped_cp(std::string& _out,
                                        const std::uint32_t _cp) {
  static constexpr char kHex[] = "0123456789ABCDEF";
  switch (_cp) {
    case '"':
      _out.append("\\\"", 2U);
      return;
    case '\\':
      _out.append("\\\\", 2U);
      return;
    case '\b':
      _out.append("\\b", 2U);
      return;
    case '\f':
      _out.append("\\f", 2U);
      return;
    case '\n':
      _out.append("\\n", 2U);
      return;
    case '\r':
      _out.append("\\r", 2U);
      return;
    case '\t':
      _out.append("\\t", 2U);
      return;
    default:
      break;
  }
  if (_cp < 0x20U) {
    const char buf[6] = {'\\', 'u', '0', '0', kHex[(_cp >> 4) & 0x0FU],
                         kHex[_cp & 0x0FU]};
    _out.append(buf, 6U);
    return;
  }
  append_utf8_scalar(_out, _cp);
}

}  // namespace rfl::json::detail

#endif
