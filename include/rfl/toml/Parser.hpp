#ifndef RFL_TOML_PARSER_HPP_
#define RFL_TOML_PARSER_HPP_

#include <chrono>
#include <cstdint>
#include <map>
#include <string>
#include <toml++/toml.hpp>
#include <type_traits>

#include "../Result.hpp"
#include "../internal/has_reflector.hpp"
#include "../internal/native_time_points_v.hpp"
#include "../parsing/Parent.hpp"
#include "../parsing/Parser.hpp"
#include "../parsing/ParserChrono.hpp"
#include "../parsing/ParserTimePoint.hpp"
#include "../parsing/schema/Type.hpp"
#include "Reader.hpp"
#include "Writer.hpp"

namespace rfl::internal::toml_chrono {

inline Result<std::chrono::year_month_day> from_toml_date(
    const ::toml::date& _d) noexcept {
  const auto ymd = std::chrono::year{static_cast<int>(_d.year)} /
                   std::chrono::month{_d.month} / std::chrono::day{_d.day};
  if (!ymd.ok()) {
    return error("Invalid TOML date value.");
  }
  return ymd;
}

inline ::toml::date to_toml_date(
    const std::chrono::year_month_day& _ymd) noexcept {
  return ::toml::date{static_cast<uint16_t>(static_cast<int>(_ymd.year())),
                      static_cast<uint8_t>(static_cast<unsigned>(_ymd.month())),
                      static_cast<uint8_t>(static_cast<unsigned>(_ymd.day()))};
}

inline bool is_valid_toml_time(const ::toml::time& _t) noexcept {
  return _t.hour <= 23U && _t.minute <= 59U && _t.second <= 59U &&
         _t.nanosecond <= 999999999U;
}

template <class Clock, class Duration>
inline ::toml::date_time to_toml_date_time(
    const std::chrono::time_point<Clock, Duration>& _tp) noexcept {
  const auto dp = std::chrono::floor<std::chrono::days>(_tp);
  const std::chrono::year_month_day ymd{dp};
  const auto tod_sec = std::chrono::floor<std::chrono::seconds>(_tp - dp);
  const auto tod_ns = static_cast<uint32_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>((_tp - dp) - tod_sec)
          .count());
  const std::chrono::hh_mm_ss<std::chrono::seconds> hms{tod_sec};
  const auto t = ::toml::time{static_cast<uint8_t>(hms.hours().count()),
                              static_cast<uint8_t>(hms.minutes().count()),
                              static_cast<uint8_t>(hms.seconds().count()),
                              tod_ns};
  if constexpr (std::is_same_v<Clock, std::chrono::system_clock>) {
    return ::toml::date_time{to_toml_date(ymd), t, ::toml::time_offset{0, 0}};
  } else {
    return ::toml::date_time{to_toml_date(ymd), t};
  }
}

template <class Clock, class Duration>
inline Result<std::chrono::time_point<Clock, Duration>> from_toml_date_time(
    const ::toml::date_time& _dt) noexcept {
  constexpr bool is_sys = std::is_same_v<Clock, std::chrono::system_clock>;
  if constexpr (is_sys) {
    if (_dt.is_local()) {
      return error(
          "Expected an offset TOML date-time (with timezone offset) for "
          "std::chrono::system_clock::time_point!");
    }
  } else {
    if (!_dt.is_local()) {
      return error(
          "Expected a local TOML date-time without timezone offset for "
          "std::chrono::local_time!");
    }
  }
  if (!is_valid_toml_time(_dt.time)) {
    return error("Invalid TOML time value.");
  }
  return from_toml_date(_dt.date).transform(
      [&](const std::chrono::year_month_day& _ymd) {
        using DaysTP = std::conditional_t<is_sys, std::chrono::sys_days,
                                          std::chrono::local_days>;
        auto sec = DaysTP{_ymd} + std::chrono::hours{_dt.time.hour} +
                   std::chrono::minutes{_dt.time.minute} +
                   std::chrono::seconds{_dt.time.second};
        if constexpr (is_sys) {
          sec -= std::chrono::minutes{_dt.offset->minutes};
        }
        return std::chrono::floor<Duration>(sec) +
               std::chrono::duration_cast<Duration>(
                   std::chrono::nanoseconds{_dt.time.nanosecond});
      });
}

}  // namespace rfl::internal::toml_chrono

namespace rfl::parsing {

template <class ProcessorsType>
struct Parser<toml::Reader, toml::Writer, std::chrono::year_month_day,
              ProcessorsType> {
  using R = toml::Reader;
  using W = toml::Writer;
  using Type = std::chrono::year_month_day;
  using InputVarType = typename R::InputVarType;

  static Result<Type> read(const R& _r, const InputVarType& _var) noexcept {
    using DepT = std::conditional_t<std::is_void_v<ProcessorsType>, void, Type>;
    if constexpr (internal::has_read_reflector<DepT>) {
      return ParserYearMonthDay<R, W, ProcessorsType>::read(_r, _var);
    } else {
      return _r.template to_basic_type<::toml::date>(_var).and_then(
          internal::toml_chrono::from_toml_date);
    }
  }

  template <class P>
  static void write(const W& _w, const Type& _ymd, const P& _parent) {
    using DepT = std::conditional_t<std::is_void_v<ProcessorsType>, void, Type>;
    if constexpr (internal::has_write_reflector<DepT>) {
      ParserYearMonthDay<R, W, ProcessorsType>::write(_w, _ymd, _parent);
    } else {
      Parent<W>::add_value(_w, internal::toml_chrono::to_toml_date(_ymd),
                           _parent);
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return ParserYearMonthDay<R, W, ProcessorsType>::to_schema(_definitions);
  }
};

template <class Duration, class ProcessorsType>
struct Parser<toml::Reader, toml::Writer, std::chrono::hh_mm_ss<Duration>,
              ProcessorsType> {
  using R = toml::Reader;
  using W = toml::Writer;
  using Type = std::chrono::hh_mm_ss<Duration>;
  using InputVarType = typename R::InputVarType;

  static Result<Type> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::has_read_reflector<Type>) {
      return ParserHhMmSs<R, W, Duration, ProcessorsType>::read(_r, _var);
    } else {
      const auto to_hms = [](const ::toml::time& _t) -> Result<Type> {
        if (!internal::toml_chrono::is_valid_toml_time(_t)) {
          return error("Invalid TOML time value.");
        }
        return Type{std::chrono::duration_cast<Duration>(
            std::chrono::hours{_t.hour} + std::chrono::minutes{_t.minute} +
            std::chrono::seconds{_t.second} +
            std::chrono::nanoseconds{_t.nanosecond})};
      };
      return _r.template to_basic_type<::toml::time>(_var).and_then(to_hms);
    }
  }

  template <class P>
  static void write(const W& _w, const Type& _hms, const P& _parent) {
    if constexpr (internal::has_write_reflector<Type>) {
      ParserHhMmSs<R, W, Duration, ProcessorsType>::write(_w, _hms, _parent);
    } else {
      const auto ns = static_cast<uint32_t>(
          std::chrono::duration_cast<std::chrono::nanoseconds>(
              _hms.subseconds())
              .count());
      Parent<W>::add_value(
          _w,
          ::toml::time{static_cast<uint8_t>(_hms.hours().count()),
                       static_cast<uint8_t>(_hms.minutes().count()),
                       static_cast<uint8_t>(_hms.seconds().count()), ns},
          _parent);
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return ParserHhMmSs<R, W, Duration, ProcessorsType>::to_schema(
        _definitions);
  }
};

template <class Duration, class ProcessorsType>
struct Parser<toml::Reader, toml::Writer,
              std::chrono::time_point<std::chrono::local_t, Duration>,
              ProcessorsType> {
  using R = toml::Reader;
  using W = toml::Writer;
  using Type = std::chrono::local_time<Duration>;
  using InputVarType = typename R::InputVarType;

  static Result<Type> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::has_read_reflector<Type>) {
      return ParserLocalTime<R, W, Duration, ProcessorsType>::read(_r, _var);
    } else {
      return _r.template to_basic_type<::toml::date_time>(_var).and_then(
          internal::toml_chrono::from_toml_date_time<std::chrono::local_t,
                                                     Duration>);
    }
  }

  template <class P>
  static void write(const W& _w, const Type& _tp, const P& _parent) {
    if constexpr (internal::has_write_reflector<Type>) {
      ParserLocalTime<R, W, Duration, ProcessorsType>::write(_w, _tp, _parent);
    } else {
      Parent<W>::add_value(_w, internal::toml_chrono::to_toml_date_time(_tp),
                           _parent);
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return ParserLocalTime<R, W, Duration, ProcessorsType>::to_schema(
        _definitions);
  }
};

template <class Duration, class ProcessorsType>
struct Parser<toml::Reader, toml::Writer,
              std::chrono::time_point<std::chrono::system_clock, Duration>,
              ProcessorsType> {
  using R = toml::Reader;
  using W = toml::Writer;
  using Type = std::chrono::sys_time<Duration>;
  using InputVarType = typename R::InputVarType;

  static Result<Type> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (!internal::native_time_points_v<ProcessorsType>) {
      return ParserTimePoint<R, W, Duration, ProcessorsType>::read(_r, _var);
    } else if constexpr (internal::has_read_reflector<Type>) {
      return internal::chrono::read_via_reflector<R, W, Type, ProcessorsType>(
          _r, _var);
    } else {
      return _r.template to_basic_type<::toml::date_time>(_var).and_then(
          internal::toml_chrono::from_toml_date_time<std::chrono::system_clock,
                                                     Duration>);
    }
  }

  template <class P>
  static void write(const W& _w, const Type& _tp, const P& _parent) {
    if constexpr (!internal::native_time_points_v<ProcessorsType>) {
      ParserTimePoint<R, W, Duration, ProcessorsType>::write(_w, _tp, _parent);
    } else if constexpr (internal::has_write_reflector<Type>) {
      internal::chrono::write_via_reflector<R, W, Type, ProcessorsType>(
          _w, _tp, _parent);
    } else {
      Parent<W>::add_value(_w, internal::toml_chrono::to_toml_date_time(_tp),
                           _parent);
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return ParserTimePoint<R, W, Duration, ProcessorsType>::to_schema(
        _definitions);
  }
};

}  // namespace rfl::parsing

namespace rfl::toml {

template <class T, class ProcessorsType>
using Parser = parsing::Parser<Reader, Writer, T, ProcessorsType>;

}  // namespace rfl::toml

#endif
