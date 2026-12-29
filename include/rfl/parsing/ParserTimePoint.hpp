#ifndef RFL_PARSING_PARSER_TIME_POINT_HPP_
#define RFL_PARSING_PARSER_TIME_POINT_HPP_

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../Result.hpp"
#include "../internal/float_checks.hpp"
#include "../internal/CleanAsciiStringView.hpp"
#include "../internal/exceptions.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "detail/checked_scale.hpp"
#include "detail/time_point_format.hpp"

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

  static consteval bool is_default_string_parser() noexcept {
    using StrParser = Parser<R, W, std::string, ProcessorsType>;
    if constexpr (requires { typename StrParser::DefaultDispatch; }) {
      return std::is_same_v<typename StrParser::DefaultDispatch, StrParser>;
    } else {
      return false;
    }
  }

  static Result<TimePointType> read(const R& _r, const InputVarType& _var) {
    if constexpr (is_default_string_parser()) {
      if constexpr (requires(const InputVarType& v, std::string_view& sv) {
                      v.try_clean_string_view(sv);
                    }) {
        std::string_view sv;
        if (_var.try_clean_string_view(sv)) [[likely]] {
          return from_string(sv);
        }
      }
      return _r.template to_basic_type<std::string>(_var).and_then(
          [](const std::string& _str) noexcept {
            return from_string(std::string_view(_str));
          });
    } else {
      return guarded_parser_read<Parser<R, W, std::string, ProcessorsType>>(
                 _r, _var)
          .and_then([](const std::string& _str) noexcept {
            return from_string(std::string_view(_str));
          });
    }
  }

  template <class P>
  static void write(const W& _w, const TimePointType& _tp, const P& _parent) {
    char buf[64];
    const std::size_t len = detail::format_time_point_iso8601_into(_tp, buf);
    const std::string_view sv(buf, len);
    if constexpr (is_default_string_parser() &&
                  requires { requires W::kDirectCleanAsciiWrite; }) {
      ParentType::add_value(_w, internal::CleanAsciiStringView{sv}, _parent);
    } else if constexpr (is_default_string_parser() &&
                         requires { requires W::kDirectStringViewWrite; }) {
      ParentType::add_value(_w, sv, _parent);
    } else {
      Parser<R, W, std::string, ProcessorsType>::write(
          _w, std::string(buf, len), _parent);
    }
  }

 private:
  static Result<TimePointType> from_string(
      const std::string_view _str) noexcept {
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      const char* p = _str.data();
      const char* const end = p + _str.size();

      bool neg_year = false;
      if (p < end && *p == '-') {
        neg_year = true;
        ++p;
      }
      // Require YYYY-MM-DDTHH:MM:SS (19 bytes).
      if (static_cast<std::size_t>(end - p) < 19U || !is_digit(p[0]) ||
          !is_digit(p[1]) || !is_digit(p[2]) || !is_digit(p[3]) ||
          p[4] != '-' || !is_digit(p[5]) || !is_digit(p[6]) || p[7] != '-' ||
          !is_digit(p[8]) || !is_digit(p[9]) || p[10] != 'T' ||
          !is_digit(p[11]) || !is_digit(p[12]) || p[13] != ':' ||
          !is_digit(p[14]) || !is_digit(p[15]) || p[16] != ':' ||
          !is_digit(p[17]) || !is_digit(p[18])) {
        return error("Could not parse time point from '" + std::string(_str) +
                     "'.");
      }

      const int year_abs = two_digits(p) * 100 + two_digits(p + 2);
      const int year_val = neg_year ? -year_abs : year_abs;
      const unsigned month_val = static_cast<unsigned>(two_digits(p + 5));
      const unsigned day_val = static_cast<unsigned>(two_digits(p + 8));
      const int hour_val = two_digits(p + 11);
      const int min_val = two_digits(p + 14);
      const int sec_val = two_digits(p + 17);
      p += 19;

      const std::chrono::year_month_day ymd{std::chrono::year{year_val},
                                            std::chrono::month{month_val},
                                            std::chrono::day{day_val}};
      if (!ymd.ok() || hour_val > 23 || min_val > 59 || sec_val > 59) {
        return error("Invalid calendar date or time in '" + std::string(_str) +
                     "'.");
      }

      const std::chrono::sys_seconds sec_tp =
          std::chrono::sys_days{ymd} + std::chrono::hours{hour_val} +
          std::chrono::minutes{min_val} + std::chrono::seconds{sec_val};

      // Parse optional fractional seconds ('.' must be followed by >= 1 digit;
      // digits beyond 9 are consumed and truncated to nanoseconds).
      std::uint64_t ns = 0;
      if (p < end && *p == '.') {
        ++p;
        bool has_digits = false;
        int digits = 0;
        while (p < end && is_digit(*p)) {
          has_digits = true;
          if (digits < 9) {
            ns = ns * 10U + static_cast<std::uint64_t>(*p - '0');
            ++digits;
          }
          ++p;
        }
        if (!has_digits) {
          return error("Could not parse time point from '" + std::string(_str) +
                       "': expected fractional digits after '.'.");
        }
        for (int i = digits; i < 9; ++i) {
          ns *= 10U;
        }
      }

      // Parse optional timezone: 'Z', '+HH:MM', '-HH:MM', '+HHMM', '-HHMM', or
      // end of string. Trailing characters (including embedded NUL) are
      // rejected.
      std::chrono::minutes tz_offset{0};
      if (p < end) {
        if (*p == 'Z') {
          ++p;
        } else if (*p == '+' || *p == '-') {
          const auto offset = parse_tz_offset(p, end);
          if (!offset) {
            return error("Could not parse timezone offset from '" +
                         std::string(_str) + "'.");
          }
          tz_offset = offset->first;
          p = offset->second;
        } else {
          return error("Could not parse time point from '" + std::string(_str) +
                       "': expected 'Z', timezone offset, or end of string.");
        }
      }
      if (p != end) {
        return error("Could not parse time point from '" + std::string(_str) +
                     "': unexpected trailing characters.");
      }

      const std::int64_t total_sec =
          (sec_tp - tz_offset).time_since_epoch().count();
      using Rep = typename Duration::rep;
      using Period = typename Duration::period;

      if constexpr (std::is_floating_point_v<Rep>) {
        const long double val = (static_cast<long double>(total_sec) +
                                 static_cast<long double>(ns) * 1e-9L) *
                                static_cast<long double>(Period::den) /
                                static_cast<long double>(Period::num);
        if (!internal::is_finite_fp(val) ||
            internal::fabs_fp(val) >
                static_cast<long double>((std::numeric_limits<Rep>::max)())) {
          return error("Time point overflows target duration type.");
        }
        return TimePointType{Duration{static_cast<Rep>(val)}};
      } else {
        bool neg = false;
        std::uint64_t ns_hi = 0;
        std::uint64_t ns_lo = 0;
        if (total_sec >= 0) {
          const auto p_ns = detail::mul_u64(
              static_cast<std::uint64_t>(total_sec), 1000000000ULL);
          ns_lo = p_ns.lo + ns;
          ns_hi = p_ns.hi + (ns_lo < p_ns.lo ? 1ULL : 0ULL);
        } else {
          neg = true;
          const std::uint64_t abs_sec =
              static_cast<std::uint64_t>(-total_sec);
          if (ns == 0U) {
            const auto p_ns = detail::mul_u64(abs_sec, 1000000000ULL);
            ns_hi = p_ns.hi;
            ns_lo = p_ns.lo;
          } else {
            const auto p_ns = detail::mul_u64(abs_sec - 1ULL, 1000000000ULL);
            const std::uint64_t add = 1000000000ULL - ns;
            ns_lo = p_ns.lo + add;
            ns_hi = p_ns.hi + (ns_lo < p_ns.lo ? 1ULL : 0ULL);
          }
        }

        const auto ticks_mag = detail::scale_u128_by_ratio<
            1ULL, 1000000000ULL, static_cast<std::uint64_t>(Period::num),
            static_cast<std::uint64_t>(Period::den)>(
            detail::U128{ns_hi, ns_lo});
        if (!ticks_mag) {
          return error("Time point overflows target duration type.");
        }
        const auto narrowed =
            detail::checked_narrow_to_rep<Rep>(neg, *ticks_mag);
        if (!narrowed) {
          return error("Time point overflows target duration type.");
        }
        return TimePointType{Duration{*narrowed}};
      }
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while parsing time point.");
    }
#endif
  }

  static constexpr bool is_digit(const char c) noexcept {
    return c >= '0' && c <= '9';
  }

  static constexpr int two_digits(const char* s) noexcept {
    return (s[0] - '0') * 10 + (s[1] - '0');
  }

  static std::optional<std::pair<std::chrono::minutes, const char*>>
  parse_tz_offset(const char* _str, const char* const _end) noexcept {
    if (_str >= _end || (*_str != '+' && *_str != '-')) {
      return std::nullopt;
    }
    const int sign = (*_str == '+') ? 1 : -1;
    ++_str;
    if (static_cast<std::size_t>(_end - _str) < 2U || !is_digit(_str[0]) ||
        !is_digit(_str[1])) {
      return std::nullopt;
    }
    const int hours = two_digits(_str);
    _str += 2;
    if (_str < _end && *_str == ':') {
      ++_str;
    }
    if (static_cast<std::size_t>(_end - _str) < 2U || !is_digit(_str[0]) ||
        !is_digit(_str[1])) {
      return std::nullopt;
    }
    const int minutes = two_digits(_str);
    _str += 2;
    if (hours > 23 || minutes > 59) {
      return std::nullopt;
    }
    return std::make_pair(std::chrono::minutes(sign * (hours * 60 + minutes)),
                          _str);
  }
};

}  // namespace rfl::parsing

#endif
