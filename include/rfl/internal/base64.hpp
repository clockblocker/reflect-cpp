#ifndef RFL_INTERNAL_BASE64_HPP_
#define RFL_INTERNAL_BASE64_HPP_

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <new>
#include <string>
#include <string_view>

#include "../Bytestring.hpp"
#include "../Result.hpp"

namespace rfl::internal {

/// Encodes `_len` bytes directly into `_dst` using the standard RFC 4648 §4
/// Base64 alphabet and padding. When `EscapeSlashes` is true, each `'/'` is
/// emitted as `"\\/"` for JSON `escape_slashes` output. Caller must provide at
/// least `(_len / 3 + (_len % 3 != 0)) * (EscapeSlashes ? 8U : 4U)` writable
/// bytes in `_dst`.
template <bool EscapeSlashes = false>
inline char* encode_base64_raw(char* _dst, const std::byte* _src,
                               const std::size_t _len) noexcept {
  static constexpr char kAlphabet[65] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  auto write_ch = [&](const char _ch) noexcept {
    if constexpr (EscapeSlashes) {
      if (_ch == '/') {
        *_dst++ = '\\';
      }
    }
    *_dst++ = _ch;
  };
  std::size_t i = 0U;
  while (i + 3U <= _len) {
    const unsigned int v =
        (std::to_integer<unsigned int>(_src[i]) << 16) |
        (std::to_integer<unsigned int>(_src[i + 1U]) << 8) |
        std::to_integer<unsigned int>(_src[i + 2U]);
    write_ch(kAlphabet[(v >> 18) & 0x3FU]);
    write_ch(kAlphabet[(v >> 12) & 0x3FU]);
    write_ch(kAlphabet[(v >> 6) & 0x3FU]);
    write_ch(kAlphabet[v & 0x3FU]);
    i += 3U;
  }
  const std::size_t rem = _len - i;
  if (rem == 1U) {
    const unsigned int v = std::to_integer<unsigned int>(_src[i]) << 16;
    write_ch(kAlphabet[(v >> 18) & 0x3FU]);
    write_ch(kAlphabet[(v >> 12) & 0x3FU]);
    *_dst++ = '=';
    *_dst++ = '=';
  } else if (rem == 2U) {
    const unsigned int v =
        (std::to_integer<unsigned int>(_src[i]) << 16) |
        (std::to_integer<unsigned int>(_src[i + 1U]) << 8);
    write_ch(kAlphabet[(v >> 18) & 0x3FU]);
    write_ch(kAlphabet[(v >> 12) & 0x3FU]);
    write_ch(kAlphabet[(v >> 6) & 0x3FU]);
    *_dst++ = '=';
  }
  return _dst;
}

/// Encodes bytes using the standard Base64 alphabet and padding (RFC 4648).
inline std::string encode_base64(const Bytestring& _bytes) {
  const std::size_t n = _bytes.size();
  const std::size_t groups = n / 3U + (n % 3U != 0U ? 1U : 0U);
  constexpr std::size_t kMaxGroups =
      static_cast<std::size_t>((std::numeric_limits<std::ptrdiff_t>::max)()) /
      4U;
  if (groups > kMaxGroups) {
#if defined(__cpp_exceptions) || defined(__EXCEPTIONS) || defined(_CPPUNWIND)
    throw std::bad_alloc();
#else
    std::abort();
#endif
  }
  std::string encoded(groups * 4U, '\0');
  encode_base64_raw<false>(encoded.data(), _bytes.data(), n);
  return encoded;
}

consteval std::array<std::int8_t, 256> make_base64_decode_lut() noexcept {
  std::array<std::int8_t, 256> lut{};
  for (auto& entry : lut) {
    entry = -1;
  }
  for (int c = 'A'; c <= 'Z'; ++c) {
    lut[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - 'A');
  }
  for (int c = 'a'; c <= 'z'; ++c) {
    lut[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - 'a' + 26);
  }
  for (int c = '0'; c <= '9'; ++c) {
    lut[static_cast<std::size_t>(c)] = static_cast<std::int8_t>(c - '0' + 52);
  }
  lut[static_cast<std::size_t>('+')] = 62;
  lut[static_cast<std::size_t>('-')] = 62;
  lut[static_cast<std::size_t>('/')] = 63;
  lut[static_cast<std::size_t>('_')] = 63;
  return lut;
}

inline constexpr std::array<std::int8_t, 256> kBase64DecodeLut =
    make_base64_decode_lut();

/// Accepts standard and URL-safe Base64, with or without padding, as in
/// ProtoJSON. Invalid characters, lengths and padding are rejected.
inline Result<Bytestring> decode_base64(const std::string_view _encoded) {
  std::size_t size = _encoded.size();
  while (size != 0U && _encoded[size - 1U] == '=') {
    --size;
  }
  const std::size_t padding = _encoded.size() - size;
  if ((size & 3U) == 1U || padding > 2U ||
      (padding != 0U && (_encoded.size() & 3U) != 0U)) [[unlikely]] {
    return error("Invalid Base64 length or padding.");
  }

  const std::size_t full_groups = size >> 2U;
  const std::size_t rem = size & 3U;
  const std::size_t out_len =
      full_groups * 3U + (rem == 0U ? 0U : rem - 1U);
  Bytestring decoded(out_len);
  if (out_len == 0U) {
    return decoded;
  }

  const auto* src = reinterpret_cast<const unsigned char*>(_encoded.data());
  std::byte* dst = decoded.data();
  const auto& lut = kBase64DecodeLut;

  for (std::size_t g = 0U; g < full_groups; ++g) {
    const int v0 = lut[src[0]];
    const int v1 = lut[src[1]];
    const int v2 = lut[src[2]];
    const int v3 = lut[src[3]];
    if ((v0 | v1 | v2 | v3) < 0) [[unlikely]] {
      return error("Invalid character in Base64 string.");
    }
    const unsigned int triple = (static_cast<unsigned int>(v0) << 18U) |
                                (static_cast<unsigned int>(v1) << 12U) |
                                (static_cast<unsigned int>(v2) << 6U) |
                                static_cast<unsigned int>(v3);
    dst[0] = static_cast<std::byte>((triple >> 16U) & 0xffU);
    dst[1] = static_cast<std::byte>((triple >> 8U) & 0xffU);
    dst[2] = static_cast<std::byte>(triple & 0xffU);
    src += 4;
    dst += 3;
  }

  if (rem == 2U) {
    const int v0 = lut[src[0]];
    const int v1 = lut[src[1]];
    if ((v0 | v1) < 0) [[unlikely]] {
      return error("Invalid character in Base64 string.");
    }
    dst[0] = static_cast<std::byte>(((static_cast<unsigned int>(v0) << 2U) |
                                     (static_cast<unsigned int>(v1) >> 4U)) &
                                    0xffU);
  } else if (rem == 3U) {
    const int v0 = lut[src[0]];
    const int v1 = lut[src[1]];
    const int v2 = lut[src[2]];
    if ((v0 | v1 | v2) < 0) [[unlikely]] {
      return error("Invalid character in Base64 string.");
    }
    const unsigned int bits = (static_cast<unsigned int>(v0) << 12U) |
                              (static_cast<unsigned int>(v1) << 6U) |
                              static_cast<unsigned int>(v2);
    dst[0] = static_cast<std::byte>((bits >> 10U) & 0xffU);
    dst[1] = static_cast<std::byte>((bits >> 2U) & 0xffU);
  }
  return decoded;
}

}  // namespace rfl::internal

#endif
