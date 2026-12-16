#include <gtest/gtest.h>

#include <map>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_transform_enum_names {

enum class CostModel { t_count, two_qubit_gate_count, gate_count };
enum class CamelMode { fastPath, eraseQEC, twoStage };

struct ProfileConfig {
  CostModel costModel;
  CamelMode camelMode;
};

TEST(json, test_transform_enum_names_direct_read_write_and_schema) {
  const ProfileConfig cfg{
      .costModel = CostModel::two_qubit_gate_count,
      .camelMode = CamelMode::eraseQEC,
  };

  // Direct zero-yyjson write + read with EnumSnakeCaseToKebabCase
  const std::string kebab_json =
      rfl::json::write<rfl::CamelCaseToKebabCase, rfl::EnumSnakeCaseToKebabCase>(
          cfg);
  EXPECT_EQ(kebab_json,
            R"({"cost-model":"two-qubit-gate-count","camel-mode":"eraseQEC"})");

  const auto back =
      rfl::json::read<ProfileConfig, rfl::CamelCaseToKebabCase,
                      rfl::EnumSnakeCaseToKebabCase, rfl::EnumNamesOnly>(
          kebab_json);
  ASSERT_TRUE(back) << back.error().what();
  EXPECT_EQ(back->costModel, CostModel::two_qubit_gate_count);
  EXPECT_EQ(back->camelMode, CamelMode::eraseQEC);

  // Raw C++ name and numeric string rejected under EnumNamesOnly + transform,
  // and diagnostic lists the transformed allowed wire names.
  const auto bad =
      rfl::json::read<ProfileConfig, rfl::CamelCaseToKebabCase,
                      rfl::EnumSnakeCaseToKebabCase, rfl::EnumNamesOnly>(
          R"({"cost-model":"two_qubit_gate_count","camel-mode":"eraseQEC"})");
  ASSERT_FALSE(bad);
  EXPECT_NE(bad.error().what().find("two-qubit-gate-count"), std::string::npos)
      << bad.error().what();

  const auto bad_num =
      rfl::json::read<ProfileConfig, rfl::CamelCaseToKebabCase,
                      rfl::EnumSnakeCaseToKebabCase, rfl::EnumNamesOnly>(
          R"({"cost-model":"0","camel-mode":"eraseQEC"})");
  ASSERT_FALSE(bad_num);

  // CamelCaseToKebabCase enum transform (acronym-aware)
  EXPECT_EQ((rfl::enum_to_string<CamelMode, rfl::EnumCamelCaseToKebabCase>(
                CamelMode::eraseQEC)),
            "erase-qec");
  EXPECT_EQ((rfl::enum_to_string<CamelMode, rfl::EnumCamelCaseToKebabCase>(
                CamelMode::fastPath)),
            "fast-path");
  const auto parsed_camel =
      rfl::string_to_enum<CamelMode, true, rfl::EnumCamelCaseToKebabCase>(
          "erase-qec");
  ASSERT_TRUE(parsed_camel) << parsed_camel.error().what();
  EXPECT_EQ(*parsed_camel, CamelMode::eraseQEC);

  // Schema emits transformed wire names
  const std::string schema =
      rfl::json::to_schema<CostModel, rfl::EnumSnakeCaseToKebabCase>();
  EXPECT_NE(schema.find("two-qubit-gate-count"), std::string::npos);
  EXPECT_NE(schema.find("t-count"), std::string::npos);
  EXPECT_NE(schema.find("gate-count"), std::string::npos);
}

TEST(json, test_transform_enum_names_all_transforms_and_map_keys) {
  EXPECT_EQ((rfl::enum_to_string<CostModel, rfl::EnumSnakeCaseToCamelCase>(
                CostModel::two_qubit_gate_count)),
            "twoQubitGateCount");
  EXPECT_EQ((rfl::enum_to_string<CostModel, rfl::EnumSnakeCaseToPascalCase>(
                CostModel::two_qubit_gate_count)),
            "TwoQubitGateCount");
  EXPECT_EQ((rfl::enum_to_string<CamelMode, rfl::EnumCamelCaseToSnakeCase>(
                CamelMode::eraseQEC)),
            "erase_qec");
  EXPECT_EQ((rfl::enum_to_string<CamelMode, rfl::EnumToLowerCase>(
                CamelMode::fastPath)),
            "fastpath");
  EXPECT_EQ((rfl::enum_to_string<CostModel, rfl::EnumToUpperCase>(
                CostModel::t_count)),
            "T_COUNT");

  const std::map<CostModel, int> m{{CostModel::two_qubit_gate_count, 42}};
  const std::string mj =
      rfl::json::write<rfl::StringifyMapKeys, rfl::EnumSnakeCaseToKebabCase>(m);
  EXPECT_EQ(mj, R"({"two-qubit-gate-count":42})");
  const auto back =
      rfl::json::read<std::map<CostModel, int>, rfl::StringifyMapKeys,
                      rfl::EnumSnakeCaseToKebabCase, rfl::EnumNamesOnly>(mj);
  ASSERT_TRUE(back) << back.error().what();
  ASSERT_EQ(back->size(), 1u);
  EXPECT_EQ(back->at(CostModel::two_qubit_gate_count), 42);
}

}  // namespace test_transform_enum_names
