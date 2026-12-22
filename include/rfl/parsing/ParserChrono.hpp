#ifndef RFL_PARSING_PARSER_CHRONO_HPP_
#define RFL_PARSING_PARSER_CHRONO_HPP_

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <map>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../internal/has_reflector.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schema/Type.hpp"

namespace rfl::internal::chrono {

inline constexpr bool is_ascii_digit(const char _c) noexcept {
  return _c >= '0' && _c <= '9';
}

inline bool parse_uint_digits(const std::string_view _sv, const size_t _pos,
                              const size_t _count, unsigned* _out) noexcept {
  if (_pos + _count > _sv.size()) {
    return false;
  }
  unsigned val = 0;
  for (size_t i = 0; i < _count; ++i) {
    const char c = _sv[_pos + i];
    if (!is_ascii_digit(c)) {
      return false;
    }
    val = val * 10U + static_cast<unsigned>(c - '0');
  }
  *_out = val;
  return true;
}

inline void append_2digits(std::string* _out, const unsigned _v) {
  _out->push_back(static_cast<char>('0' + (_v / 10U) % 10U));
  _out->push_back(static_cast<char>('0' + (_v % 10U)));
}

inline std::string format_ymd(const std::chrono::year_month_day& _ymd) {
  const int y = static_cast<int>(_ymd.year());
  const unsigned m = static_cast<unsigned>(_ymd.month());
  const unsigned d = static_cast<unsigned>(_ymd.day());
  std::string out;
  out.reserve(10);
  if (y >= 0 && y <= 9999) {
    const auto yu = static_cast<unsigned>(y);
    out.push_back(static_cast<char>('0' + (yu / 1000U) % 10U));
    out.push_back(static_cast<char>('0' + (yu / 100U) % 10U));
    out.push_back(static_cast<char>('0' + (yu / 10U) % 10U));
    out.push_back(static_cast<char>('0' + (yu % 10U)));
  } else {
    out += std::to_string(y);
  }
  out.push_back('-');
  append_2digits(&out, m);
  out.push_back('-');
  append_2digits(&out, d);
  return out;
}

inline std::string format_hms(const unsigned _h, const unsigned _m,
                              const unsigned _s, const uint32_t _ns) {
  std::string out;
  out.reserve(_ns == 0U ? 8 : 18);
  append_2digits(&out, _h);
  out.push_back(':');
  append_2digits(&out, _m);
  out.push_back(':');
  append_2digits(&out, _s);
  if (_ns != 0U) {
    out.push_back('.');
    uint32_t div = 100000000U;
    uint32_t rem = _ns;
    while (rem != 0U && div != 0U) {
      out.push_back(static_cast<char>('0' + (rem / div)));
      rem %= div;
      div /= 10U;
    }
  }
  return out;
}

inline bool parse_ymd_prefix(const std::string_view _sv,
                             std::chrono::year_month_day* _out) noexcept {
  unsigned y = 0;
  unsigned m = 0;
  unsigned d = 0;
  if (_sv.size() < 10 || _sv[4] != '-' || _sv[7] != '-' ||
      !parse_uint_digits(_sv, 0, 4, &y) || !parse_uint_digits(_sv, 5, 2, &m) ||
      !parse_uint_digits(_sv, 8, 2, &d)) {
    return false;
  }
  const auto ymd = std::chrono::year{static_cast<int>(y)} /
                   std::chrono::month{m} / std::chrono::day{d};
  if (!ymd.ok()) {
    return false;
  }
  *_out = ymd;
  return true;
}

inline bool parse_hms_exact(const std::string_view _sv, unsigned* _h,
                            unsigned* _m, unsigned* _s,
                            uint32_t* _ns) noexcept {
  unsigned h = 0;
  unsigned m = 0;
  unsigned s = 0;
  if (_sv.size() < 8 || _sv[2] != ':' || _sv[5] != ':' ||
      !parse_uint_digits(_sv, 0, 2, &h) || !parse_uint_digits(_sv, 3, 2, &m) ||
      !parse_uint_digits(_sv, 6, 2, &s) || h > 23U || m > 59U || s > 59U) {
    return false;
  }
  uint32_t ns = 0;
  if (_sv.size() > 8) {
    if (_sv[8] != '.' || _sv.size() == 9) {
      return false;
    }
    uint32_t scale = 100000000U;
    for (size_t i = 9; i < _sv.size(); ++i) {
      if (!is_ascii_digit(_sv[i])) {
        return false;
      }
      if (scale != 0U) {
        ns += static_cast<uint32_t>(_sv[i] - '0') * scale;
        scale /= 10U;
      }
    }
  }
  *_h = h;
  *_m = m;
  *_s = s;
  *_ns = ns;
  return true;
}

template <class R, class W, class T, class ProcessorsType>
Result<T> read_via_reflector(const R& _r,
                             const typename R::InputVarType& _var) noexcept {
  const auto wrap = [](auto&& _v) -> Result<T> {
    try {
      return Reflector<T>::to(std::forward<decltype(_v)>(_v));
    } catch (const std::exception& e) {
      return error(e.what());
    }
  };
  return parsing::Parser<R, W, typename Reflector<T>::ReflType,
                         ProcessorsType>::read(_r, _var)
      .and_then(wrap);
}

template <class R, class W, class T, class ProcessorsType, class P>
void write_via_reflector(const W& _w, const T& _val, const P& _parent) {
  parsing::Parser<R, W, typename Reflector<T>::ReflType, ProcessorsType>::write(
      _w, Reflector<T>::from(_val), _parent);
}

template <class R, class W, class T, class ProcessorsType>
parsing::schema::Type to_schema_or_string(
    std::map<std::string, parsing::schema::Type>* _definitions) {
  using DepT = std::conditional_t<std::is_void_v<ProcessorsType>, void, T>;
  if constexpr (has_read_reflector<DepT> || has_write_reflector<DepT>) {
    return parsing::Parser<R, W, typename Reflector<DepT>::ReflType,
                           ProcessorsType>::to_schema(_definitions);
  } else {
    return parsing::Parser<R, W, std::string, ProcessorsType>::to_schema(
        _definitions);
  }
}

}  // namespace rfl::internal::chrono

namespace rfl::parsing {

template <class T>
struct is_year_month_day : std::false_type {};

template <>
struct is_year_month_day<std::chrono::year_month_day> : std::true_type {};

template <class T>
constexpr bool is_year_month_day_v =
    is_year_month_day<std::remove_cvref_t<T>>::value;

template <class T>
struct is_hh_mm_ss : std::false_type {};

template <class Duration>
struct is_hh_mm_ss<std::chrono::hh_mm_ss<Duration>> : std::true_type {
  using duration = Duration;
};

template <class T>
constexpr bool is_hh_mm_ss_v = is_hh_mm_ss<std::remove_cvref_t<T>>::value;

template <class T>
struct is_local_time : std::false_type {};

template <class Duration>
struct is_local_time<std::chrono::time_point<std::chrono::local_t, Duration>>
    : std::true_type {
  using duration = Duration;
};

template <class T>
constexpr bool is_local_time_v = is_local_time<std::remove_cvref_t<T>>::value;

template <class R, class W, class ProcessorsType>
struct ParserYearMonthDay {
 public:
  using InputVarType = typename R::InputVarType;
  using Type = std::chrono::year_month_day;

  static Result<Type> read(const R& _r, const InputVarType& _var) noexcept {
    using DepT = std::conditional_t<std::is_void_v<ProcessorsType>, void, Type>;
    if constexpr (internal::has_read_reflector<DepT>) {
      return internal::chrono::read_via_reflector<R, W, DepT, ProcessorsType>(
          _r, _var);
    } else {
      return Parser<R, W, std::string, ProcessorsType>::read(_r, _var)
          .and_then(from_string);
    }
  }

  template <class P>
  static void write(const W& _w, const Type& _ymd, const P& _parent) {
    using DepT = std::conditional_t<std::is_void_v<ProcessorsType>, void, Type>;
    if constexpr (internal::has_write_reflector<DepT>) {
      internal::chrono::write_via_reflector<R, W, DepT, ProcessorsType>(
          _w, _ymd, _parent);
    } else {
      Parser<R, W, std::string, ProcessorsType>::write(
          _w, internal::chrono::format_ymd(_ymd), _parent);
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return internal::chrono::to_schema_or_string<R, W, Type, ProcessorsType>(
        _definitions);
  }

 private:
  static Result<Type> from_string(const std::string& _str) noexcept {
    Type ymd{};
    if (_str.size() != 10 || !internal::chrono::parse_ymd_prefix(_str, &ymd)) {
      return error("Could not parse std::chrono::year_month_day from '" + _str +
                   "'.");
    }
    return ymd;
  }
};

template <class R, class W, class Duration, class ProcessorsType>
struct ParserHhMmSs {
 public:
  using InputVarType = typename R::InputVarType;
  using Type = std::chrono::hh_mm_ss<Duration>;

  static Result<Type> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::has_read_reflector<Type>) {
      return internal::chrono::read_via_reflector<R, W, Type, ProcessorsType>(
          _r, _var);
    } else {
      return Parser<R, W, std::string, ProcessorsType>::read(_r, _var)
          .and_then(from_string);
    }
  }

  template <class P>
  static void write(const W& _w, const Type& _hms, const P& _parent) {
    if constexpr (internal::has_write_reflector<Type>) {
      internal::chrono::write_via_reflector<R, W, Type, ProcessorsType>(
          _w, _hms, _parent);
    } else {
      const auto ns = static_cast<uint32_t>(
          std::chrono::duration_cast<std::chrono::nanoseconds>(
              _hms.subseconds())
              .count());
      Parser<R, W, std::string, ProcessorsType>::write(
          _w,
          internal::chrono::format_hms(
              static_cast<unsigned>(_hms.hours().count()),
              static_cast<unsigned>(_hms.minutes().count()),
              static_cast<unsigned>(_hms.seconds().count()), ns),
          _parent);
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return internal::chrono::to_schema_or_string<R, W, Type, ProcessorsType>(
        _definitions);
  }

 private:
  static Result<Type> from_string(const std::string& _str) noexcept {
    unsigned h = 0;
    unsigned m = 0;
    unsigned s = 0;
    uint32_t ns = 0;
    if (!internal::chrono::parse_hms_exact(_str, &h, &m, &s, &ns)) {
      return error("Could not parse std::chrono::hh_mm_ss from '" + _str +
                   "'.");
    }
    return Type{std::chrono::duration_cast<Duration>(
        std::chrono::hours{h} + std::chrono::minutes{m} +
        std::chrono::seconds{s} + std::chrono::nanoseconds{ns})};
  }
};

template <class R, class W, class Duration, class ProcessorsType>
struct ParserLocalTime {
 public:
  using InputVarType = typename R::InputVarType;
  using Type = std::chrono::local_time<Duration>;

  static Result<Type> read(const R& _r, const InputVarType& _var) noexcept {
    if constexpr (internal::has_read_reflector<Type>) {
      return internal::chrono::read_via_reflector<R, W, Type, ProcessorsType>(
          _r, _var);
    } else {
      return Parser<R, W, std::string, ProcessorsType>::read(_r, _var)
          .and_then(from_string);
    }
  }

  template <class P>
  static void write(const W& _w, const Type& _tp, const P& _parent) {
    if constexpr (internal::has_write_reflector<Type>) {
      internal::chrono::write_via_reflector<R, W, Type, ProcessorsType>(
          _w, _tp, _parent);
    } else {
      const auto dp = std::chrono::floor<std::chrono::days>(_tp);
      const std::chrono::year_month_day ymd{dp};
      const auto tod_sec = std::chrono::floor<std::chrono::seconds>(_tp - dp);
      const auto tod_ns = static_cast<uint32_t>(
          std::chrono::duration_cast<std::chrono::nanoseconds>((_tp - dp) -
                                                               tod_sec)
              .count());
      const std::chrono::hh_mm_ss<std::chrono::seconds> hms{tod_sec};
      std::string out = internal::chrono::format_ymd(ymd);
      out.push_back('T');
      out += internal::chrono::format_hms(
          static_cast<unsigned>(hms.hours().count()),
          static_cast<unsigned>(hms.minutes().count()),
          static_cast<unsigned>(hms.seconds().count()), tod_ns);
      Parser<R, W, std::string, ProcessorsType>::write(_w, out, _parent);
    }
  }

  static schema::Type to_schema(
      std::map<std::string, schema::Type>* _definitions) {
    return internal::chrono::to_schema_or_string<R, W, Type, ProcessorsType>(
        _definitions);
  }

 private:
  static Result<Type> from_string(const std::string& _str) noexcept {
    std::chrono::year_month_day ymd{};
    if (_str.size() < 19 || !internal::chrono::parse_ymd_prefix(_str, &ymd)) {
      return error("Could not parse std::chrono::local_time from '" + _str +
                   "'.");
    }
    const char sep = _str[10];
    if (sep != 'T' && sep != 't' && sep != ' ') {
      return error("Could not parse std::chrono::local_time from '" + _str +
                   "'.");
    }
    unsigned h = 0;
    unsigned m = 0;
    unsigned s = 0;
    uint32_t ns = 0;
    if (!internal::chrono::parse_hms_exact(std::string_view(_str).substr(11),
                                           &h, &m, &s, &ns)) {
      return error("Could not parse std::chrono::local_time from '" + _str +
                   "'.");
    }
    const auto local_sec = std::chrono::local_days{ymd} +
                           std::chrono::hours{h} + std::chrono::minutes{m} +
                           std::chrono::seconds{s};
    return std::chrono::floor<Duration>(local_sec) +
           std::chrono::duration_cast<Duration>(std::chrono::nanoseconds{ns});
  }
};

}  // namespace rfl::parsing

#endif
