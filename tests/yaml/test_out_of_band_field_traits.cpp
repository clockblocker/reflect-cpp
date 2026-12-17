#include <gtest/gtest.h>

#include <array>
#include <rfl.hpp>
#include <rfl/yaml.hpp>
#include <string>

namespace test_yaml_out_of_band_field_traits {

enum class TargetArch { cpp20, nvqpp, wildcard };

struct QuakeUnmappedProfile {
  bool supportResourceCounts = true;
  bool emitQir = false;
  TargetArch arch = TargetArch::nvqpp;
};

struct BackendConfig {
  std::string name;
  bool isDefault = false;
  std::string secretToken;
  void* runtimeCtx = nullptr;
  QuakeUnmappedProfile profile;
};

}  // namespace test_yaml_out_of_band_field_traits

template <>
struct rfl::EnumNames<test_yaml_out_of_band_field_traits::TargetArch> {
  static constexpr std::array<
      rfl::EnumOverride<test_yaml_out_of_band_field_traits::TargetArch>, 3>
      overrides = {{
          {test_yaml_out_of_band_field_traits::TargetArch::cpp20, "c++20"},
          {test_yaml_out_of_band_field_traits::TargetArch::nvqpp, "nvq++"},
          {test_yaml_out_of_band_field_traits::TargetArch::wildcard, "*"},
      }};
};

template <>
struct rfl::Metadata<
    test_yaml_out_of_band_field_traits::QuakeUnmappedProfile> {
  static constexpr bool default_if_missing = true;
};

template <>
struct rfl::Metadata<test_yaml_out_of_band_field_traits::BackendConfig> {
  static constexpr std::array<rfl::FieldMeta, 3> fields = {{
      {.name = "isDefault", .rename = "default", .default_if_missing = true},
      {.name = "secretToken", .skip_write = true},
      {.name = "runtimeCtx", .skip_read = true, .skip_write = true},
  }};
};

namespace test_yaml_out_of_band_field_traits {

TEST(yaml, test_cuda_quantum_yaml_profile_end_to_end) {
  const std::string yaml_in = R"(
name: nvidia-mqpu
secret-token: s3cr3t
profile:
  emit-qir: true
  arch: c++20
)";

  const auto res =
      rfl::yaml::read<BackendConfig, rfl::CamelCaseToKebabCase,
                      rfl::NoExtraFields, rfl::NoDuplicateKeys>(yaml_in);
  ASSERT_TRUE(res) << res.error().what();
  EXPECT_EQ(res->name, "nvidia-mqpu");
  EXPECT_FALSE(res->isDefault);
  EXPECT_EQ(res->secretToken, "s3cr3t");
  EXPECT_EQ(res->runtimeCtx, nullptr);
  EXPECT_TRUE(res->profile.supportResourceCounts);
  EXPECT_TRUE(res->profile.emitQir);
  EXPECT_EQ(res->profile.arch, TargetArch::cpp20);

  const std::string yaml_out =
      rfl::yaml::write<rfl::CamelCaseToKebabCase>(*res);
  EXPECT_NE(yaml_out.find("default: false"), std::string::npos);
  EXPECT_NE(yaml_out.find("support-resource-counts: true"), std::string::npos);
  EXPECT_NE(yaml_out.find("arch: c++20"), std::string::npos);
  EXPECT_EQ(yaml_out.find("s3cr3t"), std::string::npos);
  EXPECT_EQ(yaml_out.find("runtime"), std::string::npos);
}

}  // namespace test_yaml_out_of_band_field_traits
