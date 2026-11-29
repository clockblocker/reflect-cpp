#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_transform_enum_names {

enum class CostModel {
  t_count,
  two_qubit_gate_count,
  gate_count,
};

enum class QuicStack {
  Mvfst,
  Picoquic,
  ProxygenQmux,
};

enum class HttpMethod {
  GET,
  POST,
  DELETE,
};

enum class Permissions {
  read_only = 1,
  write_all = 2,
};

inline Permissions operator|(Permissions _a, Permissions _b) {
  return static_cast<Permissions>(static_cast<int>(_a) | static_cast<int>(_b));
}

struct Config {
  CostModel cost_model;
  QuicStack stack;
  HttpMethod method;
};

struct FlagConfig {
  Permissions perms;
};

}  // namespace test_transform_enum_names

template <>
struct rfl::config::enum_descriptions<test_transform_enum_names::CostModel> {
  static constexpr bool has_descriptions = true;
  static std::string_view get(test_transform_enum_names::CostModel _v) {
    switch (_v) {
      case test_transform_enum_names::CostModel::t_count:
        return "T-gate count";
      case test_transform_enum_names::CostModel::two_qubit_gate_count:
        return "Two-qubit gate count";
      case test_transform_enum_names::CostModel::gate_count:
        return "Total gate count";
    }
    return "";
  }
};

namespace test_transform_enum_names {

TEST(json, test_transform_enum_names_roundtrip) {
  const auto cfg = Config{.cost_model = CostModel::two_qubit_gate_count,
                          .stack = QuicStack::ProxygenQmux,
                          .method = HttpMethod::POST};

  const auto kebab = rfl::json::write<rfl::EnumSnakeCaseToKebabCase>(cfg);
  EXPECT_NE(kebab.find("\"two-qubit-gate-count\""), std::string::npos);
  const auto back_kebab =
      rfl::json::read<Config, rfl::EnumSnakeCaseToKebabCase>(kebab).value();
  EXPECT_EQ(back_kebab.cost_model, CostModel::two_qubit_gate_count);

  const auto snake = rfl::json::write<rfl::EnumCamelCaseToSnakeCase>(cfg);
  EXPECT_NE(snake.find("\"proxygen_qmux\""), std::string::npos);
  const auto back_snake =
      rfl::json::read<Config, rfl::EnumCamelCaseToSnakeCase>(snake).value();
  EXPECT_EQ(back_snake.stack, QuicStack::ProxygenQmux);

  const auto lower = rfl::json::write<rfl::EnumToLowerCase>(cfg);
  EXPECT_NE(lower.find("\"post\""), std::string::npos);
  const auto back_lower =
      rfl::json::read<Config, rfl::EnumToLowerCase>(lower).value();
  EXPECT_EQ(back_lower.method, HttpMethod::POST);

  EXPECT_EQ((rfl::enum_to_string<CostModel, rfl::EnumSnakeCaseToCamelCase>(
                CostModel::two_qubit_gate_count)),
            "twoQubitGateCount");
  EXPECT_EQ((rfl::enum_to_string<CostModel, rfl::EnumSnakeCaseToPascalCase>(
                CostModel::two_qubit_gate_count)),
            "TwoQubitGateCount");
  EXPECT_EQ((rfl::enum_to_string<CostModel, rfl::EnumToUpperCase>(
                CostModel::t_count)),
            "T_COUNT");

  const auto parsed_sv =
      rfl::string_to_enum<CostModel, true, rfl::EnumSnakeCaseToKebabCase>(
          "two-qubit-gate-count");
  ASSERT_TRUE(parsed_sv.has_value());
  EXPECT_EQ(*parsed_sv, CostModel::two_qubit_gate_count);

  // EnumNamesOnly rejects raw C++ spelling when processor transforms it.
  const auto rejected =
      rfl::string_to_enum<CostModel, true, rfl::EnumSnakeCaseToKebabCase>(
          "two_qubit_gate_count");
  EXPECT_FALSE(rejected.has_value());
  EXPECT_NE(rejected.error().what().find("two-qubit-gate-count"),
            std::string::npos);
}

TEST(json, test_transform_enum_names_flags_and_schema) {
  const auto fcfg =
      FlagConfig{.perms = Permissions::read_only | Permissions::write_all};
  const auto js = rfl::json::write<rfl::EnumSnakeCaseToKebabCase>(fcfg);
  EXPECT_EQ(js, R"({"perms":"read-only|write-all"})");
  const auto back =
      rfl::json::read<FlagConfig, rfl::EnumSnakeCaseToKebabCase>(js).value();
  EXPECT_EQ(static_cast<int>(back.perms),
            static_cast<int>(Permissions::read_only | Permissions::write_all));

  // Schema honors transformed names including described enums.
  const auto schema =
      rfl::json::to_schema<Config, rfl::EnumSnakeCaseToKebabCase>();
  EXPECT_NE(schema.find("\"two-qubit-gate-count\""), std::string::npos);
  EXPECT_NE(schema.find("Two-qubit gate count"), std::string::npos);

  const auto snake_schema =
      rfl::json::to_schema<QuicStack, rfl::EnumCamelCaseToSnakeCase>();
  EXPECT_NE(snake_schema.find("\"proxygen_qmux\""), std::string::npos);
}

}  // namespace test_transform_enum_names
