#ifndef RFL_JSON_INTERNAL_DIRECTJSONPRIMITIVES_HPP_
#define RFL_JSON_INTERNAL_DIRECTJSONPRIMITIVES_HPP_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

#if defined(__SSE2__) || defined(_M_X64) || defined(_M_AMD64) || \
    (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
#define RFL_JSON_HAS_SSE2 1
#include <emmintrin.h>
#else
#define RFL_JSON_HAS_SSE2 0
#endif

#if ((defined(__aarch64__) && defined(__ARM_NEON)) || defined(_M_ARM64)) && \
    !defined(__AARCH64EB__) && !defined(__ARMEB__)
#define RFL_JSON_HAS_NEON64 1
#if defined(_MSC_VER) && defined(_M_ARM64) && !defined(__clang__)
#include <arm64_neon.h>
#else
#include <arm_neon.h>
#endif
#else
#define RFL_JSON_HAS_NEON64 0
#endif

#include "../../common.hpp"
#include "../../internal/Error.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/numconv.hpp"
#include "../Flags.hpp"

namespace rfl::json::internal {

// Re-export format-agnostic numeric primitives from perf-queue/7.
using rfl::internal::numconv::is_8_digits_swar;
using rfl::internal::numconv::parse_8_digits_swar;
using rfl::internal::numconv::read_int_direct;
using rfl::internal::numconv::read_int_direct_inline;
using rfl::internal::numconv::write_f64_hot;
using rfl::internal::numconv::write_f64_raw;
using rfl::internal::numconv::write_i64_fast;
using rfl::internal::numconv::write_i64_inline;
using rfl::internal::numconv::write_u64_fast;
using rfl::internal::numconv::write_u64_inline;

// ============================================================================
// Out-of-line JSON string / structural helpers (DirectJsonPrimitives.cpp)
// ============================================================================

/// RFC 8259 string unescaper supporting all escapes (incl. \uXXXX and
/// UTF-16 surrogate pairs), strict UTF-8 validation, and SIMD re-entry.
RFL_API const char* scan_string_slow(const char* _p, const char* _end,
                                     const char* _start, std::string& _out);

/// Hot RFC 8259 value validator/skipper (objects, arrays, escaped/UTF-8
/// strings, grammar-only numbers, bools, null).
RFL_API const char* skip_json_value_cold(const char* _p, const char* _end,
                                         int _depth = 0) noexcept;

/// Thread-local direct-reader state: bailout flag (unsupported fast-path
/// features), untagged variant probe nesting depth, and definitive user
/// conversion errors (e.g. failed `Reflector::to` / `from_reflection`) that
/// must not be retried via DOM fallback.
struct DirectReaderTls {
  bool bailout = false;
  bool depth_exceeded = false;
  bool allow_inf_and_nan = false;
  unsigned int variant_probe_depth = 0;
  std::optional<rfl::internal::Error> definitive_error;
};

RFL_API DirectReaderTls& direct_reader_tls() noexcept;

/// Thread-local bailout flag distinguishing unsupported direct-reader bailout
/// (e.g. escaped/duplicate keys, depth cap, float range overflow) from a
/// genuine schema/value mismatch during untagged variant alternative probing.
RFL_API bool& direct_reader_bailout_flag() noexcept;

RFL_API RFL_COLD void record_definitive_error(
    rfl::internal::Error _err) noexcept;
RFL_API RFL_COLD void record_definitive_error_msg(const char* _msg) noexcept;
RFL_API RFL_COLD void wrap_definitive_field_error(
    std::string_view _field_name) noexcept;
RFL_API RFL_COLD void save_definitive_error_cold(DirectReaderTls& _tls,
                                                 void* _buf) noexcept;
RFL_API RFL_COLD void restore_definitive_error_cold(DirectReaderTls& _tls,
                                                    void* _buf,
                                                    bool _has_prev) noexcept;

RFL_COLD inline std::nullptr_t signal_direct_bailout() noexcept {
  direct_reader_bailout_flag() = true;
  return nullptr;
}

RFL_COLD inline std::nullptr_t signal_direct_depth_exceeded() noexcept {
  auto& tls = direct_reader_tls();
  tls.bailout = true;
  tls.depth_exceeded = true;
  return nullptr;
}

/// RAII scope guard for `direct_reader_bailout_flag()` so exceptions never
/// leave thread-local bailout state poisoned across subsequent calls.
struct DirectBailoutGuard {
  bool& flag;
  bool prev;
  bool propagate_on_exit = false;
  RFL_ALWAYS_INLINE explicit DirectBailoutGuard(
      const bool _init = false) noexcept
      : flag(direct_reader_bailout_flag()), prev(flag) {
    flag = _init;
  }
  RFL_ALWAYS_INLINE void propagate() noexcept { propagate_on_exit = true; }
  RFL_ALWAYS_INLINE ~DirectBailoutGuard() noexcept {
    if (!propagate_on_exit) flag = prev;
  }
};

/// RAII scope guard for root direct JSON reads isolating bailout,
/// variant-probe depth, and definitive conversion error state across reentrant
/// reads without inlining `std::optional<Error>` ctor/assign/dtor into every
/// monomorphized reader.
struct DirectRootStateGuard {
  DirectReaderTls& tls;
  bool prev_bailout;
  bool prev_depth_exceeded;
  bool prev_allow_inf_nan;
  bool has_prev_definitive = false;
  unsigned int prev_probe_depth;
  alignas(rfl::internal::Error) unsigned char
      prev_definitive_buf[sizeof(rfl::internal::Error)];

  DirectRootStateGuard(const DirectRootStateGuard&) = delete;
  DirectRootStateGuard& operator=(const DirectRootStateGuard&) = delete;

  RFL_ALWAYS_INLINE explicit DirectRootStateGuard(
      const bool _strict_inf_nan = false) noexcept
      : tls(direct_reader_tls()),
        prev_bailout(tls.bailout),
        prev_depth_exceeded(tls.depth_exceeded),
        prev_allow_inf_nan(tls.allow_inf_and_nan),
        prev_probe_depth(tls.variant_probe_depth) {
    tls.bailout = false;
    tls.depth_exceeded = false;
    if (_strict_inf_nan) tls.allow_inf_and_nan = false;
    tls.variant_probe_depth = 0;
    if (tls.definitive_error.has_value()) [[unlikely]] {
      has_prev_definitive = true;
      save_definitive_error_cold(tls, prev_definitive_buf);
    }
  }
  RFL_ALWAYS_INLINE ~DirectRootStateGuard() noexcept {
    tls.bailout = prev_bailout;
    tls.depth_exceeded = prev_depth_exceeded;
    tls.allow_inf_and_nan = prev_allow_inf_nan;
    tls.variant_probe_depth = prev_probe_depth;
    if (has_prev_definitive || tls.definitive_error.has_value()) [[unlikely]] {
      restore_definitive_error_cold(tls, prev_definitive_buf,
                                    has_prev_definitive);
    }
  }
};

/// RAII scope guard for untagged variant probing: tracks bailout propagation
/// and suppresses definitive conversion error capture while probing
/// alternatives.
struct DirectVariantProbeGuard {
  DirectReaderTls& tls;
  bool prev_bailout;
  bool prev_depth_exceeded;
  bool propagate_on_exit = false;

  RFL_ALWAYS_INLINE DirectVariantProbeGuard() noexcept
      : tls(direct_reader_tls()),
        prev_bailout(tls.bailout),
        prev_depth_exceeded(tls.depth_exceeded) {
    tls.bailout = false;
    tls.depth_exceeded = false;
    ++tls.variant_probe_depth;
  }
  RFL_ALWAYS_INLINE void propagate() noexcept { propagate_on_exit = true; }
  RFL_ALWAYS_INLINE ~DirectVariantProbeGuard() noexcept {
    --tls.variant_probe_depth;
    if (!propagate_on_exit) {
      tls.bailout = prev_bailout;
      tls.depth_exceeded = prev_depth_exceeded;
    }
  }
};

RFL_ALWAYS_INLINE constexpr bool is_json_ws(const char _c) noexcept {
  return _c == ' ' || _c == '\t' || _c == '\n' || _c == '\r';
}

/// Out-of-line hot whitespace and long string scanning/copying helpers.
RFL_API const char* skip_ws_slow(const char* _p, const char* _end) noexcept;
RFL_API const char* find_json_str_special_long(const char* _p,
                                               const char* _end) noexcept;
RFL_API std::size_t copy_clean_json_ascii_long(char* _dst, const char* _s,
                                               std::size_t _len) noexcept;

/// Counts top-level elements in a non-empty JSON array starting at the first
/// element byte `_p` (after `[` + ws), validating delimiters/depth and capping
/// at `_max_count`. Returns `_max_count + 1` on cap overflow, `0` on invalid.
RFL_API std::size_t count_json_array_elements(
    const char* _p, const char* _end, std::size_t _max_count,
    std::uint8_t _elem_mask = 0x7FU) noexcept;

/// Zero-alloc scan through a JSON object starting after `{` (ws skipped) to
/// locate `"<_disc>":"<tag>"` at depth 0 for TaggedUnion dispatch.
/// If `_key_missing` is non-null, sets `*_key_missing = true` ONLY when the
/// object terminates cleanly at `}` without containing key `_disc`.
RFL_API RFL_COLD const char* peek_discriminator_in_object(
    const char* _p, const char* _end, std::string_view _disc,
    std::string_view& _tag_sv, std::string& _tag_scratch, int _depth = 0,
    bool* _key_missing = nullptr);

/// Thread-local flag enabling non-standard `NaN` / `Infinity` / `-Infinity`
/// literals when `rfl::json::allow_inf_and_nan` is passed to `read()`.
RFL_API bool& direct_reader_allow_inf_nan_flag() noexcept;

/// RAII scope guard for `direct_reader_allow_inf_nan_flag()`.
struct DirectAllowInfNanGuard {
  bool& flag;
  bool prev;
  RFL_ALWAYS_INLINE explicit DirectAllowInfNanGuard(const bool _enable) noexcept
      : flag(direct_reader_allow_inf_nan_flag()), prev(flag) {
    flag = _enable;
  }
  RFL_ALWAYS_INLINE ~DirectAllowInfNanGuard() noexcept { flag = prev; }
};

/// Preprocesses non-zero `ReadFlag` inputs (`allow_bom`, `allow_comments`,
/// `allow_trailing_commas`) into strict RFC 8259 JSON without external deps.
/// Returns `true` on success (`_out_view` points either into `_in` or
/// `_storage`); returns `false` and populates `_err_msg` on syntax error
/// (e.g. unterminated block comment).
RFL_API RFL_COLD bool preprocess_json_read_flags(std::string_view _in,
                                                 ReadFlag _flag,
                                                 std::string& _storage,
                                                 std::string_view& _out_view,
                                                 std::string& _err_msg);

/// Iterative arbitrary-depth RFC 8259 JSON syntax validator.
/// Returns `true` if `_json_str` is syntactically valid under `_flag`;
/// otherwise returns `false` and populates `_err_out` with a diagnostic
/// (`"Could not parse document: ..."`).
RFL_API RFL_COLD bool validate_json_syntax_cold(std::string_view _json_str,
                                                std::string& _err_out,
                                                ReadFlag _flag = 0);

/// Cold failure handler for `finish_scan_f64`: propagates out-of-range
/// signaling and optionally parses `NaN` / `Infinity` / `-Infinity` when
/// `allow_inf_and_nan` is active.
RFL_API RFL_COLD const char* finish_scan_f64_fail_cold(const char* _p,
                                                       const char* _end,
                                                       bool _oor,
                                                       double& _out) noexcept;

/// JSON-adapted float scanners bridging format-agnostic `numconv::scan_f64_*`
/// out-of-range signaling and matching exact bare `"-0"` -> `+0.0` semantics
/// (while `"-0.0"` / `"-0e0"` remain `-0.0`).
RFL_ALWAYS_INLINE const char* finish_scan_f64(const char* const _p,
                                              const char* const _end,
                                              const char* const _res,
                                              const bool _oor,
                                              double& _out) noexcept {
  if (!_res) [[unlikely]] {
    return finish_scan_f64_fail_cold(_p, _end, _oor, _out);
  }
  if (_out == 0.0 && (_res - _p) == 2) [[unlikely]]
    _out = 0.0;
  return _res;
}

RFL_ALWAYS_INLINE const char* scan_f64_fast(const char* _p, const char* _end,
                                            double& _out) noexcept {
  bool oor = false;
  const char* const res =
      rfl::internal::numconv::scan_f64_fast(_p, _end, _out, &oor);
  return finish_scan_f64(_p, _end, res, oor, _out);
}

inline const char* scan_f64_hot(const char* _p, const char* _end,
                                double& _out) noexcept {
  bool oor = false;
  const char* const res =
      rfl::internal::numconv::scan_f64_hot(_p, _end, _out, &oor);
  return finish_scan_f64(_p, _end, res, oor, _out);
}

// ============================================================================
// Leading-token bitmask & strict UTF-8 sequence validation
// ============================================================================

inline constexpr std::uint8_t kTokNull = 1U << 0;
inline constexpr std::uint8_t kTokBool = 1U << 1;
inline constexpr std::uint8_t kTokInt = 1U << 2;
inline constexpr std::uint8_t kTokFloat = 1U << 3;
inline constexpr std::uint8_t kTokStr = 1U << 4;
inline constexpr std::uint8_t kTokArr = 1U << 5;
inline constexpr std::uint8_t kTokObj = 1U << 6;
inline constexpr std::uint8_t kTokAny = 0x7FU;

RFL_ALWAYS_INLINE constexpr std::uint8_t leading_char_token_mask(
    const char _c) noexcept {
  switch (_c) {
    case '{':
      return kTokObj;
    case '[':
      return kTokArr;
    case '"':
      return kTokStr;
    case 't':
    case 'f':
      return kTokBool;
    case 'n':
      return kTokNull;
    case '-':
    case '0':
    case '1':
    case '2':
    case '3':
    case '4':
    case '5':
    case '6':
    case '7':
    case '8':
    case '9':
      return kTokInt | kTokFloat;
    default:
      return 0U;
  }
}

/// Validates one multi-byte UTF-8 sequence starting at `_p` (caller guarantees
/// `_p < _end` and `static_cast<unsigned char>(*_p) >= 0x80`).
inline std::size_t validate_utf8_len(const char* _p,
                                     const char* const _end) noexcept {
  const auto b0 = static_cast<unsigned char>(_p[0]);
  const std::size_t rem = static_cast<std::size_t>(_end - _p);
  if (b0 >= 0xC2 && b0 <= 0xDF) {
    return (rem >= 2 && (static_cast<unsigned char>(_p[1]) & 0xC0U) == 0x80U)
               ? 2U
               : 0U;
  }
  if (b0 >= 0xE0 && b0 <= 0xEF) {
    if (rem >= 3) {
      const auto b1 = static_cast<unsigned char>(_p[1]);
      const auto b2 = static_cast<unsigned char>(_p[2]);
      if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U &&
          !(b0 == 0xE0 && b1 < 0xA0) && !(b0 == 0xED && b1 >= 0xA0)) {
        return 3U;
      }
    }
    return 0U;
  }
  if (b0 >= 0xF0 && b0 <= 0xF4) {
    if (rem >= 4) {
      const auto b1 = static_cast<unsigned char>(_p[1]);
      const auto b2 = static_cast<unsigned char>(_p[2]);
      const auto b3 = static_cast<unsigned char>(_p[3]);
      if ((b1 & 0xC0U) == 0x80U && (b2 & 0xC0U) == 0x80U &&
          (b3 & 0xC0U) == 0x80U && !(b0 == 0xF0 && b1 < 0x90) &&
          !(b0 == 0xF4 && b1 >= 0x90)) {
        return 4U;
      }
    }
    return 0U;
  }
  return 0U;
}

// ============================================================================
// Unified SIMD / SWAR String Clean-Run Helpers (Write & Read)
// ============================================================================

/// Returns non-zero iff any byte in `_w` is < 0x20, >= 0x80, '"' (0x22), or
/// '\\' (0x5C). Exact across all 2^64 inputs.
RFL_ALWAYS_INLINE std::uint64_t swar_has_unsafe(
    const std::uint64_t _w) noexcept {
  constexpr std::uint64_t kHi = 0x8080808080808080ULL;
  constexpr std::uint64_t kLo = 0x0101010101010101ULL;
  const std::uint64_t q = _w ^ (kLo * 0x22ULL);
  const std::uint64_t b = _w ^ (kLo * 0x5CULL);
  const std::uint64_t bad =
      _w | (_w - (kLo * 0x20ULL)) | ((q - kLo) & ~q) | ((b - kLo) & ~b);
  return bad & kHi;
}

#if RFL_JSON_HAS_SSE2
RFL_ALWAYS_INLINE std::uint32_t simd_bad_mask_16(
    const __m128i _chunk) noexcept {
  const __m128i bad =
      _mm_or_si128(_mm_cmplt_epi8(_chunk, _mm_set1_epi8(0x20)),
                   _mm_or_si128(_mm_cmpeq_epi8(_chunk, _mm_set1_epi8('"')),
                                _mm_cmpeq_epi8(_chunk, _mm_set1_epi8('\\'))));
  return static_cast<std::uint32_t>(_mm_movemask_epi8(bad));
}
#endif

#if RFL_JSON_HAS_NEON64
RFL_ALWAYS_INLINE std::uint64_t simd_bad_mask_16(
    const uint8x16_t _chunk) noexcept {
  const uint8x16_t bad =
      vorrq_u8(vcltq_s8(vreinterpretq_s8_u8(_chunk), vdupq_n_s8(0x20)),
               vorrq_u8(vceqq_u8(_chunk, vdupq_n_u8('"')),
                        vceqq_u8(_chunk, vdupq_n_u8('\\'))));
  const uint8x8_t narrowed = vshrn_n_u16(vreinterpretq_u16_u8(bad), 4);
  return vget_lane_u64(vreinterpret_u64_u8(narrowed), 0);
}
#endif

/// Copies clean ASCII prefix `[0, ret)` from `_s` into `_dst`.
/// Stops at the first byte that is `< 0x20`, `>= 0x80`, `'"'`, or `'\\'`.
RFL_ALWAYS_INLINE std::size_t copy_clean_json_ascii(
    char* _dst, const char* _s, const std::size_t _len) noexcept {
  if (_len <= 16) [[likely]] {
#if RFL_JSON_HAS_SSE2
    if (_len == 16) {
      const __m128i chunk =
          _mm_loadu_si128(reinterpret_cast<const __m128i*>(_s));
      const std::uint32_t mask = simd_bad_mask_16(chunk);
      if (mask == 0U) [[likely]] {
        _mm_storeu_si128(reinterpret_cast<__m128i*>(_dst), chunk);
        return 16U;
      }
      const std::size_t tz = static_cast<std::size_t>(std::countr_zero(mask));
      if (tz > 0) std::memcpy(_dst, _s, tz);
      return tz;
    }
#elif RFL_JSON_HAS_NEON64
    if (_len == 16) {
      const uint8x16_t chunk =
          vld1q_u8(reinterpret_cast<const std::uint8_t*>(_s));
      const std::uint64_t mask = simd_bad_mask_16(chunk);
      if (mask == 0ULL) [[likely]] {
        vst1q_u8(reinterpret_cast<std::uint8_t*>(_dst), chunk);
        return 16U;
      }
      const std::size_t tz =
          static_cast<std::size_t>(std::countr_zero(mask)) >> 2;
      if (tz > 0) std::memcpy(_dst, _s, tz);
      return tz;
    }
#endif
    std::size_t i = 0;
    if constexpr (std::endian::native == std::endian::little) {
      while (i + 8 <= _len) {
        std::uint64_t w;
        std::memcpy(&w, _s + i, 8);
        const std::uint64_t bad = swar_has_unsafe(w);
        if (bad != 0ULL) [[unlikely]] {
          const std::size_t tz =
              static_cast<std::size_t>(std::countr_zero(bad)) >> 3;
          if (tz > 0) std::memcpy(_dst + i, _s + i, tz);
          return i + tz;
        }
        std::memcpy(_dst + i, &w, 8);
        i += 8;
      }
    }
    while (i < _len) {
      const unsigned char c = static_cast<unsigned char>(_s[i]);
      if (c < 0x20 || c >= 0x80 || c == '"' || c == '\\') [[unlikely]] {
        return i;
      }
      _dst[i] = static_cast<char>(c);
      ++i;
    }
    return _len;
  }
  return copy_clean_json_ascii_long(_dst, _s, _len);
}

/// Scans forward from `_p` (up to `_end`) for the first byte that is
/// `< 0x20`, `>= 0x80`, `'"'`, or `'\\'`.
RFL_ALWAYS_INLINE const char* find_json_str_special(
    const char* _p, const char* const _end) noexcept {
#if RFL_JSON_HAS_SSE2
  if (static_cast<std::size_t>(_end - _p) >= 16) [[likely]] {
    const std::uint32_t mask =
        simd_bad_mask_16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(_p)));
    if (mask != 0U) [[likely]] {
      return _p + static_cast<std::size_t>(std::countr_zero(mask));
    }
    return find_json_str_special_long(_p + 16, _end);
  }
#elif RFL_JSON_HAS_NEON64
  if (static_cast<std::size_t>(_end - _p) >= 16) [[likely]] {
    const std::uint64_t mask =
        simd_bad_mask_16(vld1q_u8(reinterpret_cast<const std::uint8_t*>(_p)));
    if (mask != 0ULL) [[likely]] {
      return _p + (static_cast<std::size_t>(std::countr_zero(mask)) >> 2);
    }
    return find_json_str_special_long(_p + 16, _end);
  }
#endif
  return find_json_str_special_long(_p, _end);
}

// ============================================================================
// Fast Whitespace, String, Bool, and Unknown-Value Scanners
// ============================================================================

RFL_ALWAYS_INLINE const char* skip_ws_fast(const char* p,
                                           const char* const _end) noexcept {
  if (p < _end && static_cast<unsigned char>(*p) > 0x20U) [[likely]] {
    return p;
  }
  return skip_ws_slow(p, _end);
}

inline const char* scan_string_into_fast(const char* p, const char* const _end,
                                         std::string& _out) {
  if (p >= _end || *p != '"') [[unlikely]]
    return nullptr;
  ++p;
  const char* const start = p;
  p = find_json_str_special(p, _end);
  if (p < _end && *p == '"') [[likely]] {
    _out.assign(start, static_cast<std::size_t>(p - start));
    return p + 1;
  }
  return p < _end ? scan_string_slow(p, _end, start, _out) : nullptr;
}

inline const char* scan_string_view_or_unescape(const char* p,
                                                const char* const _end,
                                                std::string_view& _sv,
                                                std::string& _scratch) {
  if (p >= _end || *p != '"') [[unlikely]]
    return nullptr;
  ++p;
  const char* const start = p;
  p = find_json_str_special(p, _end);
  if (p < _end && *p == '"') [[likely]] {
    _sv = std::string_view(start, static_cast<std::size_t>(p - start));
    return p + 1;
  }
  if (p >= _end) [[unlikely]]
    return nullptr;
  const char* const next = scan_string_slow(p, _end, start, _scratch);
  if (!next) return nullptr;
  _sv = _scratch;
  return next;
}

RFL_ALWAYS_INLINE const char* scan_bool_fast(const char* p,
                                             const char* const _end,
                                             bool& _out) noexcept {
  const std::size_t rem = static_cast<std::size_t>(_end - p);
  if (rem >= 4 && std::memcmp(p, "true", 4) == 0) {
    _out = true;
    return p + 4;
  }
  if (rem >= 5 && std::memcmp(p, "false", 5) == 0) {
    _out = false;
    return p + 5;
  }
  return nullptr;
}

/// Fast-path inline RFC 8259 scalar value skipper for unknown/ignored fields.
inline const char* skip_json_value_fast(const char* p, const char* const _end,
                                        const int _depth = 0) noexcept {
  if (p >= _end) [[unlikely]]
    return nullptr;
  const char c = *p;
  if (c == '"') {
    const char* const sp = find_json_str_special(p + 1, _end);
    return (sp < _end && *sp == '"') ? (sp + 1)
                                     : skip_json_value_cold(p, _end, _depth);
  }
  if ((c >= '0' && c <= '9') || c == '-') {
    const char* q = p + (c == '-');
    if (q >= _end) [[unlikely]]
      return nullptr;
    if (*q == '0') {
      ++q;
      if (q < _end && *q >= '0' && *q <= '9') [[unlikely]]
        return nullptr;
    } else if (*q >= '1' && *q <= '9') {
      const char* const int_start = q++;
      while (q < _end && *q >= '0' && *q <= '9') ++q;
      if (static_cast<std::size_t>(q - int_start) > 300U) [[unlikely]] {
        return skip_json_value_cold(p, _end, _depth);
      }
    } else {
      return direct_reader_allow_inf_nan_flag()
                 ? skip_json_value_cold(p, _end, _depth)
                 : nullptr;
    }
    if (q < _end && *q == '.') {
      ++q;
      if (q >= _end || *q < '0' || *q > '9') [[unlikely]]
        return nullptr;
      do {
        ++q;
      } while (q < _end && *q >= '0' && *q <= '9');
    }
    if (q < _end && (*q == 'e' || *q == 'E')) [[unlikely]] {
      return skip_json_value_cold(p, _end, _depth);
    }
    return q;
  }
  const std::size_t rem = static_cast<std::size_t>(_end - p);
  if (c == 't' && rem >= 4 && std::memcmp(p, "true", 4) == 0) return p + 4;
  if (c == 'f' && rem >= 5 && std::memcmp(p, "false", 5) == 0) return p + 5;
  if (c == 'n' && rem >= 4 && std::memcmp(p, "null", 4) == 0) return p + 4;
  return skip_json_value_cold(p, _end, _depth);
}

}  // namespace rfl::json::internal

#endif
