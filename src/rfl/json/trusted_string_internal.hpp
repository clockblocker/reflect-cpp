#ifndef RFL_SRC_JSON_TRUSTED_STRING_INTERNAL_HPP_
#define RFL_SRC_JSON_TRUSTED_STRING_INTERNAL_HPP_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include "rfl/internal/always_inline.hpp"
#include "rfl/json/Reader.hpp"

namespace rfl::json::detail {
// Validated-slice cursor helpers shared by `scan()` / `scan_fast()` /
// `ValidatedFrame` (RPC framing, MessagePack transcoding, and revisitable-slice
// typed decoding).
RFL_ALWAYS_INLINE const char* scan_trusted_str_stop(
    const char* p, const char* const end) noexcept {
#if RFL_JSON_HAS_SSE2
  const __m128i q = _mm_set1_epi8('"');
  const __m128i b = _mm_set1_epi8('\\');
  while (end - p >= 16) {
    const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
    const unsigned mask = static_cast<unsigned>(_mm_movemask_epi8(
        _mm_or_si128(_mm_cmpeq_epi8(v, q), _mm_cmpeq_epi8(v, b))));
    if (mask != 0U) {
      return p + static_cast<std::size_t>(std::countr_zero(mask));
    }
    p += 16;
  }
#else
  if constexpr (std::endian::native == std::endian::little) {
    constexpr std::uint64_t kLo = 0x0101010101010101ULL;
    constexpr std::uint64_t kHi = 0x8080808080808080ULL;
    constexpr std::uint64_t kQuote = 0x2222222222222222ULL;
    constexpr std::uint64_t kSlash = 0x5C5C5C5C5C5C5C5CULL;
    while (end - p >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8U);
      const std::uint64_t xq = w ^ kQuote;
      const std::uint64_t xs = w ^ kSlash;
      const std::uint64_t hit =
          ((xq - kLo) & ~xq & kHi) | ((xs - kLo) & ~xs & kHi);
      if (hit != 0ULL) {
        return p + (static_cast<std::size_t>(std::countr_zero(hit)) >> 3U);
      }
      p += 8;
    }
  }
#endif
  while (p < end && *p != '"' && *p != '\\') ++p;
  return p;
}

}  // namespace rfl::json::detail
#endif
