#ifndef RFL_JSON_INTERNAL_NUMCONV_HPP_
#define RFL_JSON_INTERNAL_NUMCONV_HPP_

// Isolated native decimal-to-floating-point fast-path primitives for rfl::json.
//
// Algorithm citations, provenance & attribution (see THIRD_PARTY_NOTICES.md):
// - Full-range Eisel-Lemire decimal-to-binary64 / binary32 conversion:
//   Daniel Lemire, "Number Parsing at a Gigabyte per Second", Software:
//   Practice and Experience 51(8), 2021, DOI 10.1002/spe.2984, arXiv:2101.11408.
// - Clinger single-rounding fast path:
//   William D. Clinger, "How to Read Floating Point Numbers Accurately",
//   PLDI 1990, DOI 10.1145/93542.93557.
// - Precomputed 128-bit normalized power-of-10 significand table
//   (`kPow10SigTable`, e in [-343, +324]): shared with Schubfach double
//   formatting (`src/rfl/json/numconv.cpp`), extending the yyjson 0.12.0
//   table (MIT License, Copyright (c) 2020 YaoYuan <ibireme@gmail.com>).

#include <bit>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

#if defined(_MSC_VER) && \
    (defined(_M_X64) || defined(_M_AMD64) || defined(_M_ARM64))
#include <intrin.h>
#endif

#include "../../common.hpp"
#include "../../internal/always_inline.hpp"

namespace rfl::json::internal::numconv {

inline constexpr std::int32_t kPow10TableMinExp = -343;
inline constexpr std::int32_t kPow10TableMaxExp = 324;

/// 668-entry (10.4 KiB) normalized 128-bit floor(10^e * 2^s) table for
/// e in [-343, +324], shared between Schubfach double writing and full-range
/// Eisel-Lemire decimal-to-float/double parsing (defined in numconv.cpp).
RFL_API extern const std::uint64_t kPow10SigTable[668 * 2];

#if defined(FLT_EVAL_METHOD) && (FLT_EVAL_METHOD == 0) && \
    !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_WIN32) && \
    !defined(__CYGWIN__)
[[gnu::visibility("hidden")]]
#endif
inline constexpr float kPow10F[11] = {
    1e0f, 1e1f, 1e2f, 1e3f, 1e4f, 1e5f, 1e6f, 1e7f, 1e8f, 1e9f, 1e10f};
#if (defined(__GNUC__) || defined(__clang__)) && !defined(_WIN32) && \
    !defined(__CYGWIN__)
[[gnu::visibility("hidden")]]
#endif
inline constexpr double kPow10D[23] = {
    1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
    1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
#endif

// ============================================================================
// Portable 128-bit unsigned multiplication
// ============================================================================

#if defined(__SIZEOF_INT128__)
__extension__ using UInt128 = unsigned __int128;
#endif

RFL_ALWAYS_INLINE void umul128(const std::uint64_t _a, const std::uint64_t _b,
                               std::uint64_t& _hi,
                               std::uint64_t& _lo) noexcept {
#if defined(__SIZEOF_INT128__)
  const UInt128 prod = static_cast<UInt128>(_a) * static_cast<UInt128>(_b);
  _hi = static_cast<std::uint64_t>(prod >> 64);
  _lo = static_cast<std::uint64_t>(prod);
#elif defined(_MSC_VER) && (defined(_M_X64) || defined(_M_AMD64))
  _lo = _umul128(_a, _b, &_hi);
#elif defined(_MSC_VER) && defined(_M_ARM64)
  _lo = _a * _b;
  _hi = __umulh(_a, _b);
#else
  const std::uint64_t a_lo = _a & 0xFFFFFFFFULL;
  const std::uint64_t a_hi = _a >> 32;
  const std::uint64_t b_lo = _b & 0xFFFFFFFFULL;
  const std::uint64_t b_hi = _b >> 32;
  const std::uint64_t p00 = a_lo * b_lo;
  const std::uint64_t p01 = a_lo * b_hi;
  const std::uint64_t p10 = a_hi * b_lo;
  const std::uint64_t p11 = a_hi * b_hi;
  const std::uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFULL) + p10;
  _lo = (p00 & 0xFFFFFFFFULL) | (mid << 32);
  _hi = p11 + (p01 >> 32) + (mid >> 32);
#endif
}

template <class FloatT>
inline constexpr bool is_ieee754_bin_fp_v =
    (std::is_same_v<FloatT, float> && sizeof(float) == 4U &&
     std::numeric_limits<float>::is_iec559 &&
     std::numeric_limits<float>::digits == 24 &&
     std::numeric_limits<float>::max_exponent == 128) ||
    (std::is_same_v<FloatT, double> && sizeof(double) == 8U &&
     std::numeric_limits<double>::is_iec559 &&
     std::numeric_limits<double>::digits == 53 &&
     std::numeric_limits<double>::max_exponent == 1024);

#if defined(FLT_EVAL_METHOD) && (FLT_EVAL_METHOD == 0) && \
    !defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
/// Exact single-rounding Clinger fast path (under default FE_TONEAREST) for
/// untruncated decimal significands within exact significand and exact
/// power-of-10 bounds.
template <class FloatT>
RFL_ALWAYS_INLINE bool clinger_fp(const std::uint64_t _sig,
                                  const std::int32_t _exp10, const bool _neg,
                                  FloatT& _out) noexcept {
  static_assert(std::is_same_v<FloatT, float> ||
                std::is_same_v<FloatT, double>);
  constexpr std::uint64_t kMaxSig =
      std::is_same_v<FloatT, float> ? 16777215ULL : 9007199254740991ULL;
  constexpr std::int32_t kMaxExp = std::is_same_v<FloatT, float> ? 10 : 22;
  if (_sig > kMaxSig || _exp10 < -kMaxExp || _exp10 > kMaxExp) {
    return false;
  }
  FloatT val = static_cast<FloatT>(_sig);
  if constexpr (std::is_same_v<FloatT, float>) {
    if (_exp10 > 0) {
      val *= kPow10F[_exp10];
    } else if (_exp10 < 0) {
      val /= kPow10F[-_exp10];
    }
  } else {
    if (_exp10 > 0) {
      val *= kPow10D[_exp10];
    } else if (_exp10 < 0) {
      val /= kPow10D[-_exp10];
    }
  }
  _out = _neg ? -val : val;
  return true;
}
#endif

/// Direct full-range Eisel-Lemire decimal-to-binary32 / binary64 conversion
/// using pure integer arithmetic (zero intermediate binary64 rounding for
/// `float`; 0 ULP divergence for all non-ambiguous normal IEEE-754 results).
/// Returns false on subnormals, overflow boundaries, or exact halfway ties so
/// callers fall back to `std::from_chars` / C-locale `strtod_l`/`strtof_l`.
template <class FloatT>
RFL_ALWAYS_INLINE bool eisel_lemire_fp(std::uint64_t _mant,
                                       const std::int32_t _exp10,
                                       const bool _neg,
                                       FloatT& _out) noexcept {
  static_assert(std::is_same_v<FloatT, float> ||
                std::is_same_v<FloatT, double>);
#ifdef RFL_JSON_FORCE_STRTOD_FALLBACK
  (void)_mant;
  (void)_exp10;
  (void)_neg;
  (void)_out;
  return false;
#else
  if constexpr (!is_ieee754_bin_fp_v<FloatT>) {
    (void)_mant;
    (void)_exp10;
    (void)_neg;
    (void)_out;
    return false;
  } else {
    constexpr bool kIsF32 = std::is_same_v<FloatT, float>;
    constexpr std::int32_t kMinExp = kIsF32 ? -65 : -342;
    constexpr std::int32_t kMaxExp = kIsF32 ? 38 : 308;
    if (_mant == 0ULL || _exp10 < kMinExp || _exp10 > kMaxExp) {
      return false;
    }

    const int lz = std::countl_zero(_mant);
    _mant <<= static_cast<unsigned>(lz);

    const std::size_t idx =
        static_cast<std::size_t>(_exp10 - kPow10TableMinExp) * 2U;
    const std::uint64_t p10_hi = kPow10SigTable[idx];
    const std::uint64_t p10_lo = kPow10SigTable[idx + 1U];

    std::uint64_t hi = 0;
    std::uint64_t lo = 0;
    umul128(_mant, p10_hi, hi, lo);

    constexpr unsigned kTruncShift = kIsF32 ? 38U : 9U;
    constexpr std::uint64_t kAmbigMask =
        (std::uint64_t{1} << kTruncShift) - 1ULL;
    if ((hi & kAmbigMask) == kAmbigMask && (lo + _mant) < lo) [[unlikely]] {
      std::uint64_t hi2 = 0;
      std::uint64_t lo2 = 0;
      umul128(_mant, p10_lo, hi2, lo2);
      const std::uint64_t lo_sum = lo + hi2;
      if (lo_sum < lo) ++hi;
      lo = lo_sum;
      if ((hi & kAmbigMask) == kAmbigMask && (lo + 1ULL) == 0ULL &&
          (lo2 + _mant) < _mant) {
        return false;
      }
    }

    const std::uint64_t upperbit = hi >> 63;
    const unsigned shift = static_cast<unsigned>(upperbit) + kTruncShift;
    std::uint64_t mantissa = hi >> shift;

    constexpr std::int32_t kExpBias = kIsF32 ? 127 : 1023;
    std::int32_t power2 = ((217706 * _exp10) >> 16) + 63 + kExpBias -
                          static_cast<std::int32_t>(lz) +
                          static_cast<std::int32_t>(upperbit);
    if (power2 <= 0) return false;

    if (((hi & ((std::uint64_t{1} << shift) - 1ULL)) == 0ULL) &&
        (lo == 0ULL) && ((mantissa & 3ULL) == 1ULL)) [[unlikely]] {
      return false;
    }

    mantissa += mantissa & 1ULL;
    mantissa >>= 1;

    constexpr std::uint64_t kImplicitBit =
        std::uint64_t{1} << (kIsF32 ? 23U : 52U);
    constexpr std::int32_t kMaxBiasedExp = kIsF32 ? 255 : 2047;
    if (mantissa >= (kImplicitBit << 1)) [[unlikely]] {
      mantissa = kImplicitBit;
      ++power2;
    }
    if (power2 >= kMaxBiasedExp) return false;

    if constexpr (kIsF32) {
      const std::uint32_t bits =
          (static_cast<std::uint32_t>(_neg) << 31) |
          (static_cast<std::uint32_t>(power2) << 23) |
          static_cast<std::uint32_t>(mantissa & (kImplicitBit - 1ULL));
      _out = std::bit_cast<float>(bits);
    } else {
      const std::uint64_t bits =
          (static_cast<std::uint64_t>(_neg) << 63) |
          (static_cast<std::uint64_t>(power2) << 52) |
          (mantissa & (kImplicitBit - 1ULL));
      _out = std::bit_cast<double>(bits);
    }
    return true;
  }
#endif
}

/// Converts an exact untruncated decimal `(-1)^_neg * _sig * 10^_exp10` via
/// Clinger (short exact significands & dyadic fractions) then Eisel-Lemire
/// (full 19-digit significands and exponents).
template <class FloatT>
RFL_ALWAYS_INLINE bool convert_decimal_fp(const std::uint64_t _sig,
                                          const std::int32_t _exp10,
                                          const bool _neg,
                                          FloatT& _out) noexcept {
#ifdef RFL_JSON_FORCE_STRTOD_FALLBACK
  (void)_sig;
  (void)_exp10;
  (void)_neg;
  (void)_out;
  return false;
#else
  if constexpr (!is_ieee754_bin_fp_v<FloatT>) {
    (void)_sig;
    (void)_exp10;
    (void)_neg;
    (void)_out;
    return false;
  } else {
    if (_sig == 0ULL) [[unlikely]] {
      _out = _neg ? -FloatT{0} : FloatT{0};
      return true;
    }
#if defined(FLT_EVAL_METHOD) && (FLT_EVAL_METHOD == 0)
    if (clinger_fp(_sig, _exp10, _neg, _out)) {
      return true;
    }
#endif
    return eisel_lemire_fp(_sig, _exp10, _neg, _out);
  }
#endif
}

// ============================================================================
// SWAR 8-Digit & 4-Digit Decimal Parsers (Lemire, SPE 2021)
// ============================================================================

RFL_ALWAYS_INLINE bool is_8_digits_swar_vals(const std::uint64_t _a) noexcept {
  return ((_a | (_a + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL) == 0ULL;
}

RFL_ALWAYS_INLINE std::uint32_t parse_8_digits_swar_vals(
    std::uint64_t _a) noexcept {
  _a = (_a * 10ULL + (_a >> 8)) & 0x00FF00FF00FF00FFULL;
  _a = (_a * 100ULL + (_a >> 16)) & 0x0000FFFF0000FFFFULL;
  return static_cast<std::uint32_t>((_a * 10000ULL + (_a >> 32)) &
                                    0xFFFFFFFFULL);
}

RFL_ALWAYS_INLINE bool is_4_digits_swar_vals(const std::uint32_t _a) noexcept {
  return ((_a | (_a + 0x06060606U)) & 0xF0F0F0F0U) == 0U;
}

RFL_ALWAYS_INLINE std::uint32_t parse_4_digits_swar_vals(
    std::uint32_t _a) noexcept {
  _a = (_a * 10U + (_a >> 8)) & 0x00FF00FFU;
  return (_a * 100U + (_a >> 16)) & 0xFFFFU;
}

/// Exact single-pass IEEE-754 fast parser (Clinger + Eisel-Lemire) for finite
/// decimal JSON tokens with <= 19 bytes after optional `-` (which can hold at
/// most 19 decimal digits, so `sig` never overflows `uint64_t` and never
/// truncates). Returns false for longer tokens, subnormals, exact halfway
/// ties, overflow/underflow, or non-finite literals so the caller falls back
/// to `numconv::parse_double` / `parse_float` with 0 ULP divergence.
template <class FloatT>
inline bool try_parse_fp_fast(const std::string_view _bytes,
                              FloatT& _out) noexcept {
#if defined(RFL_JSON_FORCE_STRTOD_FALLBACK)
  (void)_bytes;
  (void)_out;
  return false;
#else
  static_assert(std::is_same_v<FloatT, float> ||
                std::is_same_v<FloatT, double>);
  if constexpr (!is_ieee754_bin_fp_v<FloatT>) {
    (void)_bytes;
    (void)_out;
    return false;
  } else {
    const char* p = _bytes.data();
    const char* const end = p + _bytes.size();
    if (p == end) return false;
    const bool neg = (*p == '-');
    if (neg) {
      ++p;
      if (p == end) return false;
    }
    if (static_cast<std::size_t>(end - p) > 19U) [[unlikely]] {
      return false;
    }

    const unsigned d0 = static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                        static_cast<unsigned>('0');
    if (d0 > 9U) [[unlikely]] {
      return false;
    }
    ++p;
    std::uint64_t sig = d0;
    if (d0 == 0U) {
      if (p < end && static_cast<unsigned>(static_cast<unsigned char>(*p)) -
                             static_cast<unsigned>('0') <=
                         9U) [[unlikely]] {
        return false;
      }
    } else {
      while (p < end) {
        const unsigned d =
            static_cast<unsigned>(static_cast<unsigned char>(*p)) -
            static_cast<unsigned>('0');
        if (d > 9U) break;
        sig = sig * 10ULL + d;
        ++p;
      }
    }

    std::int32_t exp10 = 0;
    if (p < end && *p == '.') {
      ++p;
      const char* const frac_start = p;
      if constexpr (std::endian::native == std::endian::little) {
        while (static_cast<std::size_t>(end - p) >= 8U) {
          std::uint64_t w = 0;
          std::memcpy(&w, p, 8U);
          const std::uint64_t a = w ^ 0x3030303030303030ULL;
          if (!is_8_digits_swar_vals(a)) break;
          sig = sig * 100000000ULL + parse_8_digits_swar_vals(a);
          p += 8;
        }
        if (static_cast<std::size_t>(end - p) >= 4U) {
          std::uint32_t w4 = 0;
          std::memcpy(&w4, p, 4U);
          const std::uint32_t a4 = w4 ^ 0x30303030U;
          if (is_4_digits_swar_vals(a4)) {
            sig = sig * 10000ULL + parse_4_digits_swar_vals(a4);
            p += 4;
          }
        }
      }
      while (p < end) {
        const unsigned d =
            static_cast<unsigned>(static_cast<unsigned char>(*p)) -
            static_cast<unsigned>('0');
        if (d > 9U) break;
        sig = sig * 10ULL + d;
        ++p;
      }
      if (p == frac_start) [[unlikely]] {
        return false;
      }
      exp10 = -static_cast<std::int32_t>(p - frac_start);
    }

    if (p < end) [[unlikely]] {
      if (*p != 'e' && *p != 'E') return false;
      ++p;
      if (p == end) return false;
      bool exp_neg = false;
      if (*p == '-') {
        exp_neg = true;
        ++p;
      } else if (*p == '+') {
        ++p;
      }
      const char* const exp_start = p;
      std::int32_t parsed_exp = 0;
      while (p < end) {
        const unsigned d =
            static_cast<unsigned>(static_cast<unsigned char>(*p)) -
            static_cast<unsigned>('0');
        if (d > 9U) break;
        if (parsed_exp < 100000) {
          parsed_exp = parsed_exp * 10 + static_cast<std::int32_t>(d);
        }
        ++p;
      }
      if (p == exp_start || p != end || parsed_exp >= 100000) return false;
      exp10 += exp_neg ? -parsed_exp : parsed_exp;
    }

    return convert_decimal_fp(sig, exp10, neg, _out);
  }
#endif
}

}  // namespace rfl::json::internal::numconv

#endif
