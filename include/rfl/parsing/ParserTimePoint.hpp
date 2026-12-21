#ifndef RFL_PARSING_PARSER_TIME_POINT_HPP_
#define RFL_PARSING_PARSER_TIME_POINT_HPP_

#include <concepts>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <exception>
#include <map>
#include <optional>
#include <string>
#include <type_traits>

#include "../Result.hpp"
#include "../internal/exceptions.hpp"
#include "../internal/direct/TypeTraits.hpp"
#include "Parent.hpp"
#include "Parser_base.hpp"
#include "schema/Type_fwd.hpp"

namespace rfl::parsing {

template <class T>
struct is_time_point : std::false_type {};

template <class T>
  requires rfl::internal::direct::is_time_point_v<T>
struct is_time_point<T>
    : std::bool_constant <
      requires(const typename T::clock::time_point& _tp, std::time_t _t) {
  {T::clock::to_time_t(_tp)}->std::same_as<std::time_t>;
  {T::clock::from_time_t(_t)}->std::same_as<typename T::clock::time_point>;
}>{};

template <class T>
inline constexpr bool is_time_point_v =
    is_time_point<std::remove_cvref_t<T>>::value;

template <class R, class W, class TimePointType, class ProcessorsType>
struct ParserTimePoint {
 public:
  using InputVarType = typename R::InputVarType;

  using ParentType = Parent<W>;

  using Duration = typename TimePointType::duration;
  using Rep = typename Duration::rep;
  using Period = typename Duration::period;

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
  template <class SchemaType = schema::Type>
  static SchemaType to_schema(
      std::map<std::string, std::type_identity_t<SchemaType>>* _definitions) {
    return Parser<R, W, std::string, ProcessorsType>::to_schema(_definitions);
  }

 private:
  static constexpr std::intmax_t kNsPerSec = 1000000000LL;

  static constexpr std::intmax_t gcd_pos(std::intmax_t _a,
                                         std::intmax_t _b) noexcept {
    while (_b != 0) {
      const std::intmax_t t = _a % _b;
      _a = _b;
      _b = t;
    }
    return _a;
  }

  static std::string to_string(const TimePointType& _tp) {
    constexpr std::intmax_t kG = gcd_pos(Period::num, Period::den);
    constexpr std::intmax_t kPNum = Period::num / kG;
    constexpr std::intmax_t kPDen = Period::den / kG;
    constexpr std::intmax_t kG2 = gcd_pos(kNsPerSec, kPDen);
    constexpr std::intmax_t kMul = kPNum * (kNsPerSec / kG2);
    constexpr std::intmax_t kDiv = kPDen / kG2;

    const auto ticks = _tp.time_since_epoch().count();
    std::int64_t secs = 0;
    std::int64_t nsecs = 0;
    if constexpr (std::is_floating_point_v<Rep>) {
      const auto total_ns = static_cast<std::int64_t>(
          (static_cast<double>(ticks) * static_cast<double>(kMul)) /
          static_cast<double>(kDiv));
      secs = total_ns / kNsPerSec;
      nsecs = total_ns % kNsPerSec;
    } else if constexpr (kPDen == 1) {
      secs = static_cast<std::int64_t>(ticks) * kPNum;
      nsecs = 0;
    } else {
      const auto raw = static_cast<std::int64_t>(ticks);
      std::int64_t total_ns = 0;
      if constexpr (kMul == 1 && kDiv == 1) {
        total_ns = raw;
      } else if constexpr (kDiv == 1) {
        total_ns = raw * kMul;
      } else if constexpr (kMul == 1) {
        total_ns = raw / kDiv;
      } else {
#if defined(__SIZEOF_INT128__)
        total_ns = static_cast<std::int64_t>(
            (static_cast<__int128>(raw) * static_cast<__int128>(kMul)) /
            static_cast<__int128>(kDiv));
#else
        const std::int64_t q = raw / kDiv;
        const std::int64_t r = raw % kDiv;
        total_ns = q * kMul + (r * kMul) / kDiv;
#endif
      }
      secs = total_ns / kNsPerSec;
      nsecs = total_ns % kNsPerSec;
    }

    auto t = static_cast<std::time_t>(secs);
    std::tm tm{};
#if defined(_MSC_VER) || defined(__MINGW32__)
    gmtime_s(&tm, &t);
#else
    gmtime_r(&t, &tm);
#endif

    char buf[32];
    std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

    if (nsecs != 0) {
      char frac[16];
      // Write nanoseconds, then strip trailing zeros.
      std::snprintf(frac, sizeof(frac), ".%09lld",
                    static_cast<long long>(nsecs < 0 ? -nsecs : nsecs));
      auto len = std::strlen(frac);
      while (len > 1 && frac[len - 1] == '0') {
        --len;
      }
      frac[len] = '\0';
      return std::string(buf) + frac + "Z";
    }
    return std::string(buf) + "Z";
  }

  static TimePointType from_secs_and_ns(const std::int64_t _secs,
                                        const std::int64_t _frac_ns) noexcept {
    constexpr std::intmax_t kG = gcd_pos(Period::num, Period::den);
    constexpr std::intmax_t kPNum = Period::num / kG;
    constexpr std::intmax_t kPDen = Period::den / kG;
    constexpr std::intmax_t kG2 = gcd_pos(kNsPerSec, kPDen);
    constexpr std::intmax_t kMul = kPDen / kG2;
    constexpr std::intmax_t kDiv = kPNum * (kNsPerSec / kG2);

    if constexpr (std::is_floating_point_v<Rep>) {
      const double total_ns =
          static_cast<double>(_secs) * static_cast<double>(kNsPerSec) +
          static_cast<double>(_frac_ns);
      const double ticks =
          (total_ns * static_cast<double>(kMul)) / static_cast<double>(kDiv);
      return TimePointType(Duration(static_cast<Rep>(ticks)));
    } else {
#if defined(__SIZEOF_INT128__)
      const __int128 total_ns =
          static_cast<__int128>(_secs) * static_cast<__int128>(kNsPerSec) +
          static_cast<__int128>(_frac_ns);
      const __int128 ticks = (total_ns * static_cast<__int128>(kMul)) /
                             static_cast<__int128>(kDiv);
      return TimePointType(Duration(static_cast<Rep>(ticks)));
#else
      const std::int64_t total_ns = _secs * kNsPerSec + _frac_ns;
      const std::int64_t q = total_ns / kDiv;
      const std::int64_t r = total_ns % kDiv;
      const std::int64_t ticks = q * kMul + (r * kMul) / kDiv;
      return TimePointType(Duration(static_cast<Rep>(ticks)));
#endif
    }
  }

  static Result<TimePointType> from_string(const std::string& _str) noexcept {
#if RFL_HAS_EXCEPTIONS
    try {
#endif
      std::tm tm{};
      const char* str = _str.c_str();
      const char* rest = parse_datetime(str, &tm);
      if (!rest) {
        return error("Could not parse time point from '" + _str + "'.");
      }

      std::int64_t total_secs = static_cast<std::int64_t>(to_time_t(tm));
      std::int64_t frac_ns = 0;

      // Parse fractional seconds if present.
      if (*rest == '.') {
        ++rest;
        int digits = 0;
        while (*rest >= '0' && *rest <= '9' && digits < 9) {
          frac_ns = frac_ns * 10 + (*rest - '0');
          ++rest;
          ++digits;
        }
        // Pad to nanoseconds (9 digits).
        while (digits < 9) {
          frac_ns *= 10;
          ++digits;
        }
      }

      // Parse timezone: 'Z', '+HH:MM', '-HH:MM', or end of string.
      if (*rest == '+' || *rest == '-') {
        const auto offset_secs = parse_tz_offset_secs(rest);
        if (!offset_secs) {
          return error("Could not parse timezone offset from '" + _str + "'.");
        }
        total_secs -= *offset_secs;
      } else if (*rest != 'Z' && *rest != '\0') {
        return error("Could not parse time point from '" + _str +
                     "': expected 'Z', timezone offset, or end of string.");
      }

      return from_secs_and_ns(total_secs, frac_ns);
#if RFL_HAS_EXCEPTIONS
    } catch (const std::exception& e) {
      return error(e.what());
    } catch (...) {
      return error("Unknown exception while parsing time point.");
    }
#endif
  }

  static bool is_digit(const char c) noexcept { return c >= '0' && c <= '9'; }

  static int two_digits(const char* s) noexcept {
    return (s[0] - '0') * 10 + (s[1] - '0');
  }

  /// Parses a timezone offset like "+05:30" or "-08:00".
  /// Returns the offset in seconds, or std::nullopt on failure.
  static std::optional<std::int64_t> parse_tz_offset_secs(
      const char* _str) noexcept {
    if (*_str != '+' && *_str != '-') {
      return std::nullopt;
    }
    const std::int64_t sign = (*_str == '+') ? 1 : -1;
    ++_str;
    // Expect HH:MM or HHMM.
    if (!is_digit(_str[0]) || !is_digit(_str[1])) {
      return std::nullopt;
    }
    const int hours = two_digits(_str);
    _str += 2;
    if (*_str == ':') {
      ++_str;
    }
    if (!is_digit(_str[0]) || !is_digit(_str[1])) {
      return std::nullopt;
    }
    const int minutes = two_digits(_str);
    return sign * static_cast<std::int64_t>(hours * 60 + minutes) * 60;
  }

  /// Portable strict ISO-8601 "%Y-%m-%dT%H:%M:%S" parser (avoids <sstream> and
  /// platform-specific strptime / std::get_time differences).
  static const char* parse_datetime(const char* _str, std::tm* _tm) noexcept {
    if (!is_digit(_str[0]) || !is_digit(_str[1]) || !is_digit(_str[2]) ||
        !is_digit(_str[3]) || _str[4] != '-' || !is_digit(_str[5]) ||
        !is_digit(_str[6]) || _str[7] != '-' || !is_digit(_str[8]) ||
        !is_digit(_str[9]) || _str[10] != 'T' || !is_digit(_str[11]) ||
        !is_digit(_str[12]) || _str[13] != ':' || !is_digit(_str[14]) ||
        !is_digit(_str[15]) || _str[16] != ':' || !is_digit(_str[17]) ||
        !is_digit(_str[18])) {
      return nullptr;
    }
    const int year = two_digits(_str) * 100 + two_digits(_str + 2);
    const int month = two_digits(_str + 5);
    const int day = two_digits(_str + 8);
    const int hour = two_digits(_str + 11);
    const int minute = two_digits(_str + 14);
    const int second = two_digits(_str + 17);
    if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 ||
        minute > 59 || second > 60) {
      return nullptr;
    }
    _tm->tm_year = year - 1900;
    _tm->tm_mon = month - 1;
    _tm->tm_mday = day;
    _tm->tm_hour = hour;
    _tm->tm_min = minute;
    _tm->tm_sec = second;
    _tm->tm_isdst = 0;
    return _str + 19;
  }

  static std::time_t to_time_t(std::tm& _tm) noexcept {
#if defined(_MSC_VER) || defined(__MINGW32__)
    return _mkgmtime(&_tm);
#else
    return timegm(&_tm);
#endif
  }
};

}  // namespace rfl::parsing

#endif
