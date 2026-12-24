#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <sstream>
#include <string>
#include <vector>

namespace {
using Policy = rfl::Int64AsString;

struct Counters {
  std::int64_t delta;
  std::uint64_t id;
  std::uint32_t count;
  std::string text;
  std::vector<std::uint64_t> history;
  std::optional<std::int64_t> maybe;
  rfl::Omittable<std::uint64_t> extra;
};

TEST(Int64AsString, DirectAndDomAgree) {
  static_assert(
      rfl::json::internal::use_direct_json_reader_v<Counters, Policy>);
  static_assert(
      rfl::json::internal::use_direct_json_writer_v<Counters, Policy>);
  const Counters value{
      INT64_MIN, UINT64_MAX, 42, "0007", {0, 9007199254740993ULL}, -1, 7ULL};
  const std::string wire =
      R"({"delta":"-9223372036854775808","id":"18446744073709551615","count":42,"text":"0007","history":["0","9007199254740993"],"maybe":"-1","extra":"7"})";
  EXPECT_EQ(rfl::json::write<Policy>(value), wire);
  EXPECT_EQ(
      (rfl::json::internal::write_dom_str_fallback<Counters, Policy>(value, 0)),
      wire);
  std::ostringstream stream;
  rfl::json::write<Policy>(value, stream);
  EXPECT_EQ(stream.str(), wire);
  const auto direct = rfl::json::read<Counters, Policy>(wire);
  const auto dom =
      rfl::json::internal::read_dom_fallback<Counters, Policy>(wire, 0);
  ASSERT_TRUE(direct) << direct.error().what();
  ASSERT_TRUE(dom) << dom.error().what();
  EXPECT_EQ(rfl::json::write<Policy>(*direct), wire);
  EXPECT_EQ(rfl::json::write<Policy>(*dom), wire);
  EXPECT_EQ(rfl::json::write(UINT64_MAX), "18446744073709551615");
  EXPECT_EQ(rfl::json::write<Policy>(std::uint32_t{42}), "42");
  EXPECT_EQ(rfl::json::write<rfl::Processors<Policy>>(0LL), R"("0")");
  EXPECT_EQ((rfl::json::read<std::int64_t, Policy>(R"("\u0037")").value()), 7);
}

TEST(Int64AsString, RejectsInvalidAndOutOfRange) {
  for (const auto* wire :
       {"1", "null", "true", R"("")", R"("00")", R"("-0")", R"("+2")",
        R"(" 3")", R"("7 ")", "\"7\\n\"", R"("1e2")", R"("0x10")", R"("3.4")",
        R"("18446744073709551616")"}) {
    EXPECT_FALSE((rfl::json::read<std::uint64_t, Policy>(wire))) << wire;
    EXPECT_FALSE((rfl::json::read<std::int64_t, Policy>(wire))) << wire;
    EXPECT_FALSE((rfl::json::internal::read_dom_fallback<std::uint64_t, Policy>(
        wire, 0)));
  }
  EXPECT_FALSE((rfl::json::read<std::uint64_t, Policy>(R"("-1")")));
  EXPECT_FALSE(
      (rfl::json::read<std::int64_t, Policy>(R"("-9223372036854775809")")));
  EXPECT_FALSE(
      (rfl::json::read<std::int64_t, Policy>(R"("9223372036854775808")")));
  using Positive = rfl::Validator<std::int64_t, rfl::Minimum<0>>;
  EXPECT_TRUE((rfl::json::read<Positive, Policy>(R"("0")")));
  EXPECT_FALSE((rfl::json::read<Positive, Policy>(R"("-1")")));
  EXPECT_FALSE((rfl::json::read<Positive, Policy>("1")));
}

TEST(Int64AsString, OpaqueValuesAndLargeArrays) {
  const auto dynamic = rfl::json::read<rfl::Generic>(R"({"n":17})").value();
  EXPECT_EQ((rfl::json::internal::write_dom_str_fallback<rfl::Generic, Policy>(
                dynamic, 0)),
            R"({"n":17})");
  std::vector<std::uint64_t> totals(4097, UINT64_MAX);
  const auto wire = rfl::json::write<Policy>(totals);
  EXPECT_EQ(wire.size(), 1u + 23u * totals.size());
  const auto decoded = rfl::json::read<decltype(totals), Policy>(wire);
  ASSERT_TRUE(decoded);
  EXPECT_EQ(*decoded, totals);
}

TEST(Int64AsString, SchemaKeepsSignednessAndDefaults) {
  struct Defaults {
    rfl::DefaultVal<std::uint64_t> total = UINT64_MAX;
    std::int64_t delta = 0;
    std::uint32_t page = 0;
  };
  const auto schema =
      rfl::json::to_schema<Defaults, rfl::IntegerBounds, Policy>();
  EXPECT_NE(schema.find(R"("format":"uint64")"), std::string::npos) << schema;
  EXPECT_NE(schema.find(R"("format":"int64")"), std::string::npos);
  EXPECT_NE(schema.find(R"("default":"18446744073709551615")"),
            std::string::npos);
  EXPECT_NE(schema.find(R"("maximum":4294967295)"), std::string::npos);
  EXPECT_EQ(schema.find(R"("maximum":18446744073709551615)"),
            std::string::npos);
}
}  // namespace
