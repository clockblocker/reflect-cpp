#include <gtest/gtest.h>

#include <chrono>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_chrono_calendar {

struct Period {
  std::chrono::hh_mm_ss<std::chrono::seconds> start;
  std::chrono::hh_mm_ss<std::chrono::nanoseconds> end;
};

struct Schedule {
  std::string name;
  std::chrono::year_month_day day;
  std::chrono::hh_mm_ss<std::chrono::milliseconds> start;
  std::chrono::local_time<std::chrono::nanoseconds> local_dt;
  std::optional<std::chrono::hh_mm_ss<std::chrono::seconds>> optional_time;
  rfl::DefaultVal<std::chrono::year_month_day> default_day =
      std::chrono::year{2024} / std::chrono::February / std::chrono::day{29};
  std::vector<Period> periods;
};

struct DateOnly {
  std::chrono::year_month_day day;
};

struct TimeOnly {
  std::chrono::hh_mm_ss<std::chrono::nanoseconds> time;
};

struct LocalDateTimeOnly {
  std::chrono::local_time<std::chrono::nanoseconds> dt;
};

struct ConstDate {
  const std::chrono::year_month_day day;
};

TEST(json, test_chrono_calendar_round_trip) {
  using namespace std::chrono;
  const auto ymd = year{1987} / April / day{19};
  const auto sched = Schedule{
      .name = "Bart's birthday",
      .day = ymd,
      .start = hh_mm_ss<milliseconds>{8h + 30min + 15s + 250ms},
      .local_dt = local_days{ymd} + 8h + 30min + 15s + 500000000ns,
      .optional_time = hh_mm_ss<seconds>{23h + 59min + 59s},
      .default_day = year{2025} / January / day{1},
      .periods = {
          Period{.start = hh_mm_ss<seconds>{9h},
                 .end = hh_mm_ss<nanoseconds>{11h + 30min + 1ns}},
      }};

  const auto json = rfl::json::write(sched);
  EXPECT_NE(json.find(R"("day":"1987-04-19")"), std::string::npos) << json;
  EXPECT_NE(json.find(R"("start":"08:30:15.25")"), std::string::npos) << json;
  EXPECT_NE(json.find(R"("local_dt":"1987-04-19T08:30:15.5")"),
            std::string::npos)
      << json;
  EXPECT_NE(json.find(R"("end":"11:30:00.000000001")"), std::string::npos)
      << json;

  const auto res = rfl::json::read<Schedule>(json);
  ASSERT_TRUE(res && true) << res.error().what();
  EXPECT_EQ(res.value().day, sched.day);
  EXPECT_EQ(res.value().start.to_duration(), sched.start.to_duration());
  EXPECT_EQ(res.value().local_dt, sched.local_dt);
  ASSERT_TRUE(res.value().optional_time.has_value());
  EXPECT_EQ(res.value().optional_time->to_duration(),
            sched.optional_time->to_duration());
  EXPECT_EQ(res.value().default_day.value(), sched.default_day.value());
  ASSERT_EQ(res.value().periods.size(), 1U);
  EXPECT_EQ(res.value().periods[0].end.to_duration(),
            sched.periods[0].end.to_duration());
}

TEST(json, test_chrono_calendar_pre_epoch_and_separators) {
  using namespace std::chrono;
  // Pre-1970 local_time with fractional seconds.
  const auto pre_epoch = LocalDateTimeOnly{
      .dt = local_days{year{1969} / December / day{31}} + 23h + 59min + 59s +
            500000000ns};
  const auto json = rfl::json::write(pre_epoch);
  EXPECT_EQ(json, R"({"dt":"1969-12-31T23:59:59.5"})");

  const auto res = rfl::json::read<LocalDateTimeOnly>(json);
  ASSERT_TRUE(res && true) << res.error().what();
  EXPECT_EQ(res.value().dt, pre_epoch.dt);

  // Space and lowercase 't' separators are accepted per RFC 3339.
  const auto r_space =
      rfl::json::read<LocalDateTimeOnly>(R"({"dt":"1969-12-31 23:59:59.5"})");
  ASSERT_TRUE(r_space && true) << r_space.error().what();
  EXPECT_EQ(r_space.value().dt, pre_epoch.dt);

  const auto r_lower =
      rfl::json::read<LocalDateTimeOnly>(R"({"dt":"1969-12-31t23:59:59.5"})");
  ASSERT_TRUE(r_lower && true) << r_lower.error().what();
  EXPECT_EQ(r_lower.value().dt, pre_epoch.dt);
}

TEST(json, test_chrono_calendar_generic_schema_and_const) {
  using namespace std::chrono;
  const auto d = DateOnly{.day = year{2024} / February / day{29}};
  const auto gen = rfl::to_generic(d);
  const auto from_gen = rfl::from_generic<DateOnly>(gen);
  ASSERT_TRUE(from_gen && true) << from_gen.error().what();
  EXPECT_EQ(from_gen.value().day, d.day);

  const auto schema = rfl::json::to_schema<Schedule>();
  EXPECT_NE(schema.find(R"("default":"2024-02-29")"), std::string::npos)
      << schema;

  const auto cd = ConstDate{.day = year{2025} / March / day{15}};
  const auto cd_json = rfl::json::write(cd);
  const auto cd_back = rfl::json::read<ConstDate>(cd_json);
  ASSERT_TRUE(cd_back && true) << cd_back.error().what();
  EXPECT_EQ(cd_back.value().day, cd.day);
}

TEST(json, test_chrono_calendar_rejects_invalid_values) {
  // Invalid calendar dates.
  EXPECT_FALSE(rfl::json::read<DateOnly>(R"({"day":"2023-02-29"})"));
  EXPECT_FALSE(rfl::json::read<DateOnly>(R"({"day":"2024-13-01"})"));
  EXPECT_FALSE(rfl::json::read<DateOnly>(R"({"day":"2024-04-31"})"));
  EXPECT_FALSE(rfl::json::read<DateOnly>(R"({"day":"2024-01-01T00:00:00"})"));
  EXPECT_FALSE(rfl::json::read<DateOnly>(R"({"day":"2024-1-1"})"));

  // Invalid times.
  EXPECT_FALSE(rfl::json::read<TimeOnly>(R"({"time":"24:00:00"})"));
  EXPECT_FALSE(rfl::json::read<TimeOnly>(R"({"time":"08:60:00"})"));
  EXPECT_FALSE(rfl::json::read<TimeOnly>(R"({"time":"08:30:00."})"));
  EXPECT_FALSE(rfl::json::read<TimeOnly>(R"({"time":"08:30:00.123abc"})"));
  EXPECT_FALSE(rfl::json::read<TimeOnly>(R"({"time":"08:30:00Z"})"));

  // Local date-time must reject timezone offsets and bare dates/times.
  EXPECT_FALSE(
      rfl::json::read<LocalDateTimeOnly>(R"({"dt":"1987-04-19T08:30:15Z"})"));
  EXPECT_FALSE(rfl::json::read<LocalDateTimeOnly>(
      R"({"dt":"1987-04-19T08:30:15+08:00"})"));
  EXPECT_FALSE(rfl::json::read<LocalDateTimeOnly>(R"({"dt":"1987-04-19"})"));
  EXPECT_FALSE(rfl::json::read<LocalDateTimeOnly>(R"({"dt":"08:30:15"})"));
}

}  // namespace test_chrono_calendar
