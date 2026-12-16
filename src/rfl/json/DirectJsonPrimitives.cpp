#include "rfl/json/internal/DirectJsonPrimitives.hpp"

#include <cstring>

#if defined(__AVX2__)
#define RFL_JSON_HAS_AVX2 1
#include <immintrin.h>
#else
#define RFL_JSON_HAS_AVX2 0
#endif

namespace rfl::json::internal {

namespace {

#if RFL_JSON_HAS_AVX2
RFL_ALWAYS_INLINE std::uint32_t simd_bad_mask_32(
    const __m256i _chunk) noexcept {
  const __m256i bad = _mm256_or_si256(
      _mm256_cmpgt_epi8(_mm256_set1_epi8(0x20), _chunk),
      _mm256_or_si256(_mm256_cmpeq_epi8(_chunk, _mm256_set1_epi8('"')),
                      _mm256_cmpeq_epi8(_chunk, _mm256_set1_epi8('\\'))));
  return static_cast<std::uint32_t>(_mm256_movemask_epi8(bad));
}
#endif

RFL_ALWAYS_INLINE int hex_digit_val(const unsigned char _c) noexcept {
  if (_c >= '0' && _c <= '9') return _c - '0';
  if (_c >= 'a' && _c <= 'f') return _c - 'a' + 10;
  if (_c >= 'A' && _c <= 'F') return _c - 'A' + 10;
  return -1;
}

RFL_ALWAYS_INLINE bool parse_hex4(const char* _p, const char* const _end,
                                  std::uint32_t& _out) noexcept {
  if (static_cast<std::size_t>(_end - _p) < 4) return false;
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
/// advancing `p` and storing the decoded Unicode scalar value in `_cp`.
bool parse_json_unicode_escape(const char*& p, const char* const _end,
                               std::uint32_t& _cp) noexcept {
  if (!parse_hex4(p, _end, _cp)) return false;
  p += 4;
  if (_cp >= 0xD800U && _cp <= 0xDBFFU) {
    if (static_cast<std::size_t>(_end - p) < 6 || p[0] != '\\' || p[1] != 'u') {
      return false;
    }
    std::uint32_t lo = 0;
    if (!parse_hex4(p + 2, _end, lo) || lo < 0xDC00U || lo > 0xDFFFU) {
      return false;
    }
    p += 6;
    _cp = 0x10000U + (((_cp - 0xD800U) << 10) | (lo - 0xDC00U));
  } else if (_cp >= 0xDC00U && _cp <= 0xDFFFU) {
    return false;
  }
  return true;
}

/// Validates and skips an RFC 8259 string starting at opening `"`.
const char* skip_json_string(const char* p, const char* const _end) noexcept {
  if (p >= _end || *p != '"') return nullptr;
  ++p;
  for (;;) {
    p = find_json_str_special(p, _end);
    if (p >= _end) return nullptr;
    const auto c = static_cast<unsigned char>(*p);
    if (c == '"') return p + 1;
    if (c == '\\') {
      ++p;
      if (p >= _end) return nullptr;
      const char e = *p++;
      if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' ||
          e == 'n' || e == 'r' || e == 't') {
        continue;
      }
      if (e == 'u') {
        std::uint32_t cp = 0;
        if (!parse_json_unicode_escape(p, _end, cp)) return nullptr;
        continue;
      }
      return nullptr;
    }
    if (c < 0x20U) return nullptr;
    const std::size_t ulen = validate_utf8_len(p, _end);
    if (ulen == 0) return nullptr;
    p += ulen;
  }
}

/// Fast grammar-only RFC 8259 number skipper (zero float conversion).
/// Bails out on extreme exponent/integer lengths so yyjson's exact overflow
/// diagnostics are preserved.
const char* skip_json_number(const char* p, const char* const _end) noexcept {
  if (p >= _end) return nullptr;
  if (*p == '-') {
    ++p;
    if (p >= _end) return nullptr;
  }
  const unsigned d0 =
      static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
  if (d0 > 9U) return nullptr;
  ++p;
  std::size_t int_digits = 0;
  if (d0 == 0U) {
    if (p < _end &&
        static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') <= 9U) {
      return nullptr;
    }
  } else {
    const char* const int_start = p;
    while (p < _end &&
           static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') <= 9U) {
      ++p;
    }
    int_digits = static_cast<std::size_t>(p - int_start) + 1U;
    if (int_digits > 300U) {
      direct_reader_bailout_flag() = true;
      return nullptr;
    }
  }
  if (p < _end && *p == '.') {
    ++p;
    if (p >= _end ||
        static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') > 9U) {
      return nullptr;
    }
    ++p;
    while (p < _end &&
           static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') <= 9U) {
      ++p;
    }
  }
  if (p < _end && (*p == 'e' || *p == 'E')) {
    ++p;
    bool exp_neg = false;
    if (p < _end && (*p == '+' || *p == '-')) {
      exp_neg = (*p == '-');
      ++p;
    }
    if (p >= _end ||
        static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') > 9U) {
      return nullptr;
    }
    std::int32_t ev = 0;
    while (p < _end) {
      const unsigned d =
          static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
      if (d > 9U) break;
      ev = ev * 10 + static_cast<std::int32_t>(d);
      if (ev > 300 || (!exp_neg && (static_cast<std::int64_t>(ev) +
                                        static_cast<std::int64_t>(int_digits) >
                                    305))) {
        direct_reader_bailout_flag() = true;
        return nullptr;
      }
      ++p;
    }
  }
  return p;
}

/// Fast non-validating string-skip used only by `count_json_array_elements`
/// (exact string syntax & UTF-8 are validated during actual element parsing).
RFL_ALWAYS_INLINE const char* skip_array_string_fast(
    const char* p, const char* const _end) noexcept {
  for (;;) {
    p = find_json_str_special(p, _end);
    if (p >= _end) return nullptr;
    if (*p == '"') return p + 1;
    if (*p == '\\') {
      if (_end - p < 2) return nullptr;
      p += 2;
      continue;
    }
    ++p;
  }
}

/// Unified AVX2 / SSE2 / NEON64 / SWAR clean-ASCII scan (and optional copy).
template <bool _copy>
RFL_ALWAYS_INLINE std::size_t scan_clean_json_ascii_impl(
    char* _dst, const char* _s, const std::size_t _len) noexcept {
  std::size_t i = 0;
#if RFL_JSON_HAS_AVX2
  while (i + 32 <= _len) {
    const __m256i chunk =
        _mm256_loadu_si256(reinterpret_cast<const __m256i*>(_s + i));
    const std::uint32_t mask = simd_bad_mask_32(chunk);
    if (mask != 0U) [[unlikely]] {
      const std::size_t tz = static_cast<std::size_t>(std::countr_zero(mask));
      if constexpr (_copy) {
        if (tz > 0) std::memcpy(_dst + i, _s + i, tz);
      }
      return i + tz;
    }
    if constexpr (_copy) {
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(_dst + i), chunk);
    }
    i += 32;
  }
#endif
#if RFL_JSON_HAS_SSE2
  while (i + 16 <= _len) {
    const __m128i chunk =
        _mm_loadu_si128(reinterpret_cast<const __m128i*>(_s + i));
    const std::uint32_t mask = simd_bad_mask_16(chunk);
    if (mask != 0U) [[unlikely]] {
      const std::size_t tz = static_cast<std::size_t>(std::countr_zero(mask));
      if constexpr (_copy) {
        if (tz > 0) std::memcpy(_dst + i, _s + i, tz);
      }
      return i + tz;
    }
    if constexpr (_copy) {
      _mm_storeu_si128(reinterpret_cast<__m128i*>(_dst + i), chunk);
    }
    i += 16;
  }
#elif RFL_JSON_HAS_NEON64
  while (i + 16 <= _len) {
    const uint8x16_t chunk =
        vld1q_u8(reinterpret_cast<const std::uint8_t*>(_s + i));
    const std::uint64_t mask = simd_bad_mask_16(chunk);
    if (mask != 0ULL) [[unlikely]] {
      const std::size_t tz =
          static_cast<std::size_t>(std::countr_zero(mask)) >> 2;
      if constexpr (_copy) {
        if (tz > 0) std::memcpy(_dst + i, _s + i, tz);
      }
      return i + tz;
    }
    if constexpr (_copy) {
      vst1q_u8(reinterpret_cast<std::uint8_t*>(_dst + i), chunk);
    }
    i += 16;
  }
#endif
  if constexpr (std::endian::native == std::endian::little) {
    while (i + 8 <= _len) {
      std::uint64_t w;
      std::memcpy(&w, _s + i, 8);
      const std::uint64_t bad = swar_has_unsafe(w);
      if (bad != 0ULL) [[unlikely]] {
        const std::size_t tz =
            static_cast<std::size_t>(std::countr_zero(bad)) >> 3;
        if constexpr (_copy) {
          if (tz > 0) std::memcpy(_dst + i, _s + i, tz);
        }
        return i + tz;
      }
      if constexpr (_copy) std::memcpy(_dst + i, &w, 8);
      i += 8;
    }
  }
  while (i < _len) {
    const unsigned char c = static_cast<unsigned char>(_s[i]);
    if (c < 0x20 || c >= 0x80 || c == '"' || c == '\\') [[unlikely]] {
      return i;
    }
    if constexpr (_copy) _dst[i] = static_cast<char>(c);
    ++i;
  }
  return _len;
}

}  // namespace

DirectReaderTls& direct_reader_tls() noexcept {
  thread_local DirectReaderTls state{};
  return state;
}

bool& direct_reader_bailout_flag() noexcept {
  return direct_reader_tls().bailout;
}

RFL_COLD void record_definitive_error(rfl::internal::Error _err) noexcept {
  auto& tls = direct_reader_tls();
  if (tls.variant_probe_depth == 0 && !tls.definitive_error.has_value()) {
    tls.definitive_error.emplace(std::move(_err));
  }
}

RFL_COLD void record_definitive_error_msg(const char* const _msg) noexcept {
  auto& tls = direct_reader_tls();
  if (tls.variant_probe_depth == 0 && !tls.definitive_error.has_value()) {
    try {
      tls.definitive_error.emplace(_msg ? std::string(_msg) : std::string());
    } catch (...) {
    }
  }
}

RFL_COLD void wrap_definitive_field_error(
    const std::string_view _field_name) noexcept {
  auto& slot = direct_reader_tls().definitive_error;
  if (!slot.has_value()) return;
  try {
    const std::string prev = slot->what();
    std::string msg;
    msg.reserve(25U + _field_name.size() + prev.size());
    msg.append("Failed to parse field '");
    msg.append(_field_name);
    msg.append("': ");
    msg.append(prev);
    auto details = slot->details();
    for (auto& d : details) {
      d.path.emplace(d.path.begin(), std::in_place_type<std::string>,
                     _field_name);
    }
    slot.emplace(std::move(msg), std::move(details));
  } catch (...) {
  }
}

const char* scan_string_slow(const char* p, const char* const _end,
                             const char* const _start, std::string& _out) {
  static constexpr unsigned char kUnescape[256] = {
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, '"', 0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, '/', 0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, '\\', 0, 0, 0, 0,    0, '\b', 0, 0, 0,   '\f', 0, 0, 0, 0,   0,
      0, 0, '\n', 0, 0, 0, '\r', 0, '\t', 0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0, 0, 0, 0,    0, 0,    0, 0, 0,   0,    0, 0, 0, 0,   0,
      0, 0, 0,    0,
  };

  char tmp[2048];
  char* dst = tmp;
  char* const tmp_end = tmp + sizeof(tmp);
  bool spilled = false;

  auto flush_tmp = [&]() {
    const std::size_t n = static_cast<std::size_t>(dst - tmp);
    if (!spilled) {
      _out.clear();
      const std::size_t rem = static_cast<std::size_t>(_end - p);
      const std::size_t est = n + (rem < 4096 ? rem : 4096);
      if (_out.capacity() < est) _out.reserve(est);
      spilled = true;
    }
    if (n > 0) {
      _out.append(tmp, n);
      dst = tmp;
    }
  };

  auto append_bytes = [&](const char* _src, const std::size_t _n) {
    if (static_cast<std::size_t>(tmp_end - dst) >= _n) [[likely]] {
      std::memcpy(dst, _src, _n);
      dst += _n;
    } else {
      flush_tmp();
      if (_n <= sizeof(tmp)) {
        std::memcpy(dst, _src, _n);
        dst += _n;
      } else {
        _out.append(_src, _n);
      }
    }
  };

  const std::size_t prefix = static_cast<std::size_t>(p - _start);
  if (prefix > 0) append_bytes(_start, prefix);

  for (;;) {
    if (p >= _end) [[unlikely]]
      return nullptr;
    const auto c = static_cast<unsigned char>(*p);
    if (c == '"') {
      const std::size_t n = static_cast<std::size_t>(dst - tmp);
      if (!spilled) [[likely]] {
        _out.assign(tmp, n);
      } else if (n > 0) {
        _out.append(tmp, n);
      }
      return p + 1;
    }
    if (c == '\\') {
      ++p;
      if (p >= _end) [[unlikely]]
        return nullptr;
      const unsigned char e = static_cast<unsigned char>(*p++);
      const unsigned char mapped = kUnescape[e];
      if (mapped != 0U) [[likely]] {
        if (dst >= tmp_end) [[unlikely]]
          flush_tmp();
        *dst++ = static_cast<char>(mapped);
      } else if (e == 'u') {
        std::uint32_t cp = 0;
        if (!parse_json_unicode_escape(p, _end, cp)) return nullptr;
        if (static_cast<std::size_t>(tmp_end - dst) < 4) [[unlikely]]
          flush_tmp();
        if (cp <= 0x7FU) {
          *dst++ = static_cast<char>(cp);
        } else if (cp <= 0x7FFU) {
          *dst++ = static_cast<char>(0xC0U | (cp >> 6));
          *dst++ = static_cast<char>(0x80U | (cp & 0x3FU));
        } else if (cp <= 0xFFFFU) {
          *dst++ = static_cast<char>(0xE0U | (cp >> 12));
          *dst++ = static_cast<char>(0x80U | ((cp >> 6) & 0x3FU));
          *dst++ = static_cast<char>(0x80U | (cp & 0x3FU));
        } else {
          *dst++ = static_cast<char>(0xF0U | (cp >> 18));
          *dst++ = static_cast<char>(0x80U | ((cp >> 12) & 0x3FU));
          *dst++ = static_cast<char>(0x80U | ((cp >> 6) & 0x3FU));
          *dst++ = static_cast<char>(0x80U | (cp & 0x3FU));
        }
      } else {
        return nullptr;
      }
    } else if (c >= 0x80U) {
      const std::size_t ulen = validate_utf8_len(p, _end);
      if (ulen == 0) return nullptr;
      append_bytes(p, ulen);
      p += ulen;
    } else {
      return nullptr;
    }
    const char* const run_start = p;
    p = find_json_str_special(p, _end);
    if (p > run_start) {
      append_bytes(run_start, static_cast<std::size_t>(p - run_start));
    }
  }
}

const char* skip_json_value_cold(const char* p, const char* const _end,
                                 const int _depth) noexcept {
  if (_depth >= 256) {
    direct_reader_bailout_flag() = true;
    return nullptr;
  }
  p = skip_ws_fast(p, _end);
  if (p >= _end) return nullptr;
  const char c = *p;
  if (c == '"') return skip_json_string(p, _end);
  if (c == '{') {
    p = skip_ws_fast(p + 1, _end);
    if (p < _end && *p == '}') return p + 1;
    for (;;) {
      p = skip_json_string(p, _end);
      if (!p) return nullptr;
      p = skip_ws_fast(p, _end);
      if (p >= _end || *p != ':') return nullptr;
      p = skip_json_value_cold(p + 1, _end, _depth + 1);
      if (!p) return nullptr;
      p = skip_ws_fast(p, _end);
      if (p >= _end) return nullptr;
      if (*p == '}') return p + 1;
      if (*p != ',') return nullptr;
      p = skip_ws_fast(p + 1, _end);
    }
  }
  if (c == '[') {
    p = skip_ws_fast(p + 1, _end);
    if (p < _end && *p == ']') return p + 1;
    for (;;) {
      p = skip_json_value_cold(p, _end, _depth + 1);
      if (!p) return nullptr;
      p = skip_ws_fast(p, _end);
      if (p >= _end) return nullptr;
      if (*p == ']') return p + 1;
      if (*p != ',') return nullptr;
      ++p;
    }
  }
  const std::size_t rem = static_cast<std::size_t>(_end - p);
  if (c == 't')
    return (rem >= 4 && std::memcmp(p, "true", 4) == 0) ? (p + 4) : nullptr;
  if (c == 'f')
    return (rem >= 5 && std::memcmp(p, "false", 5) == 0) ? (p + 5) : nullptr;
  if (c == 'n')
    return (rem >= 4 && std::memcmp(p, "null", 4) == 0) ? (p + 4) : nullptr;
  return skip_json_number(p, _end);
}

const char* skip_ws_slow(const char* p, const char* const _end) noexcept {
  if (p < _end && *p == '\n') {
    ++p;
    constexpr std::uint64_t kEightSpaces = 0x2020202020202020ULL;
    while (static_cast<std::size_t>(_end - p) >= 8) {
      std::uint64_t w;
      std::memcpy(&w, p, 8);
      if (w != kEightSpaces) break;
      p += 8;
    }
  }
  while (p < _end) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c > 0x20U) [[likely]]
      return p;
    if (!is_json_ws(*p)) [[unlikely]]
      return p;
    ++p;
  }
  return p;
}

std::size_t count_json_array_elements(const char* p, const char* const _end,
                                      const std::size_t _max_count,
                                      const std::uint8_t _elem_mask) noexcept {
  constexpr int kMaxArrayCountDepth = 128;
  std::size_t count = 0;
  int depth = 0;
  bool expecting_value = true;
  while (p < _end) {
    const char c = *p++;
    if (depth == 0) {
      if (expecting_value) {
        if (is_json_ws(c)) continue;
        if ((leading_char_token_mask(c) & _elem_mask) == 0U) return 0;
        ++count;
        if (count > _max_count) return _max_count + 1U;
        expecting_value = false;
        if (c == '"') {
          p = skip_array_string_fast(p, _end);
          if (!p) return 0;
        } else if (c == '[' || c == '{') {
          ++depth;
        }
        continue;
      }
      if (c == ',') {
        expecting_value = true;
      } else if (c == ']') {
        return count;
      } else if (c == '}' || c == '[' || c == '{' || c == '"') {
        return 0;
      }
      continue;
    }
    if (c == '"') {
      p = skip_array_string_fast(p, _end);
      if (!p) return 0;
    } else if (c == '[' || c == '{') {
      if (++depth > kMaxArrayCountDepth) return _max_count + 1U;
    } else if (c == ']' || c == '}') {
      --depth;
    }
  }
  return 0;
}

RFL_COLD const char* peek_discriminator_in_object(
    const char* p, const char* const _end, const std::string_view _disc,
    std::string_view& _tag_sv, std::string& _tag_scratch, const int _depth) {
  std::string kscratch;
  for (;;) {
    if (p >= _end || *p == '}') return nullptr;
    std::string_view ksv;
    p = scan_string_view_or_unescape(p, _end, ksv, kscratch);
    if (!p) return nullptr;
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ':') return nullptr;
    p = skip_ws_fast(p + 1, _end);
    if (ksv == _disc) {
      return scan_string_view_or_unescape(p, _end, _tag_sv, _tag_scratch);
    }
    p = skip_json_value_fast(p, _end, _depth);
    if (!p) return nullptr;
    p = skip_ws_fast(p, _end);
    if (p >= _end || *p != ',') return nullptr;
    p = skip_ws_fast(p + 1, _end);
  }
}

const char* find_json_str_special_long(const char* _p,
                                       const char* const _end) noexcept {
  return _p + scan_clean_json_ascii_impl<false>(
                  nullptr, _p, static_cast<std::size_t>(_end - _p));
}

std::size_t copy_clean_json_ascii_long(char* _dst, const char* _s,
                                       const std::size_t _len) noexcept {
  return scan_clean_json_ascii_impl<true>(_dst, _s, _len);
}

}  // namespace rfl::json::internal
