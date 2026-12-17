#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>

namespace test_yaml_dto_readonly {

struct DeviceConfig {
  std::string name;
  int port;
  std::string secret;
};

TEST(yaml, test_readonly_yaml_roundtrip) {
  using FrozenPublic = rfl::Readonly<rfl::Omit<DeviceConfig, "secret">>;

  const auto parsed =
      rfl::yaml::read<FrozenPublic>(std::string("name: edge-01\nport: 8080\n"));
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->get<"name">(), "edge-01");
  EXPECT_EQ(parsed->get<"port">(), 8080);

  const std::string out = rfl::yaml::write(*parsed);
  EXPECT_NE(out.find("edge-01"), std::string::npos) << out;
  EXPECT_NE(out.find("8080"), std::string::npos) << out;
}

}  // namespace test_yaml_dto_readonly
