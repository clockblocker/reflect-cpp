#ifndef RFL_PARSING_DETAIL_CHECKED_SCALE_HPP_
#define RFL_PARSING_DETAIL_CHECKED_SCALE_HPP_

#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <type_traits>

namespace rfl::parsing::detail {

struct U128 {
  std::uint64_t hi;
  std::uint64_t lo;
};

struct DivMod128 {
  std::uint64_t q_hi;
  std::uint64_t q_lo;
  std::uint64_t rem;
};

/// Exact portable 64x64 -> 128-bit unsigned multiplication.
inline constexpr U128 mul_u64(const std::uint64_t _a,
                              const std::uint64_t _b) noexcept {
#if defined(__SIZEOF_INT128__) && !defined(RFL_FORCE_PORTABLE_U128) && \
    !defined(RFL_DURATION_FORCE_PORTABLE_U128) &&                      \
    !defined(RFL_TIME_FORCE_PORTABLE_U128)
  __extension__ const unsigned __int128 p =
      static_cast<unsigned __int128>(_a) * static_cast<unsigned __int128>(_b);
  return {static_cast<std::uint64_t>(p >> 64), static_cast<std::uint64_t>(p)};
#else
  const std::uint64_t a_lo = _a & 0xFFFFFFFFULL;
  const std::uint64_t a_hi = _a >> 32;
  const std::uint64_t b_lo = _b & 0xFFFFFFFFULL;
  const std::uint64_t b_hi = _b >> 32;
  const std::uint64_t p0 = a_lo * b_lo;
  const std::uint64_t p1 = a_lo * b_hi;
  const std::uint64_t p2 = a_hi * b_lo;
  const std::uint64_t p3 = a_hi * b_hi;
  const std::uint64_t mid =
      (p0 >> 32) + (p1 & 0xFFFFFFFFULL) + (p2 & 0xFFFFFFFFULL);
  return {p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32),
          (p0 & 0xFFFFFFFFULL) | (mid << 32)};
#endif
}

/// Exact portable 128 / 64 -> (128-bit quotient, 64-bit remainder) division.
inline constexpr DivMod128 divmod_u128(const std::uint64_t _hi,
                                       const std::uint64_t _lo,
                                       const std::uint64_t _d) noexcept {
#if defined(__SIZEOF_INT128__) && !defined(RFL_FORCE_PORTABLE_U128) && \
    !defined(RFL_DURATION_FORCE_PORTABLE_U128) &&                      \
    !defined(RFL_TIME_FORCE_PORTABLE_U128)
  __extension__ const unsigned __int128 v =
      (static_cast<unsigned __int128>(_hi) << 64) |
      static_cast<unsigned __int128>(_lo);
  __extension__ const unsigned __int128 q =
      v / static_cast<unsigned __int128>(_d);
  const std::uint64_t r =
      static_cast<std::uint64_t>(v % static_cast<unsigned __int128>(_d));
  return {static_cast<std::uint64_t>(q >> 64), static_cast<std::uint64_t>(q),
          r};
#else
  const std::uint64_t q_hi = _hi / _d;
  std::uint64_t rem = _hi % _d;
  std::uint64_t q_lo = 0;
  for (int bit = 63; bit >= 0; --bit) {
    const bool carry = (rem >> 63) != 0U;
    rem = (rem << 1) | ((_lo >> bit) & 1ULL);
    if (carry || rem >= _d) {
      rem -= _d;
      q_lo |= (1ULL << bit);
    }
  }
  return {q_hi, q_lo, rem};
#endif
}

/// Exact checked floor((_v * _mul) / _div) returning both the 128-bit quotient
/// and the 64-bit remainder mod _div, or std::nullopt if the quotient overflows
/// 128 bits.
inline constexpr std::optional<DivMod128> mul_divmod_u128_checked(
    const U128 _v, const std::uint64_t _mul, const std::uint64_t _div) noexcept {
  const auto d0 = divmod_u128(_v.hi, _v.lo, _div);
  constexpr std::uint64_t kMax = (std::numeric_limits<std::uint64_t>::max)();
  if (d0.q_hi > kMax / _mul) {
    return std::nullopt;
  }
  const auto p_lo = mul_u64(d0.q_lo, _mul);
  const std::uint64_t hi_from_qhi = d0.q_hi * _mul;
  if (p_lo.hi > kMax - hi_from_qhi) {
    return std::nullopt;
  }
  const std::uint64_t out_hi = hi_from_qhi + p_lo.hi;
  const std::uint64_t out_lo = p_lo.lo;
  const auto rem_p = mul_u64(d0.rem, _mul);
  const auto d1 = divmod_u128(rem_p.hi, rem_p.lo, _div);
  // Since d0.rem < _div, d1.q_hi is always 0 and d1.q_lo < _mul.
  const std::uint64_t sum_lo = out_lo + d1.q_lo;
  const std::uint64_t carry = (sum_lo < out_lo) ? 1ULL : 0ULL;
  if (carry != 0U && out_hi == kMax) {
    return std::nullopt;
  }
  return DivMod128{out_hi + carry, sum_lo, d1.rem};
}

/// Exact checked floor((_mag * SrcNum * DstDen) / (SrcDen * DstNum)) into
/// uint64_t without invoking std::ratio_divide (which can fail to compile when
/// cross-products exceed INT64_MAX) and without dropping division remainders.
template <std::uint64_t SrcNum, std::uint64_t SrcDen, std::uint64_t DstNum,
          std::uint64_t DstDen>
inline constexpr std::optional<std::uint64_t> scale_u128_by_ratio(
    const U128 _mag) noexcept {
  if (_mag.hi == 0U && _mag.lo == 0U) {
    return std::uint64_t{0};
  }
  static_assert(std::gcd(SrcNum, SrcDen) == 1U &&
                    std::gcd(DstNum, DstDen) == 1U,
                "scale_u128_by_ratio requires reduced source/dest ratios.");
  constexpr std::uint64_t kG1 = std::gcd(SrcNum, DstNum);
  constexpr std::uint64_t kG2 = std::gcd(DstDen, SrcDen);
  constexpr std::uint64_t kRN1 = SrcNum / kG1;
  constexpr std::uint64_t kRN2 = DstDen / kG2;
  constexpr std::uint64_t kRD1 = SrcDen / kG2;
  constexpr std::uint64_t kRD2 = DstNum / kG1;
  constexpr std::uint64_t kMax = (std::numeric_limits<std::uint64_t>::max)();

  if constexpr (kRN1 <= kMax / kRN2 && kRD1 <= kMax / kRD2) {
    const auto q = mul_divmod_u128_checked(_mag, kRN1 * kRN2, kRD1 * kRD2);
    if (!q || q->q_hi != 0U) return std::nullopt;
    return q->q_lo;
  } else if constexpr (kRN1 <= kMax / kRN2) {
    // Exact nested floor division: floor(floor(X / d1) / d2) == floor(X / (d1 * d2)).
    const auto q1 = mul_divmod_u128_checked(_mag, kRN1 * kRN2, kRD1);
    if (!q1) return std::nullopt;
    const auto dm2 = divmod_u128(q1->q_hi, q1->q_lo, kRD2);
    if (dm2.q_hi != 0U) return std::nullopt;
    return dm2.q_lo;
  } else if constexpr (kRD1 <= kMax / kRD2) {
    // kRN1 * kRN2 > UINT64_MAX: any _mag >= D guarantees quotient >= 2^64.
    constexpr std::uint64_t kD = kRD1 * kRD2;
    const auto d0 = divmod_u128(_mag.hi, _mag.lo, kD);
    if (d0.q_hi != 0U || d0.q_lo != 0U) {
      return std::nullopt;
    }
    const auto p1 = mul_u64(d0.rem, kRN1);
    const auto d1 = divmod_u128(p1.hi, p1.lo, kD);
    if (d1.q_hi != 0U || d1.q_lo > kMax / kRN2) {
      return std::nullopt;
    }
    const std::uint64_t part0 = d1.q_lo * kRN2;
    const auto p2 = mul_u64(d1.rem, kRN2);
    const auto d2 = divmod_u128(p2.hi, p2.lo, kD);
    if (d2.q_hi != 0U || d2.q_lo > kMax - part0) {
      return std::nullopt;
    }
    return part0 + d2.q_lo;
  } else {
    // Both numerator and denominator products exceed 64 bits: apply exact
    // nested floor division dividing by the larger denominator first,
    // retaining the exact remainder from mul_divmod_u128_checked.
    constexpr std::uint64_t kDFirst = (kRD1 >= kRD2) ? kRD1 : kRD2;
    constexpr std::uint64_t kDSecond = (kRD1 >= kRD2) ? kRD2 : kRD1;
    const auto dm1 = mul_divmod_u128_checked(_mag, kRN1, kDFirst);
    if (!dm1 || dm1->q_hi > kMax / kRN2) return std::nullopt;
    const auto q_lo_p = mul_u64(dm1->q_lo, kRN2);
    const std::uint64_t q_hi_part = dm1->q_hi * kRN2;
    if (q_lo_p.hi > kMax - q_hi_part) return std::nullopt;
    std::uint64_t acc_hi = q_hi_part + q_lo_p.hi;
    std::uint64_t acc_lo = q_lo_p.lo;
    const auto r_p = mul_u64(dm1->rem, kRN2);
    const auto d_r = divmod_u128(r_p.hi, r_p.lo, kDFirst);
    const std::uint64_t sum_lo = acc_lo + d_r.q_lo;
    const std::uint64_t carry = (sum_lo < acc_lo) ? 1ULL : 0ULL;
    if (carry != 0U && acc_hi == kMax) return std::nullopt;
    acc_hi += carry;
    acc_lo = sum_lo;
    const auto dm_final = divmod_u128(acc_hi, acc_lo, kDSecond);
    if (dm_final.q_hi != 0U) return std::nullopt;
    return dm_final.q_lo;
  }
}

/// Checked narrowing from (sign, uint64_t magnitude) into <= 64-bit integral Rep.
template <class Rep>
inline constexpr std::optional<Rep> checked_narrow_to_rep(
    const bool _neg, const std::uint64_t _mag) noexcept {
  static_assert(std::is_integral_v<Rep>);
  static_assert(sizeof(Rep) <= sizeof(std::int64_t),
                "Integral Rep wider than 64 bits is unsupported.");
  if constexpr (std::is_unsigned_v<Rep>) {
    if ((_neg && _mag != 0U) ||
        _mag > static_cast<std::uint64_t>((std::numeric_limits<Rep>::max)())) {
      return std::nullopt;
    }
    return static_cast<Rep>(_mag);
  } else {
    if (!_neg) {
      if (_mag >
          static_cast<std::uint64_t>((std::numeric_limits<Rep>::max)())) {
        return std::nullopt;
      }
      return static_cast<Rep>(_mag);
    }
    const auto min_i =
        static_cast<std::int64_t>((std::numeric_limits<Rep>::min)());
    const std::uint64_t min_mag =
        static_cast<std::uint64_t>(-(min_i + 1)) + 1ULL;
    if (_mag > min_mag) {
      return std::nullopt;
    }
    if (_mag == 0U) {
      return Rep{0};
    }
    if (_mag == min_mag) {
      return (std::numeric_limits<Rep>::min)();
    }
    return static_cast<Rep>(-static_cast<std::int64_t>(_mag));
  }
}

}  // namespace rfl::parsing::detail

#endif
