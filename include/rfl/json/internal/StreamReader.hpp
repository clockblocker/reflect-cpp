#ifndef RFL_JSON_INTERNAL_STREAMREADER_HPP_
#define RFL_JSON_INTERNAL_STREAMREADER_HPP_

// Lean, D3-compliant single-pass strict RFC 8259 validating stream reader (V14).
//
// Architecture & D3 Policy Discipline:
//   - Consumes D3 `RecordCore` (`Traits`, `kNameBlob`, `kNameOffsets`,
//     `wire::Rules`, `RawStorage`, `construct`) as the ONE authoritative owner.
//   - Defers ALL exceptional/policy cases (duplicate keys, `NoExtraFields`
//     unknown keys, `NoDuplicateKeys` unknown keys, invalid syntax, type
//     mismatch, error message formatting) immediately back to the normal 2-pass
//     `scan_fast` + `read_root` pipeline with zero policy duplication!
//   - Moves all cold/non-template helpers out-of-line into
//     `src/rfl/json/StreamReader.cpp` so header instantiations stay compact.

#include <array>
#include <bit>
#include <cfloat>
#include <charconv>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#if (defined(__SSE2__) || defined(_M_AMD64) || defined(_M_X64) || \
     (defined(_M_IX86_FP) && _M_IX86_FP >= 2)) &&                 \
    !defined(_M_ARM64EC)
#include <emmintrin.h>
#define RFL_STREAM_HAS_SSE2 1
#else
#define RFL_STREAM_HAS_SSE2 0
#endif

#include "../../Attribute.hpp"
#include "../../Deprecated.hpp"
#include "../../Description.hpp"
#include "../../Rename.hpp"
#include "../../Result.hpp"
#include "../../Short.hpp"
#include "../../Tuple.hpp"
#include "../../common.hpp"
#include "../../internal/NameIndex.hpp"
#include "../../internal/always_inline.hpp"
#include "../../internal/exceptions.hpp"
#include "../../internal/cold.hpp"
#include "../../internal/cpp20/num_fields.hpp"
#include "../../internal/default_if_missing_v.hpp"
#include "../../internal/has_default_val_v.hpp"
#include "../../internal/has_reflection_type_v.hpp"
#include "../../internal/has_reflector.hpp"
#include "../../internal/is_flatten_field.hpp"
#include "../../internal/is_validator.hpp"
#include "../../internal/max_depth.hpp"
#include "../../internal/no_duplicate_keys_v.hpp"
#include "../../internal/no_extra_fields_v.hpp"
#include "../../internal/no_field_names_v.hpp"
#include "../../internal/no_optionals_v.hpp"
#include "../../parsing/ParserSkip.hpp"
#include "../../parsing/PullReader.hpp"
#include "../../parsing/RecordPolicy.hpp"
#include "../../parsing/RecordSlots.hpp"
#include "../../wire.hpp"
#include "../Flags.hpp"
#include "../Reader.hpp"
#include "../Writer.hpp"
#include "numconv.hpp"

namespace rfl::json::detail {

namespace stream_detail {

inline constexpr std::uint64_t kRfcWsMask =
    (1ULL << 9) | (1ULL << 10) | (1ULL << 13) | (1ULL << 32);

inline constexpr std::array<std::uint8_t, 256> kDelimLut = []() consteval {
  std::array<std::uint8_t, 256> t{};
  t[static_cast<unsigned char>(' ')] = 1U;
  t[static_cast<unsigned char>('\t')] = 1U;
  t[static_cast<unsigned char>('\n')] = 1U;
  t[static_cast<unsigned char>('\r')] = 1U;
  t[static_cast<unsigned char>(',')] = 1U;
  t[static_cast<unsigned char>(':')] = 1U;
  t[static_cast<unsigned char>('{')] = 1U;
  t[static_cast<unsigned char>('}')] = 1U;
  t[static_cast<unsigned char>('[')] = 1U;
  t[static_cast<unsigned char>(']')] = 1U;
  return t;
}();

inline constexpr std::uint64_t kSmallPow10[9] = {
    1ULL,      10ULL,      100ULL,      1000ULL,     10000ULL,
    100000ULL, 1000000ULL, 10000000ULL, 100000000ULL};

struct StreamState {
  const char* p = nullptr;
  const char* end = nullptr;
  std::size_t depth = 0U;
  std::size_t max_depth = 1024U;
  bool reject_unknown = false;
};

struct KeyScratch {
  std::string* buf = nullptr;
  ~KeyScratch() noexcept { delete buf; }
  std::string& get() {
    if (!buf) buf = new std::string();
    return *buf;
  }
};

RFL_ALWAYS_INLINE bool is_rfc_ws(const unsigned char c) noexcept {
  return c <= 32U && ((kRfcWsMask >> c) & 1ULL) != 0ULL;
}

RFL_ALWAYS_INLINE bool is_delim_or_end(const char* p,
                                       const char* end) noexcept {
  return p >= end || kDelimLut[static_cast<unsigned char>(*p)] != 0U;
}

// Inline short-key byte equality (<= 32B uses overlapping 4B/8B/16B loads,
// strictly within [0, len) — zero out-of-bounds reads, zero bcmp@plt calls!).
template <std::size_t MaxLen = static_cast<std::size_t>(-1)>
RFL_ALWAYS_INLINE bool fast_bytes_eq(const char* const a, const char* const b,
                                     const std::size_t len) noexcept {
  if constexpr (std::endian::native == std::endian::little) {
    if (len <= 8U) {
      if constexpr (MaxLen >= 4U) {
        if (len >= 4U) [[likely]] {
          std::uint32_t a0 = 0, b0 = 0, a1 = 0, b1 = 0;
          std::memcpy(&a0, a, 4U);
          std::memcpy(&b0, b, 4U);
          std::memcpy(&a1, a + len - 4U, 4U);
          std::memcpy(&b1, b + len - 4U, 4U);
          return ((a0 ^ b0) | (a1 ^ b1)) == 0U;
        }
      }
      for (std::size_t i = 0U; i < len; ++i) {
        if (a[i] != b[i]) return false;
      }
      return true;
    }
    if constexpr (MaxLen >= 9U) {
      if (len <= 16U) {
        std::uint64_t a0 = 0, b0 = 0, a1 = 0, b1 = 0;
        std::memcpy(&a0, a, 8U);
        std::memcpy(&b0, b, 8U);
        std::memcpy(&a1, a + len - 8U, 8U);
        std::memcpy(&b1, b + len - 8U, 8U);
        return ((a0 ^ b0) | (a1 ^ b1)) == 0ULL;
      }
    }
#if RFL_STREAM_HAS_SSE2
    if constexpr (MaxLen >= 17U) {
      if (len <= 32U) {
        const __m128i va0 =
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(a));
        const __m128i vb0 =
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(b));
        const __m128i va1 =
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(a + len - 16U));
        const __m128i vb1 =
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(b + len - 16U));
        const __m128i diff =
            _mm_or_si128(_mm_xor_si128(va0, vb0), _mm_xor_si128(va1, vb1));
        return _mm_movemask_epi8(_mm_cmpeq_epi8(diff, _mm_setzero_si128())) ==
               0xFFFF;
      }
    }
#endif
  }
  if constexpr (MaxLen > 32U || !RFL_STREAM_HAS_SSE2 ||
                std::endian::native != std::endian::little) {
    return std::memcmp(a, b, len) == 0;
  }
  return false;
}

RFL_ALWAYS_INLINE bool fast_sv_eq(const std::string_view a,
                                  const std::string_view b) noexcept {
  return a.size() == b.size() && fast_bytes_eq(a.data(), b.data(), a.size());
}

RFL_ALWAYS_INLINE const char* scan_strict_clean_ascii_str(
    const char* p, const char* const end) noexcept {
#if RFL_STREAM_HAS_SSE2
  const __m128i q = _mm_set1_epi8('"');
  const __m128i b = _mm_set1_epi8('\\');
  const __m128i sp = _mm_set1_epi8(0x20);
  while (end - p >= 16) {
    const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
    const __m128i bad = _mm_or_si128(
        _mm_or_si128(_mm_cmpeq_epi8(v, q), _mm_cmpeq_epi8(v, b)),
        _mm_cmplt_epi8(v, sp));
    const unsigned mask = static_cast<unsigned>(_mm_movemask_epi8(bad));
    if (mask != 0U) {
      return p + static_cast<std::size_t>(std::countr_zero(mask));
    }
    p += 16;
  }
#endif
  while (p < end) {
    const unsigned char c = static_cast<unsigned char>(*p);
    if (c < 0x20U || c == '"' || c == '\\' || c >= 0x80U) return p;
    ++p;
  }
  return p;
}

// Out-of-line helpers in `src/rfl/json/StreamReader.cpp` (0 header bloat!)
RFL_API const char* skip_rfc_ws_run_slow(const char* p,
                                         const char* end) noexcept;
RFL_API bool decode_string_slow(const char* str_begin, const char* p,
                                const char* end, std::string& out,
                                const char*& p_out);
RFL_API bool skip_strict_value(const char*& p, const char* end,
                               std::size_t depth,
                               std::size_t max_depth) noexcept;
RFL_API bool construct_string_stream(StreamState& st, std::string* out);
RFL_API bool construct_opt_string_stream(StreamState& st,
                                         std::optional<std::string>* out);

RFL_ALWAYS_INLINE bool construct_string_stream_fast(StreamState& st,
                                                    std::string* out) {
  return construct_string_stream(st, out);
}

RFL_ALWAYS_INLINE bool construct_opt_string_stream_fast(
    StreamState& st, std::optional<std::string>* out) {
  const char* const p = st.p;
  const char* const end = st.end;
  if (p < end && *p == 'n') {
    if (end - p >= 4 && std::memcmp(p, "null", 4) == 0 &&
        is_delim_or_end(p + 4, end)) [[likely]] {
      ::new (static_cast<void*>(out)) std::optional<std::string>();
      st.p = p + 4;
      return true;
    }
    return false;
  }
  return construct_opt_string_stream(st, out);
}
RFL_API bool read_object_key_direct(StreamState& st, KeyScratch& scratch,
                                    std::string_view& key_out);
RFL_API bool parse_strict_fp_bounded_f64(const char*& p, const char* end,
                                         double& out,
                                         bool check_delim) noexcept;
RFL_API bool parse_strict_fp_bounded_f32(const char*& p, const char* end,
                                         float& out, bool check_delim) noexcept;
RFL_API RFL_COLD bool parse_strict_fp_from_chars_f64(const char* start,
                                                     const char* end,
                                                     double& out) noexcept;
RFL_API RFL_COLD bool parse_strict_fp_from_chars_f32(const char* start,
                                                     const char* end,
                                                     float& out) noexcept;

// Compact inline WS skipper: 1-branch compact fast path, 2-shot 16B SSE2
// indent check (handles up to 32-space indents inline with zero out-of-line
// calls on nested pretty-printed JSON like Twitter/CITM!), out-of-line
// `skip_rfc_ws_run_slow` only for >32B runs or multi-line gaps.
RFL_ALWAYS_INLINE const char* skip_rfc_ws(const char* p,
                                          const char* const end) noexcept {
  if (p >= end || static_cast<unsigned char>(*p) > 32U) [[likely]] {
    return p;
  }
  if (!is_rfc_ws(static_cast<unsigned char>(*p))) [[unlikely]] {
    return p;
  }
  ++p;
  if (p >= end || static_cast<unsigned char>(*p) > 32U) [[likely]] {
    return p;
  }
#if RFL_STREAM_HAS_SSE2
  if (*p == ' ' && end - p >= 16) [[likely]] {
    const __m128i sp = _mm_set1_epi8(' ');
    const __m128i v0 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
    const unsigned non_sp0 =
        static_cast<unsigned>(_mm_movemask_epi8(_mm_cmpeq_epi8(v0, sp))) ^
        0xFFFFU;
    if (non_sp0 != 0U) [[likely]] {
      p += static_cast<std::size_t>(std::countr_zero(non_sp0));
      if (static_cast<unsigned char>(*p) > 32U) [[likely]] return p;
    } else {
      p += 16;
      if (end - p >= 16) [[likely]] {
        const __m128i v1 =
            _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
        const unsigned non_sp1 =
            static_cast<unsigned>(_mm_movemask_epi8(_mm_cmpeq_epi8(v1, sp))) ^
            0xFFFFU;
        if (non_sp1 != 0U) [[likely]] {
          p += static_cast<std::size_t>(std::countr_zero(non_sp1));
          if (static_cast<unsigned char>(*p) > 32U) [[likely]] return p;
        } else {
          p += 16;
        }
      }
    }
  }
#endif
  if (p >= end || !is_rfc_ws(static_cast<unsigned char>(*p))) [[likely]] {
    return p;
  }
  return skip_rfc_ws_run_slow(p + 1, end);
}

// Pure-SSE2 inline clean-ASCII JSON object key reader (handles `:` + optional
// single `' '`; zero AVX2 YMM ops -> zero vzeroupper before calls!).
RFL_ALWAYS_INLINE bool read_clean_key_inline(StreamState& st,
                                             std::string_view& key_out) noexcept {
  const char* const p = st.p;
  const char* const end = st.end;
  if (p >= end || *p != '"') [[unlikely]] return false;
  const char* const s = p + 1;
  const char* const q = scan_strict_clean_ascii_str(s, end);
  if (q >= end || *q != '"') [[unlikely]] return false;
  const char* np = q + 1;
  if (np >= end || *np != ':') [[unlikely]] return false;
  ++np;
  if (np < end) [[likely]] {
    const unsigned char c = static_cast<unsigned char>(*np);
    if (c == ' ') {
      ++np;
      if (np < end && static_cast<unsigned char>(*np) <= ' ') [[unlikely]] {
        np = skip_rfc_ws(np, end);
      }
    } else if (c <= ' ') [[unlikely]] {
      np = skip_rfc_ws(np, end);
    }
  }
  key_out = std::string_view(s, static_cast<std::size_t>(q - s));
  st.p = np;
  return true;
}

// Branchless 64-bit SWAR slack decimal-to-double parser (caller guarantees
// `end - p >= 36` and immediately checks `,` / `]` delimiter).
// Handles 1..16 fractional digits in 1 predictable branch with 0 branch
// mispredictions across variable fractional lengths (e.g. 13..16 digits).
// Returns:  1 = parsed on fast path (guaranteed p - start <= 21 bytes, max
//               read <= start + 22 bytes),
//           0 = invalid JSON number syntax,
//          -1 = needs bounded slow fallback (p restored to start).
RFL_ALWAYS_INLINE int parse_strict_fp_slack_fast_f64(const char*& p,
                                                     double& out) noexcept {
#ifdef RFL_JSON_FORCE_STRTOD_FALLBACK
  (void)p;
  (void)out;
  return -1;
#else
  const char* const start = p;
  if constexpr (std::endian::native == std::endian::little) {
    const bool neg = (*p == '-');
    p += neg;
    const unsigned d0 =
        static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
    if (d0 > 9U) [[unlikely]] return 0;
    ++p;
    std::uint64_t sig = d0;
    if (d0 == 0U) {
      if (static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') <= 9U)
          [[unlikely]] {
        return 0;
      }
    } else {
      unsigned d =
          static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
      if (d <= 9U) {
        sig = sig * 10ULL + d;
        ++p;
        d = static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
        if (d <= 9U) {
          sig = sig * 10ULL + d;
          ++p;
          if (static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') <= 9U)
              [[unlikely]] {
            p = start;
            return -1;
          }
        }
      }
    }

    if (*p == '.') [[likely]] {
      ++p;
      if (static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') > 9U)
          [[unlikely]] {
        return 0;
      }
      if (sig == 0ULL && *p == '0') [[unlikely]] {
        p = start;
        return -1;
      }
      int exp10 = 0;
      std::uint64_t w = 0;
      std::memcpy(&w, p, 8U);
      const std::uint64_t a = w ^ 0x3030303030303030ULL;
      const std::uint64_t nd =
          (a | (a + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL;
      if (nd == 0ULL) [[likely]] {
        sig = sig * 100000000ULL +
              internal::numconv::parse_8_digits_swar_vals(a);
        exp10 = -8;
        p += 8;
        std::memcpy(&w, p, 8U);
        const std::uint64_t a2 = w ^ 0x3030303030303030ULL;
        const std::uint64_t nd2 =
            (a2 | (a2 + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL;
        if (nd2 != 0ULL) [[likely]] {
          const unsigned shift_bits =
              static_cast<unsigned>(std::countr_zero(nd2)) & ~7U;
          const unsigned k = shift_bits >> 3;
          const std::uint64_t mask_nz =
              std::uint64_t{0} - std::uint64_t{shift_bits != 0U};
          const unsigned sh = (64U - shift_bits) & 63U;
          const std::uint64_t aligned = (a2 << sh) & mask_nz;
          const std::uint32_t tail_val =
              internal::numconv::parse_8_digits_swar_vals(aligned);
          sig = sig * kSmallPow10[k] + tail_val;
          exp10 -= static_cast<int>(k);
          p += k;
        } else {
          sig = sig * 100000000ULL +
                internal::numconv::parse_8_digits_swar_vals(a2);
          exp10 = -16;
          p += 8;
          if (static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') <= 9U)
              [[unlikely]] {
            p = start;
            return -1;
          }
        }
      } else {
        const unsigned shift_bits =
            static_cast<unsigned>(std::countr_zero(nd)) & ~7U;
        const unsigned k = shift_bits >> 3;
        const std::uint64_t aligned = a << (64U - shift_bits);
        sig = sig * kSmallPow10[k] +
              internal::numconv::parse_8_digits_swar_vals(aligned);
        exp10 = -static_cast<int>(k);
        p += k;
      }

      if (*p == 'e' || *p == 'E') [[unlikely]] {
        p = start;
        return -1;
      }
      if (internal::numconv::eisel_lemire_fp<double>(sig, exp10, neg, out))
          [[likely]] {
        return 1;
      }
      return parse_strict_fp_from_chars_f64(start, p, out) ? 1 : 0;
    }

    if (*p != 'e' && *p != 'E') [[likely]] {
      const double dv = static_cast<double>(sig);
      out = (neg && sig != 0ULL) ? -dv : dv;
      return 1;
    }
    p = start;
  }
  return -1;
#endif
}

RFL_ALWAYS_INLINE bool parse_strict_fp_slack_f64(const char*& p,
                                                 const char* const end,
                                                 double& out) noexcept {
  const int rc = parse_strict_fp_slack_fast_f64(p, out);
  if (rc == 1) [[likely]] return true;
  if (rc == 0) return false;
  return parse_strict_fp_bounded_f64(p, end, out, false);
}

template <class FloatT, bool CheckDelim = true>
RFL_ALWAYS_INLINE bool parse_strict_fp(const char*& p, const char* const end,
                                       FloatT& out) noexcept {
  if constexpr (std::is_same_v<FloatT, double>) {
    if (static_cast<std::size_t>(end - p) >= 36U) [[likely]] {
      if (!parse_strict_fp_slack_f64(p, end, out)) [[unlikely]] return false;
      if constexpr (CheckDelim) {
        if (p < end && *p != ',' && *p != ']' && *p != '}' &&
            !is_delim_or_end(p, end)) [[unlikely]] {
          return false;
        }
      }
      return true;
    }
    return parse_strict_fp_bounded_f64(p, end, out, CheckDelim);
  } else {
    return parse_strict_fp_bounded_f32(p, end, out, CheckDelim);
  }
}

template <class T>
RFL_ALWAYS_INLINE bool parse_strict_int(const char*& p, const char* const end,
                                        T& out) noexcept {
  if (p >= end) [[unlikely]] return false;
  bool neg = false;
  if (*p == '-') {
    if constexpr (!std::is_signed_v<T>) return false;
    neg = true;
    ++p;
    if (p >= end) [[unlikely]] return false;
  }
  const unsigned d0 =
      static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
  if (d0 > 9U) [[unlikely]] return false;
  const char* const dstart = p;
  ++p;

  std::uint64_t mag = d0;
  if (d0 == 0U) {
    if (p < end && static_cast<unsigned char>(*p - '0') <= 9U) [[unlikely]] {
      return false;
    }
  } else {
    bool done_digits = false;
    if constexpr (std::endian::native == std::endian::little &&
                  sizeof(T) >= 4U) {
      if (static_cast<std::size_t>(end - p) >= 8U) [[likely]] {
        std::uint64_t w = 0;
        std::memcpy(&w, p, 8U);
        const std::uint64_t a = w ^ 0x3030303030303030ULL;
        if (!internal::numconv::is_8_digits_swar_vals(a)) {
          for (;;) {
            const unsigned d =
                static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
            if (d > 9U) break;
            mag = mag * 10ULL + d;
            ++p;
          }
          done_digits = true;
        } else {
          mag = mag * 100000000ULL +
                internal::numconv::parse_8_digits_swar_vals(a);
          p += 8;
          if (p >= end ||
              static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') > 9U)
              [[likely]] {
            done_digits = true;
          } else if constexpr (sizeof(T) >= 8U) {
            if (static_cast<std::size_t>(end - p) >= 8U) {
              std::memcpy(&w, p, 8U);
              const std::uint64_t a2 = w ^ 0x3030303030303030ULL;
              if (internal::numconv::is_8_digits_swar_vals(a2)) {
                mag = mag * 100000000ULL +
                      internal::numconv::parse_8_digits_swar_vals(a2);
                p += 8;
              }
            }
          }
        }
      }
    }
    if (!done_digits) {
      while (p < end) {
        const unsigned d =
            static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
        if (d > 9U) break;
        mag = mag * 10ULL + d;
        ++p;
      }
      const std::size_t len = static_cast<std::size_t>(p - dstart);
      if (len > 19U) [[unlikely]] {
        std::uint64_t u64 = 0;
        const auto [fp, ec] = std::from_chars(dstart, p, u64);
        if (ec != std::errc{} || fp != p) return false;
        mag = u64;
      }
    }
  }

  if (p < end && *p != ',' && *p != '}' && *p != ']' &&
      !is_delim_or_end(p, end)) [[unlikely]] {
    return false;
  }
  if constexpr (std::is_same_v<T, std::int64_t>) {
    if (!neg) {
      if (mag > static_cast<std::uint64_t>(
                    (std::numeric_limits<std::int64_t>::max)())) [[unlikely]] {
        return false;
      }
      out = static_cast<std::int64_t>(mag);
      return true;
    }
    if (mag > static_cast<std::uint64_t>(
                  (std::numeric_limits<std::int64_t>::max)()) +
                  1ULL) [[unlikely]] {
      return false;
    }
    out = static_cast<std::int64_t>(0ULL - mag);
    return true;
  } else if constexpr (std::is_same_v<T, std::uint64_t>) {
    out = mag;
    return true;
  } else {
    return parsing::pull_detail::convert_integer_to_target(
        parsing::Integer{mag, neg && mag != 0U}, out);
  }
}

RFL_ALWAYS_INLINE constexpr std::uint32_t fast_key_hash_ct(
    const std::string_view s, const std::uint64_t seed) noexcept {
  const std::size_t n = s.size();
  std::uint64_t w0 = 0, w1 = 0;
  if (n >= 4U) {
    w0 = static_cast<std::uint64_t>(static_cast<unsigned char>(s[0])) |
         (static_cast<std::uint64_t>(static_cast<unsigned char>(s[1])) << 8) |
         (static_cast<std::uint64_t>(static_cast<unsigned char>(s[2])) << 16) |
         (static_cast<std::uint64_t>(static_cast<unsigned char>(s[3])) << 24);
    w1 = static_cast<std::uint64_t>(static_cast<unsigned char>(s[n - 4U])) |
         (static_cast<std::uint64_t>(static_cast<unsigned char>(s[n - 3U])) << 8) |
         (static_cast<std::uint64_t>(static_cast<unsigned char>(s[n - 2U])) << 16) |
         (static_cast<std::uint64_t>(static_cast<unsigned char>(s[n - 1U])) << 24);
    if (n >= 8U) {
      w0 ^= static_cast<std::uint64_t>(static_cast<unsigned char>(s[n >> 1U]))
            << 32;
    }
  } else {
    for (std::size_t i = 0U; i < n; ++i) {
      w0 |= static_cast<std::uint64_t>(static_cast<unsigned char>(s[i]))
            << (i * 8U);
    }
  }
  const std::uint64_t x = (w0 ^ (w1 << 32) ^ (n * 0x9E3779B97F4A7C15ULL)) * seed;
  return static_cast<std::uint32_t>(x ^ (x >> 32));
}

RFL_ALWAYS_INLINE std::uint32_t fast_key_hash_rt(
    const std::string_view s, const std::uint64_t seed) noexcept {
  const std::size_t n = s.size();
  const char* const d = s.data();
  std::uint64_t w0 = 0, w1 = 0;
  if constexpr (std::endian::native == std::endian::little) {
    if (n >= 4U) [[likely]] {
      std::uint32_t lo = 0, hi = 0;
      std::memcpy(&lo, d, 4U);
      std::memcpy(&hi, d + n - 4U, 4U);
      w0 = lo;
      w1 = hi;
      if (n >= 8U) {
        w0 ^= static_cast<std::uint64_t>(static_cast<unsigned char>(d[n >> 1U]))
              << 32;
      }
    } else {
      for (std::size_t i = 0U; i < n; ++i) {
        w0 |= static_cast<std::uint64_t>(static_cast<unsigned char>(d[i]))
              << (i * 8U);
      }
    }
  } else {
    return fast_key_hash_ct(s, seed);
  }
  const std::uint64_t x = (w0 ^ (w1 << 32) ^ (n * 0x9E3779B97F4A7C15ULL)) * seed;
  return static_cast<std::uint32_t>(x ^ (x >> 32));
}

template <std::size_t N>
struct FastWordKeyTable {
  static constexpr std::size_t kCap = std::bit_ceil(N * 8U);
  static constexpr std::uint32_t kMask = static_cast<std::uint32_t>(kCap - 1U);
  std::array<std::uint8_t, kCap> buckets_{};
  std::uint64_t seed = 0;
  bool ok = false;
  bool perfect = false;

  static consteval FastWordKeyTable build(
      const std::array<std::string_view, N>& names) noexcept {
    FastWordKeyTable best{};
    std::size_t best_max_probe = 999U;
    std::uint64_t sd = 0x9E3779B97F4A7C15ULL;
    for (int trial = 0; trial < 64; ++trial) {
      sd = (sd ^ (sd >> 30)) * 0xBF58476D1CE4E5B9ULL + 1ULL;
      FastWordKeyTable cur{};
      cur.seed = sd | 1ULL;
      cur.buckets_.fill(0xFFU);
      std::size_t max_p = 0U;
      for (std::size_t i = 0U; i < N; ++i) {
        std::uint32_t pos = fast_key_hash_ct(names[i], cur.seed) & kMask;
        std::size_t probes = 0U;
        while (cur.buckets_[pos] != 0xFFU) {
          pos = (pos + 1U) & kMask;
          ++probes;
        }
        cur.buckets_[pos] = static_cast<std::uint8_t>(i);
        if (probes > max_p) max_p = probes;
      }
      if (max_p < best_max_probe) {
        best_max_probe = max_p;
        best = cur;
        best.ok = (max_p <= 4U);
        best.perfect = (max_p == 0U);
        if (max_p == 0U) break;
      }
    }
    return best;
  }

  RFL_ALWAYS_INLINE std::size_t lookup(
      const std::string_view key,
      const std::array<std::string_view, N>& names) const noexcept {
    std::uint32_t pos = fast_key_hash_rt(key, seed) & kMask;
    if (perfect) {
      const std::uint8_t idx = buckets_[pos];
      if (idx != 0xFFU && fast_sv_eq(names[idx], key)) [[likely]] {
        return static_cast<std::size_t>(idx);
      }
      return N;
    }
    for (;;) {
      const std::uint8_t idx = buckets_[pos];
      if (idx == 0xFFU) return N;
      if (fast_sv_eq(names[idx], key)) [[likely]] {
        return static_cast<std::size_t>(idx);
      }
      pos = (pos + 1U) & kMask;
    }
  }
};

template <std::size_t Len>
struct QuotedKey {
  char data[Len + 3U]{};
};

template <std::size_t Len>
consteval QuotedKey<Len> make_quoted_key(const std::string_view name) noexcept {
  QuotedKey<Len> q{};
  q.data[0] = '"';
  for (std::size_t i = 0U; i < Len; ++i) q.data[1U + i] = name[i];
  q.data[Len + 1U] = '"';
  q.data[Len + 2U] = ':';
  return q;
}

template <std::size_t Len>
RFL_ALWAYS_INLINE bool try_match_quoted_key(
    StreamState& st, const QuotedKey<Len>& qk) noexcept {
  const char* p = st.p;
  const char* const end = st.end;
  constexpr std::size_t kQ = Len + 3U;
  if (static_cast<std::size_t>(end - p) > kQ &&
      std::memcmp(p, qk.data, kQ) == 0) [[likely]] {
    p += kQ;
    if (static_cast<unsigned char>(*p) <= ' ') {
      if (*p == ' ' && p + 1 < end &&
          static_cast<unsigned char>(p[1]) > ' ') [[likely]] {
        ++p;
      } else {
        p = skip_rfc_ws(p, end);
      }
    }
    st.p = p;
    return true;
  }
  if (static_cast<std::size_t>(end - p) > Len + 2U &&
      std::memcmp(p, qk.data, Len + 2U) == 0) {
    p = skip_rfc_ws(p + Len + 2U, end);
    if (p < end && *p == ':') {
      ++p;
      if (p < end && static_cast<unsigned char>(*p) <= ' ') {
        p = skip_rfc_ws(p, end);
      }
      st.p = p;
      return true;
    }
  }
  return false;
}

template <bool ExpectClose = false>
RFL_ALWAYS_INLINE int advance_object_after_value(StreamState& st) noexcept {
  const char* p = st.p;
  const char* const end = st.end;
  if constexpr (ExpectClose) {
    if (p < end && *p == '}') [[likely]] {
      st.p = p + 1;
      --st.depth;
      return 0;
    }
  }
  if (p < end && *p == ',') [[likely]] {
    ++p;
    if (p < end && static_cast<unsigned char>(*p) <= ' ') {
      p = skip_rfc_ws(p, end);
    }
    if (p >= end || *p == '}') [[unlikely]] return -1;
    st.p = p;
    return 1;
  }
  if constexpr (!ExpectClose) {
    if (p < end && *p == '}') [[likely]] {
      st.p = p + 1;
      --st.depth;
      return 0;
    }
  }
  p = skip_rfc_ws(p, end);
  if (p >= end) [[unlikely]] return -1;
  if (*p == ',') {
    p = skip_rfc_ws(p + 1, end);
    if (p >= end || *p == '}') [[unlikely]] return -1;
    st.p = p;
    return 1;
  }
  if (*p == '}') {
    st.p = p + 1;
    --st.depth;
    return 0;
  }
  return -1;
}

RFL_ALWAYS_INLINE bool try_consume_null_literal(StreamState& st) noexcept {
  const char* const p = st.p;
  const char* const end = st.end;
  if (end - p >= 4 && std::memcmp(p, "null", 4) == 0 &&
      is_delim_or_end(p + 4, end)) {
    st.p = p + 4;
    return true;
  }
  return false;
}

template <class T> inline constexpr bool is_std_vector_default_v = false;
template <class E>
inline constexpr bool is_std_vector_default_v<std::vector<E, std::allocator<E>>> = true;

template <class T> inline constexpr bool is_std_optional_v = false;
template <class E> inline constexpr bool is_std_optional_v<std::optional<E>> = true;

template <class T> inline constexpr bool is_std_unique_ptr_default_v = false;
template <class E>
inline constexpr bool
    is_std_unique_ptr_default_v<std::unique_ptr<E, std::default_delete<E>>> = true;

template <class T> inline constexpr bool is_std_array_v = false;
template <class E, std::size_t K>
inline constexpr bool is_std_array_v<std::array<E, K>> = true;

template <class T> inline constexpr bool is_std_pair_v = false;
template <class A, class B> inline constexpr bool is_std_pair_v<std::pair<A, B>> = true;

template <class T> inline constexpr bool is_std_tuple_v = false;
template <class... Es> inline constexpr bool is_std_tuple_v<std::tuple<Es...>> = true;

template <class T> inline constexpr bool is_rfl_tuple_v = false;
template <class... Es> inline constexpr bool is_rfl_tuple_v<rfl::Tuple<Es...>> = true;

template <class T> inline constexpr bool is_std_string_map_default_v = false;
template <class V>
inline constexpr bool is_std_string_map_default_v<
    std::map<std::string, V, std::less<std::string>,
             std::allocator<std::pair<const std::string, V>>>> = true;

template <class T> inline constexpr bool is_std_string_umap_default_v = false;
template <class V>
inline constexpr bool is_std_string_umap_default_v<std::unordered_map<
    std::string, V, std::hash<std::string>, std::equal_to<std::string>,
    std::allocator<std::pair<const std::string, V>>>> = true;

template <class T> inline constexpr bool is_pure_meta_wrapper_v = false;
template <::rfl::StringLiteral N, class E>
inline constexpr bool is_pure_meta_wrapper_v<Rename<N, E>> = true;
template <::rfl::StringLiteral N, class E>
inline constexpr bool is_pure_meta_wrapper_v<Short<N, E>> = true;
template <::rfl::StringLiteral D, class E>
inline constexpr bool is_pure_meta_wrapper_v<Description<D, E>> = true;
template <::rfl::StringLiteral M, ::rfl::StringLiteral D, class E>
inline constexpr bool is_pure_meta_wrapper_v<Deprecated<M, D, E>> = true;
template <class E>
inline constexpr bool is_pure_meta_wrapper_v<Attribute<E>> = true;

template <class T>
inline constexpr bool is_stream_record_v =
    std::is_class_v<T> && std::is_aggregate_v<T> &&
    !std::is_same_v<T, std::string> && !is_std_vector_default_v<T> &&
    !is_std_optional_v<T> && !is_std_unique_ptr_default_v<T> &&
    !is_std_array_v<T> && !is_std_tuple_v<T> && !is_rfl_tuple_v<T> &&
    !is_std_pair_v<T> && !is_std_string_map_default_v<T> &&
    !is_std_string_umap_default_v<T> && !is_pure_meta_wrapper_v<T>;

template <class T>
consteval bool is_fixed_double_tuple() noexcept {
  if constexpr (is_std_tuple_v<T> || is_std_array_v<T> || is_std_pair_v<T>) {
    constexpr std::size_t K = std::tuple_size_v<T>;
    if constexpr (K >= 1U && K <= 4U) {
      return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
        return (std::is_same_v<std::tuple_element_t<Is, T>, double> && ...);
      }(std::make_index_sequence<K>{});
    }
  } else if constexpr (is_rfl_tuple_v<T>) {
    constexpr std::size_t K = rfl::tuple_size_v<T>;
    if constexpr (K >= 1U && K <= 4U) {
      return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
        return (std::is_same_v<rfl::tuple_element_t<Is, T>, double> && ...);
      }(std::make_index_sequence<K>{});
    }
  }
  return false;
}

template <class T>
consteval std::size_t generic_tuple_size() noexcept {
  if constexpr (is_rfl_tuple_v<T>) return rfl::tuple_size_v<T>;
  else return std::tuple_size_v<T>;
}

template <std::size_t I, class T, bool IsRfl = is_rfl_tuple_v<T>>
struct generic_tuple_elem { using type = std::tuple_element_t<I, T>; };
template <std::size_t I, class T>
struct generic_tuple_elem<I, T, true> { using type = rfl::tuple_element_t<I, T>; };

template <class T, class P>
inline bool construct_from_stream(StreamState& st, T* out);

template <class T, class P>
bool construct_record_from_stream(StreamState& st, T* out);

// Fast initial capacity estimator for vectors of homogeneous fixed-width items
inline std::size_t estimate_vec_init_cap(const char* p, const char* const end,
                                         const std::size_t min_elem_bytes,
                                         const std::size_t max_cap) noexcept {
  const std::size_t rem = static_cast<std::size_t>(end - p);
  if (rem < min_elem_bytes * 8U) return 8U;
  const std::size_t scan = rem < 4096U ? rem : 4096U;
  const std::size_t est = scan / (min_elem_bytes * 4U);
  return est < 16U ? 16U : (est > max_cap ? max_cap : est);
}

RFL_ALWAYS_INLINE std::size_t estimate_tuple_vec_cap(
    const char* const p, const char* const end) noexcept {
  const std::size_t rem = static_cast<std::size_t>(end - p);
  const std::size_t probe = rem < 2048U ? rem : 2048U;
  std::size_t q = 0U;
  while (q + 1U < probe) {
    const char* const rb =
        static_cast<const char*>(std::memchr(p + q, ']', probe - q));
    if (!rb) return 64U;
    q = static_cast<std::size_t>(rb - p) + 1U;
    if (q < probe && p[q] == ']') {
      const std::size_t est = q / 24U + 4U;
      return est < 16U ? 16U : (est > 128U ? 128U : est);
    }
  }
  return 128U;
}

template <class Elem, std::size_t K, std::size_t... Is>
RFL_ALWAYS_INLINE void emplace_double_tuple(std::vector<Elem>& vec,
                                            const double (&vals)[K],
                                            std::index_sequence<Is...>) {
  if constexpr (is_std_array_v<Elem>) {
    vec.push_back(Elem{vals[Is]...});
  } else {
    vec.emplace_back(vals[Is]...);
  }
}

template <class Elem>
#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
inline bool read_double_tuple_vector(StreamState& st, std::vector<Elem>& vec) {
  const char* p = st.p;
  const char* const end = st.end;
  if (p >= end || *p != '[' || st.depth >= st.max_depth) [[unlikely]] {
    return false;
  }
  ++p;
  if (p < end && *p == ']') {
    st.p = p + 1;
    return true;
  }
  if (p < end && static_cast<unsigned char>(*p) <= ' ') {
    p = skip_rfc_ws(p, end);
    if (p >= end) return false;
    if (*p == ']') {
      st.p = p + 1;
      return true;
    }
  }
  if (st.depth + 1U >= st.max_depth) [[unlikely]] return false;

  constexpr std::size_t K = generic_tuple_size<Elem>();
  vec.reserve(estimate_tuple_vec_cap(p, end));
  if (p >= end || *p != '[') [[unlikely]] return false;
  ++p;

  // ZERO-lambda hoisted slack loop for ANY fixed-width K = 1..4!
  // Inductive invariant at element i: end - p >= (K - i) * 36U + 12U.
  // Because parse_strict_fp_slack_fast_f64 consumes <= 21 bytes (reads <= 22)
  // and fast ',' consumes 1 byte (<= 22 total per element < 36), the clean
  // fast path preserves end - p >= 12U after all K elements with ZERO per-
  // element slack checks; only cold whitespace or slow bounded fallbacks
  // re-verify remaining slack and transition to bounded mode if exhausted.
  constexpr std::size_t kSlack = K * 36U + 12U;
  while (static_cast<std::size_t>(end - p) >= kSlack) [[likely]] {
    double vals[K];
    std::size_t i = 0U;
    bool slack_exhausted = false;
    for (; i < K; ++i) {
      if (i > 0U) {
        if (p[0] == ',' && static_cast<unsigned char>(p[1]) > 0x20U) [[likely]] {
          ++p;
        } else {
          p = skip_rfc_ws(p, end);
          if (p >= end || *p != ',') [[unlikely]] return false;
          p = skip_rfc_ws(p + 1, end);
          if (static_cast<std::size_t>(end - p) < (K - i) * 36U + 12U)
              [[unlikely]] {
            if (!parse_strict_fp_bounded_f64(p, end, vals[i], false)) {
              return false;
            }
            ++i;
            slack_exhausted = true;
            break;
          }
        }
      } else if (static_cast<unsigned char>(*p) <= 0x20U) [[unlikely]] {
        p = skip_rfc_ws(p, end);
        if (static_cast<std::size_t>(end - p) < kSlack) [[unlikely]] {
          if (!parse_strict_fp_bounded_f64(p, end, vals[0], false)) {
            return false;
          }
          i = 1U;
          slack_exhausted = true;
          break;
        }
      }
      const int rc = parse_strict_fp_slack_fast_f64(p, vals[i]);
      if (rc != 1) [[unlikely]] {
        if (rc == 0) return false;
        if (!parse_strict_fp_bounded_f64(p, end, vals[i], false)) {
          return false;
        }
        if (static_cast<std::size_t>(end - p) <
            (K - i - 1U) * 36U + 12U) [[unlikely]] {
          ++i;
          slack_exhausted = true;
          break;
        }
      }
    }

    if (slack_exhausted) [[unlikely]] {
      for (; i < K; ++i) {
        p = skip_rfc_ws(p, end);
        if (p >= end || *p != ',') [[unlikely]] return false;
        p = skip_rfc_ws(p + 1, end);
        if (!parse_strict_fp_bounded_f64(p, end, vals[i], false)) [[unlikely]] {
          return false;
        }
      }
      p = skip_rfc_ws(p, end);
      if (p >= end || *p != ']') [[unlikely]] return false;
      ++p;
      emplace_double_tuple<Elem, K>(vec, vals, std::make_index_sequence<K>{});
      p = skip_rfc_ws(p, end);
      if (p >= end) [[unlikely]] return false;
      if (*p == ',') {
        p = skip_rfc_ws(p + 1, end);
        if (p >= end || *p != '[') [[unlikely]] return false;
        ++p;
        break;
      }
      if (*p == ']') {
        st.p = p + 1;
        return true;
      }
      return false;
    }

    if constexpr (std::endian::native == std::endian::little) {
      std::uint32_t sep4 = 0;
      std::memcpy(&sep4, p, 4U);
      if ((sep4 & 0x00FFFFFFU) == 0x005B2C5DU) [[likely]] {
        emplace_double_tuple<Elem, K>(vec, vals,
                                      std::make_index_sequence<K>{});
        p += 3;
        continue;
      }
    } else if (p[0] == ']' && p[1] == ',' && p[2] == '[') [[likely]] {
      emplace_double_tuple<Elem, K>(vec, vals,
                                    std::make_index_sequence<K>{});
      p += 3;
      continue;
    }

    if (*p == ']') [[likely]] {
      ++p;
    } else {
      p = skip_rfc_ws(p, end);
      if (p >= end || *p != ']') [[unlikely]] return false;
      ++p;
    }
    emplace_double_tuple<Elem, K>(vec, vals, std::make_index_sequence<K>{});
    p = skip_rfc_ws(p, end);
    if (p >= end) [[unlikely]] return false;
    if (*p == ',') {
      p = skip_rfc_ws(p + 1, end);
      if (p >= end || *p != '[') [[unlikely]] return false;
      ++p;
      continue;
    }
    if (*p == ']') {
      st.p = p + 1;
      return true;
    }
    return false;
  }

  // Cold tail loop (< kSlack bytes remaining at EOF): call out-of-line
  // `parse_strict_fp_bounded_f64` so we don't duplicate slack parser code!
  for (;;) {
    double vals[K];
    for (std::size_t i = 0U; i < K; ++i) {
      if (i > 0U) {
        if (p < end && *p == ',') [[likely]] {
          ++p;
        } else {
          p = skip_rfc_ws(p, end);
          if (p >= end || *p != ',') [[unlikely]] return false;
          ++p;
        }
      }
      if (p < end && static_cast<unsigned char>(*p) <= ' ') {
        p = skip_rfc_ws(p, end);
      }
      if (!parse_strict_fp_bounded_f64(p, end, vals[i], false)) [[unlikely]] {
        return false;
      }
    }
    if (p < end && *p == ']') [[likely]] {
      ++p;
    } else {
      p = skip_rfc_ws(p, end);
      if (p >= end || *p != ']') [[unlikely]] return false;
      ++p;
    }
    emplace_double_tuple<Elem, K>(vec, vals, std::make_index_sequence<K>{});
    p = skip_rfc_ws(p, end);
    if (p >= end) [[unlikely]] return false;
    if (*p == ',') {
      p = skip_rfc_ws(p + 1, end);
      if (p >= end || *p != '[') [[unlikely]] return false;
      ++p;
      continue;
    }
    if (*p == ']') {
      st.p = p + 1;
      return true;
    }
    return false;
  }
}

#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
inline bool read_double_vector(StreamState& st, std::vector<double>& vec) {
  const char* p = st.p;
  const char* const end = st.end;
  if (p >= end || *p != '[' || st.depth >= st.max_depth) [[unlikely]] {
    return false;
  }
  ++p;
  if (p < end && *p == ']') {
    st.p = p + 1;
    return true;
  }
  if (p < end && static_cast<unsigned char>(*p) <= ' ') {
    p = skip_rfc_ws(p, end);
    if (p >= end) return false;
    if (*p == ']') {
      st.p = p + 1;
      return true;
    }
  }
  vec.reserve(estimate_vec_init_cap(p, end, 4U, 128U));
  for (;;) {
    double v = 0.0;
    if (!parse_strict_fp<double, false>(p, end, v)) [[unlikely]] return false;
    vec.push_back(v);
    if (p < end && *p == ',') [[likely]] {
      ++p;
      if (p < end && static_cast<unsigned char>(*p) <= ' ') [[unlikely]] {
        p = skip_rfc_ws(p, end);
      }
      if (p >= end || *p == ']') [[unlikely]] return false;
      continue;
    }
    if (p < end && *p == ']') [[likely]] {
      st.p = p + 1;
      return true;
    }
    p = skip_rfc_ws(p, end);
    if (p >= end) [[unlikely]] return false;
    if (*p == ',') {
      p = skip_rfc_ws(p + 1, end);
      if (p >= end || *p == ']') [[unlikely]] return false;
      continue;
    }
    if (*p == ']') {
      st.p = p + 1;
      return true;
    }
    return false;
  }
}

// Guaranteed copy-elision proxy for `vec.emplace_back(...)` -> constructs `T`
// directly in-place in `std::vector<T>` storage with ZERO `T(T&&)` move!
template <class T, class Core, class RawStorage>
struct StreamEmplaceProxy {
  RawStorage& storage;
  RFL_ALWAYS_INLINE operator T() const { return Core::construct(storage); }
};

// Core D3 `RecordCore`-backed single-pass aggregate decoder.
// Defers duplicate keys & `NoExtraFields`/`NoDuplicateKeys`-on-unknown-keys
// immediately to normal 2-pass `RecordReader` (zero policy duplication!).
template <class T, class P>
struct RecordStreamHelper {
  static constexpr bool kAllReq = ::rfl::internal::no_optionals_v<P>;
  using Core = parsing::RecordSlotsFor<T, P, kAllReq, false, false, T>;
  using Traits = typename Core::Traits;
  using RawStorage = typename Traits::template RawStorage<Reader, Writer, P>;
  using FieldTuple = typename Core::NamedTupleType::Fields;
  static constexpr std::size_t N = Core::n;

  static constexpr std::array<std::string_view, N> kNames =
      []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
        return std::array<std::string_view, N>{std::string_view(
            Core::kNameBlob.data() + Core::kNameOffsets[Is],
            std::remove_cvref_t<decltype(
                rfl::tuple_element_t<Is, FieldTuple>::name_)>::length)...};
      }(std::make_index_sequence<N>{});

  static consteval bool is_strict_ascii_clean_key(
      const std::string_view sv) noexcept {
    for (const char ch : sv) {
      const unsigned char c = static_cast<unsigned char>(ch);
      if (c < 0x20U || c >= 0x7FU || c == '"' || c == '\\') {
        return false;
      }
    }
    return true;
  }

  static constexpr std::array<bool, N> kCleanKey =
      []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
        return std::array<bool, N>{is_strict_ascii_clean_key(kNames[Is])...};
      }(std::make_index_sequence<N>{});

  // Pre-quoted `"name":` flat blob for O(1) inline `fast_bytes_eq` key matching!
  static constexpr std::size_t kQuotedBlobSize = []() consteval {
    std::size_t tot = 0U;
    for (std::size_t i = 0U; i < N; ++i) tot += kNames[i].size() + 3U;
    return tot;
  }();

  static constexpr std::array<std::uint32_t, N> kQuotedOff = []() consteval {
    std::array<std::uint32_t, N> off{};
    std::size_t cur = 0U;
    for (std::size_t i = 0U; i < N; ++i) {
      off[i] = static_cast<std::uint32_t>(cur);
      cur += kNames[i].size() + 3U;
    }
    return off;
  }();

  static constexpr std::array<std::uint32_t, N> kQuotedLen = []() consteval {
    std::array<std::uint32_t, N> lens{};
    for (std::size_t i = 0U; i < N; ++i) {
      lens[i] = static_cast<std::uint32_t>(kNames[i].size() + 3U);
    }
    return lens;
  }();

  static constexpr std::size_t kMaxQuotedLen = []() consteval {
    std::size_t m = 0U;
    for (std::size_t i = 0U; i < N; ++i) {
      const std::size_t ql = kNames[i].size() + 3U;
      if (ql > m) m = ql;
    }
    return m;
  }();

  static constexpr std::array<char, kQuotedBlobSize + 32U> kQuotedBlob =
      []() consteval {
        std::array<char, kQuotedBlobSize + 32U> buf{};
        std::size_t cur = 0U;
        for (std::size_t i = 0U; i < N; ++i) {
          buf[cur++] = '"';
          for (std::size_t j = 0U; j < kNames[i].size(); ++j) {
            buf[cur++] = kNames[i][j];
          }
          buf[cur++] = '"';
          buf[cur++] = ':';
        }
        return buf;
      }();

  RFL_ALWAYS_INLINE static bool try_match_quoted_idx(
      StreamState& st, const std::size_t idx) noexcept {
    const std::size_t qlen = kQuotedLen[idx];
    const char* const qptr = kQuotedBlob.data() + kQuotedOff[idx];
    const char* p = st.p;
    const char* const end = st.end;
    if (static_cast<std::size_t>(end - p) > qlen &&
        fast_bytes_eq<kMaxQuotedLen>(p, qptr, qlen)) [[likely]] {
      p += qlen;
      if (static_cast<unsigned char>(*p) <= ' ') {
        if (*p == ' ' && p + 1 < end &&
            static_cast<unsigned char>(p[1]) > ' ') [[likely]] {
          ++p;
        } else {
          p = skip_rfc_ws(p, end);
        }
      }
      st.p = p;
      return true;
    }
    return false;
  }

  template <std::size_t I>
  RFL_ALWAYS_INLINE static bool read_slot(StreamState& st, RawStorage& storage,
                                          std::uint64_t& seen,
                                          std::uint64_t& written) {
    using FT = rfl::tuple_element_t<I, FieldTuple>;
    using OrigT = std::remove_const_t<typename FT::Type>;
    using SlotT =
        parsing::slot_detail::peel_transparent_read_t<Reader, Writer, P, OrigT>;
    SlotT* ptr = static_cast<SlotT*>(storage.template addr<I>());
    if (!construct_from_stream<SlotT, P>(st, ptr)) [[unlikely]] {
      return false;
    }
    const std::uint64_t bit = std::uint64_t{1} << I;
    seen |= bit;
    written |= bit;
    return true;
  }

  // Zero-lambda direct jump-table dispatch (eliminates all out-of-line lambda
  // calls Clang emitted inside Status/User/RetweetedStatus in V12!).
  RFL_ALWAYS_INLINE static bool dispatch_slot(const std::size_t idx,
                                              StreamState& st,
                                              RawStorage& storage,
                                              std::uint64_t& seen,
                                              std::uint64_t& written) {
#define RFL_DS_CASE(K)                                                   \
  case K##U:                                                             \
    if constexpr (K##U < N)                                              \
      return read_slot<K##U>(st, storage, seen, written);                \
    return false
    switch (idx) {
      RFL_DS_CASE(0);  RFL_DS_CASE(1);  RFL_DS_CASE(2);  RFL_DS_CASE(3);
      RFL_DS_CASE(4);  RFL_DS_CASE(5);  RFL_DS_CASE(6);  RFL_DS_CASE(7);
      RFL_DS_CASE(8);  RFL_DS_CASE(9);  RFL_DS_CASE(10); RFL_DS_CASE(11);
      RFL_DS_CASE(12); RFL_DS_CASE(13); RFL_DS_CASE(14); RFL_DS_CASE(15);
      RFL_DS_CASE(16); RFL_DS_CASE(17); RFL_DS_CASE(18); RFL_DS_CASE(19);
      RFL_DS_CASE(20); RFL_DS_CASE(21); RFL_DS_CASE(22); RFL_DS_CASE(23);
      RFL_DS_CASE(24); RFL_DS_CASE(25); RFL_DS_CASE(26); RFL_DS_CASE(27);
      RFL_DS_CASE(28); RFL_DS_CASE(29); RFL_DS_CASE(30); RFL_DS_CASE(31);
      RFL_DS_CASE(32); RFL_DS_CASE(33); RFL_DS_CASE(34); RFL_DS_CASE(35);
      RFL_DS_CASE(36); RFL_DS_CASE(37); RFL_DS_CASE(38); RFL_DS_CASE(39);
      RFL_DS_CASE(40); RFL_DS_CASE(41); RFL_DS_CASE(42); RFL_DS_CASE(43);
      RFL_DS_CASE(44); RFL_DS_CASE(45); RFL_DS_CASE(46); RFL_DS_CASE(47);
      RFL_DS_CASE(48); RFL_DS_CASE(49); RFL_DS_CASE(50); RFL_DS_CASE(51);
      RFL_DS_CASE(52); RFL_DS_CASE(53); RFL_DS_CASE(54); RFL_DS_CASE(55);
      RFL_DS_CASE(56); RFL_DS_CASE(57); RFL_DS_CASE(58); RFL_DS_CASE(59);
      RFL_DS_CASE(60); RFL_DS_CASE(61); RFL_DS_CASE(62); RFL_DS_CASE(63);
      default:
        return false;
    }
#undef RFL_DS_CASE
  }

  template <std::size_t I>
  RFL_ALWAYS_INLINE static bool seq_step(StreamState& st, RawStorage& storage,
                                         std::uint64_t& seen,
                                         std::uint64_t& written,
                                         std::size_t& hint, bool& closed,
                                         bool& fell_out) {
    if constexpr (kCleanKey[I]) {
      static constexpr std::size_t kLen =
          std::remove_cvref_t<decltype(
              rfl::tuple_element_t<I, FieldTuple>::name_)>::length;
      static constexpr QuotedKey<kLen> kQK = make_quoted_key<kLen>(kNames[I]);
      if (try_match_quoted_key(st, kQK)) [[likely]] {
        if (!read_slot<I>(st, storage, seen, written)) [[unlikely]] {
          fell_out = true;
          closed = true;
          return false;
        }
        const int adv = advance_object_after_value<(I + 1U == N)>(st);
        if (adv == 1) {
          hint = I + 1U;
          return true;
        }
        if (adv == 0) {
          closed = true;
          return false;
        }
        fell_out = true;
        closed = true;
        return false;
      }
    }
    hint = I;
    fell_out = true;
    return false;
  }

  template <std::size_t... Is>
  RFL_ALWAYS_INLINE static void run_seq(StreamState& st, RawStorage& storage,
                                        std::uint64_t& seen,
                                        std::uint64_t& written,
                                        std::size_t& hint, bool& closed,
                                        bool& fell_out,
                                        std::index_sequence<Is...>) {
    (seq_step<Is>(st, storage, seen, written, hint, closed, fell_out) && ...);
  }

  template <std::size_t... Is>
  RFL_ALWAYS_INLINE static void default_missing(RawStorage& storage,
                                                const std::uint64_t seen,
                                                std::uint64_t& written,
                                                std::index_sequence<Is...>) {
    (([&]() {
       const std::uint64_t bit = std::uint64_t{1} << Is;
       if ((seen & bit) == 0ULL) {
         using FT = rfl::tuple_element_t<Is, FieldTuple>;
         using OrigT = std::remove_const_t<typename FT::Type>;
         using SlotT =
             parsing::slot_detail::peel_transparent_read_t<Reader, Writer, P,
                                                           OrigT>;
         ::new (storage.template addr<Is>()) SlotT();
         written |= bit;
       }
     }()),
     ...);
  }

  template <std::size_t... Is>
  RFL_ALWAYS_INLINE static void destroy_all(RawStorage& storage,
                                            std::index_sequence<Is...>) noexcept {
    (([&]() {
       using FT = rfl::tuple_element_t<Is, FieldTuple>;
       using OrigT = std::remove_const_t<typename FT::Type>;
       using SlotT =
           parsing::slot_detail::peel_transparent_read_t<Reader, Writer, P,
                                                         OrigT>;
       if constexpr (!std::is_trivially_destructible_v<SlotT>) {
         std::destroy_at(std::launder(
             static_cast<SlotT*>(storage.template addr<Is>())));
       }
     }()),
     ...);
  }
};

template <class T, class P, class EmitFromStorageFn>
RFL_ALWAYS_INLINE bool parse_record_stream_impl(StreamState& st,
                                                EmitFromStorageFn&& emit_fn) {
  using H = RecordStreamHelper<T, P>;
  using RawStorage = typename H::RawStorage;
  using FieldTuple = typename H::FieldTuple;
  static constexpr bool kAllReq = H::kAllReq;
  static constexpr std::size_t N = H::N;
  static_assert(N <= 64U, "Stream record fast path handles N <= 64.");

  if (st.p >= st.end || *st.p != '{' || st.depth >= st.max_depth) [[unlikely]] {
    return false;
  }
  ++st.depth;
  const char* p0 = st.p + 1;
  if (p0 < st.end && static_cast<unsigned char>(*p0) <= ' ') {
    p0 = skip_rfc_ws(p0, st.end);
  }
  if (p0 >= st.end) [[unlikely]] return false;
  st.p = p0;

  static constexpr std::uint64_t kRequiredMask =
      []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
        std::uint64_t m = 0ULL;
        (([&]() {
           using FT = rfl::tuple_element_t<Is, FieldTuple>;
           using OrigT = std::remove_const_t<typename FT::Type>;
           using Rules = wire::Rules<OrigT, P, kAllReq, false>;
           if constexpr (Rules::required && !Rules::omit_omittable) {
             m |= (std::uint64_t{1} << Is);
           }
         }()),
         ...);
        return m;
      }(std::make_index_sequence<N>{});

  RawStorage storage;
  std::uint64_t seen = 0ULL;
  std::uint64_t written = 0ULL;

  struct RawCleanup {
    RawStorage& s;
    std::uint64_t& w;
    ~RawCleanup() noexcept {
      if (w != 0ULL) [[unlikely]] {
        std::array<std::uint64_t, 1> arr{w};
        s.destroy_written_inline(arr);
      }
    }
  } guard{storage, written};

  if (*st.p == '}') {
    ++st.p;
    --st.depth;
    if constexpr (kRequiredMask != 0ULL) {
      return false;
    }
  } else {
    bool closed = false;
    bool fell_out = false;
    std::size_t hint = 0U;

    if constexpr (N <= 8U) {
      H::run_seq(st, storage, seen, written, hint, closed, fell_out,
                 std::make_index_sequence<N>{});
      if (closed) [[likely]] {
        if (fell_out) [[unlikely]] {
          return false;
        }
        if (hint + 1U == N) [[likely]] {
          emit_fn(storage);
          written = 0ULL;
          H::destroy_all(storage, std::make_index_sequence<N>{});
          return true;
        }
      }
    }

    if (!closed) {
      KeyScratch scratch;
      static constexpr auto kInitOrder = []() consteval {
        std::array<std::uint8_t, N + 1U> a{};
        for (std::size_t i = 0U; i < N; ++i) a[i] = static_cast<std::uint8_t>(i + 1U);
        a[N] = 0U;
        return a;
      }();
      thread_local std::array<std::uint8_t, N + 1U> tls_next = kInitOrder;
      std::size_t prev_slot = N;
      unsigned miss_streak = fell_out ? 4U : 0U;

      for (;;) {
        std::size_t idx = N;
        std::string_view key;
        if constexpr (N >= 9U) {
          hint = tls_next[prev_slot];
        }
        if (miss_streak < 4U && hint < N && H::kCleanKey[hint] &&
            H::try_match_quoted_idx(st, hint)) [[likely]] {
          idx = hint;
          miss_streak = 0U;
        } else {
          if (!read_clean_key_inline(st, key)) [[unlikely]] {
            if (!read_object_key_direct(st, scratch, key)) [[unlikely]] {
              return false;
            }
          }
          if (miss_streak < 2U && hint < N && fast_sv_eq(H::kNames[hint], key)) {
            idx = hint;
            miss_streak = 0U;
          } else {
            ++miss_streak;
            if constexpr (N >= 9U) {
              static constexpr auto kWordTbl =
                  FastWordKeyTable<N>::build(H::kNames);
              if constexpr (kWordTbl.ok) {
                idx = kWordTbl.lookup(key, H::kNames);
              } else {
                static constexpr auto kPlan =
                    ::rfl::internal::StaticIndexPlan<N, 9U>::build_record(
                        H::kNames, N);
                static constexpr auto kIndexStorage =
                    ::rfl::internal::materialize_static_index<
                        N, kPlan.active, decltype(kPlan)::kTableCap,
                        kPlan.strategy>(kPlan);
                static constexpr auto view = kIndexStorage.view();
                const std::uint32_t found =
                    ::rfl::internal::lookup_static_index<false>(
                        view, key,
                        [&](const std::uint32_t i) noexcept -> std::string_view {
                          return H::kNames[i];
                        });
                if (found != ::rfl::internal::StaticIndexView::kNotFound) {
                  idx = static_cast<std::size_t>(found);
                }
              }
            } else {
              for (std::size_t i = 0U; i < N; ++i) {
                if (fast_sv_eq(H::kNames[i], key)) {
                  idx = i;
                  break;
                }
              }
            }
          }
        }

        if (idx < N) [[likely]] {
          if constexpr (N >= 9U) {
            if (idx != hint) {
              tls_next[prev_slot] = static_cast<std::uint8_t>(idx);
            }
            prev_slot = idx;
          } else {
            hint = idx + 1U;
          }
          const std::uint64_t bit = std::uint64_t{1} << idx;
          if ((seen & bit) != 0ULL) [[unlikely]] {
            return false;
          }
          if (!H::dispatch_slot(idx, st, storage, seen, written)) [[unlikely]] {
            return false;
          }
        } else {
          if (st.reject_unknown) [[unlikely]] {
            return false;
          }
          const char* sp = st.p;
          if (!skip_strict_value(sp, st.end, st.depth, st.max_depth)) {
            return false;
          }
          st.p = sp;
        }

        const int adv = advance_object_after_value(st);
        if (adv == 1) continue;
        if (adv == 0) break;
        return false;
      }
    }
  }

  if ((seen & kRequiredMask) != kRequiredMask) [[unlikely]] {
    return false;
  }

  static constexpr std::uint64_t kFullMask =
      (N == 64U) ? ~std::uint64_t{0} : ((std::uint64_t{1} << N) - 1ULL);
  if (seen != kFullMask) {
    H::default_missing(storage, seen, written, std::make_index_sequence<N>{});
  }

  emit_fn(storage);
  written = 0ULL;
  H::destroy_all(storage, std::make_index_sequence<N>{});
  return true;
}

template <class T, class P>
#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
inline bool construct_record_from_stream(StreamState& st, T* out) {
  using H = RecordStreamHelper<T, P>;
  return parse_record_stream_impl<T, P>(st, [&](auto& storage) {
    ::new (static_cast<void*>(out)) T(H::Core::construct(storage));
  });
}

template <class T, class P>
#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
inline bool emplace_record_from_stream(StreamState& st, std::vector<T>& vec) {
  using H = RecordStreamHelper<T, P>;
  using Proxy = StreamEmplaceProxy<T, typename H::Core, typename H::RawStorage>;
  return parse_record_stream_impl<T, P>(st, [&](auto& storage) {
    vec.emplace_back(Proxy{storage});
  });
}

// Register-local vector loop for small records (`N <= 4`) using a non-escaping
// local `StreamState` copy so LLVM keeps `p`, `end`, `depth` in CPU registers!
template <class Elem, class P>
#if defined(__GNUC__) || defined(__clang__)
[[gnu::noinline]]
#endif
inline bool read_small_record_vector(StreamState& st, std::vector<Elem>& vec) {
  using H = RecordStreamHelper<Elem, P>;
  using Proxy = StreamEmplaceProxy<Elem, typename H::Core, typename H::RawStorage>;
  StreamState local = st;
  const char* const end = local.end;
  vec.reserve(16U);
  for (;;) {
    if (!parse_record_stream_impl<Elem, P>(local, [&](auto& storage) {
          vec.emplace_back(Proxy{storage});
        })) [[unlikely]] {
      return false;
    }
    const char* q = local.p;
    if (end - q > 1 && q[0] == ',' && q[1] == '{') [[likely]] {
      local.p = q + 1;
      continue;
    }
    if (q < end && *q == ',') [[likely]] {
      ++q;
      if (q < end && static_cast<unsigned char>(*q) <= ' ') {
        q = skip_rfc_ws(q, end);
      }
      if (q >= end || *q == ']') [[unlikely]] return false;
      local.p = q;
      continue;
    }
    if (q < end && *q == ']') [[likely]] {
      local.p = q + 1;
      --local.depth;
      st = local;
      return true;
    }
    q = skip_rfc_ws(q, end);
    if (q >= end) [[unlikely]] return false;
    if (*q == ',') {
      q = skip_rfc_ws(q + 1, end);
      if (q >= end || *q == ']') [[unlikely]] return false;
      local.p = q;
      continue;
    }
    if (*q == ']') {
      local.p = q + 1;
      --local.depth;
      st = local;
      return true;
    }
    return false;
  }
}

template <class U>
struct PlacementGuard {
  U* ptr;
  ~PlacementGuard() noexcept {
    if (ptr) ptr->~U();
  }
  RFL_ALWAYS_INLINE void release() noexcept { ptr = nullptr; }
};

template <class T, class P>
inline bool construct_from_stream(StreamState& st, T* out) {
  if constexpr (std::is_same_v<T, std::string>) {
    return construct_string_stream_fast(st, out);
  } else if constexpr (std::is_same_v<T, bool>) {
    const char* const p = st.p;
    const char* const end = st.end;
    if (p < end) [[likely]] {
      if (*p == 'f') {
        if (end - p >= 5 && std::memcmp(p + 1, "alse", 4) == 0 &&
            is_delim_or_end(p + 5, end)) [[likely]] {
          ::new (static_cast<void*>(out)) bool(false);
          st.p = p + 5;
          return true;
        }
        return false;
      }
      if (*p == 't') {
        if (end - p >= 4 && std::memcmp(p + 1, "rue", 3) == 0 &&
            is_delim_or_end(p + 4, end)) [[likely]] {
          ::new (static_cast<void*>(out)) bool(true);
          st.p = p + 4;
          return true;
        }
        return false;
      }
    }
    return false;
  } else if constexpr (std::is_same_v<T, double> || std::is_same_v<T, float>) {
    const char* p = st.p;
    T v{};
    if (!parse_strict_fp<T>(p, st.end, v)) [[unlikely]] return false;
    ::new (static_cast<void*>(out)) T(v);
    st.p = p;
    return true;
  } else if constexpr (std::is_floating_point_v<T>) {
    const char* p = st.p;
    double d = 0.0;
    if (!parse_strict_fp<double>(p, st.end, d)) [[unlikely]] return false;
    ::new (static_cast<void*>(out)) T(static_cast<T>(d));
    st.p = p;
    return true;
  } else if constexpr (std::is_integral_v<T>) {
    const char* p = st.p;
    T v{};
    if (!parse_strict_int<T>(p, st.end, v)) [[unlikely]] return false;
    ::new (static_cast<void*>(out)) T(v);
    st.p = p;
    return true;
  } else if constexpr (std::is_enum_v<T>) {
    return false;
  } else if constexpr (is_pure_meta_wrapper_v<T>) {
    using Inner = typename T::Type;
    alignas(Inner) unsigned char buf[sizeof(Inner)];
    auto* ip = reinterpret_cast<Inner*>(buf);
    if (!construct_from_stream<Inner, P>(st, ip)) [[unlikely]] return false;
    auto* live_ip = std::launder(ip);
    PlacementGuard<Inner> ip_guard{live_ip};
    ::new (static_cast<void*>(out)) T(std::move(*live_ip));
    return true;
  } else if constexpr (is_std_optional_v<T>) {
    using Inner = typename T::value_type;
    if constexpr (std::is_same_v<Inner, std::string>) {
      return construct_opt_string_stream_fast(st, out);
    } else {
      if (try_consume_null_literal(st)) {
        ::new (static_cast<void*>(out)) T();
        return true;
      }
      if constexpr (std::is_arithmetic_v<Inner>) {
        Inner v{};
        if (!construct_from_stream<Inner, P>(st, &v)) [[unlikely]] return false;
        ::new (static_cast<void*>(out)) T(v);
        return true;
      } else {
        alignas(Inner) unsigned char buf[sizeof(Inner)];
        auto* ip = reinterpret_cast<Inner*>(buf);
        if (!construct_from_stream<Inner, P>(st, ip)) [[unlikely]] return false;
        auto* live_ip = std::launder(ip);
        PlacementGuard<Inner> ip_guard{live_ip};
        ::new (static_cast<void*>(out)) T(std::move(*live_ip));
        return true;
      }
    }
  } else if constexpr (is_std_unique_ptr_default_v<T>) {
    using Inner = typename T::element_type;
    if (try_consume_null_literal(st)) {
      ::new (static_cast<void*>(out)) T();
      return true;
    }
    struct RawMemGuard {
      void* ptr;
      ~RawMemGuard() noexcept {
        if (ptr) ::operator delete(ptr);
      }
    } mem_guard{::operator new(sizeof(Inner))};
    auto* ip = static_cast<Inner*>(mem_guard.ptr);
    if (!construct_from_stream<Inner, P>(st, ip)) [[unlikely]] {
      return false;
    }
    mem_guard.ptr = nullptr;
    ::new (static_cast<void*>(out)) T(std::launder(ip));
    return true;
  } else if constexpr (is_std_vector_default_v<T>) {
    using Elem = typename T::value_type;
    const char* p = st.p;
    const char* const end = st.end;
    if (p >= end || *p != '[' || st.depth >= st.max_depth) [[unlikely]] {
      return false;
    }
    if (end - p > 1 && p[1] == ']') {
      ::new (static_cast<void*>(out)) T();
      st.p = p + 2;
      return true;
    }
    T* const live_vec = ::new (static_cast<void*>(out)) T();
    PlacementGuard<T> vec_guard{live_vec};
    if constexpr (std::is_same_v<Elem, double>) {
      if (!read_double_vector(st, *live_vec)) [[unlikely]] {
        return false;
      }
      vec_guard.release();
      return true;
    } else if constexpr (is_fixed_double_tuple<Elem>()) {
      if (!read_double_tuple_vector<Elem>(st, *live_vec)) [[unlikely]] {
        return false;
      }
      vec_guard.release();
      return true;
    } else {
      ++st.depth;
      p = skip_rfc_ws(p + 1, end);
      if (p >= end) [[unlikely]] {
        return false;
      }
      if (*p == ']') {
        st.p = p + 1;
        --st.depth;
        vec_guard.release();
        return true;
      }
      st.p = p;
      if constexpr (is_stream_record_v<Elem>) {
        static constexpr std::size_t kElemFields = named_tuple_t<Elem>::size();
        if constexpr (kElemFields <= 4U) {
          if (!read_small_record_vector<Elem, P>(st, *live_vec)) [[unlikely]] {
            return false;
          }
          vec_guard.release();
          return true;
        }
      }
      if constexpr (sizeof(Elem) <= 64U) {
        live_vec->reserve(8U);
      } else if constexpr (is_stream_record_v<Elem>) {
        live_vec->reserve(16U);
      }
      for (;;) {
        if constexpr (is_stream_record_v<Elem>) {
          if (!emplace_record_from_stream<Elem, P>(st, *live_vec)) [[unlikely]] {
            return false;
          }
        } else {
          alignas(Elem) unsigned char ebuf[sizeof(Elem)];
          auto* ep = reinterpret_cast<Elem*>(ebuf);
          if (!construct_from_stream<Elem, P>(st, ep)) [[unlikely]] {
            return false;
          }
          auto* live_ep = std::launder(ep);
          PlacementGuard<Elem> ep_guard{live_ep};
          live_vec->emplace_back(std::move(*live_ep));
        }
        const char* q = st.p;
        if (q < end && *q == ',') [[likely]] {
          ++q;
          if (q < end && static_cast<unsigned char>(*q) <= ' ') {
            q = skip_rfc_ws(q, end);
          }
          if (q >= end || *q == ']') [[unlikely]] {
            return false;
          }
          st.p = q;
          continue;
        }
        if (q < end && *q == ']') [[likely]] {
          st.p = q + 1;
          --st.depth;
          vec_guard.release();
          return true;
        }
        q = skip_rfc_ws(q, end);
        if (q >= end) [[unlikely]] {
          return false;
        }
        if (*q == ',') {
          q = skip_rfc_ws(q + 1, end);
          if (q >= end || *q == ']') [[unlikely]] {
            return false;
          }
          st.p = q;
          continue;
        }
        if (*q == ']') {
          st.p = q + 1;
          --st.depth;
          vec_guard.release();
          return true;
        }
        return false;
      }
    }
  } else if constexpr (is_std_array_v<T> || is_std_tuple_v<T> ||
                       is_rfl_tuple_v<T> || is_std_pair_v<T>) {
    constexpr std::size_t K = generic_tuple_size<T>();
    const char* p = st.p;
    const char* const end = st.end;
    if (p >= end || *p != '[' || st.depth >= st.max_depth) [[unlikely]] {
      return false;
    }
    ++st.depth;
    p = skip_rfc_ws(p + 1, end);
    if (p >= end) [[unlikely]] return false;
    st.p = p;
    if constexpr (K == 0U) {
      if (*st.p != ']') return false;
      ++st.p;
      --st.depth;
      ::new (static_cast<void*>(out)) T{};
      return true;
    } else if constexpr (is_std_array_v<T>) {
      using Elem = typename T::value_type;
      alignas(T) unsigned char buf[sizeof(T)];
      auto* elems = reinterpret_cast<Elem*>(buf);
      std::size_t constructed = 0U;
      struct ArrayCleanup {
        Elem* arr;
        std::size_t& n;
        ~ArrayCleanup() noexcept {
          for (std::size_t j = n; j-- > 0U;) std::launder(arr + j)->~Elem();
        }
      } arr_guard{elems, constructed};
      for (std::size_t i = 0U; i < K; ++i) {
        if (i > 0U) {
          const char* q = st.p;
          if (q < end && *q == ',') [[likely]] {
            ++q;
          } else {
            q = skip_rfc_ws(q, end);
            if (q >= end || *q != ',') {
              return false;
            }
            ++q;
          }
          if (q < end && static_cast<unsigned char>(*q) <= ' ') {
            q = skip_rfc_ws(q, end);
          }
          st.p = q;
        }
        if (!construct_from_stream<Elem, P>(st, elems + i)) [[unlikely]] {
          return false;
        }
        ++constructed;
      }
      const char* q = st.p;
      if (q < end && *q == ']') [[likely]] {
        st.p = q + 1;
      } else {
        q = skip_rfc_ws(q, end);
        if (q >= end || *q != ']') {
          return false;
        }
        st.p = q + 1;
      }
      --st.depth;
      [&]<std::size_t... Is>(std::index_sequence<Is...>) {
        ::new (static_cast<void*>(out))
            T{std::move(*std::launder(elems + Is))...};
      }(std::make_index_sequence<K>{});
      return true;
    } else {
      auto read_tup = [&]<std::size_t... Is>(std::index_sequence<Is...>) -> bool {
        std::tuple<std::optional<typename generic_tuple_elem<Is, T>::type>...>
            elem_slots;
        bool ok = true;
        (([&]() {
           if (!ok) return;
           if constexpr (Is > 0U) {
             const char* q = st.p;
             if (q < end && *q == ',') [[likely]] {
               ++q;
             } else {
               q = skip_rfc_ws(q, end);
               if (q >= end || *q != ',') {
                 ok = false;
                 return;
               }
               ++q;
             }
             if (q < end && static_cast<unsigned char>(*q) <= ' ') {
               q = skip_rfc_ws(q, end);
             }
             st.p = q;
           }
           using E = typename generic_tuple_elem<Is, T>::type;
           alignas(E) unsigned char ebuf[sizeof(E)];
           auto* ep = reinterpret_cast<E*>(ebuf);
           if (!construct_from_stream<E, P>(st, ep)) {
             ok = false;
             return;
           }
           auto* live_ep = std::launder(ep);
           PlacementGuard<E> ep_guard{live_ep};
           std::get<Is>(elem_slots).emplace(std::move(*live_ep));
         }()),
         ...);
        if (!ok) return false;
        const char* q = st.p;
        if (q < end && *q == ']') [[likely]] {
          st.p = q + 1;
        } else {
          q = skip_rfc_ws(q, end);
          if (q >= end || *q != ']') return false;
          st.p = q + 1;
        }
        --st.depth;
        ::new (static_cast<void*>(out))
            T(std::move(*std::get<Is>(elem_slots))...);
        return true;
      };
      return read_tup(std::make_index_sequence<K>{});
    }
  } else if constexpr (is_std_string_map_default_v<T> ||
                       is_std_string_umap_default_v<T>) {
    using V = typename T::mapped_type;
    const char* p = st.p;
    const char* const end = st.end;
    if (p >= end || *p != '{' || st.depth >= st.max_depth) [[unlikely]] {
      return false;
    }
    T* const live_map = ::new (static_cast<void*>(out)) T();
    PlacementGuard<T> map_guard{live_map};
    ++st.depth;
    p = skip_rfc_ws(p + 1, end);
    if (p >= end) [[unlikely]] {
      return false;
    }
    if (*p == '}') {
      st.p = p + 1;
      --st.depth;
      map_guard.release();
      return true;
    }
    st.p = p;
    KeyScratch scratch;
    for (;;) {
      std::string_view key;
      if (!read_clean_key_inline(st, key)) [[unlikely]] {
        if (!read_object_key_direct(st, scratch, key)) [[unlikely]] {
          return false;
        }
      }
      alignas(V) unsigned char vbuf[sizeof(V)];
      auto* vp = reinterpret_cast<V*>(vbuf);
      if (!construct_from_stream<V, P>(st, vp)) [[unlikely]] {
        return false;
      }
      bool inserted = false;
      {
        auto* live_vp = std::launder(vp);
        PlacementGuard<V> vp_guard{live_vp};
        if constexpr (is_std_string_map_default_v<T>) {
          if (live_map->empty() || live_map->rbegin()->first < key) {
            live_map->emplace_hint(live_map->end(), std::string(key),
                                   std::move(*live_vp));
            inserted = true;
          } else {
            inserted = live_map->try_emplace(std::string(key),
                                             std::move(*live_vp))
                           .second;
          }
        } else {
          inserted =
              live_map->try_emplace(std::string(key), std::move(*live_vp))
                  .second;
        }
      }
      if (!inserted) [[unlikely]] {
        return false;
      }
      const int adv = advance_object_after_value(st);
      if (adv == 1) continue;
      if (adv == 0) {
        map_guard.release();
        return true;
      }
      return false;
    }
  } else {
    return construct_record_from_stream<T, P>(st, out);
  }
}

}  // namespace stream_detail

namespace stream_elig {

template <class U>
consteval bool is_constexpr_default_constructible() noexcept {
  if constexpr (!std::is_default_constructible_v<U>) {
    return false;
  } else {
    return requires {
      typename std::bool_constant<([]() constexpr -> bool {
        U tmp{};
        (void)tmp;
        return true;
      }())>;
    };
  }
}

template <class E>
inline constexpr bool has_class_new_or_delete_v =
    requires { E::operator new(std::size_t{}); } ||
    requires(void* p) { E::operator delete(p); } ||
    requires(void* p) { E::operator delete(p, std::size_t{}); } ||
    requires { E::operator new(std::size_t{}, std::align_val_t{}); } ||
    requires(void* p) { E::operator delete(p, std::align_val_t{}); } ||
    requires(void* p) {
      E::operator delete(p, std::size_t{}, std::align_val_t{});
    }
#if defined(__cpp_impl_destroying_delete) && defined(__cpp_lib_destroying_delete)
    || requires(E* p) { E::operator delete(p, std::destroying_delete); } ||
    requires(E* p) {
      E::operator delete(p, std::destroying_delete, std::size_t{});
    } ||
    requires(E* p) {
      E::operator delete(p, std::destroying_delete, std::align_val_t{});
    } ||
    requires(E* p) {
      E::operator delete(p, std::destroying_delete, std::size_t{},
                         std::align_val_t{});
    }
#endif
    ;

template <class NT, class... Fs>
consteval bool nt_fields_match_raw_members(
    ::rfl::internal::MemberTypeList<Fs...>) noexcept {
  if constexpr (NT::size() != sizeof...(Fs)) {
    return false;
  } else {
    return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
      using RawTuple = std::tuple<Fs...>;
      return (true && ... &&
              std::is_same_v<
                  std::remove_cvref_t<typename ::rfl::tuple_element_t<
                      Is, typename NT::Fields>::Type>,
                  std::remove_cvref_t<std::tuple_element_t<Is, RawTuple>>>);
    }(std::make_index_sequence<sizeof...(Fs)>{});
  }
}

template <class U, class... Fs>
consteval bool aggregate_has_no_base_and_no_user_dtor(
    ::rfl::internal::MemberTypeList<Fs...>) noexcept {
  constexpr std::size_t N = sizeof...(Fs);
  constexpr bool kFullInit = requires { U{std::declval<Fs&&>()...}; };
  if constexpr (!kFullInit) {
    return false;
  } else {
    constexpr bool kExtraEmptyBraces =
        requires { U{{}, std::declval<Fs&&>()...}; };
    if constexpr (kExtraEmptyBraces) {
      return false;
    } else if constexpr (N > 0U) {
      using F0 = std::tuple_element_t<0, std::tuple<Fs...>>;
      constexpr bool kExtraF0 =
          requires { U{std::declval<F0&&>(), std::declval<Fs&&>()...}; };
      if constexpr (kExtraF0) {
        return false;
      } else {
        constexpr bool kAllTrivDtor =
            (std::is_trivially_destructible_v<Fs> && ...);
        if constexpr (kAllTrivDtor) {
          return std::is_trivially_destructible_v<U>;
        } else {
          constexpr bool kAnyThrowingOrDeletedCopy =
              (!std::is_nothrow_copy_constructible_v<Fs> || ...);
          return kAnyThrowingOrDeletedCopy &&
                 std::is_nothrow_move_constructible_v<U>;
        }
      }
    } else {
      return std::is_trivially_destructible_v<U>;
    }
  }
}

template <class T, class P, class... Seen>
consteval bool is_safe_type() noexcept {
  if constexpr ((std::is_same_v<T, Seen> || ...)) {
    return true;
  } else if constexpr (std::is_const_v<T> || std::is_volatile_v<T> ||
                       std::is_reference_v<T> || std::is_array_v<T>) {
    return false;
  } else if constexpr (::rfl::internal::has_read_reflector<T> ||
                       ::rfl::internal::has_reflection_type_v<T> ||
                       Reader::template has_custom_constructor<T> ||
                       ::rfl::internal::is_validator_v<T> ||
                       parsing::is_skip_v<T> ||
                       ::rfl::internal::is_flatten_field_v<T>) {
    return false;
  } else if constexpr (!parsing::field_storage_detail::is_default_parser_v<
                           Reader, Writer, T, P>) {
    return false;
  } else if constexpr (std::is_same_v<T, bool> ||
                       std::is_same_v<T, signed char> ||
                       std::is_same_v<T, unsigned char> ||
                       std::is_same_v<T, short> ||
                       std::is_same_v<T, unsigned short> ||
                       std::is_same_v<T, int> ||
                       std::is_same_v<T, unsigned int> ||
                       std::is_same_v<T, long> ||
                       std::is_same_v<T, unsigned long> ||
                       std::is_same_v<T, long long> ||
                       std::is_same_v<T, unsigned long long> ||
                       std::is_same_v<T, float> ||
                       std::is_same_v<T, double> ||
                       std::is_same_v<T, std::string>) {
    return true;
  } else if constexpr (stream_detail::is_pure_meta_wrapper_v<T>) {
    return is_safe_type<typename T::Type, P, Seen..., T>();
  } else if constexpr (stream_detail::is_std_optional_v<T>) {
    return is_safe_type<typename T::value_type, P, Seen..., T>();
  } else if constexpr (stream_detail::is_std_vector_default_v<T>) {
    return is_safe_type<typename T::value_type, P, Seen..., T>();
  } else if constexpr (stream_detail::is_std_unique_ptr_default_v<T>) {
    using E = typename T::element_type;
    return (alignof(E) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__) &&
           !has_class_new_or_delete_v<E> &&
           is_safe_type<E, P, Seen..., T>();
  } else if constexpr (stream_detail::is_std_array_v<T>) {
    return is_safe_type<typename T::value_type, P, Seen..., T>();
  } else if constexpr (stream_detail::is_std_string_map_default_v<T> ||
                       stream_detail::is_std_string_umap_default_v<T>) {
    return is_safe_type<std::string, P, Seen..., T>() &&
           is_safe_type<typename T::mapped_type, P, Seen..., T>();
  } else if constexpr (stream_detail::is_std_pair_v<T>) {
    using TupEq = std::tuple<typename T::first_type, typename T::second_type>;
    return is_safe_type<TupEq, P, Seen..., T>();
  } else if constexpr (stream_detail::is_std_tuple_v<T>) {
    return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
      return (true && ... &&
              is_safe_type<std::tuple_element_t<Is, T>, P, Seen..., T>());
    }(std::make_index_sequence<std::tuple_size_v<T>>{});
  } else if constexpr (stream_detail::is_rfl_tuple_v<T>) {
    return []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
      return (true && ... &&
              is_safe_type<rfl::tuple_element_t<Is, T>, P, Seen..., T>());
    }(std::make_index_sequence<rfl::tuple_size_v<T>>{});
  } else if constexpr (std::is_class_v<T> && std::is_aggregate_v<T> &&
                       !std::is_polymorphic_v<T> &&
                       !::rfl::internal::is_named_tuple_v<T>) {
    constexpr bool kHasAnyBase = []() consteval {
#ifndef REFLECTCPP_USE_CPP26_REFLECTION
      constexpr std::size_t kMaxAgg =
          ::rfl::internal::cpp20::CountFieldsHelper<T>::count_max_args_in_agg_init();
      return ::rfl::internal::cpp20::CountFieldsHelper<T>::template has_n_base_param<
          1U, kMaxAgg>();
#else
      return false;
#endif
    }();
    if constexpr (kHasAnyBase) {
      return false;
    } else if constexpr (::rfl::internal::has_default_val_v<T> ||
                         wire::detail::wire_owner_has_flatten<T>()) {
      return false;
    } else {
      constexpr bool kAllReq = ::rfl::internal::no_optionals_v<P>;
      using Core = parsing::RecordSlotsFor<T, P, kAllReq, false, false, T>;
      if constexpr (!Core::supported) {
        return false;
      } else {
      using NT = typename Core::NamedTupleType;
      using RawMembers = ::rfl::internal::member_type_list_t<T>;
      if constexpr (NT::size() == 0U || NT::size() > 64U ||
                    !nt_fields_match_raw_members<NT>(RawMembers{}) ||
                    wire::detail::NamedTupleIndexTraits<NT>::kExtraIndex <
                        NT::size()) {
        return false;
      } else if constexpr (Core::template can_read_live<Reader, Writer>() &&
                           !is_constexpr_default_constructible<T>()) {
        return false;
      } else if constexpr (!aggregate_has_no_base_and_no_user_dtor<T>(
                               RawMembers{})) {
        return false;
      } else {
        constexpr bool kAnySkip =
            []<std::size_t... Is>(std::index_sequence<Is...>) consteval {
              return (false || ... || wire::skip_input_at<T, NT, Is, P>());
            }(std::make_index_sequence<NT::size()>{});
        if constexpr (kAnySkip) {
          return false;
        } else {
          return []<class... Fs>(::rfl::internal::MemberTypeList<Fs...>) consteval {
            return (true && ... && is_safe_type<Fs, P, Seen..., T>());
          }(RawMembers{});
        }
      }
      }
    }
  } else {
    return false;
  }
}

template <class T, class P>
consteval bool can_stream_single_pass() noexcept {
  using Policy = parsing::RecordReaderPolicy<Reader, Writer, P>;
  if constexpr (!Policy::default_named_tuple_dispatch ||
                Policy::no_field_names ||
                ::rfl::internal::default_if_missing_v<P> ||
                ::rfl::internal::no_field_names_v<P> ||
                P::added_prefix_fields != 0U ||
                !P::preserves_bindings) {
    return false;
  } else {
    return is_safe_type<std::remove_cvref_t<T>, P>();
  }
}

}  // namespace stream_elig

#ifdef RFL_JSON_DEBUG_PATH_COUNTERS
inline thread_local std::uint64_t g_single_pass_ok_hits = 0U;
inline thread_local std::uint64_t g_two_pass_hits = 0U;
#endif

template <class T, class P>
inline constexpr bool can_stream_single_pass_v =
    stream_elig::can_stream_single_pass<T, P>();

template <class P>
using stream_canon_processors_t = std::conditional_t<
    ::rfl::internal::all_marker_processors_v<P> &&
        !parsing::RecordReaderPolicy<Reader, Writer, P>::all_required,
    Processors<>, P>;

template <class T, class P>
RFL_ALWAYS_INLINE Result<T> read_single_pass(const std::string_view bytes) {
  using CleanT = std::remove_cvref_t<T>;
  constexpr std::size_t kMd = ::rfl::internal::max_depth_v<P>;
  constexpr std::size_t kEffMd = (kMd > 0U) ? kMd : 1024U;
  // Cap single-pass C++ recursion at 256 frames; deeper inputs fall back to
  // the iterative 2-pass Scanner (SIMP-401).
  constexpr std::size_t kStreamMaxDepth = (kEffMd < 256U) ? kEffMd : 256U;
  using CanonP = stream_canon_processors_t<P>;
  stream_detail::StreamState st;
  st.p = stream_detail::skip_rfc_ws(bytes.data(), bytes.data() + bytes.size());
  st.end = bytes.data() + bytes.size();
  st.max_depth = kStreamMaxDepth;
  st.reject_unknown = ::rfl::internal::no_extra_fields_v<P> ||
                      ::rfl::internal::no_duplicate_keys_v<P>;
  if (st.p >= st.end) [[unlikely]] {
    return error("empty");
  }
#if RFL_HAS_EXCEPTIONS
  try {
#endif
    alignas(CleanT) unsigned char buf[sizeof(CleanT)];
    auto* out = reinterpret_cast<CleanT*>(buf);
    if (!stream_detail::construct_from_stream<CleanT, CanonP>(st, out))
        [[unlikely]] {
      return error("fallback");
    }
    auto* live_out = std::launder(out);
    stream_detail::PlacementGuard<CleanT> out_guard{live_out};
    if (st.depth != 0U) [[unlikely]] {
      return error("depth");
    }
    st.p = stream_detail::skip_rfc_ws(st.p, st.end);
    if (st.p != st.end) [[unlikely]] {
      return error("trailing");
    }
    return Result<T>(std::move(*live_out));
#if RFL_HAS_EXCEPTIONS
  } catch (const std::bad_alloc&) {
    return error("oom");
  }
#endif
}

}  // namespace rfl::json::detail

#undef RFL_STREAM_HAS_SSE2
#endif
