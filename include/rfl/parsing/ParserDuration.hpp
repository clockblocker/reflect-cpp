#ifndef RFL_PARSING_PARSER_DURATION_HPP_
#define RFL_PARSING_PARSER_DURATION_HPP_

#include <cstdint>
#include <map>
#include <string>
#include <type_traits>

#include "../Literal.hpp"
#include "../Result.hpp"
#include "../always_false.hpp"
#include "../internal/direct/TypeTraits.hpp"
#include "../internal/durations_as_count_v.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schema/Type_fwd.hpp"

namespace rfl::parsing {

template <class T>
struct is_duration
    : std::bool_constant<rfl::internal::direct::is_duration_v<T>> {};

template <class T>
constexpr bool is_duration_v = rfl::internal::direct::is_duration_v<T>;

template <class R, class W, class DurationType, class ProcessorsType>
struct ParserDuration {
 public:
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  using Rep = typename DurationType::rep;
  using Period = typename DurationType::period;

  using Unit = Literal<"nanoseconds", "microseconds", "milliseconds", "seconds",
                       "minutes", "hours", "days", "weeks", "months", "years">;

  struct RType {
    int64_t count;
    Unit unit;
  };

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
      return Parser<R, W, Rep, ProcessorsType>::read(_r, _var).transform(
          [](const Rep _count) { return DurationType(_count); });
    } else {
      return Parser<R, W, RType, ProcessorsType>::read(_r, _var).and_then(
          to_duration);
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
      const auto r =
          RType{.count = static_cast<int64_t>(_d.count()), .unit = make_unit()};
      Parser<R, W, RType, ProcessorsType>::write(_w, r, _parent);
    }
  }

  /**
   * @brief Generates the schema for the duration.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    if constexpr (internal::durations_as_count_v<ProcessorsType>) {
      return Parser<R, W, Rep, ProcessorsType>::to_schema(_definitions);
    } else {
      return Parser<R, W, RType, ProcessorsType>::to_schema(_definitions);
    }
  }

 private:
  static constexpr std::intmax_t gcd_pos(std::intmax_t _a,
                                         std::intmax_t _b) noexcept {
    while (_b != 0) {
      const std::intmax_t t = _a % _b;
      _a = _b;
      _b = t;
    }
    return _a;
  }

  template <std::intmax_t _src_num, std::intmax_t _src_den>
  static DurationType convert_count(const std::int64_t _count) noexcept {
    constexpr std::intmax_t kG1 = gcd_pos(_src_num, Period::num);
    constexpr std::intmax_t kG2 = gcd_pos(_src_den, Period::den);
    constexpr std::intmax_t kRawNum = (_src_num / kG1) * (Period::den / kG2);
    constexpr std::intmax_t kRawDen = (_src_den / kG2) * (Period::num / kG1);
    constexpr std::intmax_t kG3 = gcd_pos(kRawNum, kRawDen);
    constexpr std::intmax_t kNum = kRawNum / kG3;
    constexpr std::intmax_t kDen = kRawDen / kG3;

    if constexpr (std::is_floating_point_v<Rep>) {
      return DurationType(static_cast<Rep>(
          (static_cast<double>(_count) * static_cast<double>(kNum)) /
          static_cast<double>(kDen)));
    } else if constexpr (kNum == 1 && kDen == 1) {
      return DurationType(static_cast<Rep>(_count));
    } else if constexpr (kDen == 1) {
      return DurationType(static_cast<Rep>(_count * kNum));
    } else if constexpr (kNum == 1) {
      return DurationType(static_cast<Rep>(_count / kDen));
    } else {
#if defined(__SIZEOF_INT128__)
      const auto scaled =
          (static_cast<__int128>(_count) * static_cast<__int128>(kNum)) /
          static_cast<__int128>(kDen);
      return DurationType(static_cast<Rep>(scaled));
#else
      const std::int64_t q = _count / kDen;
      const std::int64_t r = _count % kDen;
      return DurationType(static_cast<Rep>(q * kNum + (r * kNum) / kDen));
#endif
    }
  }

  static Result<DurationType> to_duration(const RType& _r) {
    switch (_r.unit.value()) {
      case Unit::value_of<"nanoseconds">():
        return convert_count<1, 1000000000>(_r.count);

      case Unit::value_of<"microseconds">():
        return convert_count<1, 1000000>(_r.count);

      case Unit::value_of<"milliseconds">():
        return convert_count<1, 1000>(_r.count);

      case Unit::value_of<"seconds">():
        return convert_count<1, 1>(_r.count);

      case Unit::value_of<"minutes">():
        return convert_count<60, 1>(_r.count);

      case Unit::value_of<"hours">():
        return convert_count<3600, 1>(_r.count);

      case Unit::value_of<"days">():
        return convert_count<86400, 1>(_r.count);

      case Unit::value_of<"weeks">():
        return convert_count<604800, 1>(_r.count);

      case Unit::value_of<"months">():
        return convert_count<2629746, 1>(_r.count);

      case Unit::value_of<"years">():
        return convert_count<31556952, 1>(_r.count);

      default:
        return error("Unsupported unit.");
    }
  }

  static auto make_unit() noexcept {
    constexpr std::intmax_t kG = gcd_pos(Period::num, Period::den);
    constexpr std::intmax_t kNum = Period::num / kG;
    constexpr std::intmax_t kDen = Period::den / kG;

    if constexpr (kNum == 1 && kDen == 1000000000) {
      return Unit::make<"nanoseconds">();

    } else if constexpr (kNum == 1 && kDen == 1000000) {
      return Unit::make<"microseconds">();

    } else if constexpr (kNum == 1 && kDen == 1000) {
      return Unit::make<"milliseconds">();

    } else if constexpr (kNum == 1 && kDen == 1) {
      return Unit::make<"seconds">();

    } else if constexpr (kNum == 60 && kDen == 1) {
      return Unit::make<"minutes">();

    } else if constexpr (kNum == 3600 && kDen == 1) {
      return Unit::make<"hours">();

    } else if constexpr (kNum == 86400 && kDen == 1) {
      return Unit::make<"days">();

    } else if constexpr (kNum == 604800 && kDen == 1) {
      return Unit::make<"weeks">();

    } else if constexpr (kNum == 2629746 && kDen == 1) {
      return Unit::make<"months">();

    } else if constexpr (kNum == 31556952 && kDen == 1) {
      return Unit::make<"years">();

    } else {
      static_assert(always_false_v<DurationType>, "Unsupported type.");
    }
  }
};

}  // namespace rfl::parsing

#endif
