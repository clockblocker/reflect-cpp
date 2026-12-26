#ifndef RFL_PARSING_DETAIL_DURATION_REPR_HPP_
#define RFL_PARSING_DETAIL_DURATION_REPR_HPP_

#include <chrono>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <type_traits>

#include "../../Literal.hpp"
#include "../../always_false.hpp"
#include "../../internal/float_checks.hpp"

namespace rfl::parsing::detail {

using DurationUnit =
    Literal<"nanoseconds", "microseconds", "milliseconds", "seconds", "minutes",
            "hours", "days", "weeks", "months", "years">;

/// Shared wire representation struct for `std::chrono::duration<Rep, Period>`.
/// Retaining the exact unqualified name `RType` guarantees `$defs` and
/// `rfl::AddStructName` parity across `ParserDuration`, `rfl::schema::make`,
/// and schema default emission (F-03 / SIMP-69).
struct RType {
  int64_t count;
  DurationUnit unit;
};

template <class Period>
inline DurationUnit duration_period_unit() noexcept {
  if constexpr (std::is_same_v<Period, std::chrono::nanoseconds::period>) {
    return DurationUnit::make<"nanoseconds">();
  } else if constexpr (std::is_same_v<Period,
                                      std::chrono::microseconds::period>) {
    return DurationUnit::make<"microseconds">();
  } else if constexpr (std::is_same_v<Period,
                                      std::chrono::milliseconds::period>) {
    return DurationUnit::make<"milliseconds">();
  } else if constexpr (std::is_same_v<Period, std::chrono::seconds::period>) {
    return DurationUnit::make<"seconds">();
  } else if constexpr (std::is_same_v<Period, std::chrono::minutes::period>) {
    return DurationUnit::make<"minutes">();
  } else if constexpr (std::is_same_v<Period, std::chrono::hours::period>) {
    return DurationUnit::make<"hours">();
  } else if constexpr (std::is_same_v<Period, std::chrono::days::period>) {
    return DurationUnit::make<"days">();
  } else if constexpr (std::is_same_v<Period, std::chrono::weeks::period>) {
    return DurationUnit::make<"weeks">();
  } else if constexpr (std::is_same_v<Period, std::chrono::months::period>) {
    return DurationUnit::make<"months">();
  } else if constexpr (std::is_same_v<Period, std::chrono::years::period>) {
    return DurationUnit::make<"years">();
  } else {
    static_assert(always_false_v<Period>, "Unsupported duration period.");
  }
}

template <class Rep, class Period>
inline RType duration_to_rtype(const std::chrono::duration<Rep, Period>& _d) {
  if constexpr (std::is_integral_v<Rep>) {
    static_assert(
        sizeof(Rep) <= sizeof(std::int64_t),
        "Duration representation wider than 64 bits is not supported.");
  }
  if constexpr (std::is_unsigned_v<Rep>) {
    if constexpr (sizeof(Rep) >= sizeof(std::int64_t)) {
      if (_d.count() >
          static_cast<Rep>((std::numeric_limits<std::int64_t>::max)())) {
        throw std::out_of_range("Duration count overflows int64_t.");
      }
    }
  } else if constexpr (std::is_floating_point_v<Rep>) {
    const Rep raw_count = _d.count();
    if (!internal::is_finite_fp(raw_count)) {
      throw std::out_of_range("Duration count overflows int64_t.");
    }
    const long double c = static_cast<long double>(raw_count);
    if (!internal::is_finite_fp(c) ||
        c < static_cast<long double>(
                (std::numeric_limits<std::int64_t>::min)()) ||
        c >= 9223372036854775808.0L) {
      throw std::out_of_range("Duration count overflows int64_t.");
    }
  }
  return RType{.count = static_cast<int64_t>(_d.count()),
               .unit = duration_period_unit<Period>()};
}

}  // namespace rfl::parsing::detail

#endif
