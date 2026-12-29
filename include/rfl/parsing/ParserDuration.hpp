#ifndef RFL_PARSING_PARSER_DURATION_HPP_
#define RFL_PARSING_PARSER_DURATION_HPP_

#include <chrono>
#include <cstdint>
#include <limits>
#include <type_traits>

#include "../internal/durations_as_count_v.hpp"
#include "../internal/float_checks.hpp"
#include "Parser_base.hpp"
#include "detail/checked_scale.hpp"
#include "detail/duration_repr.hpp"

namespace rfl::parsing {

template <class T>
struct is_duration : std::false_type {};

template <class Rep, class Period>
struct is_duration<std::chrono::duration<Rep, Period>> : std::true_type {};

template <class T>
constexpr bool is_duration_v = is_duration<std::remove_cvref_t<T>>::value;

template <class R, class W, class Rep, class Period, class ProcessorsType>
struct ParserDuration {
 public:
  using InputVarType = typename R::InputVarType;

  using DurationType = std::chrono::duration<Rep, Period>;

  using Unit = detail::DurationUnit;

  using RType = detail::RType;

  /**
   * @brief Reads a duration from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed duration or an error.
   */
  static Result<DurationType> read(const R& _r,
                                   const InputVarType& _var) noexcept {
    if constexpr (internal::durations_as_count_v<ProcessorsType>) {
      return guarded_parser_read<Parser<R, W, Rep, ProcessorsType>>(_r, _var)
          .transform([](const Rep _count) { return DurationType(_count); });
    } else {
      return guarded_parser_read<Parser<R, W, RType, ProcessorsType>>(_r, _var)
          .and_then(from_rtype);
    }
  }

  /**
   * @brief Writes a duration to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _d The duration to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const DurationType& _d, const P& _parent) {
    if constexpr (internal::durations_as_count_v<ProcessorsType>) {
      Parser<R, W, Rep, ProcessorsType>::write(_w, _d.count(), _parent);
    } else {
      const auto r = detail::duration_to_rtype(_d);
      Parser<R, W, RType, ProcessorsType>::write(_w, r, _parent);
    }
  }

 private:
  template <class SrcPeriod>
  static Result<DurationType> checked_scale_count(
      const std::int64_t _count) noexcept {
    if constexpr (std::is_integral_v<Rep>) {
      if (_count == 0) {
        return DurationType(Rep{0});
      }
      const bool neg = _count < 0;
      const std::uint64_t mag =
          neg ? (static_cast<std::uint64_t>(-(_count + 1)) + 1ULL)
              : static_cast<std::uint64_t>(_count);
      const auto scaled = detail::scale_u128_by_ratio<
          static_cast<std::uint64_t>(SrcPeriod::num),
          static_cast<std::uint64_t>(SrcPeriod::den),
          static_cast<std::uint64_t>(Period::num),
          static_cast<std::uint64_t>(Period::den)>(detail::U128{0U, mag});
      if (!scaled) {
        return error("Duration count overflows target duration type.");
      }
      const auto narrowed = detail::checked_narrow_to_rep<Rep>(neg, *scaled);
      if (!narrowed) {
        return error("Duration count overflows target duration type.");
      }
      return DurationType(*narrowed);
    } else {
      const long double scaled =
          (static_cast<long double>(_count) *
           static_cast<long double>(SrcPeriod::num) *
           static_cast<long double>(Period::den)) /
          (static_cast<long double>(SrcPeriod::den) *
           static_cast<long double>(Period::num));
      if (!internal::is_finite_fp(scaled) ||
          internal::fabs_fp(scaled) >
              static_cast<long double>((std::numeric_limits<Rep>::max)())) {
        return error("Duration count overflows target duration type.");
      }
      return DurationType(static_cast<Rep>(scaled));
    }
  }

  static Result<DurationType> from_rtype(const RType& _r) noexcept {
    switch (_r.unit.value()) {
      case Unit::value_of<"nanoseconds">():
        return checked_scale_count<std::chrono::nanoseconds::period>(_r.count);

      case Unit::value_of<"microseconds">():
        return checked_scale_count<std::chrono::microseconds::period>(_r.count);

      case Unit::value_of<"milliseconds">():
        return checked_scale_count<std::chrono::milliseconds::period>(_r.count);

      case Unit::value_of<"seconds">():
        return checked_scale_count<std::chrono::seconds::period>(_r.count);

      case Unit::value_of<"minutes">():
        return checked_scale_count<std::chrono::minutes::period>(_r.count);

      case Unit::value_of<"hours">():
        return checked_scale_count<std::chrono::hours::period>(_r.count);

      case Unit::value_of<"days">():
        return checked_scale_count<std::chrono::days::period>(_r.count);

      case Unit::value_of<"weeks">():
        return checked_scale_count<std::chrono::weeks::period>(_r.count);

      case Unit::value_of<"months">():
        return checked_scale_count<std::chrono::months::period>(_r.count);

      case Unit::value_of<"years">():
        return checked_scale_count<std::chrono::years::period>(_r.count);

      default:
        return error("Unsupported unit.");
    }
  }
};

}  // namespace rfl::parsing

#endif
