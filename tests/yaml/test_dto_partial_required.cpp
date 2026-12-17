#include <gtest/gtest.h>

#include <optional>
#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>

namespace test_yaml_dto_partial_required {

struct ProfilePatchBase {
  bool muted;
  std::optional<std::string> label;
};

TEST(yaml, test_partial_and_required_yaml_presence_vs_nullability) {
  using Patch = rfl::Partial<ProfilePatchBase>;
  using Strict = rfl::Required<ProfilePatchBase>;

  // Omitted key -> absent
  const auto empty = rfl::yaml::read<Patch>(std::string("{}"));
  ASSERT_TRUE(empty.has_value()) << empty.error().what();
  EXPECT_FALSE(empty->get<"muted">().has_value());
  EXPECT_FALSE(empty->get<"label">().has_value());

  // Non-nullable bool rejects YAML null!
  EXPECT_FALSE(
      rfl::yaml::read<Patch>(std::string("muted: null\n")).has_value());

  // Nullable label accepts YAML null as PRESENT nullopt and roundtrips it!
  const auto cleared = rfl::yaml::read<Patch>(std::string("label: null\n"));
  ASSERT_TRUE(cleared.has_value()) << cleared.error().what();
  ASSERT_TRUE(cleared->get<"label">().has_value());
  EXPECT_FALSE(cleared->get<"label">()->has_value());
  const std::string yaml_out = rfl::yaml::write(*cleared);
  EXPECT_NE(yaml_out.find("label:"), std::string::npos) << yaml_out;

  // Strict requires both keys, accepting null for `label`.
  EXPECT_FALSE(
      rfl::yaml::read<Strict>(std::string("muted: true\n")).has_value());
  const auto ok =
      rfl::yaml::read<Strict>(std::string("muted: false\nlabel: null\n"));
  ASSERT_TRUE(ok.has_value()) << ok.error().what();
  EXPECT_EQ(ok->get<"muted">(), false);
  EXPECT_FALSE(ok->get<"label">()->has_value());
}

}  // namespace test_yaml_dto_partial_required
