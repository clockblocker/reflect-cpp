#include <gtest/gtest.h>

#include <array>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>

namespace test_enum_names_trait {

enum class CompilerFlag {
  no_opt,
  dep_analysis,
  cxx_standard,
  nvqpp_driver,
  custom_high = 5000,
};

enum class Action { read_only, write_all, wildcard };

}  // namespace test_enum_names_trait

template <>
struct rfl::EnumNames<test_enum_names_trait::CompilerFlag> {
  static constexpr auto transform = rfl::EnumNameTransform::snake_to_kebab;
  static constexpr std::array<
      rfl::EnumOverride<test_enum_names_trait::CompilerFlag>, 3>
      overrides = {{
          {test_enum_names_trait::CompilerFlag::cxx_standard, "c++20"},
          {test_enum_names_trait::CompilerFlag::nvqpp_driver, "nvq++"},
          {test_enum_names_trait::CompilerFlag::custom_high, "cudaq-high"},
      }};
};

template <>
struct rfl::EnumNames<test_enum_names_trait::Action> {
  static constexpr std::array<rfl::EnumOverride<test_enum_names_trait::Action>,
                              1>
      overrides = {{
          {test_enum_names_trait::Action::wildcard, "*"},
      }};
};

namespace test_enum_names_trait {

struct BuildProfile {
  CompilerFlag flag;
  Action action;
};

TEST(json, test_enum_names_trait_direct_json_non_identifier_and_kebab) {
  const BuildProfile p{
      .flag = CompilerFlag::cxx_standard,
      .action = Action::wildcard,
  };

  // Direct zero-yyjson write without call-site processor needed for CompilerFlag!
  const std::string out = rfl::json::write(p);
  EXPECT_EQ(out, R"({"flag":"c++20","action":"*"})");

  // Direct zero-yyjson read
  const auto back = rfl::json::read<BuildProfile, rfl::EnumNamesOnly>(out);
  ASSERT_TRUE(back) << back.error().what();
  EXPECT_EQ(back->flag, CompilerFlag::cxx_standard);
  EXPECT_EQ(back->action, Action::wildcard);

  // Per-enum snake_to_kebab applies automatically alongside overrides
  const auto back_kebab = rfl::json::read<BuildProfile, rfl::EnumNamesOnly>(
      R"({"flag":"dep-analysis","action":"read_only"})");
  ASSERT_TRUE(back_kebab) << back_kebab.error().what();
  EXPECT_EQ(back_kebab->flag, CompilerFlag::dep_analysis);
  EXPECT_EQ(back_kebab->action, Action::read_only);

  // Non-overridden enum still inherits call-site TransformEnumNames while
  // keeping overrides ("*").
  const std::string out_with_proc =
      rfl::json::write<rfl::EnumSnakeCaseToKebabCase>(
          BuildProfile{.flag = CompilerFlag::nvqpp_driver,
                       .action = Action::write_all});
  EXPECT_EQ(out_with_proc, R"({"flag":"nvq++","action":"write-all"})");

  // Out-of-range enumerator (5000) works via explicit override.
  const std::string high_out = rfl::json::write(
      BuildProfile{.flag = CompilerFlag::custom_high,
                   .action = Action::wildcard});
  EXPECT_EQ(high_out, R"({"flag":"cudaq-high","action":"*"})");
  const auto high_back =
      rfl::json::read<BuildProfile, rfl::EnumNamesOnly>(high_out);
  ASSERT_TRUE(high_back) << high_back.error().what();
  EXPECT_EQ(high_back->flag, CompilerFlag::custom_high);
}

TEST(json, test_enum_names_trait_diagnostics_wire_names_and_schema) {
  // Invalid value reports resolved wire names (including "c++20", "nvq++", "dep-analysis").
  const auto bad = rfl::json::read<BuildProfile, rfl::EnumNamesOnly>(
      R"({"flag":"bad","action":"*"})");
  ASSERT_FALSE(bad);
  const std::string msg = bad.error().what();
  EXPECT_NE(msg.find("c++20"), std::string::npos) << msg;
  EXPECT_NE(msg.find("nvq++"), std::string::npos) << msg;
  EXPECT_NE(msg.find("dep-analysis"), std::string::npos) << msg;

  // get_enum_wire_names returns all enumerators + out-of-range overrides.
  const auto wire = rfl::get_enum_wire_names<CompilerFlag>();
  EXPECT_EQ(wire.size(), 5u);

  // JSON Schema emits resolved wire names.
  const std::string schema = rfl::json::to_schema<BuildProfile>();
  EXPECT_NE(schema.find("c++20"), std::string::npos) << schema;
  EXPECT_NE(schema.find("nvq++"), std::string::npos) << schema;
  EXPECT_NE(schema.find("dep-analysis"), std::string::npos) << schema;
  EXPECT_NE(schema.find("cudaq-high"), std::string::npos) << schema;
  EXPECT_NE(schema.find("\"*\""), std::string::npos) << schema;
}

}  // namespace test_enum_names_trait
