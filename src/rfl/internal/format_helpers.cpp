/*

MIT License

Copyright (c) 2023-2024 Code17 GmbH

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

#include "rfl/internal/format_helpers.hpp"

#include <clocale>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <exception>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>

namespace rfl::internal {

namespace {

bool is_iso_digit(const char _c) { return _c >= '0' && _c <= '9'; }

int parse_two_digits(const char* _s) {
  return (_s[0] - '0') * 10 + (_s[1] - '0');
}

std::optional<std::int64_t> parse_tz_offset_minutes(const char* _str) {
  if (*_str != '+' && *_str != '-') {
    return std::nullopt;
  }
  const int sign = (*_str == '+') ? 1 : -1;
  ++_str;
  if (!is_iso_digit(_str[0]) || !is_iso_digit(_str[1])) {
    return std::nullopt;
  }
  const int hours = parse_two_digits(_str);
  _str += 2;
  if (*_str == ':') {
    ++_str;
  }
  if (!is_iso_digit(_str[0]) || !is_iso_digit(_str[1])) {
    return std::nullopt;
  }
  const int minutes = parse_two_digits(_str);
  return static_cast<std::int64_t>(sign * (hours * 60 + minutes));
}

const char* parse_iso_datetime(const char* _str, std::tm* _tm) {
#if defined(_MSC_VER) || defined(__MINGW32__)
  std::istringstream input(_str);
  input.imbue(std::locale::classic());
  input >> std::get_time(_tm, "%Y-%m-%dT%H:%M:%S");
  if (input.fail()) {
    return nullptr;
  }
  const auto pos = input.tellg();
  if (pos == std::streampos(-1)) {
    return _str + std::strlen(_str);
  }
  return _str + static_cast<std::ptrdiff_t>(pos);
#else
  return strptime(_str, "%Y-%m-%dT%H:%M:%S", _tm);
#endif
}

std::time_t tm_to_utc_time_t(std::tm& _tm) {
#if defined(_MSC_VER) || defined(__MINGW32__)
  return _mkgmtime(&_tm);
#else
  return timegm(&_tm);
#endif
}

}  // namespace

std::string format_time_point_iso8601(const std::int64_t _secs,
                                      const std::int64_t _nsecs) {
  auto t = static_cast<std::time_t>(_secs);
  std::tm tm{};
#if defined(_MSC_VER) || defined(__MINGW32__)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif

  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &tm);

  if (_nsecs != 0) {
    char frac[24];
    const auto abs_ns = _nsecs < 0
                            ? 0ULL - static_cast<unsigned long long>(_nsecs)
                            : static_cast<unsigned long long>(_nsecs);
    std::snprintf(frac, sizeof(frac), ".%09llu", abs_ns);
    auto len = std::strlen(frac);
    while (len > 1 && frac[len - 1] == '0') {
      --len;
    }
    frac[len] = '\0';
    return std::string(buf) + frac + "Z";
  }
  return std::string(buf) + "Z";
}

Result<ParsedTimePoint> parse_time_point_iso8601(
    const std::string& _str) noexcept {
  try {
    std::tm tm{};
    const char* str = _str.c_str();
    const char* rest = parse_iso_datetime(str, &tm);
    if (!rest) {
      return error("Could not parse time point from '" + _str + "'.");
    }

    ParsedTimePoint out{};
    out.epoch_sec = tm_to_utc_time_t(tm);

    if (*rest == '.') {
      ++rest;
      long long frac = 0;
      int digits = 0;
      while (*rest >= '0' && *rest <= '9' && digits < 9) {
        frac = frac * 10 + (*rest - '0');
        ++rest;
        ++digits;
      }
      while (digits < 9) {
        frac *= 10;
        ++digits;
      }
      while (digits > 9) {
        frac /= 10;
        --digits;
      }
      out.frac_ns = static_cast<std::int64_t>(frac);
    }

    if (*rest == '+' || *rest == '-') {
      const auto offset = parse_tz_offset_minutes(rest);
      if (!offset) {
        return error("Could not parse timezone offset from '" + _str + "'.");
      }
      out.tz_offset_minutes = *offset;
    } else if (*rest != 'Z' && *rest != '\0') {
      return error("Could not parse time point from '" + _str +
                   "': expected 'Z', timezone offset, or end of string.");
    }

    return out;
  } catch (const std::exception& e) {
    return error(e.what());
  } catch (...) {
    return error("Unknown exception while parsing time point.");
  }
}

}  // namespace rfl::internal
