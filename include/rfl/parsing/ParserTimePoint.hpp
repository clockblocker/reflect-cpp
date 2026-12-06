#ifndef RFL_PARSING_PARSER_TIME_POINT_HPP_
#define RFL_PARSING_PARSER_TIME_POINT_HPP_

#include <chrono>
#include <map>
#include <string>
#include <type_traits>

#include "../Result.hpp"
#include "../internal/format_helpers.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schema/Type.hpp"

namespace rfl::parsing {

template <class T>
struct is_time_point : std::false_type {};

template <class Duration>
struct is_time_point<
    std::chrono::time_point<std::chrono::system_clock, Duration>>
    : std::true_type {};

template <class T>
constexpr bool is_time_point_v = is_time_point<std::remove_cvref_t<T>>::value;

template <class R, class W, class Duration, class ProcessorsType>
struct ParserTimePoint {
 public:
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  using TimePointType =
      std::chrono::time_point<std::chrono::system_clock, Duration>;

  /**
   * @brief Reads a time point from the input.
   *
   * @param _r The reader to use.
   * @param _var The input variable to read from.
   * @return A Result containing the parsed time point or an error.
   */
  static Result<TimePointType> read(const R& _r,
                                    const InputVarType& _var) noexcept {
    return Parser<R, W, std::string, ProcessorsType>::read(_r, _var).and_then(
        from_string);
  }

  /**
   * @brief Writes a time point to the output.
   *
   * @tparam P The type of the parent.
   * @param _w The writer to use.
   * @param _tp The time point to write.
   * @param _parent The parent object.
   */
  template <class P>
  static void write(const W& _w, const TimePointType& _tp, const P& _parent) {
    Parser<R, W, std::string, ProcessorsType>::write(_w, to_string(_tp),
                                                     _parent);
  }

  /**
   * @brief Generates the schema for the time point.
   *
   * @param _definitions The map of definitions to add to.
   * @return The schema type.
   */
  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return Parser<R, W, std::string, ProcessorsType>::to_schema(_definitions);
  }

 private:
  static std::string to_string(const TimePointType& _tp) {
    const auto sys_time =
        std::chrono::time_point_cast<std::chrono::nanoseconds>(_tp);
    const auto epoch = sys_time.time_since_epoch();
    const auto secs = std::chrono::duration_cast<std::chrono::seconds>(epoch);
    const auto nsecs =
        std::chrono::duration_cast<std::chrono::nanoseconds>(epoch - secs);
    return internal::format_time_point_iso8601(secs.count(), nsecs.count());
  }

  static Result<TimePointType> from_string(const std::string& _str) noexcept {
    return internal::parse_time_point_iso8601(_str).transform(
        [](const internal::ParsedTimePoint& _p) {
          auto tp = std::chrono::system_clock::from_time_t(_p.epoch_sec);
          if (_p.frac_ns != 0) {
            tp += std::chrono::duration_cast<std::chrono::system_clock::duration>(
                std::chrono::nanoseconds(_p.frac_ns));
          }
          if (_p.tz_offset_minutes != 0) {
            tp -= std::chrono::minutes(_p.tz_offset_minutes);
          }
          return std::chrono::time_point_cast<Duration>(tp);
        });
  }
};

}  // namespace rfl::parsing

#endif
