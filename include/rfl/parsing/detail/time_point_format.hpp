#ifndef RFL_PARSING_DETAIL_TIME_POINT_FORMAT_HPP_
#define RFL_PARSING_DETAIL_TIME_POINT_FORMAT_HPP_

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>

#include "../../internal/exceptions.hpp"
#include "../../internal/float_checks.hpp"
#include "checked_scale.hpp"

namespace rfl::parsing::detail {

inline void write_2_digits(char* _dst, const unsigned _v) noexcept {
  _dst[0] = static_cast<char>('0' + (_v / 10U));
  _dst[1] = static_cast<char>('0' + (_v % 10U));
}

inline void write_4_digits(char* _dst, const unsigned _v) noexcept {
  write_2_digits(_dst, _v / 100U);
  write_2_digits(_dst + 2, _v % 100U);
}

// Exact 4-digit ISO-8601 bounds [-9999-01-01T00:00:00Z, +9999-12-31T23:59:59Z]
// guaranteed to stay well within int32_t days and int16_t std::chrono::year.
inline constexpr std::int64_t kMinIsoSec =
    std::chrono::sys_seconds{
        std::chrono::sys_days{std::chrono::year{-9999} /
                              std::chrono::January / 1}}
        .time_since_epoch()
        .count();

inline constexpr std::int64_t kMaxIsoSec =
    (std::chrono::sys_seconds{
         std::chrono::sys_days{std::chrono::year{9999} /
                               std::chrono::December / 31}} +
     std::chrono::hours{23} + std::chrono::minutes{59} +
     std::chrono::seconds{59})
        .time_since_epoch()
        .count();

/// Single exact 128-bit ISO-8601 formatter writing directly into a caller-owned
/// 64-byte stack buffer (zero heap allocations; maximum output is 31 bytes:
/// `-YYYY-MM-DDTHH:MM:SS.nnnnnnnnnZ`). Returns the formatted byte length.
template <class Duration>
inline std::size_t format_time_point_iso8601_into(
    const std::chrono::time_point<std::chrono::system_clock, Duration>& _tp,
    char (&_buf)[64]) {
  using Rep = typename Duration::rep;
  using Period = typename Duration::period;

  std::int64_t sec = 0;
  std::uint32_t ns = 0;

  if constexpr (std::is_floating_point_v<Rep>) {
    const Rep raw_rep = _tp.time_since_epoch().count();
    if (!internal::is_finite_fp(raw_rep)) {
      RFL_THROW_OR_ABORT(std::out_of_range("Time point is not finite."));
    }
    const long double raw = static_cast<long double>(raw_rep);
    if (!internal::is_finite_fp(raw)) {
      RFL_THROW_OR_ABORT(std::out_of_range("Time point is not finite."));
    }
    const long double secs_ld = raw * static_cast<long double>(Period::num) /
                                static_cast<long double>(Period::den);
    if (!internal::is_finite_fp(secs_ld) ||
        secs_ld < static_cast<long double>(kMinIsoSec) ||
        secs_ld >= static_cast<long double>(kMaxIsoSec + 1LL)) {
      RFL_THROW_OR_ABORT(std::out_of_range(
          "Time point out of representable ISO-8601 range."));
    }
    const long double fl = internal::floor_bounded_ld(secs_ld);
    sec = static_cast<std::int64_t>(fl);
    long double frac_ld =
        internal::floor_bounded_ld((secs_ld - fl) * 1000000000.0L);
    if (frac_ld < 0.0L) frac_ld = 0.0L;
    if (frac_ld >= 1000000000.0L) {
      ++sec;
      frac_ld = 0.0L;
    }
    if (sec < kMinIsoSec || sec > kMaxIsoSec) {
      RFL_THROW_OR_ABORT(std::out_of_range(
          "Time point out of representable ISO-8601 range."));
    }
    ns = static_cast<std::uint32_t>(frac_ld);
  } else {
    static_assert(sizeof(Rep) <= sizeof(std::int64_t),
                  "Integral time_point Rep wider than 64 bits is unsupported.");
    bool neg = false;
    std::uint64_t mag = 0;
    const Rep raw = _tp.time_since_epoch().count();
    if constexpr (std::is_signed_v<Rep>) {
      if (raw < 0) {
        neg = true;
        const auto raw_i64 = static_cast<std::int64_t>(raw);
        mag = static_cast<std::uint64_t>(-(raw_i64 + 1)) + 1ULL;
      } else {
        mag = static_cast<std::uint64_t>(raw);
      }
    } else {
      mag = static_cast<std::uint64_t>(raw);
    }

    const auto prod = mul_u64(mag, static_cast<std::uint64_t>(Period::num));
    const auto dm =
        divmod_u128(prod.hi, prod.lo, static_cast<std::uint64_t>(Period::den));
    constexpr std::uint64_t kMaxPosSec = static_cast<std::uint64_t>(kMaxIsoSec);
    constexpr std::uint64_t kMaxNegSec =
        static_cast<std::uint64_t>(-kMinIsoSec);
    if (dm.q_hi != 0U) {
      RFL_THROW_OR_ABORT(std::out_of_range(
          "Time point out of representable ISO-8601 range."));
    }
    if (!neg) {
      if (dm.q_lo > kMaxPosSec) {
        RFL_THROW_OR_ABORT(std::out_of_range(
            "Time point out of representable ISO-8601 range."));
      }
      sec = static_cast<std::int64_t>(dm.q_lo);
      const auto np = mul_u64(dm.rem, 1000000000ULL);
      ns = static_cast<std::uint32_t>(
          divmod_u128(np.hi, np.lo, static_cast<std::uint64_t>(Period::den))
              .q_lo);
    } else if (dm.rem == 0U) {
      if (dm.q_lo > kMaxNegSec) {
        RFL_THROW_OR_ABORT(std::out_of_range(
            "Time point out of representable ISO-8601 range."));
      }
      sec = -static_cast<std::int64_t>(dm.q_lo);
      ns = 0U;
    } else {
      if (dm.q_lo >= kMaxNegSec) {
        RFL_THROW_OR_ABORT(std::out_of_range(
            "Time point out of representable ISO-8601 range."));
      }
      sec = -static_cast<std::int64_t>(dm.q_lo) - 1LL;
      const std::uint64_t pos_rem =
          static_cast<std::uint64_t>(Period::den) - dm.rem;
      const auto np = mul_u64(pos_rem, 1000000000ULL);
      ns = static_cast<std::uint32_t>(
          divmod_u128(np.hi, np.lo, static_cast<std::uint64_t>(Period::den))
              .q_lo);
    }
  }

  const std::chrono::sys_seconds sec_tp{std::chrono::seconds{sec}};
  const auto dp = std::chrono::floor<std::chrono::days>(sec_tp);
  const std::chrono::year_month_day ymd{dp};
  const std::chrono::hh_mm_ss hms{sec_tp - dp};

  const int year_val = static_cast<int>(ymd.year());
  const unsigned month_val = static_cast<unsigned>(ymd.month());
  const unsigned day_val = static_cast<unsigned>(ymd.day());
  const int hour_val = static_cast<int>(hms.hours().count());
  const int min_val = static_cast<int>(hms.minutes().count());
  const int sec_val = static_cast<int>(hms.seconds().count());

  char* p = _buf;
  unsigned abs_year = 0U;
  if (year_val < 0) {
    *p++ = '-';
    abs_year = static_cast<unsigned>(-year_val);
  } else {
    abs_year = static_cast<unsigned>(year_val);
  }
  write_4_digits(p, abs_year);
  p[4] = '-';
  write_2_digits(p + 5, month_val);
  p[7] = '-';
  write_2_digits(p + 8, day_val);
  p[10] = 'T';
  write_2_digits(p + 11, static_cast<unsigned>(hour_val));
  p[13] = ':';
  write_2_digits(p + 14, static_cast<unsigned>(min_val));
  p[16] = ':';
  write_2_digits(p + 17, static_cast<unsigned>(sec_val));
  p += 19;

  const std::uint32_t frac = ns % 1000000000U;
  if (frac != 0U) {
    *p++ = '.';
    std::uint32_t v = frac;
    char* const frac_start = p;
    for (int i = 8; i >= 0; --i) {
      frac_start[i] = static_cast<char>('0' + (v % 10U));
      v /= 10U;
    }
    std::size_t frac_len = 9U;
    while (frac_len > 1U && frac_start[frac_len - 1U] == '0') {
      --frac_len;
    }
    p += frac_len;
  }
  *p++ = 'Z';
  return static_cast<std::size_t>(p - _buf);
}

/// Single exact 128-bit ISO-8601 formatter shared by `ParserTimePoint` and
/// codec-free schema default materialization (F6 / SIMP-69).
template <class Duration>
inline std::string format_time_point_iso8601(
    const std::chrono::time_point<std::chrono::system_clock, Duration>& _tp) {
  char buf[64];
  const std::size_t len = format_time_point_iso8601_into(_tp, buf);
  return std::string(buf, len);
}

}  // namespace rfl::parsing::detail

#endif
