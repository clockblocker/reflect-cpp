#ifndef RFL_INTERNAL_FORMAT_HELPERS_HPP_
#define RFL_INTERNAL_FORMAT_HELPERS_HPP_

#include <cstdint>
#include <ctime>
#include <string>

#include "../Result.hpp"
#include "../common.hpp"

namespace rfl::internal {

struct ParsedTimePoint {
  std::time_t epoch_sec = 0;
  std::int64_t frac_ns = 0;
  std::int64_t tz_offset_minutes = 0;
};

RFL_API std::string format_time_point_iso8601(std::int64_t _secs,
                                              std::int64_t _nsecs);

RFL_API Result<ParsedTimePoint> parse_time_point_iso8601(
    const std::string& _str) noexcept;

}  // namespace rfl::internal

#endif
