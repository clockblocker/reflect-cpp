#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <rfl.hpp>
#include <rfl/generic/read.hpp>
#include <rfl/generic/write.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace test_r5_178_timepoint {

template <class Duration>
using SysTp = std::chrono::time_point<std::chrono::system_clock, Duration>;

using TpSec = SysTp<std::chrono::seconds>;
using TpMs = SysTp<std::chrono::milliseconds>;
using TpUs = SysTp<std::chrono::microseconds>;
using TpNs = SysTp<std::chrono::nanoseconds>;
using TpDbl = SysTp<std::chrono::duration<double>>;

struct MultiPrecisionRecord {
  TpSec s;
  TpMs ms;
  TpUs us;
  TpNs ns;
};

struct TimeSeries {
  std::string label;
  std::vector<TpNs> samples;
};

TEST(json_r5_178, epoch_and_subsecond_precisions) {
  // Unix epoch across all precisions: no fractional component, trailing 'Z'.
  const MultiPrecisionRecord epoch{
      .s = TpSec{std::chrono::seconds{0}},
      .ms = TpMs{std::chrono::milliseconds{0}},
      .us = TpUs{std::chrono::microseconds{0}},
      .ns = TpNs{std::chrono::nanoseconds{0}},
  };
  const std::string epoch_json = rfl::json::write(epoch);
  EXPECT_EQ(epoch_json,
            R"({"s":"1970-01-01T00:00:00Z","ms":"1970-01-01T00:00:00Z",)"
            R"("us":"1970-01-01T00:00:00Z","ns":"1970-01-01T00:00:00Z"})");

  const auto parsed_epoch = rfl::json::read<MultiPrecisionRecord>(epoch_json);
  ASSERT_TRUE(parsed_epoch) << parsed_epoch.error().what();
  EXPECT_EQ(parsed_epoch->s, epoch.s);
  EXPECT_EQ(parsed_epoch->ms, epoch.ms);
  EXPECT_EQ(parsed_epoch->us, epoch.us);
  EXPECT_EQ(parsed_epoch->ns, epoch.ns);

  // Fractional formatting + trailing-zero trimming for s / ms / us / ns.
  const std::chrono::sys_seconds base =
      std::chrono::sys_days{std::chrono::year{2024} / std::chrono::January /
                            15} +
      std::chrono::hours{12} + std::chrono::minutes{34} +
      std::chrono::seconds{56};

  const MultiPrecisionRecord frac{
      .s = base,
      .ms = base + std::chrono::milliseconds{500},
      .us = base + std::chrono::microseconds{123400},
      .ns = base + std::chrono::nanoseconds{1},
  };
  const std::string frac_json = rfl::json::write(frac);
  EXPECT_EQ(frac_json,
            R"({"s":"2024-01-15T12:34:56Z","ms":"2024-01-15T12:34:56.5Z",)"
            R"("us":"2024-01-15T12:34:56.1234Z",)"
            R"("ns":"2024-01-15T12:34:56.000000001Z"})");

  const auto parsed_frac = rfl::json::read<MultiPrecisionRecord>(frac_json);
  ASSERT_TRUE(parsed_frac) << parsed_frac.error().what();
  EXPECT_EQ(parsed_frac->s, frac.s);
  EXPECT_EQ(parsed_frac->ms, frac.ms);
  EXPECT_EQ(parsed_frac->us, frac.us);
  EXPECT_EQ(parsed_frac->ns, frac.ns);

  // Root-level and array-element paths (CleanAsciiStringView fast path).
  const TpNs full_ns = base + std::chrono::nanoseconds{123456789};
  const std::string root_json = rfl::json::write(full_ns);
  EXPECT_EQ(root_json, R"("2024-01-15T12:34:56.123456789Z")");
  const auto parsed_root = rfl::json::read<TpNs>(root_json);
  ASSERT_TRUE(parsed_root) << parsed_root.error().what();
  EXPECT_EQ(*parsed_root, full_ns);

  const TimeSeries series{
      .label = "tick",
      .samples = {TpNs{std::chrono::nanoseconds{0}},
                  base + std::chrono::nanoseconds{100000000}, full_ns},
  };
  const std::string series_json = rfl::json::write(series);
  EXPECT_EQ(series_json,
            R"({"label":"tick","samples":["1970-01-01T00:00:00Z",)"
            R"("2024-01-15T12:34:56.1Z","2024-01-15T12:34:56.123456789Z"]})");
  const auto parsed_series = rfl::json::read<TimeSeries>(series_json);
  ASSERT_TRUE(parsed_series) << parsed_series.error().what();
  EXPECT_EQ(parsed_series->samples, series.samples);

  // Floating-point duration round-trip.
  const TpDbl fp_tp{std::chrono::duration<double>{1705320000.25}};
  const std::string fp_json = rfl::json::write(fp_tp);
  EXPECT_EQ(fp_json, R"("2024-01-15T12:00:00.25Z")");
  const auto parsed_fp = rfl::json::read<TpDbl>(fp_json);
  ASSERT_TRUE(parsed_fp) << parsed_fp.error().what();
  EXPECT_DOUBLE_EQ(parsed_fp->time_since_epoch().count(), 1705320000.25);

  // Digits beyond 9 fractional places are truncated to nanoseconds.
  const auto extra_digits =
      rfl::json::read<TpNs>(R"("2024-01-15T12:34:56.123456789987Z")");
  ASSERT_TRUE(extra_digits) << extra_digits.error().what();
  EXPECT_EQ(*extra_digits, full_ns);
}

TEST(json_r5_178, pre_1970_negative_years_and_bounds) {
  // Exact negative second before epoch: 1969-12-31T23:59:59Z (-1s).
  const TpSec minus_1s{std::chrono::seconds{-1}};
  EXPECT_EQ(rfl::json::write(minus_1s), R"("1969-12-31T23:59:59Z")");
  const auto p_m1s = rfl::json::read<TpSec>(R"("1969-12-31T23:59:59Z")");
  ASSERT_TRUE(p_m1s) << p_m1s.error().what();
  EXPECT_EQ(*p_m1s, minus_1s);

  // Pre-1970 with fractional seconds: -750ms == 1969-12-31T23:59:59.25Z.
  const TpMs minus_750ms{std::chrono::milliseconds{-750}};
  const std::string m750_json = rfl::json::write(minus_750ms);
  EXPECT_EQ(m750_json, R"("1969-12-31T23:59:59.25Z")");
  const auto p_m750 = rfl::json::read<TpMs>(m750_json);
  ASSERT_TRUE(p_m750) << p_m750.error().what();
  EXPECT_EQ(*p_m750, minus_750ms);

  // Pre-1970 -1ns == 1969-12-31T23:59:59.999999999Z.
  const TpNs minus_1ns{std::chrono::nanoseconds{-1}};
  const std::string m1ns_json = rfl::json::write(minus_1ns);
  EXPECT_EQ(m1ns_json, R"("1969-12-31T23:59:59.999999999Z")");
  const auto p_m1ns = rfl::json::read<TpNs>(m1ns_json);
  ASSERT_TRUE(p_m1ns) << p_m1ns.error().what();
  EXPECT_EQ(*p_m1ns, minus_1ns);

  // Year 0000 and negative years (-0001, -9999) + upper bound (9999).
  const TpSec y0 =
      std::chrono::sys_days{std::chrono::year{0} / std::chrono::January / 1};
  EXPECT_EQ(rfl::json::write(y0), R"("0000-01-01T00:00:00Z")");
  const auto p_y0 = rfl::json::read<TpSec>(R"("0000-01-01T00:00:00Z")");
  ASSERT_TRUE(p_y0) << p_y0.error().what();
  EXPECT_EQ(*p_y0, y0);

  const TpMs y_neg =
      std::chrono::sys_days{std::chrono::year{-500} / std::chrono::June / 15} +
      std::chrono::hours{8} + std::chrono::minutes{9} +
      std::chrono::seconds{10} + std::chrono::milliseconds{500};
  const std::string y_neg_json = rfl::json::write(y_neg);
  EXPECT_EQ(y_neg_json, R"("-0500-06-15T08:09:10.5Z")");
  const auto p_y_neg = rfl::json::read<TpMs>(y_neg_json);
  ASSERT_TRUE(p_y_neg) << p_y_neg.error().what();
  EXPECT_EQ(*p_y_neg, y_neg);

  const TpSec y_max =
      std::chrono::sys_days{std::chrono::year{9999} / std::chrono::December /
                            31} +
      std::chrono::hours{23} + std::chrono::minutes{59} +
      std::chrono::seconds{59};
  EXPECT_EQ(rfl::json::write(y_max), R"("9999-12-31T23:59:59Z")");
  const auto p_ymax = rfl::json::read<TpSec>(R"("9999-12-31T23:59:59Z")");
  ASSERT_TRUE(p_ymax) << p_ymax.error().what();
  EXPECT_EQ(*p_ymax, y_max);

  // Verify stack-buffer helper matches format_time_point_iso8601 byte-for-byte.
  char stack_buf[64];
  const std::size_t n =
      rfl::parsing::detail::format_time_point_iso8601_into(y_neg, stack_buf);
  EXPECT_EQ(std::string_view(stack_buf, n),
            rfl::parsing::detail::format_time_point_iso8601(y_neg));
}

TEST(json_r5_178, leap_years_and_invalid_iso8601) {
  // Valid leap days: 2000 (div by 400) and 2024 (div by 4).
  const auto leap_2000 = rfl::json::read<TpSec>(R"("2000-02-29T12:34:56Z")");
  ASSERT_TRUE(leap_2000) << leap_2000.error().what();
  EXPECT_EQ(rfl::json::write(*leap_2000), R"("2000-02-29T12:34:56Z")");

  const auto leap_2024 =
      rfl::json::read<TpNs>(R"("2024-02-29T23:59:59.999999999Z")");
  ASSERT_TRUE(leap_2024) << leap_2024.error().what();
  EXPECT_EQ(rfl::json::write(*leap_2024),
            R"("2024-02-29T23:59:59.999999999Z")");

  // Non-leap years: 2023 and 1900 (div by 100 but not 400) must be rejected.
  EXPECT_FALSE(rfl::json::read<TpSec>(R"("2023-02-29T00:00:00Z")").has_value());
  EXPECT_FALSE(rfl::json::read<TpSec>(R"("1900-02-29T00:00:00Z")").has_value());

  // Malformed ISO-8601 strings and wrong JSON types must fail cleanly.
  const std::vector<std::string> bad_inputs = {
      R"("")",
      R"("2024-01-15")",
      R"("2024/01/15T10:30:00Z")",
      R"("2024-13-01T00:00:00Z")",
      R"("2024-01-32T00:00:00Z")",
      R"("2024-01-15T24:00:00Z")",
      R"("2024-01-15T10:60:00Z")",
      R"("2024-01-15T10:30:60Z")",
      R"("2024-01-15T10:30:00.Z")",
      R"("2024-01-15T10:30:00+24:00")",
      R"("2024-01-15T10:30:00-00:60")",
      R"("2024-01-15T10:30:00+05")",
      R"("2024-01-15T10:30:00Zextra")",
      R"("2024-01-15T10:30:00Z\u0000")",
      R"(1705320000)",
      R"(null)",
      R"(true)",
      R"({})",
  };
  for (const auto& bad : bad_inputs) {
    EXPECT_FALSE(rfl::json::read<TpNs>(bad).has_value())
        << "Expected parse failure for: " << bad;
  }
}

TEST(json_r5_178, escaped_json_timestamps_fallback) {
  // Escaped JSON strings have kind == EscapedStr, forcing fallback from
  // try_clean_string_view to to_basic_type<std::string>.
  const auto escaped_z =
      rfl::json::read<TpMs>(R"("2024-01-15T10:30:00.125\u005a")");
  ASSERT_TRUE(escaped_z) << escaped_z.error().what();
  const auto clean_z = rfl::json::read<TpMs>(R"("2024-01-15T10:30:00.125Z")");
  ASSERT_TRUE(clean_z) << clean_z.error().what();
  EXPECT_EQ(*escaped_z, *clean_z);

  // Escaped '-' and '+' with timezone offset.
  const auto escaped_tz = rfl::json::read<TpSec>(
      R"("2024\u002d01\u002d15T12:30:00\u002b02:00")");
  ASSERT_TRUE(escaped_tz) << escaped_tz.error().what();
  const auto expected_utc = rfl::json::read<TpSec>(R"("2024-01-15T10:30:00Z")");
  ASSERT_TRUE(expected_utc) << expected_utc.error().what();
  EXPECT_EQ(*escaped_tz, *expected_utc);

  // Escaped invalid calendar date still fails cleanly.
  EXPECT_FALSE(
      rfl::json::read<TpSec>(R"("2023-02-29T10:30:00\u005a")").has_value());
}

TEST(json_r5_178, generic_non_json_round_trip) {
  // Exercises non-JSON writer (without kDirectCleanAsciiWrite) and non-JSON
  // reader (without try_clean_string_view).
  const std::chrono::sys_seconds base =
      std::chrono::sys_days{std::chrono::year{2024} / std::chrono::February /
                            29} +
      std::chrono::hours{6} + std::chrono::minutes{7} + std::chrono::seconds{8};

  const MultiPrecisionRecord orig{
      .s = base,
      .ms = TpMs{std::chrono::milliseconds{-750}},
      .us = base + std::chrono::microseconds{42},
      .ns = base + std::chrono::nanoseconds{987654321},
  };

  const rfl::Generic gen = rfl::generic::write(orig);
  const auto obj = gen.to_object();
  ASSERT_TRUE(obj);
  EXPECT_EQ(obj->get("s").value().to_string().value(), "2024-02-29T06:07:08Z");
  EXPECT_EQ(obj->get("ms").value().to_string().value(),
            "1969-12-31T23:59:59.25Z");
  EXPECT_EQ(obj->get("us").value().to_string().value(),
            "2024-02-29T06:07:08.000042Z");
  EXPECT_EQ(obj->get("ns").value().to_string().value(),
            "2024-02-29T06:07:08.987654321Z");

  const auto round_tripped = rfl::generic::read<MultiPrecisionRecord>(gen);
  ASSERT_TRUE(round_tripped) << round_tripped.error().what();
  EXPECT_EQ(round_tripped->s, orig.s);
  EXPECT_EQ(round_tripped->ms, orig.ms);
  EXPECT_EQ(round_tripped->us, orig.us);
  EXPECT_EQ(round_tripped->ns, orig.ns);

  // Invalid Generic string and non-string fail cleanly on generic::read.
  EXPECT_FALSE(
      rfl::generic::read<TpSec>(rfl::Generic("not-a-timestamp")).has_value());
  EXPECT_FALSE(rfl::generic::read<TpSec>(rfl::Generic(42)).has_value());
}

}  // namespace test_r5_178_timepoint
