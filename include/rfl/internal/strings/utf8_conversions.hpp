#ifndef RFL_INTERNAL_STRINGS_UTF8_CONVERSIONS_HPP_
#define RFL_INTERNAL_STRINGS_UTF8_CONVERSIONS_HPP_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>

namespace rfl::internal::strings {

// Locale-independent single-pass conversion between UTF-8 (std::string) and
// std::wstring.
//
// JSON is defined to be UTF-8 (RFC 8259), so the std::string side is always
// UTF-8. wchar_t is treated as UTF-32 where it is >= 4 bytes (Linux, macOS) and
// as UTF-16 where it is 2 bytes (Windows). Unlike std::mbsrtowcs / std::wcsrtombs
// this does not depend on the process's C locale, allocates no intermediate
// std::u32string, and cannot return an unchecked error sentinel.

namespace utf8_detail {

inline void append_utf8_codepoint(std::string& _out, const char32_t _cp) {
  if (_cp < 0x80U) {
    _out.push_back(static_cast<char>(_cp));
  } else if (_cp < 0x800U) {
    const char tmp[2] = {
        static_cast<char>(0xC0U | (_cp >> 6)),
        static_cast<char>(0x80U | (_cp & 0x3FU)),
    };
    _out.append(tmp, 2U);
  } else if (_cp < 0x10000U) {
    const char tmp[3] = {
        static_cast<char>(0xE0U | (_cp >> 12)),
        static_cast<char>(0x80U | ((_cp >> 6) & 0x3FU)),
        static_cast<char>(0x80U | (_cp & 0x3FU)),
    };
    _out.append(tmp, 3U);
  } else {
    const char tmp[4] = {
        static_cast<char>(0xF0U | (_cp >> 18)),
        static_cast<char>(0x80U | ((_cp >> 12) & 0x3FU)),
        static_cast<char>(0x80U | ((_cp >> 6) & 0x3FU)),
        static_cast<char>(0x80U | (_cp & 0x3FU)),
    };
    _out.append(tmp, 4U);
  }
}

/// Decodes UTF-8 directly into UTF-32 (`sizeof(WideChar) >= 4`) or UTF-16
/// (`sizeof(WideChar) == 2`) in a single pass with zero intermediate
/// `std::u32string`. Returns `std::nullopt` if the input is not well-formed
/// UTF-8 (truncated, overlong, bad continuation byte, surrogate code point, or
/// `> 0x10FFFF`).
template <class WideChar>
inline std::optional<std::basic_string<WideChar>> utf8_to_wide_impl(
    const std::string_view _str) {
  static_assert(sizeof(WideChar) == 2 || sizeof(WideChar) >= 4,
                "Unsupported wide character width.");
  std::basic_string<WideChar> out;
  const std::size_t n = _str.size();
  if (n == 0U) {
    return out;
  }
  // Every valid UTF-8 sequence emits at most as many UTF-16 or UTF-32 code
  // units as its input byte length (1->1, 2->1, 3->1, 4->1 or 2).
  out.reserve(n);

  std::size_t i = 0;
  while (i < n) {
    const auto c = static_cast<unsigned char>(_str[i]);
    if (c < 0x80U) {
      out.push_back(static_cast<WideChar>(c));
      ++i;
      continue;
    }

    if ((c >> 5) == 0x6U) {
      if (n - i < 2U) {
        return std::nullopt;  // truncated 2-byte sequence
      }
      const auto cc1 = static_cast<unsigned char>(_str[i + 1U]);
      if ((cc1 & 0xC0U) != 0x80U) {
        return std::nullopt;  // bad continuation byte
      }
      const char32_t cp =
          (static_cast<char32_t>(c & 0x1FU) << 6) | (cc1 & 0x3FU);
      if (cp < 0x80U) {
        return std::nullopt;  // overlong 2-byte encoding
      }
      out.push_back(static_cast<WideChar>(cp));
      i += 2U;
    } else if ((c >> 4) == 0xEU) {
      if (n - i < 3U) {
        return std::nullopt;  // truncated 3-byte sequence
      }
      const auto cc1 = static_cast<unsigned char>(_str[i + 1U]);
      const auto cc2 = static_cast<unsigned char>(_str[i + 2U]);
      if ((cc1 & 0xC0U) != 0x80U || (cc2 & 0xC0U) != 0x80U) {
        return std::nullopt;  // bad continuation byte
      }
      const char32_t cp = (static_cast<char32_t>(c & 0x0FU) << 12) |
                          (static_cast<char32_t>(cc1 & 0x3FU) << 6) |
                          (cc2 & 0x3FU);
      if (cp < 0x800U) {
        return std::nullopt;  // overlong 3-byte encoding
      }
      if (cp >= 0xD800U && cp <= 0xDFFFU) {
        return std::nullopt;  // UTF-16 surrogate code point
      }
      out.push_back(static_cast<WideChar>(cp));
      i += 3U;
    } else if ((c >> 3) == 0x1EU) {
      if (n - i < 4U) {
        return std::nullopt;  // truncated 4-byte sequence
      }
      const auto cc1 = static_cast<unsigned char>(_str[i + 1U]);
      const auto cc2 = static_cast<unsigned char>(_str[i + 2U]);
      const auto cc3 = static_cast<unsigned char>(_str[i + 3U]);
      if ((cc1 & 0xC0U) != 0x80U || (cc2 & 0xC0U) != 0x80U ||
          (cc3 & 0xC0U) != 0x80U) {
        return std::nullopt;  // bad continuation byte
      }
      const char32_t cp = (static_cast<char32_t>(c & 0x07U) << 18) |
                          (static_cast<char32_t>(cc1 & 0x3FU) << 12) |
                          (static_cast<char32_t>(cc2 & 0x3FU) << 6) |
                          (cc3 & 0x3FU);
      if (cp < 0x10000U || cp > 0x10FFFFU) {
        return std::nullopt;  // overlong 4-byte encoding or out of range
      }
      if constexpr (sizeof(WideChar) >= 4) {
        out.push_back(static_cast<WideChar>(cp));
      } else {
        const char32_t v = cp - 0x10000U;
        out.push_back(static_cast<WideChar>(0xD800U + (v >> 10)));
        out.push_back(static_cast<WideChar>(0xDC00U + (v & 0x3FFU)));
      }
      i += 4U;
    } else {
      return std::nullopt;  // invalid leading byte
    }
  }
  return out;
}

/// Encodes UTF-32 (`sizeof(WideChar) >= 4`) or UTF-16 (`sizeof(WideChar) == 2`)
/// directly to UTF-8 in a single pass with zero intermediate `std::u32string`.
/// Takes `(data, size)` rather than `std::basic_string_view<WideChar>` so it
/// never depends on `std::char_traits` for arbitrary wide integer types.
/// Returns `std::nullopt` on negative signed UTF-32 values, surrogates,
/// unpaired UTF-16 surrogates, or code points `> 0x10FFFF`.
template <class WideChar>
inline std::optional<std::string> wide_to_utf8_impl(const WideChar* _data,
                                                    const std::size_t _n) {
  static_assert(sizeof(WideChar) == 2 || sizeof(WideChar) >= 4,
                "Unsupported wide character width.");
  std::string out;
  if (_n == 0U) {
    return out;
  }
  out.reserve(_n);

  if constexpr (sizeof(WideChar) >= 4) {
    using UnsignedWide = std::make_unsigned_t<WideChar>;
    for (std::size_t i = 0; i < _n; ++i) {
      const WideChar w = _data[i];
      if constexpr (std::is_signed_v<WideChar>) {
        if (w < 0) {
          return std::nullopt;  // negative signed wchar_t
        }
      }
      const auto u = static_cast<UnsignedWide>(w);
      if (u > 0x10FFFFU || (u >= 0xD800U && u <= 0xDFFFU)) {
        return std::nullopt;  // out of range or surrogate code point
      }
      append_utf8_codepoint(out, static_cast<char32_t>(u));
    }
  } else {  // UTF-16
    for (std::size_t i = 0; i < _n; ++i) {
      const auto u =
          static_cast<char32_t>(static_cast<std::uint16_t>(_data[i]));
      if (u >= 0xD800U && u <= 0xDBFFU) {  // high surrogate
        if (i + 1U >= _n) {
          return std::nullopt;  // unpaired high surrogate at end
        }
        const auto lo =
            static_cast<char32_t>(static_cast<std::uint16_t>(_data[i + 1U]));
        if (lo < 0xDC00U || lo > 0xDFFFU) {
          return std::nullopt;  // high surrogate not followed by low surrogate
        }
        const char32_t cp =
            0x10000U + ((u - 0xD800U) << 10) + (lo - 0xDC00U);
        append_utf8_codepoint(out, cp);
        ++i;
      } else if (u >= 0xDC00U && u <= 0xDFFFU) {
        return std::nullopt;  // unpaired low surrogate
      } else {
        append_utf8_codepoint(out, u);
      }
    }
  }
  return out;
}

}  // namespace utf8_detail

/// Converts a UTF-8-encoded string to a std::wstring. Returns std::nullopt
/// if the input is not well-formed UTF-8.
inline std::optional<std::wstring> utf8_to_wstring(
    const std::string_view _str) {
  return utf8_detail::utf8_to_wide_impl<wchar_t>(_str);
}

/// Converts a std::wstring to a UTF-8-encoded std::string. Returns std::nullopt
/// if the input contains unpaired surrogates or otherwise invalid code units.
inline std::optional<std::string> wstring_to_utf8(
    const std::wstring_view _str) {
  return utf8_detail::wide_to_utf8_impl(_str.data(), _str.size());
}

}  // namespace rfl::internal::strings

#endif
