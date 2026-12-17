#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>

namespace test_yaml_dto_pick_omit_extend {

struct TargetSpec {
  std::string name;
  int qubits;
  std::string internal_secret;
};

TEST(yaml, test_pick_omit_extend_yaml_roundtrip) {
  using PublicSpec = rfl::Omit<TargetSpec, "internal_secret">;
  using ExtendedSpec = rfl::Extend<PublicSpec, rfl::Field<"ready", bool>>;

  const TargetSpec spec{
      .name = "nvidia-mqpu", .qubits = 32, .internal_secret = "skip-me"};
  const auto ext =
      rfl::extend(rfl::omit<"internal_secret">(spec),
                  rfl::make_field<"ready">(true));

  const std::string yaml = rfl::yaml::write(ext);
  EXPECT_EQ(yaml.find("internal_secret"), std::string::npos) << yaml;

  const auto parsed = rfl::yaml::read<ExtendedSpec>(yaml);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->get<"name">(), "nvidia-mqpu");
  EXPECT_EQ(parsed->get<"qubits">(), 32);
  EXPECT_EQ(parsed->get<"ready">(), true);
}

}  // namespace test_yaml_dto_pick_omit_extend
