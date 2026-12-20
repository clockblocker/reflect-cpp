#ifndef RFL_INTERNAL_NUMCONV_HPP_
#define RFL_INTERNAL_NUMCONV_HPP_

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>

#if defined(_MSC_VER) && \
    (defined(_M_X64) || defined(_M_AMD64) || defined(_M_ARM64))
#include <intrin.h>
#endif

#include "../common.hpp"
#include "always_inline.hpp"
#include "cold.hpp"

namespace rfl::internal::numconv {

// ============================================================================
// Shared constants & cold helpers (defined in src/rfl/numconv.cpp)
// ============================================================================

inline constexpr std::int32_t kPow10TableMinExp = -343;
inline constexpr std::int32_t kPow10TableMaxExp = 324;

/// 668-entry (10.4 KiB) normalized 128-bit floor(10^e * 2^s) table for
/// e in [-343, +324], shared between inline Schubfach double writing and
/// full-range Eisel-Lemire float/double parsing.
RFL_API extern const std::uint64_t kPow10SigTable[668 * 2];

/// Out-of-line exact Schubfach IEEE-754 double formatter (subnormals,
/// exact-midpoint tie-breaks). Caller guarantees `_buf` has >= 48 bytes.
RFL_API char* write_f64_schubfach_slow(char* _buf, std::uint64_t _raw) noexcept;

/// Out-of-line hot Schubfach IEEE-754 double formatter.
RFL_API char* write_f64_hot(char* _buf, double _v) noexcept;

/// Out-of-line cold helper for fixed-point dot_ofs <= 0 or >= 5 and scientific
/// notation, keeping inline `write_f64_raw` compact for hot scalar/pair loops.
RFL_API RFL_COLD char* write_f64_non_fixed14_cold(
    char* _buf, std::uint64_t _sig_dec, std::int32_t _dot_ofs) noexcept;

/// Out-of-line batch formatter for `[d0,d1]` coordinate pairs (`_vals` holds
/// `2 * _cnt` doubles `[d0, d1, d0, d1, ...]`). Hoists table pointers and
/// callee-saved registers across a chunk of pairs; returns nullptr on NaN/Inf.
RFL_API char* write_f64_pairs_chunk_hot(char* _buf, const double* _vals,
                                        std::size_t _cnt,
                                        bool _leading_comma) noexcept;

/// Cold exact decimal-to-double fallback (`std::from_chars` / Apple
/// `strtod_l`). Sets `*_out_of_range = true` (when non-null) if the valid
/// decimal token overflowed/underflowed or could not be parsed by the fallback.
RFL_API RFL_COLD const char* scan_double_from_chars(
    const char* _start, const char* _p, double& _out,
    bool* _out_of_range = nullptr) noexcept;

/// Out-of-line hot decimal-to-double scanner.
RFL_API const char* scan_f64_hot(const char* _p, const char* _end, double& _out,
                                 bool* _out_of_range = nullptr) noexcept;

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
  _hi = p11 + (p01 >> 32) + (mid >> 32);
  _lo = (mid << 32) | (p00 & 0xFFFFFFFFULL);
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
  std::uint64_t hi = 0;
  std::uint64_t lo = 0;
  umul128(_a, _b, hi, lo);
  const std::uint64_t sum = lo + _c;
  _hi = hi + (sum < lo ? 1ULL : 0ULL);
  _lo = sum;
#endif
}

// ============================================================================
// Digit tables & Branchless Forward Integer Formatting
// ============================================================================

inline constexpr char kDigits200[201] =
    "0001020304050607080910111213141516171819"
    "2021222324252627282930313233343536373839"
    "4041424344454647484950515253545556575859"
    "6061626364656667686970717273747576777879"
    "8081828384858687888990919293949596979899";

inline constexpr std::uint8_t kDecTrailingZeroTable[100] = {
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

/// Writes an unsigned integer in [0, 99999999] strictly forward (0 divisions,
/// branchless 1-vs-2 leading digit emission, compact 200-byte L1d table).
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

/// Always-inline branchless-forward unsigned 64-bit integer formatter (0
/// hardware divisions, 4-digit LUT stores, zero stack temp).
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
  // _v >= 10^16 -> hi is guaranteed in [1, 1844] (1..4 digits).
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

RFL_ALWAYS_INLINE char* write_i64_inline(char* _p,
                                         const std::int64_t _v) noexcept {
  std::uint64_t u;
  if (_v < 0) {
    *_p++ = '-';
    u = static_cast<std::uint64_t>(-(_v + 1)) + 1ULL;
  } else {
    u = static_cast<std::uint64_t>(_v);
  }
  return write_u64_inline(_p, u);
}

inline char* write_u64_fast(char* _p, const std::uint64_t _v) noexcept {
  return write_u64_inline(_p, _v);
}

inline char* write_i64_fast(char* _p, const std::int64_t _v) noexcept {
  return write_i64_inline(_p, _v);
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
// Inline Exact-Parity Schubfach IEEE-754 Double Writer
// Produces shortest exact round-trip representation with `.0` for exact integer
// doubles. Caller guarantees `_buf` has >= 40 bytes. Returns nullptr on
// NaN/Inf.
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

  // Fast bit-test exact integer double in [1, 2^53 - 1]. When exp_biased < 52
  // and the shifted fractional bits are non-zero, sig_raw != 0 is guaranteed.
  if (exp_biased < 52U) {
    if ((raw << (12U + exp_biased)) == 0ULL) [[unlikely]] {
      const std::uint64_t iv = sig_bin >> (52U - exp_biased);
      _buf = write_u64_fast(_buf, iv);
      std::memcpy(_buf, ".0", 2);
      return _buf + 2;
    }
  } else {
    if (exp_biased == 52U) [[unlikely]] {
      _buf = write_u64_fast(_buf, sig_bin);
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
    if (dot_ofs >= 1 && dot_ofs <= 4) [[likely]] {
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
      return write_f64_tail_digits_trim(_buf + 5 + (a > 0U), bb, cc, ddee,
                                        ffgghhii);
    }
  }
  return write_f64_non_fixed14_cold(_buf, sig_dec, dot_ofs);
}

// ============================================================================
// SWAR 8-Digit / 4-Digit Integer & Full-Range Eisel-Lemire Double Scanners
// ============================================================================

RFL_ALWAYS_INLINE std::uint32_t parse_8_digits_swar_vals(
    std::uint64_t _a) noexcept {
  _a = (_a * 10ULL + (_a >> 8)) & 0x00FF00FF00FF00FFULL;
  _a = (_a * 100ULL + (_a >> 16)) & 0x0000FFFF0000FFFFULL;
  return static_cast<std::uint32_t>((_a * 10000ULL + (_a >> 32)) &
                                    0xFFFFFFFFULL);
}

RFL_ALWAYS_INLINE bool is_8_digits_swar(const std::uint64_t _w) noexcept {
  const std::uint64_t a = _w ^ 0x3030303030303030ULL;
  return ((a | (a + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL) == 0ULL;
}

RFL_ALWAYS_INLINE std::uint32_t parse_8_digits_swar(std::uint64_t _w) noexcept {
  return parse_8_digits_swar_vals(_w ^ 0x3030303030303030ULL);
}

RFL_ALWAYS_INLINE std::uint32_t parse_4_digits_swar_vals(
    std::uint32_t _a) noexcept {
  _a = (_a * 10U + (_a >> 8)) & 0x00FF00FFU;
  return (_a * 100U + (_a >> 16)) & 0xFFFFU;
}

RFL_ALWAYS_INLINE bool is_4_digits_swar(const std::uint32_t _w) noexcept {
  const std::uint32_t a = _w ^ 0x30303030U;
  return ((a | (a + 0x06060606U)) & 0xF0F0F0F0U) == 0U;
}

RFL_ALWAYS_INLINE std::uint32_t parse_4_digits_swar(std::uint32_t _w) noexcept {
  return parse_4_digits_swar_vals(_w ^ 0x30303030U);
}

/// Unified SWAR signed/unsigned decimal integer scanner (strict RFC 8259
/// integer syntax: no leading zeros, rejects `.`/`e`/`E` float suffixes, exact
/// width overflow checking).
template <class IntT>
RFL_ALWAYS_INLINE const char* read_int_direct_inline(const char* p,
                                                     const char* const _end,
                                                     IntT& _out) noexcept {
  static_assert(std::is_integral_v<IntT> && !std::is_same_v<IntT, bool> &&
                sizeof(IntT) <= 8);
  if (p >= _end) [[unlikely]]
    return nullptr;

  bool neg = false;
  if constexpr (std::is_signed_v<IntT>) {
    if (*p == '-') {
      neg = true;
      ++p;
      if (p >= _end) [[unlikely]]
        return nullptr;
    }
  }

  const unsigned d0 =
      static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
  if (d0 > 9U) [[unlikely]]
    return nullptr;
  ++p;

  std::uint64_t uv = d0;
  if (d0 == 0U) {
    if (p < _end && static_cast<unsigned>(static_cast<unsigned char>(*p) -
                                          '0') <= 9U) [[unlikely]] {
      return nullptr;
    }
  } else {
    int n = 1;
    bool done_digits = false;
    if constexpr (std::endian::native == std::endian::little &&
                  sizeof(IntT) >= 4) {
      if (static_cast<std::size_t>(_end - p) >= 8U) [[likely]] {
        std::uint64_t w;
        std::memcpy(&w, p, 8);
        if (!is_8_digits_swar(w)) {
          // At least one byte in p[0..7] is non-digit -> <= 8 digits total
          // (never overflows int32/uint32/int64/uint64 and never reaches _end).
          for (;;) {
            const unsigned d =
                static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
            if (d > 9U) break;
            uv = uv * 10ULL + d;
            ++p;
          }
          done_digits = true;
        } else {
          uv = uv * 100000000ULL + parse_8_digits_swar(w);
          p += 8;
          n = 9;
          if constexpr (sizeof(IntT) >= 8) {
            if (static_cast<std::size_t>(_end - p) >= 8U) {
              std::memcpy(&w, p, 8);
              if (is_8_digits_swar(w)) {
                uv = uv * 100000000ULL + parse_8_digits_swar(w);
                p += 8;
                n = 17;
              }
            }
          }
        }
      }
    }
    if (!done_digits) {
      while (p < _end) {
        const unsigned d =
            static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
        if (d > 9U) break;
        if constexpr (sizeof(IntT) >= 8 && std::is_unsigned_v<IntT>) {
          if (n == 19) [[unlikely]] {
            if (uv > 1844674407370955161ULL ||
                (uv == 1844674407370955161ULL && d > 5U)) [[unlikely]] {
              return nullptr;
            }
            uv = uv * 10ULL + d;
            ++p;
            if (p < _end &&
                static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') <=
                    9U) [[unlikely]] {
              return nullptr;
            }
            break;
          }
        } else if constexpr (sizeof(IntT) >= 8 && std::is_signed_v<IntT>) {
          if (n == 18) [[unlikely]] {
            uv = uv * 10ULL + d;
            ++p;
            if (uv > (9223372036854775807ULL + static_cast<std::uint64_t>(neg)))
                [[unlikely]] {
              return nullptr;
            }
            if (p < _end &&
                static_cast<unsigned>(static_cast<unsigned char>(*p) - '0') <=
                    9U) [[unlikely]] {
              return nullptr;
            }
            break;
          }
        } else {
          if (n >= 10) [[unlikely]]
            return nullptr;
        }
        uv = uv * 10ULL + d;
        ++n;
        ++p;
      }
    }
  }

  if (p < _end && (*p == '.' || *p == 'e' || *p == 'E')) [[unlikely]] {
    return nullptr;
  }
  if constexpr (std::is_unsigned_v<IntT>) {
    if constexpr (sizeof(IntT) < 8) {
      if (uv > static_cast<std::uint64_t>(std::numeric_limits<IntT>::max()))
          [[unlikely]] {
        return nullptr;
      }
    }
    _out = static_cast<IntT>(uv);
  } else {
    const std::int64_t v = neg ? static_cast<std::int64_t>(0ULL - uv)
                               : static_cast<std::int64_t>(uv);
    if constexpr (sizeof(IntT) < 8) {
      if (v < static_cast<std::int64_t>(std::numeric_limits<IntT>::min()) ||
          v > static_cast<std::int64_t>(std::numeric_limits<IntT>::max()))
          [[unlikely]] {
        return nullptr;
      }
    }
    _out = static_cast<IntT>(v);
  }
  return p;
}

template <class IntT>
inline const char* read_int_direct(const char* p, const char* const _end,
                                   IntT& _out) noexcept {
  return read_int_direct_inline<IntT>(p, _end, _out);
}

/// Full-range [-342, +308] Eisel-Lemire decimal-to-double conversion.
RFL_ALWAYS_INLINE bool eisel_lemire_f64(std::uint64_t _mant,
                                        const std::int32_t _exp10,
                                        const bool _neg,
                                        double& _out) noexcept {
  if (_exp10 < -342 || _exp10 > 308 || _mant == 0ULL) return false;
  const int lz = std::countl_zero(_mant);
  _mant <<= lz;
  const std::size_t idx =
      static_cast<std::size_t>(_exp10 - kPow10TableMinExp) * 2U;
  const std::uint64_t p10_hi = kPow10SigTable[idx];
  const std::uint64_t p10_lo = kPow10SigTable[idx + 1];

  std::uint64_t hi = 0;
  std::uint64_t lo = 0;
  umul128(_mant, p10_hi, hi, lo);
  if ((hi & 0x1FFULL) == 0x1FFULL && (lo + _mant) < lo) [[unlikely]] {
    std::uint64_t hi2 = 0;
    std::uint64_t lo2 = 0;
    umul128(_mant, p10_lo, hi2, lo2);
    const std::uint64_t lo_sum = lo + hi2;
    if (lo_sum < lo) ++hi;
    lo = lo_sum;
    if ((hi & 0x1FFULL) == 0x1FFULL && (lo + 1ULL) == 0ULL &&
        (lo2 + _mant) < _mant) {
      return false;
    }
  }
  const std::uint64_t upperbit = hi >> 63;
  std::uint64_t mantissa = hi >> (upperbit + 9);
  std::int32_t power2 = ((217706 * _exp10) >> 16) + 63 + 1023 - lz +
                        static_cast<std::int32_t>(upperbit);
  if (power2 <= 0) return false;
  if (((hi & ((std::uint64_t{1} << (upperbit + 9)) - 1ULL)) == 0ULL) &&
      (lo == 0ULL) && ((mantissa & 3ULL) == 1ULL)) [[unlikely]] {
    return false;
  }
  mantissa += mantissa & 1ULL;
  mantissa >>= 1;
  if (mantissa >= (std::uint64_t{1} << 53)) [[unlikely]] {
    mantissa = std::uint64_t{1} << 52;
    ++power2;
  }
  if (power2 >= 2047) return false;
  const std::uint64_t bits = (static_cast<std::uint64_t>(_neg) << 63) |
                             (static_cast<std::uint64_t>(power2) << 52) |
                             (mantissa & ((std::uint64_t{1} << 52) - 1ULL));
  _out = std::bit_cast<double>(bits);
  return true;
}

/// Fast RFC 8259 decimal-to-double scanner with SWAR 8-digit fraction parsing
/// and full-range Eisel-Lemire (exact `scan_double_from_chars` fallback on
/// ties/subnormals/range boundaries).
RFL_ALWAYS_INLINE const char* scan_f64_fast(
    const char* p, const char* const _end, double& _out,
    bool* _out_of_range = nullptr) noexcept {
  const char* const start = p;
  if (p >= _end) [[unlikely]]
    return nullptr;
  bool neg = false;
  if (*p == '-') {
    neg = true;
    ++p;
    if (p >= _end) [[unlikely]]
      return nullptr;
  }
  const unsigned d0 =
      static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
  if (d0 > 9U) [[unlikely]]
    return nullptr;
  ++p;

  std::uint64_t mant = d0;
  int sig_digits = (d0 != 0U) ? 1 : 0;
  std::int32_t exp10 = 0;
  bool truncated = false;

  if (d0 == 0U) {
    if (p < _end && static_cast<unsigned>(static_cast<unsigned char>(*p) -
                                          '0') <= 9U) [[unlikely]] {
      return nullptr;
    }
  } else {
    while (p < _end) {
      const unsigned d =
          static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
      if (d > 9U) break;
      if (sig_digits < 19) [[likely]] {
        mant = mant * 10ULL + d;
        ++sig_digits;
      } else {
        ++exp10;
        if (d != 0U) truncated = true;
      }
      ++p;
    }
  }

  if (p < _end && *p == '.') {
    ++p;
    if (p >= _end || static_cast<unsigned>(static_cast<unsigned char>(*p) -
                                           '0') > 9U) [[unlikely]] {
      return nullptr;
    }
    if (sig_digits == 0) {
      while (p < _end && *p == '0') {
        --exp10;
        ++p;
      }
    }
    bool frac_done = false;
    if constexpr (std::endian::native == std::endian::little) {
      if (sig_digits <= 11 && static_cast<std::size_t>(_end - p) >= 8U) {
        std::uint64_t w;
        std::memcpy(&w, p, 8);
        const std::uint64_t a = w ^ 0x3030303030303030ULL;
        const std::uint64_t nd =
            (a | (a + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL;
        if (nd == 0ULL) {
          mant = mant * 100000000ULL + parse_8_digits_swar_vals(a);
          sig_digits += 8;
          exp10 -= 8;
          p += 8;
          if (static_cast<std::size_t>(_end - p) >= 8U) [[likely]] {
            std::memcpy(&w, p, 8);
            const std::uint64_t a2 = w ^ 0x3030303030303030ULL;
            const std::uint64_t nd2 =
                (a2 | (a2 + 0x0606060606060606ULL)) & 0xF0F0F0F0F0F0F0F0ULL;
            if (nd2 == 0ULL) [[unlikely]] {
              if (sig_digits <= 11) {
                mant = mant * 100000000ULL + parse_8_digits_swar_vals(a2);
                sig_digits += 8;
                exp10 -= 8;
                p += 8;
              }
            } else {
              if ((nd2 & 0xFFFFFFFFULL) == 0ULL && sig_digits <= 15) [[likely]] {
                mant = mant * 10000ULL +
                       parse_4_digits_swar_vals(static_cast<std::uint32_t>(a2));
                sig_digits += 4;
                exp10 -= 4;
                p += 4;
                std::uint32_t rem4 = static_cast<std::uint32_t>(a2 >> 32);
                std::uint32_t nd_hi = static_cast<std::uint32_t>(nd2 >> 32);
                if (sig_digits <= 16) [[likely]] {
                  if ((nd_hi & 0xFFU) == 0U) {
                    mant = mant * 10ULL + (rem4 & 0xFFU);
                    ++sig_digits;
                    --exp10;
                    ++p;
                    if ((nd_hi & 0xFF00U) == 0U) {
                      mant = mant * 10ULL + ((rem4 >> 8) & 0xFFU);
                      ++sig_digits;
                      --exp10;
                      ++p;
                      if ((nd_hi & 0xFF0000U) == 0U) {
                        mant = mant * 10ULL + ((rem4 >> 16) & 0xFFU);
                        ++sig_digits;
                        --exp10;
                        ++p;
                      }
                    }
                  }
                  frac_done = true;
                }
              }
            }
          }
        } else {
          std::uint32_t rem4 = static_cast<std::uint32_t>(a);
          std::uint32_t nd4 = static_cast<std::uint32_t>(nd);
          if (nd4 == 0U) {
            mant = mant * 10000ULL + parse_4_digits_swar_vals(rem4);
            sig_digits += 4;
            exp10 -= 4;
            p += 4;
            rem4 = static_cast<std::uint32_t>(a >> 32);
            nd4 = static_cast<std::uint32_t>(nd >> 32);
          }
          if ((nd4 & 0xFFU) == 0U) {
            mant = mant * 10ULL + (rem4 & 0xFFU);
            ++sig_digits;
            --exp10;
            ++p;
            if ((nd4 & 0xFF00U) == 0U) {
              mant = mant * 10ULL + ((rem4 >> 8) & 0xFFU);
              ++sig_digits;
              --exp10;
              ++p;
              if ((nd4 & 0xFF0000U) == 0U) {
                mant = mant * 10ULL + ((rem4 >> 16) & 0xFFU);
                ++sig_digits;
                --exp10;
                ++p;
              }
            }
          }
          frac_done = true;
        }
      } else if (sig_digits <= 15 && static_cast<std::size_t>(_end - p) >= 4U) {
        std::uint32_t w4;
        std::memcpy(&w4, p, 4);
        if (is_4_digits_swar(w4)) {
          mant = mant * 10000ULL + parse_4_digits_swar(w4);
          sig_digits += 4;
          exp10 -= 4;
          p += 4;
        }
      }
    }
    if (!frac_done) {
      while (p < _end) {
        const unsigned d =
            static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
        if (d > 9U) break;
        if (sig_digits < 19) [[likely]] {
          mant = mant * 10ULL + d;
          if (mant != 0ULL) ++sig_digits;
          --exp10;
        } else {
          if (d != 0U) truncated = true;
        }
        ++p;
      }
    }
  }

  if (p < _end && (*p == 'e' || *p == 'E')) {
    ++p;
    bool eneg = false;
    if (p < _end && (*p == '-' || *p == '+')) {
      eneg = (*p == '-');
      ++p;
    }
    if (p >= _end || static_cast<unsigned>(static_cast<unsigned char>(*p) -
                                           '0') > 9U) [[unlikely]] {
      return nullptr;
    }
    std::int32_t ev = 0;
    while (p < _end) {
      const unsigned d =
          static_cast<unsigned>(static_cast<unsigned char>(*p) - '0');
      if (d > 9U) break;
      if (ev < 100000) {
        ev = ev * 10 + static_cast<std::int32_t>(d);
      } else {
        truncated = true;
      }
      ++p;
    }
    exp10 += eneg ? -ev : ev;
  }

  if (mant == 0ULL) {
    _out = neg ? -0.0 : 0.0;
    return p;
  }

  if (!truncated) [[likely]] {
    static constexpr double kPow10F64[23] = {
        1e0,  1e1,  1e2,  1e3,  1e4,  1e5,  1e6,  1e7,  1e8,  1e9,  1e10, 1e11,
        1e12, 1e13, 1e14, 1e15, 1e16, 1e17, 1e18, 1e19, 1e20, 1e21, 1e22};
    if (mant <= 9007199254740991ULL && exp10 >= -22 && exp10 <= 22) {
      double v = static_cast<double>(mant);
      if (exp10 < 0)
        v /= kPow10F64[-exp10];
      else if (exp10 > 0)
        v *= kPow10F64[exp10];
      _out = neg ? -v : v;
      return p;
    }
    double v = 0.0;
    if (eisel_lemire_f64(mant, exp10, neg, v)) [[likely]] {
      _out = v;
      return p;
    }
  }
  return scan_double_from_chars(start, p, _out, _out_of_range);
}

}  // namespace rfl::internal::numconv

#endif
