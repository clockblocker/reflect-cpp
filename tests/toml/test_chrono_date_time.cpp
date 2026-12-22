#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <rfl.hpp>
#include <rfl/toml.hpp>
#include <string>
#include <string_view>
#include <toml++/toml.hpp>
#include <vector>

#include "write_and_read.hpp"

namespace test_chrono_date_time {

struct Period {
  std::chrono::hh_mm_ss<std::chrono::seconds> start;
  std::chrono::hh_mm_ss<std::chrono::seconds> end;
};

struct Event {
  std::string name;
  std::chrono::year_month_day day;
  std::chrono::hh_mm_ss<std::chrono::seconds> start;
  std::chrono::local_time<std::chrono::seconds> local_date_time;
  std::chrono::sys_time<std::chrono::nanoseconds> offset_date_time;
  std::optional<std::chrono::hh_mm_ss<std::chrono::seconds>> optional_time;
  std::vector<Period> periods;
};

struct DateOnly {
  std::chrono::year_month_day value;
};

struct LocalDateTimeOnly {
  std::chrono::local_time<std::chrono::nanoseconds> value;
};

struct OffsetDateTimeOnly {
  std::chrono::sys_time<std::chrono::nanoseconds> value;
};

TEST(toml, test_chrono_date_time_round_trip) {
  using namespace std::chrono;
  const auto ymd = year{1987} / April / day{19};
  const auto event = Event{
      .name = "Bart's birthday",
      .day = ymd,
      .start = hh_mm_ss<seconds>{8h + 30min},
      .local_date_time = local_days{ymd} + 8h + 30min + 15s,
      .offset_date_time = sys_days{ymd} + 30min + 15s + 500000000ns,
      .optional_time = hh_mm_ss<seconds>{23h + 59min + 59s},
      .periods = {
          Period{.start = hh_mm_ss<seconds>{9h},
                 .end = hh_mm_ss<seconds>{11h + 30min}},
          Period{.start = hh_mm_ss<seconds>{13h + 30min},
                 .end = hh_mm_ss<seconds>{15h}},
      }};

  write_and_read<rfl::NativeTimePoints>(event);

  // Without rfl::NativeTimePoints, system_clock::time_point stays a string
  // (backwards-compatible default), while calendar types stay native.
  const auto default_serialized = rfl::toml::write(event);
  const auto default_table = toml::parse(default_serialized);
  EXPECT_TRUE(default_table["day"].is_date());
  EXPECT_TRUE(default_table["start"].is_time());
  EXPECT_TRUE(default_table["local_date_time"].is_date_time());
  EXPECT_TRUE(default_table["local_date_time"].as_date_time()->get().is_local());
  EXPECT_TRUE(default_table["offset_date_time"].is_string());

  // The exact same struct also converts cleanly through rfl::Generic.
  const auto generic = rfl::to_generic(event);
  const auto from_gen = rfl::from_generic<Event>(generic);
  ASSERT_TRUE(from_gen && true) << from_gen.error().what();
  EXPECT_EQ(from_gen.value().day, event.day);
  EXPECT_EQ(from_gen.value().local_date_time, event.local_date_time);
  EXPECT_EQ(from_gen.value().offset_date_time, event.offset_date_time);
}

TEST(toml, test_chrono_date_time_written_as_native_toml_values) {
  using namespace std::chrono;
  const auto ymd = year{1987} / April / day{19};
  const auto event = Event{
      .name = "Bart's birthday",
      .day = ymd,
      .start = hh_mm_ss<seconds>{8h + 30min},
      .local_date_time = local_days{ymd} + 8h + 30min + 15s,
      .offset_date_time = sys_days{ymd} + 30min + 15s + 500000000ns,
      .optional_time = std::nullopt,
      .periods = {}};

  const auto serialized = rfl::toml::write<rfl::NativeTimePoints>(event);
  const auto table = toml::parse(serialized);
  EXPECT_TRUE(table["day"].is_date());
  EXPECT_TRUE(table["start"].is_time());
  ASSERT_TRUE(table["local_date_time"].is_date_time());
  EXPECT_TRUE(table["local_date_time"].as_date_time()->get().is_local());
  ASSERT_TRUE(table["offset_date_time"].is_date_time());
  EXPECT_FALSE(table["offset_date_time"].as_date_time()->get().is_local());
}

TEST(toml, test_chrono_date_time_read_native_toml_values) {
  using namespace std::chrono;
  const std::string_view toml_string = R"(
name = "Bart's birthday"
day = 1987-04-19
start = 08:30:00
local_date_time = 1987-04-19T08:30:15
offset_date_time = 1987-04-19T08:30:15.5+08:00
periods = [
  { start = 09:00:00, end = 11:30:00 },
  { start = 13:30:00, end = 15:00:00 },
]
)";

  const auto res = rfl::toml::read<Event, rfl::NativeTimePoints>(toml_string);
  ASSERT_TRUE(res && true) << res.error().what();

  const auto& event = res.value();
  const auto ymd = year{1987} / April / day{19};
  EXPECT_EQ(event.day, ymd);
  EXPECT_EQ(event.start.to_duration(), 8h + 30min);
  EXPECT_EQ(event.local_date_time, local_days{ymd} + 8h + 30min + 15s);
  // 1987-04-19T08:30:15.5+08:00 == 1987-04-19T00:30:15.5Z
  EXPECT_EQ(event.offset_date_time, sys_days{ymd} + 30min + 15s + 500000000ns);
  EXPECT_FALSE(event.optional_time.has_value());
  ASSERT_EQ(event.periods.size(), 2U);
  EXPECT_EQ(event.periods[1].end.to_duration(), 15h);

  // Offset crossing midnight into previous day.
  const auto cross = rfl::toml::read<OffsetDateTimeOnly, rfl::NativeTimePoints>(
      "value = 1987-04-19T00:30:15.5+08:00\n");
  ASSERT_TRUE(cross && true) << cross.error().what();
  EXPECT_EQ(cross.value().value,
            sys_days{year{1987} / April / day{18}} + 16h + 30min + 15s +
                500000000ns);
}

TEST(toml, test_chrono_date_time_rejects_mismatched_kinds_and_null) {
  // Strings are rejected for native calendar types and NativeTimePoints.
  EXPECT_FALSE(rfl::toml::read<DateOnly>(R"(value = "1987-04-19")"));
  EXPECT_FALSE(rfl::toml::read<Period>(R"(
start = "08:30:00"
end = 10:15:00
)"));
  EXPECT_FALSE(
      rfl::toml::read<LocalDateTimeOnly>(R"(value = "1987-04-19T08:30:15")"));
  EXPECT_FALSE((rfl::toml::read<OffsetDateTimeOnly, rfl::NativeTimePoints>(
      R"(value = "1987-04-19T08:30:15Z")")));

  // Cross-kind mismatches are rejected.
  EXPECT_FALSE(rfl::toml::read<Period>(R"(
start = 1987-04-19
end = 10:15:00
)"));
  EXPECT_FALSE(rfl::toml::read<LocalDateTimeOnly>("value = 08:30:00"));
  EXPECT_FALSE(rfl::toml::read<LocalDateTimeOnly>("value = 1987-04-19"));
  EXPECT_FALSE(
      rfl::toml::read<LocalDateTimeOnly>("value = 1987-04-19T08:30:15+08:00"));
  EXPECT_FALSE((rfl::toml::read<OffsetDateTimeOnly, rfl::NativeTimePoints>(
      "value = 1987-04-19T08:30:15")));

  // Null TOML node returns an error rather than dereferencing nullptr.
  auto tbl = toml::parse("other = 1\n");
  EXPECT_FALSE(
      rfl::toml::read<std::chrono::year_month_day>(tbl["missing"].node()));
}

}  // namespace test_chrono_date_time
