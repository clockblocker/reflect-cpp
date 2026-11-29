#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_json_flags {

struct Config {
  std::string name;
  int port;
  std::vector<std::string> hosts;
};

struct FloatingValues {
  double pos_inf;
  double nan_val;
};

struct OptionalFloatingValues {
  std::optional<double> pos_inf;
  std::optional<double> nan_val;
};

TEST(json, test_json_flags_values_disambiguated) {
  static_assert(rfl::json::pretty == YYJSON_WRITE_PRETTY);
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000700
  static_assert(rfl::json::pretty_two_spaces == YYJSON_WRITE_PRETTY_TWO_SPACES);
#endif
  static_assert(rfl::json::escape_unicode == YYJSON_WRITE_ESCAPE_UNICODE);
  static_assert(rfl::json::escape_slashes == YYJSON_WRITE_ESCAPE_SLASHES);
  static_assert(rfl::json::write_allow_inf_and_nan ==
                YYJSON_WRITE_ALLOW_INF_AND_NAN);
  static_assert(rfl::json::inf_and_nan_as_null ==
                YYJSON_WRITE_INF_AND_NAN_AS_NULL);
  static_assert(rfl::json::write_allow_invalid_unicode ==
                YYJSON_WRITE_ALLOW_INVALID_UNICODE);
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000900
  static_assert(rfl::json::newline_at_end == YYJSON_WRITE_NEWLINE_AT_END);
#endif

  static_assert(rfl::json::stop_when_done == YYJSON_READ_STOP_WHEN_DONE);
  static_assert(rfl::json::allow_trailing_commas ==
                YYJSON_READ_ALLOW_TRAILING_COMMAS);
  static_assert(rfl::json::allow_comments == YYJSON_READ_ALLOW_COMMENTS);
  static_assert(rfl::json::read_allow_inf_and_nan ==
                YYJSON_READ_ALLOW_INF_AND_NAN);
  static_assert(rfl::json::read_allow_invalid_unicode ==
                YYJSON_READ_ALLOW_INVALID_UNICODE);
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000B00
  static_assert(rfl::json::allow_bom == YYJSON_READ_ALLOW_BOM);
#endif
  static_assert(rfl::json::jsonc ==
                (YYJSON_READ_ALLOW_COMMENTS | YYJSON_READ_ALLOW_TRAILING_COMMAS));
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000C00
  static_assert(rfl::json::allow_ext_number == YYJSON_READ_ALLOW_EXT_NUMBER);
  static_assert(rfl::json::allow_ext_escape == YYJSON_READ_ALLOW_EXT_ESCAPE);
  static_assert(rfl::json::allow_ext_whitespace ==
                YYJSON_READ_ALLOW_EXT_WHITESPACE);
  static_assert(rfl::json::allow_single_quoted_str ==
                YYJSON_READ_ALLOW_SINGLE_QUOTED_STR);
  static_assert(rfl::json::allow_unquoted_key ==
                YYJSON_READ_ALLOW_UNQUOTED_KEY);
  static_assert(rfl::json::json5 == YYJSON_READ_JSON5);
#endif

  static_assert(rfl::json::read_allow_inf_and_nan !=
                rfl::json::write_allow_inf_and_nan);
  static_assert(rfl::json::read_allow_invalid_unicode !=
                rfl::json::write_allow_invalid_unicode);
  SUCCEED();
}

TEST(json, test_json_flags_jsonc) {
  const std::string input =
      "{\n  // line comment\n  \"name\": \"app\",\n"
      "  /* block comment */ \"port\": 8080,\n  \"hosts\": [\"localhost\",],\n}";
  EXPECT_FALSE(rfl::json::read<Config>(input).has_value());
  const auto res = rfl::json::read<Config>(input, rfl::json::jsonc);
  ASSERT_TRUE(res.has_value());
  EXPECT_EQ(res->name, "app");
  EXPECT_EQ(res->port, 8080);
  EXPECT_EQ(res->hosts, (std::vector<std::string>{"localhost"}));
}

TEST(json, test_json_flags_pretty_and_newline) {
  const auto cfg = Config{.name = "app", .port = 8080, .hosts = {"a"}};
#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000700
  const std::string expected_two =
      "{\n  \"name\": \"app\",\n  \"port\": 8080,\n  \"hosts\": [\n    \"a\"\n  ]\n}";
  EXPECT_EQ(rfl::json::write(cfg, rfl::json::pretty_two_spaces), expected_two);
#if YYJSON_VERSION_HEX >= 0x000900
  EXPECT_EQ(rfl::json::write(
                cfg, rfl::json::pretty_two_spaces | rfl::json::newline_at_end),
            expected_two + "\n");
#endif
#endif
}

TEST(json, test_json_flags_inf_and_nan) {
  const FloatingValues vals{std::numeric_limits<double>::infinity(),
                            std::numeric_limits<double>::quiet_NaN()};
  const auto written =
      rfl::json::write(vals, rfl::json::write_allow_inf_and_nan);
  EXPECT_EQ(written, R"({"pos_inf":Infinity,"nan_val":NaN})");

  const auto reparsed = rfl::json::read<FloatingValues>(
      written, rfl::json::read_allow_inf_and_nan);
  ASSERT_TRUE(reparsed.has_value());
  EXPECT_TRUE(std::isinf(reparsed->pos_inf) && reparsed->pos_inf > 0);
  EXPECT_TRUE(std::isnan(reparsed->nan_val));

  const auto as_null = rfl::json::write(vals, rfl::json::inf_and_nan_as_null);
  EXPECT_EQ(as_null, R"({"pos_inf":null,"nan_val":null})");
  const auto opt = rfl::json::read<OptionalFloatingValues>(as_null);
  ASSERT_TRUE(opt.has_value());
  EXPECT_FALSE(opt->pos_inf.has_value());
  EXPECT_FALSE(opt->nan_val.has_value());
}

#if defined(YYJSON_VERSION_HEX) && YYJSON_VERSION_HEX >= 0x000C00
TEST(json, test_json_flags_json5) {
  const std::string input = "{name: 'app', port: 0x1F90, hosts: ['a',],}";
  EXPECT_FALSE(rfl::json::read<Config>(input).has_value());
  const auto res = rfl::json::read<Config>(input, rfl::json::json5);
  ASSERT_TRUE(res.has_value());
  EXPECT_EQ(res->name, "app");
  EXPECT_EQ(res->port, 8080);
  EXPECT_EQ(res->hosts, (std::vector<std::string>{"a"}));
}
#endif

}  // namespace test_json_flags
