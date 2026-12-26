#ifndef RFL_JSON_SRC_NUMCONV_INTERNAL_HPP_
#define RFL_JSON_SRC_NUMCONV_INTERNAL_HPP_

// Isolated native floating-point formatting (Schubfach) and portable
// locale-independent floating-point parsing for rfl::json.
//
// Algorithm citations, provenance & attribution (see THIRD_PARTY_NOTICES.md):
// - Schubfach IEEE-754 double-to-decimal shortest round-trip algorithm:
//   Raffaello Giulietti, "The Schubfach way to render doubles" (2020/2022),
//   https://github.com/c4f7fcce9cb06515/Schubfach.
// - `yy_double` Schubfach formulation and precomputed power-of-10 /
//   trailing-zero tables (`kPow10SigTable`, `kDecTrailingZeroTable`):
//   adapted from yyjson 0.12.0 (Copyright (c) 2020 YaoYuan <ibireme@gmail.com>,
//   MIT License, https://github.com/ibireme/yyjson).
// - Digit-pair LUT (`kDigits200`) and division-by-invariant-multiplication
//   helpers: Andrei Alexandrescu, "Three Optimization Tips for C++" (2013);
//   Torbjorn Granlund & Peter L. Montgomery, "Division by Invariant Integers
//   using Multiplication", PLDI 1994, DOI 10.1145/178243.178249.

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>

#if defined(_MSC_VER) && \
    (defined(_M_X64) || defined(_M_AMD64) || defined(_M_ARM64))
#include <intrin.h>
#endif

#include "rfl/internal/always_inline.hpp"
#include "rfl/internal/cold.hpp"

namespace rfl::json::internal::numconv {

// ============================================================================
// Shared constants & internal out-of-line entry points (defined in numconv.cpp)
// ============================================================================

inline constexpr std::int32_t kPow10TableMinExp = -292;

/// 617-entry (9.6 KiB) normalized 128-bit floor(10^e * 2^s) table for
/// e in [-292, +324], covering all finite IEEE-754 binary64 exponents
/// [-1074, 971], derived verbatim from yyjson 0.12.0 (MIT License).
extern const std::uint64_t kPow10SigTable[617 * 2];

/// Out-of-line exact Schubfach IEEE-754 double formatter (subnormals,
/// irregular powers of two, and exact-midpoint tie-breaks).
/// Caller guarantees `_buf` has >= 48 bytes.
char* write_f64_schubfach_slow(char* _buf, std::uint64_t _raw) noexcept;

/// Out-of-line non-cold helper for fixed-point dot_ofs >= 5 (e.g. >= 10000.0),
/// big-endian fixed-point fallback, and scientific notation, keeping inline
/// `write_f64_raw` compact without routing common large floats into `.text.unlikely`.
char* write_f64_non_fixed14(char* _buf, std::uint64_t _sig_dec,
                            std::int32_t _dot_ofs) noexcept;

/// Result status for portable finite decimal-to-floating-point parsing.
enum class ParseFpStatus : std::uint8_t {
  ok = 0,
  invalid = 1,
  out_of_range = 2,
};

/// Locale-independent finite JSON decimal-to-double parser for tokens whose
/// lexical grammar was validated by Scanner or yyjson.
ParseFpStatus parse_double(std::string_view _bytes, double& _out) noexcept;

/// Locale-independent finite JSON decimal-to-float parser (direct binary32
/// conversion without intermediate `double` rounding).
ParseFpStatus parse_float(std::string_view _bytes, float& _out) noexcept;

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

RFL_ALWAYS_INLINE void umul128_add(const std::uint64_t _a,
                                   const std::uint64_t _b,
                                   const std::uint64_t _c, std::uint64_t& _hi,
                                   std::uint64_t& _lo) noexcept {
#if defined(__SIZEOF_INT128__)
  const UInt128 prod = static_cast<UInt128>(_a) * static_cast<UInt128>(_b) +
                       static_cast<UInt128>(_c);
  _hi = static_cast<std::uint64_t>(prod >> 64);
  _lo = static_cast<std::uint64_t>(prod);
#else
  std::uint64_t h = 0;
  std::uint64_t l = 0;
  umul128(_a, _b, h, l);
  const std::uint64_t sum = l + _c;
  _hi = h + (sum < l ? 1ULL : 0ULL);
  _lo = sum;
#endif
}

// ============================================================================
// Digit-pair tables & branchless integer digit emission for Schubfach
// ============================================================================

alignas(64) inline constexpr char kDigits200[200] = {
    '0', '0', '0', '1', '0', '2', '0', '3', '0', '4', '0', '5', '0', '6', '0',
    '7', '0', '8', '0', '9', '1', '0', '1', '1', '1', '2', '1', '3', '1', '4',
    '1', '5', '1', '6', '1', '7', '1', '8', '1', '9', '2', '0', '2', '1', '2',
    '2', '2', '3', '2', '4', '2', '5', '2', '6', '2', '7', '2', '8', '2', '9',
    '3', '0', '3', '1', '3', '2', '3', '3', '3', '4', '3', '5', '3', '6', '3',
    '7', '3', '8', '3', '9', '4', '0', '4', '1', '4', '2', '4', '3', '4', '4',
    '4', '5', '4', '6', '4', '7', '4', '8', '4', '9', '5', '0', '5', '1', '5',
    '2', '5', '3', '5', '4', '5', '5', '5', '6', '5', '7', '5', '8', '5', '9',
    '6', '0', '6', '1', '6', '2', '6', '3', '6', '4', '6', '5', '6', '6', '6',
    '7', '6', '8', '6', '9', '7', '0', '7', '1', '7', '2', '7', '3', '7', '4',
    '7', '5', '7', '6', '7', '7', '7', '8', '7', '9', '8', '0', '8', '1', '8',
    '2', '8', '3', '8', '4', '8', '5', '8', '6', '8', '7', '8', '8', '8', '9',
    '9', '0', '9', '1', '9', '2', '9', '3', '9', '4', '9', '5', '9', '6', '9',
    '7', '9', '8', '9', '9',
};

alignas(64) inline constexpr std::uint8_t kDecTrailingZeroTable[100] = {
    2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

RFL_ALWAYS_INLINE std::uint64_t div_1e8(const std::uint64_t _v) noexcept {
#if defined(__SIZEOF_INT128__)
  return static_cast<std::uint64_t>(
      (static_cast<UInt128>(_v) * 0xABCC77118461CEFDULL) >> 90);
#else
  return _v / 100000000ULL;
#endif
}

RFL_ALWAYS_INLINE void write_4_digits(char* _p,
                                      const std::uint32_t _v) noexcept {
  const std::uint32_t hi = (_v * 5243U) >> 19;  // _v / 100 for _v < 10000
  const std::uint32_t lo = _v - hi * 100U;
  std::memcpy(_p, kDigits200 + static_cast<std::size_t>(hi) * 2U, 2);
  std::memcpy(_p + 2, kDigits200 + static_cast<std::size_t>(lo) * 2U, 2);
}

RFL_ALWAYS_INLINE char* write_8_digits(char* _p,
                                       const std::uint32_t _v) noexcept {
  const std::uint32_t hi = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(_v) * 109951163ULL) >>
      40);  // _v / 10000 for _v < 10^8
  const std::uint32_t lo = _v - hi * 10000U;
  write_4_digits(_p, hi);
  write_4_digits(_p + 4, lo);
  return _p + 8;
}

RFL_ALWAYS_INLINE char* write_u32_under_1e8(char* _p,
                                            const std::uint32_t _v) noexcept {
  if (_v < 100U) {
    const std::size_t lz = _v < 10U;
    std::memcpy(_p, kDigits200 + ((static_cast<std::size_t>(_v) * 2U) | lz), 2);
    return _p + 2U - lz;
  }
  if (_v < 10000U) {
    const std::uint32_t hi = (_v * 5243U) >> 19;
    const std::size_t lz = _v < 1000U;
    std::memcpy(_p, kDigits200 + ((static_cast<std::size_t>(hi) * 2U) | lz), 2);
    std::memcpy(_p + 2U - lz, kDigits200 + (_v - hi * 100U) * 2U, 2);
    return _p + 4U - lz;
  }
  if (_v < 1000000U) {
    const std::uint32_t hi = static_cast<std::uint32_t>(
        (static_cast<std::uint64_t>(_v) * 429497ULL) >> 32);
    const std::size_t lz = _v < 100000U;
    std::memcpy(_p, kDigits200 + ((static_cast<std::size_t>(hi) * 2U) | lz), 2);
    write_4_digits(_p + 2U - lz, _v - hi * 10000U);
    return _p + 6U - lz;
  }
  const std::uint32_t aabb = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(_v) * 109951163ULL) >> 40);
  const std::uint32_t aa = (aabb * 5243U) >> 19;
  const std::size_t lz = _v < 10000000U;
  std::memcpy(_p, kDigits200 + ((static_cast<std::size_t>(aa) * 2U) | lz), 2);
  std::memcpy(_p + 2U - lz, kDigits200 + (aabb - aa * 100U) * 2U, 2);
  write_4_digits(_p + 4U - lz, _v - aabb * 10000U);
  return _p + 8U - lz;
}

RFL_ALWAYS_INLINE char* write_u64_inline(char* _p,
                                         const std::uint64_t _v) noexcept {
  if (_v < 100000000ULL) {
    return write_u32_under_1e8(_p, static_cast<std::uint32_t>(_v));
  }
  if (_v < 10000000000000000ULL) {
    const std::uint64_t hi_mid = div_1e8(_v);
    const std::uint32_t lo =
        static_cast<std::uint32_t>(_v - hi_mid * 100000000ULL);
    _p = write_u32_under_1e8(_p, static_cast<std::uint32_t>(hi_mid));
    return write_8_digits(_p, lo);
  }
  const std::uint64_t hi_mid = div_1e8(_v);
  const std::uint32_t lo =
      static_cast<std::uint32_t>(_v - hi_mid * 100000000ULL);
  const std::uint32_t hi = static_cast<std::uint32_t>(div_1e8(hi_mid));
  const std::uint32_t mid = static_cast<std::uint32_t>(
      hi_mid - static_cast<std::uint64_t>(hi) * 100000000ULL);
  if (hi < 100U) {
    const std::size_t lz = hi < 10U;
    std::memcpy(_p, kDigits200 + ((static_cast<std::size_t>(hi) * 2U) | lz), 2);
    _p += 2U - lz;
  } else {
    const std::uint32_t q = (hi * 5243U) >> 19;
    const std::size_t lz = hi < 1000U;
    std::memcpy(_p, kDigits200 + ((static_cast<std::size_t>(q) * 2U) | lz), 2);
    std::memcpy(_p + 2U - lz, kDigits200 + (hi - q * 100U) * 2U, 2);
    _p += 4U - lz;
  }
  _p = write_8_digits(_p, mid);
  return write_8_digits(_p, lo);
}

RFL_ALWAYS_INLINE std::uint16_t load_digits2(const std::uint32_t _v) noexcept {
  std::uint16_t u;
  std::memcpy(&u, kDigits200 + static_cast<std::size_t>(_v) * 2U, 2);
  return u;
}

/// Emits the trailing 4..12 digits (`ddee` and `ffgghhii`) of a 16/17-digit
/// significand using packed 32/64-bit stores and trims trailing zeros.
RFL_ALWAYS_INLINE char* write_f64_tail_digits_trim(
    char* const _tail, const std::uint32_t _bb, const std::uint32_t _cc,
    const std::uint32_t _ddee, const std::uint32_t _ffgghhii) noexcept {
  if (_ffgghhii != 0U) {
    const std::uint32_t dd = (_ddee * 5243U) >> 19;
    const std::uint32_t ee = _ddee - dd * 100U;
    const std::uint32_t ffgg = static_cast<std::uint32_t>(
        (static_cast<std::uint64_t>(_ffgghhii) * 109951163ULL) >> 40);
    const std::uint32_t hhii = _ffgghhii - ffgg * 10000U;
    const std::uint32_t ff = (ffgg * 5243U) >> 19;
    const std::uint32_t gg = ffgg - ff * 100U;
    if constexpr (std::endian::native == std::endian::little) {
      const std::uint64_t mid8 =
          static_cast<std::uint64_t>(load_digits2(dd)) |
          (static_cast<std::uint64_t>(load_digits2(ee)) << 16) |
          (static_cast<std::uint64_t>(load_digits2(ff)) << 32) |
          (static_cast<std::uint64_t>(load_digits2(gg)) << 48);
      std::memcpy(_tail, &mid8, 8);
    } else {
      std::memcpy(_tail + 0, kDigits200 + dd * 2U, 2);
      std::memcpy(_tail + 2, kDigits200 + ee * 2U, 2);
      std::memcpy(_tail + 4, kDigits200 + ff * 2U, 2);
      std::memcpy(_tail + 6, kDigits200 + gg * 2U, 2);
    }
    if (hhii != 0U) {
      const std::uint32_t hh = (hhii * 5243U) >> 19;
      const std::uint32_t ii = hhii - hh * 100U;
      if constexpr (std::endian::native == std::endian::little) {
        const std::uint32_t tail4 =
            static_cast<std::uint32_t>(load_digits2(hh)) |
            (static_cast<std::uint32_t>(load_digits2(ii)) << 16);
        std::memcpy(_tail + 8, &tail4, 4);
      } else {
        std::memcpy(_tail + 8, kDigits200 + hh * 2U, 2);
        std::memcpy(_tail + 10, kDigits200 + ii * 2U, 2);
      }
      const std::uint32_t tz1 = kDecTrailingZeroTable[hh];
      const std::uint32_t tz2 = kDecTrailingZeroTable[ii];
      const std::uint32_t tz = ii ? tz2 : (tz1 + 2U);
      return _tail + 12 - tz;
    }
    const std::uint32_t tz1 = kDecTrailingZeroTable[ff];
    const std::uint32_t tz2 = kDecTrailingZeroTable[gg];
    const std::uint32_t tz = gg ? tz2 : (tz1 + 2U);
    return _tail + 8 - tz;
  }
  if (_ddee != 0U) {
    const std::uint32_t dd = (_ddee * 5243U) >> 19;
    const std::uint32_t ee = _ddee - dd * 100U;
    if constexpr (std::endian::native == std::endian::little) {
      const std::uint32_t mid4 =
          static_cast<std::uint32_t>(load_digits2(dd)) |
          (static_cast<std::uint32_t>(load_digits2(ee)) << 16);
      std::memcpy(_tail, &mid4, 4);
    } else {
      std::memcpy(_tail + 0, kDigits200 + dd * 2U, 2);
      std::memcpy(_tail + 2, kDigits200 + ee * 2U, 2);
    }
    const std::uint32_t tz1 = kDecTrailingZeroTable[dd];
    const std::uint32_t tz2 = kDecTrailingZeroTable[ee];
    const std::uint32_t tz = ee ? tz2 : (tz1 + 2U);
    return _tail + 4 - tz;
  }
  const std::uint32_t tz1 = kDecTrailingZeroTable[_bb];
  const std::uint32_t tz2 = kDecTrailingZeroTable[_cc];
  const std::uint32_t tz = _cc ? tz2 : (tz1 + tz2);
  return _tail - tz;
}

/// Writes 16- or 17-digit significand `_val` (`10^15 <= _val < 10^17`) and
/// trims trailing zeros without hardware divisions.
RFL_ALWAYS_INLINE char* write_u64_len_16_to_17_trim(const std::uint64_t _val,
                                                    char* _buf) noexcept {
  const std::uint32_t abbccddee = static_cast<std::uint32_t>(div_1e8(_val));
  const std::uint32_t ffgghhii = static_cast<std::uint32_t>(
      _val - static_cast<std::uint64_t>(abbccddee) * 100000000ULL);
  const std::uint32_t abbcc = abbccddee / 10000U;
  const std::uint32_t ddee = abbccddee - abbcc * 10000U;
  const std::uint32_t abb = static_cast<std::uint32_t>(
      (static_cast<std::uint64_t>(abbcc) * 167773ULL) >> 24);
  const std::uint32_t a = (abb * 41U) >> 12;
  const std::uint32_t bb = abb - a * 100U;
  const std::uint32_t cc = abbcc - abb * 100U;
  _buf[0] = static_cast<char>(a + '0');
  _buf += (a > 0U);
  if constexpr (std::endian::native == std::endian::little) {
    const std::uint32_t head4 =
        static_cast<std::uint32_t>(load_digits2(bb)) |
        (static_cast<std::uint32_t>(load_digits2(cc)) << 16);
    std::memcpy(_buf, &head4, 4);
  } else {
    std::memcpy(_buf + 0, kDigits200 + bb * 2U, 2);
    std::memcpy(_buf + 2, kDigits200 + cc * 2U, 2);
  }
  return write_f64_tail_digits_trim(_buf + 4, bb, cc, ddee, ffgghhii);
}

RFL_ALWAYS_INLINE char* write_f64_exp_inline(std::int32_t _exp,
                                             char* _buf) noexcept {
  std::memcpy(_buf, "e-", 2);
  _buf += 2 - (_exp >= 0 ? 1 : 0);
  if (_exp < 0) _exp = -_exp;
  if (_exp < 100) {
    const std::size_t lz = _exp < 10;
    std::memcpy(_buf, kDigits200 + ((static_cast<std::size_t>(_exp) * 2U) | lz),
                2);
    return _buf + 2U - lz;
  }
  const std::uint32_t hi = (static_cast<std::uint32_t>(_exp) * 656U) >> 16;
  const std::uint32_t lo = static_cast<std::uint32_t>(_exp) - hi * 100U;
  _buf[0] = static_cast<char>('0' + hi);
  std::memcpy(_buf + 1, kDigits200 + lo * 2U, 2);
  return _buf + 3;
}

// ============================================================================
// Inline Exact-Parity Schubfach IEEE-754 Double Writer (`yy_double` variant
// derived from yyjson 0.12.0, MIT; Raffaello Giulietti, Schubfach 2020/2022)
//
// Produces the shortest decimal representation that round-trips to the exact
// IEEE-754 binary64 value, emitting `.0` for exact integer doubles and using
// fixed notation for decimal point offsets in (-6, 21] (i.e. [1e-6, 1e21)).
// Caller guarantees `_buf` has >= 48 bytes. Returns nullptr on NaN/Inf.
// ============================================================================

RFL_ALWAYS_INLINE char* write_f64_raw(char* _buf, const double _v) noexcept {
  const std::uint64_t raw = std::bit_cast<std::uint64_t>(_v);
  constexpr std::uint64_t kSigMask = (std::uint64_t{1} << 52) - 1ULL;
  const std::uint32_t exp_raw =
      static_cast<std::uint32_t>((raw >> 52) & 0x7FFU);
  if (exp_raw == 0x7FFU) [[unlikely]] {
    return nullptr;
  }
  const bool sign = (raw >> 63) != 0ULL;
  _buf[0] = '-';
  _buf += sign;

  if ((raw << 1) == 0ULL) {
    std::memcpy(_buf, "0.0", 4);
    return _buf + 3;
  }
  const std::uint64_t sig_raw = raw & kSigMask;
  if (exp_raw == 0U) [[unlikely]] {
    return write_f64_schubfach_slow(_buf - sign, raw);
  }

  const std::uint64_t sig_bin = sig_raw | (std::uint64_t{1} << 52);
  const std::uint32_t exp_biased = exp_raw - 1023U;

  // Fast bit-test exact integer double in [1, 2^53 - 1].
  if (exp_biased < 52U) {
    if ((raw << (12U + exp_biased)) == 0ULL) {
      const std::uint64_t iv = sig_bin >> (52U - exp_biased);
      _buf = write_u64_inline(_buf, iv);
      std::memcpy(_buf, ".0", 2);
      return _buf + 2;
    }
  } else {
    if (exp_biased == 52U) [[unlikely]] {
      _buf = write_u64_inline(_buf, sig_bin);
      std::memcpy(_buf, ".0", 2);
      return _buf + 2;
    }
    if (sig_raw == 0ULL) [[unlikely]] {
      return write_f64_schubfach_slow(_buf - sign, raw);
    }
  }

  const std::int32_t exp_bin = static_cast<std::int32_t>(exp_raw) - 1023 - 52;

  const std::int32_t k = (exp_bin * 315653) >> 20;
  const std::int32_t h = exp_bin + ((-k * 217707) >> 16);
  const std::size_t idx =
      static_cast<std::size_t>((-k) - kPow10TableMinExp) * 2U;
  const std::uint64_t p10_hi = kPow10SigTable[idx];
  const std::uint64_t p10_lo = kPow10SigTable[idx + 1];

  const std::uint64_t cb = sig_bin << (h + 1);
  std::uint64_t s_hi = 0;
  std::uint64_t s_lo = 0;
  umul128(cb, p10_lo, s_hi, s_lo);
  umul128_add(cb, p10_hi, s_hi, s_hi, s_lo);

  const std::uint64_t mod = s_hi % 10ULL;
  const std::uint64_t dec = s_hi - mod;
  const std::uint64_t c = (mod << 60) | (s_lo >> 4);
  const std::uint64_t half_ulp = p10_hi >> (4 - h);

  const bool w1_inside = (s_lo >= (std::uint64_t{1} << 63));
  const bool u0_inside = (half_ulp >= c);
  constexpr std::uint64_t kT0 = std::uint64_t{10} << 60;
  const std::uint64_t t1 = c + half_ulp;
  const bool w0_inside = (t1 >= kT0);

  if ((s_lo == (std::uint64_t{1} << 63)) | (half_ulp == c) |
      ((kT0 - t1) <= 1ULL)) [[unlikely]] {
    return write_f64_schubfach_slow(_buf - sign, raw);
  }

  const bool trim = (u0_inside | w0_inside);
  const std::uint64_t sig_dec =
      dec +
      (trim ? (w0_inside ? 10ULL : 0ULL) : (mod + (w1_inside ? 1ULL : 0ULL)));
  const std::int32_t sig_len = 16 + (sig_dec >= 10000000000000000ULL ? 1 : 0);
  const std::int32_t dot_ofs = sig_len + k;

  if constexpr (std::endian::native == std::endian::little) {
    if (dot_ofs > -6 && dot_ofs <= 4) [[likely]] {
      const std::uint32_t abbccddee =
          static_cast<std::uint32_t>(div_1e8(sig_dec));
      const std::uint32_t ffgghhii = static_cast<std::uint32_t>(
          sig_dec - static_cast<std::uint64_t>(abbccddee) * 100000000ULL);
      const std::uint32_t abbcc = abbccddee / 10000U;
      const std::uint32_t ddee = abbccddee - abbcc * 10000U;
      const std::uint32_t abb = static_cast<std::uint32_t>(
          (static_cast<std::uint64_t>(abbcc) * 167773ULL) >> 24);
      const std::uint32_t a = (abb * 41U) >> 12;
      const std::uint32_t bb = abb - a * 100U;
      const std::uint32_t cc = abbcc - abb * 100U;
      char* tail = nullptr;
      if (dot_ofs >= 1) {
        std::uint64_t head =
            static_cast<std::uint64_t>(load_digits2(bb)) |
            (static_cast<std::uint64_t>(load_digits2(cc)) << 16);
        if (a > 0U) {
          head = (head << 8) | static_cast<std::uint64_t>('0' + a);
        }
        const unsigned shift = static_cast<unsigned>(dot_ofs) * 8U;
        const std::uint64_t lo_mask = (std::uint64_t{1} << shift) - 1ULL;
        const std::uint64_t with_dot =
            (head & lo_mask) | (std::uint64_t{'.'} << shift) |
            ((head & ~lo_mask) << 8);
        std::memcpy(_buf, &with_dot, 8);
        tail = _buf + 5 + (a > 0U);
      } else {
        std::memcpy(_buf, "0.000000", 8);
        char* p = _buf + (2 - dot_ofs);
        p[0] = static_cast<char>('0' + a);
        p += (a > 0U);
        const std::uint32_t head4 =
            static_cast<std::uint32_t>(load_digits2(bb)) |
            (static_cast<std::uint32_t>(load_digits2(cc)) << 16);
        std::memcpy(p, &head4, 4);
        tail = p + 4;
      }
      return write_f64_tail_digits_trim(tail, bb, cc, ddee, ffgghhii);
    }
  }
  return write_f64_non_fixed14(_buf, sig_dec, dot_ofs);
}

}  // namespace rfl::json::internal::numconv

#endif
