#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <limits>
#include <rfl.hpp>
#include <rfl/cli.hpp>
#include <rfl/json.hpp>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test_enum_names {

enum class OptimizationLevel {
  no_opt,
  size_opt,
  speed_opt,
  cxx_standard,
};

enum class OutputMode {
  plain_text,
  json_pretty,
  xml_compact,
};

enum class CustomPrefixEnum {
  fast_path,
  slow_path,
};

enum class MixedCaseEnum {
  Fast_Path,
  Read,
};

enum class StringViewTransformEnum {
  first_item,
  second_item,
};

enum class SpanOverridesEnum {
  alpha_val,
  beta_val,
  gamma_val,
};

enum class DupOverrideEnum {
  first,
  second,
};

enum class ThrowingTransformEnum {
  ok,
};

enum class ThrowingNonStdTransformEnum {
  ok,
};

enum class DescribedWireEnum {
  fast_mode,
  safe_mode,
};

enum UnscopedWireEnum : uint8_t {
  unscoped_one = 1,
  unscoped_two = 2,
};

enum class WideWireEnum : int64_t {
  small_val = 1,
  big_val = 1000000,
};

enum class WireFlags : uint32_t {
  none = 0,
  read_access = 1u << 0,
  write_access = 1u << 1,
  exec_access = 1u << 2,
};

inline WireFlags operator|(WireFlags _a, WireFlags _b) {
  return static_cast<WireFlags>(static_cast<uint32_t>(_a) |
                                static_cast<uint32_t>(_b));
}

struct CompilerConfig {
  OptimizationLevel opt = OptimizationLevel::speed_opt;
  OutputMode output = OutputMode::plain_text;
  CustomPrefixEnum mode = CustomPrefixEnum::fast_path;
};

struct CliEnumConfig {
  rfl::DefaultVal<OptimizationLevel> opt = OptimizationLevel::speed_opt;
  rfl::DefaultVal<OutputMode> output = OutputMode::json_pretty;
};

enum class HttpStatus {
  ok = 200,
  not_found = 404,
};

struct StatusPayload {
  HttpStatus status = HttpStatus::ok;
};

struct DescribedPayload {
  DescribedWireEnum mode = DescribedWireEnum::fast_mode;
};

#define RFL_TEST_SPARSE64_BLOCK(B)                                             \
  sparse_item_##B##_0 = -128 + ((B) * 8 + 0) * 4,                              \
  sparse_item_##B##_1 = -128 + ((B) * 8 + 1) * 4,                              \
  sparse_item_##B##_2 = -128 + ((B) * 8 + 2) * 4,                              \
  sparse_item_##B##_3 = -128 + ((B) * 8 + 3) * 4,                              \
  sparse_item_##B##_4 = -128 + ((B) * 8 + 4) * 4,                              \
  sparse_item_##B##_5 = -128 + ((B) * 8 + 5) * 4,                              \
  sparse_item_##B##_6 = -128 + ((B) * 8 + 6) * 4,                              \
  sparse_item_##B##_7 = -128 + ((B) * 8 + 7) * 4

enum class Sparse64Enum : int {
  RFL_TEST_SPARSE64_BLOCK(0), RFL_TEST_SPARSE64_BLOCK(1),
  RFL_TEST_SPARSE64_BLOCK(2), RFL_TEST_SPARSE64_BLOCK(3),
  RFL_TEST_SPARSE64_BLOCK(4), RFL_TEST_SPARSE64_BLOCK(5),
  RFL_TEST_SPARSE64_BLOCK(6), RFL_TEST_SPARSE64_BLOCK(7),
};

enum class Sparse64CustomEnum : int {
  RFL_TEST_SPARSE64_BLOCK(0), RFL_TEST_SPARSE64_BLOCK(1),
  RFL_TEST_SPARSE64_BLOCK(2), RFL_TEST_SPARSE64_BLOCK(3),
  RFL_TEST_SPARSE64_BLOCK(4), RFL_TEST_SPARSE64_BLOCK(5),
  RFL_TEST_SPARSE64_BLOCK(6), RFL_TEST_SPARSE64_BLOCK(7),
  extra_alpha = 500,
  extra_beta = 600,
  extra_gamma = 700,
};

#undef RFL_TEST_SPARSE64_BLOCK

#define RFL_TEST_DENSE64_BLOCK(B)                                              \
  dense_item_##B##_0, dense_item_##B##_1, dense_item_##B##_2,                  \
  dense_item_##B##_3, dense_item_##B##_4, dense_item_##B##_5,                  \
  dense_item_##B##_6, dense_item_##B##_7

enum class Dense64Enum : int {
  RFL_TEST_DENSE64_BLOCK(0), RFL_TEST_DENSE64_BLOCK(1),
  RFL_TEST_DENSE64_BLOCK(2), RFL_TEST_DENSE64_BLOCK(3),
  RFL_TEST_DENSE64_BLOCK(4), RFL_TEST_DENSE64_BLOCK(5),
  RFL_TEST_DENSE64_BLOCK(6), RFL_TEST_DENSE64_BLOCK(7),
};

#undef RFL_TEST_DENSE64_BLOCK

enum class CollidingWireEnum {
  foo_bar = 1,
  fooBar = 2,
  baz_qux = 3,
};

enum class PrecedenceEnum {
  alpha = 1,
  beta = 2,
  gamma = 3,
  extra_one = 500,
  extra_two = 600,
};

enum class BoolWireEnum : bool {
  disabled_state = false,
  enabled_state = true,
};

enum class Extreme64Enum : int64_t {
  min_extreme = std::numeric_limits<int64_t>::min(),
  max_extreme = std::numeric_limits<int64_t>::max(),
};

enum class CustomWireFlags : uint32_t {
  none = 0,
  read_access = 1u << 0,
  write_access = 1u << 1,
  exec_access = 1u << 2,
  read_write = (1u << 0) | (1u << 1),
  high_custom = 1u << 24,
};

inline CustomWireFlags operator|(CustomWireFlags _a, CustomWireFlags _b) {
  return static_cast<CustomWireFlags>(static_cast<uint32_t>(_a) |
                                      static_cast<uint32_t>(_b));
}

enum class SignedFlags32 : int32_t {
  none = 0,
  low_flag = 1 << 0,
  mid_flag = 1 << 10,
  sign_flag = static_cast<int32_t>(1u << 31),
};

inline SignedFlags32 operator|(SignedFlags32 _a, SignedFlags32 _b) {
  return static_cast<SignedFlags32>(
      static_cast<int32_t>(static_cast<uint32_t>(_a) |
                           static_cast<uint32_t>(_b)));
}

enum class SignedFlags32Custom : int32_t {
  none = 0,
  low_flag = 1 << 0,
  sign_flag = static_cast<int32_t>(1u << 31),
};

inline SignedFlags32Custom operator|(SignedFlags32Custom _a,
                                     SignedFlags32Custom _b) {
  return static_cast<SignedFlags32Custom>(
      static_cast<int32_t>(static_cast<uint32_t>(_a) |
                           static_cast<uint32_t>(_b)));
}

enum class SignedFlags64 : int64_t {
  none = 0,
  low_bit = 1ll << 0,
  sign_bit = static_cast<int64_t>(1ull << 63),
};

inline SignedFlags64 operator|(SignedFlags64 _a, SignedFlags64 _b) {
  return static_cast<SignedFlags64>(
      static_cast<int64_t>(static_cast<uint64_t>(_a) |
                           static_cast<uint64_t>(_b)));
}

}  // namespace test_enum_names

namespace rfl {

// Combine snake_to_kebab transform with an explicit per-enumerator override
// (for identifiers like C++ keywords or non-identifier wire names like "c++20").
template <>
struct EnumNames<test_enum_names::OptimizationLevel> {
  static constexpr EnumNameTransform transform =
      EnumNameTransform::snake_to_kebab;
  static constexpr std::array<
      EnumOverride<test_enum_names::OptimizationLevel>, 1>
      overrides = {{
          {test_enum_names::OptimizationLevel::cxx_standard, "c++20"},
      }};
};

// Custom transform function returning std::string.
template <>
struct EnumNames<test_enum_names::CustomPrefixEnum> {
  static std::string transform(const std::string_view _raw) {
    return "x-" + apply_enum_name_transform(_raw, EnumNameTransform::snake_to_kebab);
  }
};

// Custom transform function returning std::string_view.
template <>
struct EnumNames<test_enum_names::StringViewTransformEnum> {
  static std::string_view transform(const std::string_view _raw) {
    return _raw == "first_item" ? std::string_view("one")
                                : std::string_view("two");
  }
};

// Borrowed-range function form of overrides() without transform (non-overridden
// enumerators still inherit processor transforms).
template <>
struct EnumNames<test_enum_names::SpanOverridesEnum> {
  static std::span<const EnumOverride<test_enum_names::SpanOverridesEnum>>
  overrides() {
    static constexpr std::array<
        EnumOverride<test_enum_names::SpanOverridesEnum>, 1>
        kOverrides = {{
            {test_enum_names::SpanOverridesEnum::alpha_val, "custom-alpha"},
        }};
    return kOverrides;
  }
};

// Duplicate override entries for the same enumerator: first entry wins everywhere.
template <>
struct EnumNames<test_enum_names::DupOverrideEnum> {
  static constexpr std::array<
      EnumOverride<test_enum_names::DupOverrideEnum>, 2>
      overrides = {{
          {test_enum_names::DupOverrideEnum::first, "primary"},
          {test_enum_names::DupOverrideEnum::first, "shadowed"},
      }};
};

// Throwing custom transform must return rfl::Error rather than terminating.
template <>
struct EnumNames<test_enum_names::ThrowingTransformEnum> {
  static std::string transform(const std::string_view) {
    throw std::runtime_error("transform boom");
  }
};

// Non-std::exception throw must also be caught inside the noexcept boundary.
template <>
struct EnumNames<test_enum_names::ThrowingNonStdTransformEnum> {
  static std::string transform(const std::string_view) {
    throw 42;
  }
};

// Out-of-range enum overrides (outside default enchantum range).
template <>
struct EnumNames<test_enum_names::HttpStatus> {
  static constexpr std::array<EnumOverride<test_enum_names::HttpStatus>, 2>
      overrides = {{
          {test_enum_names::HttpStatus::ok, "ok"},
          {test_enum_names::HttpStatus::not_found, "not-found"},
      }};
};

template <>
struct EnumNames<test_enum_names::WideWireEnum> {
  static constexpr std::array<EnumOverride<test_enum_names::WideWireEnum>, 1>
      overrides = {{
          {test_enum_names::WideWireEnum::big_val, "one-million"},
      }};
};

template <>
struct EnumNames<test_enum_names::Sparse64CustomEnum> {
  static std::string transform(const std::string_view _raw) {
    return "p:" + apply_enum_name_transform(_raw,
                                            EnumNameTransform::snake_to_kebab);
  }
  static constexpr std::array<
      EnumOverride<test_enum_names::Sparse64CustomEnum>, 6>
      overrides = {{
          {test_enum_names::Sparse64CustomEnum::sparse_item_0_0, "first-win"},
          {test_enum_names::Sparse64CustomEnum::sparse_item_0_0, "first-lose"},
          {test_enum_names::Sparse64CustomEnum::extra_alpha, "extra-a"},
          {test_enum_names::Sparse64CustomEnum::extra_beta, "extra-b"},
          {test_enum_names::Sparse64CustomEnum::extra_alpha, "extra-a-dup"},
          {test_enum_names::Sparse64CustomEnum::extra_gamma, "extra-g"},
      }};
};

template <>
struct EnumNames<test_enum_names::PrecedenceEnum> {
  static constexpr std::array<EnumOverride<test_enum_names::PrecedenceEnum>, 7>
      overrides = {{
          {test_enum_names::PrecedenceEnum::alpha, "shared-wire"},
          {test_enum_names::PrecedenceEnum::alpha, "shadowed-alpha"},
          {test_enum_names::PrecedenceEnum::beta, "shared-wire"},
          {test_enum_names::PrecedenceEnum::gamma, ""},
          {test_enum_names::PrecedenceEnum::extra_one, "out-one"},
          {test_enum_names::PrecedenceEnum::extra_two, "out-two"},
          {test_enum_names::PrecedenceEnum::extra_one, "out-one-shadowed"},
      }};
};

template <>
struct EnumNames<test_enum_names::Extreme64Enum> {
  static constexpr std::array<EnumOverride<test_enum_names::Extreme64Enum>, 2>
      overrides = {{
          {test_enum_names::Extreme64Enum::min_extreme, "int64-min"},
          {test_enum_names::Extreme64Enum::max_extreme, "int64-max"},
      }};
};

template <>
struct EnumNames<test_enum_names::CustomWireFlags> {
  static constexpr EnumNameTransform transform =
      EnumNameTransform::snake_to_kebab;
  static constexpr std::array<EnumOverride<test_enum_names::CustomWireFlags>, 4>
      overrides = {{
          {test_enum_names::CustomWireFlags::none, "no-flags"},
          {test_enum_names::CustomWireFlags::read_access, "r"},
          {test_enum_names::CustomWireFlags::read_write, "read-write"},
          {test_enum_names::CustomWireFlags::high_custom, "high-bit"},
      }};
};

template <>
struct EnumNames<test_enum_names::SignedFlags32Custom> {
  static constexpr EnumNameTransform transform =
      EnumNameTransform::snake_to_kebab;
  static constexpr std::array<
      EnumOverride<test_enum_names::SignedFlags32Custom>, 2>
      overrides = {{
          {test_enum_names::SignedFlags32Custom::none, "zero-bits"},
          {test_enum_names::SignedFlags32Custom::sign_flag, "msb-flag"},
      }};
};

template <>
struct config::enum_descriptions<test_enum_names::DescribedWireEnum> {
  static constexpr bool has_descriptions = true;
  static std::string_view get(const test_enum_names::DescribedWireEnum _e) {
    return _e == test_enum_names::DescribedWireEnum::fast_mode
               ? "Fast execution"
               : "Safe execution";
  }
};

}  // namespace rfl

namespace test_enum_names {

TEST(json, test_enum_names_trait_overrides_and_transform) {
  EXPECT_EQ(rfl::enum_to_string(OptimizationLevel::no_opt), "no-opt");
  EXPECT_EQ(rfl::enum_to_string(OptimizationLevel::size_opt), "size-opt");
  EXPECT_EQ(rfl::enum_to_string(OptimizationLevel::speed_opt), "speed-opt");
  EXPECT_EQ(rfl::enum_to_string(OptimizationLevel::cxx_standard), "c++20");

  ASSERT_EQ(*rfl::string_to_enum<OptimizationLevel>("no-opt"),
            OptimizationLevel::no_opt);
  ASSERT_EQ(*rfl::string_to_enum<OptimizationLevel>("c++20"),
            OptimizationLevel::cxx_standard);
  // Raw C++ identifier and wrong case should not match.
  EXPECT_FALSE(rfl::string_to_enum<OptimizationLevel>("no_opt"));
  EXPECT_FALSE(rfl::string_to_enum<OptimizationLevel>("NO-OPT"));
  EXPECT_FALSE(rfl::string_to_enum<OptimizationLevel>("cxx_standard"));

  // Custom transform function returning std::string and std::string_view.
  EXPECT_EQ(rfl::enum_to_string(CustomPrefixEnum::fast_path), "x-fast-path");
  ASSERT_EQ(*rfl::string_to_enum<CustomPrefixEnum>("x-slow-path"),
            CustomPrefixEnum::slow_path);

  EXPECT_EQ(rfl::enum_to_string(StringViewTransformEnum::first_item), "one");
  ASSERT_EQ(*rfl::string_to_enum<StringViewTransformEnum>("two"),
            StringViewTransformEnum::second_item);

  // Borrowed-range overrides() function form + processor fallback.
  EXPECT_EQ(rfl::enum_to_string(SpanOverridesEnum::alpha_val), "custom-alpha");
  EXPECT_EQ(rfl::enum_to_string(SpanOverridesEnum::beta_val), "beta_val");
  EXPECT_EQ((rfl::enum_to_string<SpanOverridesEnum,
                                 rfl::EnumSnakeCaseToKebabCase>(
                SpanOverridesEnum::alpha_val)),
            "custom-alpha");
  EXPECT_EQ((rfl::enum_to_string<SpanOverridesEnum,
                                 rfl::EnumSnakeCaseToKebabCase>(
                SpanOverridesEnum::beta_val)),
            "beta-val");
  ASSERT_EQ(*(rfl::string_to_enum<SpanOverridesEnum, true,
                                  rfl::EnumSnakeCaseToKebabCase>("beta-val")),
            SpanOverridesEnum::beta_val);

  // Duplicate override entries: first wins consistently across read/write/schema.
  EXPECT_EQ(rfl::enum_to_string(DupOverrideEnum::first), "primary");
  ASSERT_EQ((*(rfl::string_to_enum<DupOverrideEnum, true>("primary"))),
            DupOverrideEnum::first);
  EXPECT_FALSE((rfl::string_to_enum<DupOverrideEnum, true>("shadowed")));

  // Throwing custom transform returns rfl::Error instead of terminating, both
  // through rfl::json::read and direct rfl::string_to_enum.
  const auto thrown =
      rfl::json::read<ThrowingTransformEnum>(R"("ok")");
  EXPECT_FALSE(thrown);
  EXPECT_NE(thrown.error().what().find("transform boom"), std::string::npos);

  const auto thrown_direct = rfl::string_to_enum<ThrowingTransformEnum>("ok");
  EXPECT_FALSE(thrown_direct);
  EXPECT_NE(thrown_direct.error().what().find("transform boom"),
            std::string::npos);

  const auto thrown_non_std =
      rfl::json::read<ThrowingNonStdTransformEnum>(R"("ok")");
  EXPECT_FALSE(thrown_non_std);
  EXPECT_FALSE(thrown_non_std.error().what().empty());

  const auto thrown_non_std_direct =
      rfl::string_to_enum<ThrowingNonStdTransformEnum>("ok");
  EXPECT_FALSE(thrown_non_std_direct);
  EXPECT_FALSE(thrown_non_std_direct.error().what().empty());
}

TEST(json, test_enum_names_processor_transforms_and_nested_processors) {
  static_assert(rfl::internal::enum_name_transform_v<
                    rfl::EnumSnakeCaseToKebabCase> ==
                rfl::EnumNameTransform::snake_to_kebab);
  static_assert(
      rfl::internal::enum_name_transform_v<
          rfl::Processors<rfl::Processors<rfl::EnumSnakeCaseToKebabCase>>> ==
      rfl::EnumNameTransform::snake_to_kebab);

  // Direct calls with bare processor, variadic multi-processor packs, and
  // nested Processors<...>.
  EXPECT_EQ((rfl::enum_to_string<OutputMode, rfl::EnumSnakeCaseToKebabCase>(
                OutputMode::json_pretty)),
            "json-pretty");
  const auto direct_wire =
      rfl::get_enum_wire_names<OutputMode, rfl::EnumSnakeCaseToKebabCase>();
  ASSERT_EQ(direct_wire.size(), 3u);
  EXPECT_EQ(direct_wire[1].first, "json-pretty");

  const auto variadic_wire =
      rfl::get_enum_wire_names<OutputMode, rfl::EnumNamesOnly,
                               rfl::EnumSnakeCaseToKebabCase>();
  ASSERT_EQ(variadic_wire.size(), 3u);
  EXPECT_EQ(variadic_wire[1].first, "json-pretty");

  // OutputMode has no EnumNames<OutputMode> specialization; processor applies.
  const CompilerConfig cfg{
      .opt = OptimizationLevel::cxx_standard,
      .output = OutputMode::json_pretty,
      .mode = CustomPrefixEnum::slow_path,
  };

  const auto kebab_json = rfl::json::write<rfl::EnumSnakeCaseToKebabCase>(cfg);
  EXPECT_EQ(
      kebab_json,
      R"({"opt":"c++20","output":"json-pretty","mode":"x-slow-path"})");

  const auto parsed =
      rfl::json::read<CompilerConfig, rfl::EnumSnakeCaseToKebabCase>(kebab_json);
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->opt, OptimizationLevel::cxx_standard);
  EXPECT_EQ(parsed->output, OutputMode::json_pretty);
  EXPECT_EQ(parsed->mode, CustomPrefixEnum::slow_path);

  // CamelCase lowercases the leading character too.
  EXPECT_EQ((rfl::enum_to_string<MixedCaseEnum, rfl::EnumSnakeCaseToCamelCase>(
                MixedCaseEnum::Fast_Path)),
            "fastPath");
  EXPECT_EQ((rfl::enum_to_string<MixedCaseEnum, rfl::EnumSnakeCaseToCamelCase>(
                MixedCaseEnum::Read)),
            "read");
  EXPECT_EQ((rfl::enum_to_string<MixedCaseEnum, rfl::EnumToLowerCase>(
                MixedCaseEnum::Fast_Path)),
            "fast_path");

  const auto camel_json = rfl::json::write<rfl::EnumSnakeCaseToCamelCase>(cfg);
  EXPECT_NE(camel_json.find(R"("output":"jsonPretty")"), std::string::npos)
      << camel_json;

  const auto pascal_json = rfl::json::write<rfl::EnumSnakeCaseToPascalCase>(cfg);
  EXPECT_NE(pascal_json.find(R"("output":"JsonPretty")"), std::string::npos)
      << pascal_json;

  const auto upper_json = rfl::json::write<rfl::EnumToUpperCase>(cfg);
  EXPECT_NE(upper_json.find(R"("output":"JSON_PRETTY")"), std::string::npos)
      << upper_json;

  // EnumNamesOnly rejects numeric strings, while UnderlyingEnums uses integers.
  EXPECT_FALSE(
      (rfl::json::read<OutputMode, rfl::EnumSnakeCaseToKebabCase,
                       rfl::EnumNamesOnly>(R"("1")")));
  EXPECT_EQ(
      (rfl::json::write<rfl::EnumSnakeCaseToKebabCase, rfl::UnderlyingEnums>(
          OutputMode::json_pretty)),
      "1");
}

TEST(json, test_enum_names_json_schema_and_default_val) {
  const auto schema =
      rfl::json::to_schema<CompilerConfig, rfl::EnumSnakeCaseToKebabCase>();
  EXPECT_NE(schema.find(R"("enum":["no-opt","size-opt","speed-opt","c++20"])"),
            std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("enum":["plain-text","json-pretty","xml-compact"])"),
            std::string::npos)
      << schema;
  EXPECT_NE(schema.find(R"("enum":["x-fast-path","x-slow-path"])"),
            std::string::npos)
      << schema;

  // DefaultVal<Enum> must emit the transformed wire name matching its enum schema.
  const auto default_schema =
      rfl::json::to_schema<CliEnumConfig, rfl::EnumSnakeCaseToKebabCase>();
  EXPECT_NE(default_schema.find(
                R"("enum":["plain-text","json-pretty","xml-compact"])"),
            std::string::npos)
      << default_schema;
  EXPECT_NE(default_schema.find(R"("default":"json-pretty")"),
            std::string::npos)
      << default_schema;
  EXPECT_NE(default_schema.find(R"("default":"speed-opt")"),
            std::string::npos)
      << default_schema;

  // DescribedLiteral respects enum wire transforms too.
  const auto desc_schema =
      rfl::json::to_schema<DescribedPayload, rfl::EnumSnakeCaseToKebabCase>();
  EXPECT_NE(desc_schema.find(R"("fast-mode")"), std::string::npos)
      << desc_schema;
  EXPECT_NE(desc_schema.find(R"("Fast execution")"), std::string::npos)
      << desc_schema;
}

TEST(json, test_enum_names_flags_unscoped_and_wide_underlying) {
  // Flag enum with TransformEnumNames: zero flag and combined flags.
  EXPECT_EQ((rfl::enum_to_string<WireFlags, rfl::EnumSnakeCaseToKebabCase>(
                WireFlags::none)),
            "none");
  const auto combined = WireFlags::read_access | WireFlags::exec_access;
  EXPECT_EQ((rfl::enum_to_string<WireFlags, rfl::EnumSnakeCaseToKebabCase>(
                combined)),
            "read-access|exec-access");
  const auto parsed_flags =
      rfl::string_to_enum<WireFlags, true, rfl::EnumSnakeCaseToKebabCase>(
          "read-access|write-access");
  ASSERT_TRUE(parsed_flags) << parsed_flags.error().what();
  EXPECT_EQ(*parsed_flags, WireFlags::read_access | WireFlags::write_access);

  // Unscoped uint8_t enum.
  EXPECT_EQ((rfl::enum_to_string<UnscopedWireEnum,
                                 rfl::EnumSnakeCaseToKebabCase>(
                unscoped_two)),
            "unscoped-two");
  ASSERT_EQ(*(rfl::string_to_enum<UnscopedWireEnum, true,
                                  rfl::EnumSnakeCaseToKebabCase>(
                "unscoped-one")),
            unscoped_one);

  // Non-int int64_t enum with out-of-range override + processor transform.
  EXPECT_EQ((rfl::enum_to_string<WideWireEnum, rfl::EnumSnakeCaseToKebabCase>(
                WideWireEnum::small_val)),
            "small-val");
  EXPECT_EQ((rfl::enum_to_string<WideWireEnum, rfl::EnumSnakeCaseToKebabCase>(
                WideWireEnum::big_val)),
            "one-million");
  ASSERT_EQ(*(rfl::string_to_enum<WideWireEnum, true,
                                  rfl::EnumSnakeCaseToKebabCase>(
                "one-million")),
            WideWireEnum::big_val);
}

TEST(json, test_enum_names_cli_read) {
  const std::vector<std::string> args = {
      "--opt=c++20", "--output=xml-compact"};
  const auto parsed =
      rfl::cli::read<CliEnumConfig, rfl::EnumSnakeCaseToKebabCase>(args);
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->opt.value(), OptimizationLevel::cxx_standard);
  EXPECT_EQ(parsed->output.value(), OutputMode::xml_compact);
}

TEST(json, test_enum_names_out_of_range_overrides_in_schema_and_errors) {
  const auto names = rfl::get_enum_wire_names<HttpStatus>();
  ASSERT_EQ(names.size(), 2u);
  EXPECT_EQ(names[0].first, "ok");
  EXPECT_EQ(names[1].first, "not-found");

  const auto schema = rfl::json::to_schema<StatusPayload>();
  EXPECT_NE(schema.find(R"("enum":["ok","not-found"])"), std::string::npos)
      << schema;

  const auto parsed = rfl::json::read<StatusPayload>(R"({"status":"not-found"})");
  ASSERT_TRUE(parsed) << parsed.error().what();
  EXPECT_EQ(parsed->status, HttpStatus::not_found);

  const auto bad = rfl::string_to_enum<HttpStatus, true>("bogus");
  ASSERT_FALSE(bad);
  EXPECT_NE(bad.error().what().find("ok, not-found"), std::string::npos)
      << bad.error().what();
}

TEST(json, test_enum_names_sparse_and_dense_64_enums) {
  // 64-enumerator sparse enum with TransformEnumNames (binary-search value
  // index + binary-search name index).
  const auto camel_names =
      rfl::get_enum_wire_names<Sparse64Enum, rfl::EnumSnakeCaseToCamelCase>();
  ASSERT_EQ(camel_names.size(), 64u);
  for (std::size_t i = 0; i < camel_names.size(); ++i) {
    const auto& [wire, val] = camel_names[i];
    EXPECT_EQ((rfl::enum_to_string<Sparse64Enum, rfl::EnumSnakeCaseToCamelCase>(
                  val)),
              wire);
    const auto parsed =
        rfl::string_to_enum<Sparse64Enum, true, rfl::EnumSnakeCaseToCamelCase>(
            wire);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);

    const auto upper =
        rfl::enum_to_string<Sparse64Enum, rfl::EnumToUpperCase>(val);
    const auto parsed_upper =
        rfl::string_to_enum<Sparse64Enum, true, rfl::EnumToUpperCase>(upper);
    ASSERT_TRUE(parsed_upper.has_value()) << parsed_upper.error().what();
    EXPECT_EQ(*parsed_upper, val);
  }
  EXPECT_EQ((rfl::enum_to_string<Sparse64Enum, rfl::EnumSnakeCaseToCamelCase>(
                Sparse64Enum::sparse_item_0_0)),
            "sparseItem00");
  EXPECT_EQ((rfl::enum_to_string<Sparse64Enum, rfl::EnumToUpperCase>(
                Sparse64Enum::sparse_item_7_7)),
            "SPARSE_ITEM_7_7");
  // Unknown value in a gap falls back to numeric string.
  EXPECT_EQ((rfl::enum_to_string<Sparse64Enum, rfl::EnumSnakeCaseToCamelCase>(
                static_cast<Sparse64Enum>(-127))),
            "-127");
  EXPECT_FALSE((rfl::string_to_enum<Sparse64Enum, true,
                                    rfl::EnumSnakeCaseToCamelCase>("missing")));

  // 64-enumerator sparse enum with custom EnumNames<E>::transform + overrides +
  // out-of-range deduplicated overrides preserving exact first-occurrence order.
  const auto custom_names = rfl::get_enum_wire_names<Sparse64CustomEnum>();
  ASSERT_EQ(custom_names.size(), 67u);
  EXPECT_EQ(custom_names[0].first, "first-win");
  EXPECT_EQ(custom_names[0].second, Sparse64CustomEnum::sparse_item_0_0);
  EXPECT_EQ(custom_names[1].first, "p:sparse-item-0-1");
  EXPECT_EQ(custom_names[64].first, "extra-a");
  EXPECT_EQ(custom_names[64].second, Sparse64CustomEnum::extra_alpha);
  EXPECT_EQ(custom_names[65].first, "extra-b");
  EXPECT_EQ(custom_names[65].second, Sparse64CustomEnum::extra_beta);
  EXPECT_EQ(custom_names[66].first, "extra-g");
  EXPECT_EQ(custom_names[66].second, Sparse64CustomEnum::extra_gamma);

  for (const auto& [wire, val] : custom_names) {
    EXPECT_EQ(rfl::enum_to_string(val), wire);
    const auto parsed = rfl::string_to_enum<Sparse64CustomEnum, true>(wire);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }
  EXPECT_FALSE(
      (rfl::string_to_enum<Sparse64CustomEnum, true>("first-lose").has_value()));
  EXPECT_FALSE(
      (rfl::string_to_enum<Sparse64CustomEnum, true>("extra-a-dup").has_value()));

  // 64-enumerator contiguous dense enum (exercises O(1) dense value table).
  const auto dense_names =
      rfl::get_enum_wire_names<Dense64Enum, rfl::EnumSnakeCaseToCamelCase>();
  ASSERT_EQ(dense_names.size(), 64u);
  for (const auto& [wire, val] : dense_names) {
    EXPECT_EQ((rfl::enum_to_string<Dense64Enum, rfl::EnumSnakeCaseToCamelCase>(
                  val)),
              wire);
    const auto parsed =
        rfl::string_to_enum<Dense64Enum, true, rfl::EnumSnakeCaseToCamelCase>(
            wire);
    ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
    EXPECT_EQ(*parsed, val);
  }
  EXPECT_EQ((rfl::enum_to_string<Dense64Enum, rfl::EnumSnakeCaseToCamelCase>(
                static_cast<Dense64Enum>(-1))),
            "-1");
  EXPECT_EQ((rfl::enum_to_string<Dense64Enum, rfl::EnumSnakeCaseToCamelCase>(
                static_cast<Dense64Enum>(64))),
            "64");
}

TEST(json, test_enum_names_first_occurrence_precedence_and_edge_types) {
  // Two distinct enumerators transforming to the same wire string: both
  // serialize to "fooBar", deserialization returns the first enumerator, and
  // schema/errors deduplicate while preserving first-occurrence order.
  EXPECT_EQ((rfl::enum_to_string<CollidingWireEnum,
                                 rfl::EnumSnakeCaseToCamelCase>(
                CollidingWireEnum::foo_bar)),
            "fooBar");
  EXPECT_EQ((rfl::enum_to_string<CollidingWireEnum,
                                 rfl::EnumSnakeCaseToCamelCase>(
                CollidingWireEnum::fooBar)),
            "fooBar");
  const auto collided =
      rfl::string_to_enum<CollidingWireEnum, true,
                          rfl::EnumSnakeCaseToCamelCase>("fooBar");
  ASSERT_TRUE(collided.has_value()) << collided.error().what();
  EXPECT_EQ(*collided, CollidingWireEnum::foo_bar);

  const auto collided_schema =
      rfl::json::to_schema<CollidingWireEnum, rfl::EnumSnakeCaseToCamelCase>();
  EXPECT_NE(collided_schema.find(R"("enum":["fooBar","bazQux"])"),
            std::string::npos)
      << collided_schema;

  const auto collided_err =
      rfl::string_to_enum<CollidingWireEnum, true,
                          rfl::EnumSnakeCaseToCamelCase>("nope");
  ASSERT_FALSE(collided_err.has_value());
  EXPECT_NE(collided_err.error().what().find("[fooBar, bazQux]"),
            std::string::npos)
      << collided_err.error().what();

  // Duplicate overrides, colliding override strings, and empty wire string "".
  const auto prec_all = rfl::get_enum_wire_names<PrecedenceEnum>();
  ASSERT_EQ(prec_all.size(), 5u);
  EXPECT_EQ(prec_all[0].first, "shared-wire");
  EXPECT_EQ(prec_all[0].second, PrecedenceEnum::alpha);
  EXPECT_EQ(prec_all[1].first, "shared-wire");
  EXPECT_EQ(prec_all[1].second, PrecedenceEnum::beta);
  EXPECT_EQ(prec_all[2].first, "");
  EXPECT_EQ(prec_all[2].second, PrecedenceEnum::gamma);
  EXPECT_EQ(prec_all[3].first, "out-one");
  EXPECT_EQ(prec_all[3].second, PrecedenceEnum::extra_one);
  EXPECT_EQ(prec_all[4].first, "out-two");
  EXPECT_EQ(prec_all[4].second, PrecedenceEnum::extra_two);

  EXPECT_EQ(rfl::enum_to_string(PrecedenceEnum::alpha), "shared-wire");
  EXPECT_EQ(rfl::enum_to_string(PrecedenceEnum::beta), "shared-wire");
  EXPECT_EQ(rfl::enum_to_string(PrecedenceEnum::gamma), "");
  EXPECT_EQ(rfl::enum_to_string(PrecedenceEnum::extra_one), "out-one");
  EXPECT_EQ(rfl::enum_to_string(PrecedenceEnum::extra_two), "out-two");
  EXPECT_EQ(rfl::enum_to_string(static_cast<PrecedenceEnum>(700)), "700");

  const auto prec_shared =
      rfl::string_to_enum<PrecedenceEnum, true>("shared-wire");
  ASSERT_TRUE(prec_shared.has_value()) << prec_shared.error().what();
  EXPECT_EQ(*prec_shared, PrecedenceEnum::alpha);

  const auto prec_empty = rfl::string_to_enum<PrecedenceEnum, true>("");
  ASSERT_TRUE(prec_empty.has_value()) << prec_empty.error().what();
  EXPECT_EQ(*prec_empty, PrecedenceEnum::gamma);

  EXPECT_FALSE(
      (rfl::string_to_enum<PrecedenceEnum, true>("shadowed-alpha").has_value()));
  EXPECT_FALSE(
      (rfl::string_to_enum<PrecedenceEnum, true>("out-one-shadowed")
           .has_value()));

  const auto prec_schema = rfl::json::to_schema<PrecedenceEnum>();
  EXPECT_NE(prec_schema.find(R"("enum":["shared-wire","","out-one","out-two"])"),
            std::string::npos)
      << prec_schema;

  // bool underlying enum with TransformEnumNames.
  EXPECT_EQ((rfl::enum_to_string<BoolWireEnum, rfl::EnumSnakeCaseToKebabCase>(
                BoolWireEnum::disabled_state)),
            "disabled-state");
  EXPECT_EQ((rfl::enum_to_string<BoolWireEnum, rfl::EnumSnakeCaseToKebabCase>(
                BoolWireEnum::enabled_state)),
            "enabled-state");
  const auto parsed_bool =
      rfl::string_to_enum<BoolWireEnum, true, rfl::EnumSnakeCaseToKebabCase>(
          "enabled-state");
  ASSERT_TRUE(parsed_bool.has_value()) << parsed_bool.error().what();
  EXPECT_EQ(*parsed_bool, BoolWireEnum::enabled_state);

  // int64_t extreme values (INT64_MIN and INT64_MAX) via EnumNames overrides.
  EXPECT_EQ(rfl::enum_to_string(Extreme64Enum::min_extreme), "int64-min");
  EXPECT_EQ(rfl::enum_to_string(Extreme64Enum::max_extreme), "int64-max");
  EXPECT_EQ(rfl::enum_to_string(static_cast<Extreme64Enum>(0)), "0");
  const auto parsed_min =
      rfl::string_to_enum<Extreme64Enum, true>("int64-min");
  ASSERT_TRUE(parsed_min.has_value()) << parsed_min.error().what();
  EXPECT_EQ(*parsed_min, Extreme64Enum::min_extreme);
  const auto parsed_max =
      rfl::string_to_enum<Extreme64Enum, true>("int64-max");
  ASSERT_TRUE(parsed_max.has_value()) << parsed_max.error().what();
  EXPECT_EQ(*parsed_max, Extreme64Enum::max_extreme);
}

TEST(json, test_enum_names_signed_and_custom_flags) {
  // Unsigned flag enum with EnumNames overrides, zero, high bit, compound read,
  // and unknown bit fallback.
  EXPECT_EQ(rfl::enum_to_string(CustomWireFlags::none), "no-flags");
  EXPECT_EQ(rfl::enum_to_string(CustomWireFlags::read_access |
                                CustomWireFlags::write_access |
                                CustomWireFlags::high_custom),
            "r|write-access|high-bit");
  EXPECT_EQ(rfl::enum_to_string(CustomWireFlags::read_write), "r|write-access");
  EXPECT_EQ(rfl::enum_to_string(CustomWireFlags::read_access |
                                static_cast<CustomWireFlags>(1u << 10)),
            "r|1024");

  const auto parsed_custom_flags =
      rfl::string_to_enum<CustomWireFlags, true>("r|high-bit");
  ASSERT_TRUE(parsed_custom_flags.has_value())
      << parsed_custom_flags.error().what();
  EXPECT_EQ(*parsed_custom_flags,
            CustomWireFlags::read_access | CustomWireFlags::high_custom);

  const auto parsed_compound =
      rfl::string_to_enum<CustomWireFlags, true>("read-write");
  ASSERT_TRUE(parsed_compound.has_value()) << parsed_compound.error().what();
  EXPECT_EQ(*parsed_compound, CustomWireFlags::read_write);

  // Signed 32-bit flag enum with sign bit (INT32_MIN) set — must not
  // infinite-loop on right shift under TransformEnumNames or EnumNames.
  EXPECT_EQ((rfl::enum_to_string<SignedFlags32, rfl::EnumSnakeCaseToKebabCase>(
                SignedFlags32::none)),
            "none");
  EXPECT_EQ((rfl::enum_to_string<SignedFlags32, rfl::EnumSnakeCaseToKebabCase>(
                SignedFlags32::sign_flag)),
            "sign-flag");
  EXPECT_EQ((rfl::enum_to_string<SignedFlags32, rfl::EnumSnakeCaseToKebabCase>(
                SignedFlags32::low_flag | SignedFlags32::mid_flag |
                SignedFlags32::sign_flag)),
            "low-flag|mid-flag|sign-flag");
  EXPECT_EQ((rfl::enum_to_string<SignedFlags32, rfl::EnumSnakeCaseToKebabCase>(
                SignedFlags32::sign_flag |
                static_cast<SignedFlags32>(1 << 5))),
            "32|sign-flag");

  const auto parsed_s32 =
      rfl::string_to_enum<SignedFlags32, true, rfl::EnumSnakeCaseToKebabCase>(
          "low-flag|sign-flag");
  ASSERT_TRUE(parsed_s32.has_value()) << parsed_s32.error().what();
  EXPECT_EQ(*parsed_s32, SignedFlags32::low_flag | SignedFlags32::sign_flag);

  // Signed 32-bit flag enum with EnumNames overrides on zero and sign bit.
  EXPECT_EQ(rfl::enum_to_string(SignedFlags32Custom::none), "zero-bits");
  EXPECT_EQ(rfl::enum_to_string(SignedFlags32Custom::low_flag |
                                SignedFlags32Custom::sign_flag),
            "low-flag|msb-flag");
  const auto parsed_s32_custom =
      rfl::string_to_enum<SignedFlags32Custom, true>("low-flag|msb-flag");
  ASSERT_TRUE(parsed_s32_custom.has_value())
      << parsed_s32_custom.error().what();
  EXPECT_EQ(*parsed_s32_custom,
            SignedFlags32Custom::low_flag | SignedFlags32Custom::sign_flag);

  // Signed 64-bit flag enum with sign bit (INT64_MIN) set.
  EXPECT_EQ((rfl::enum_to_string<SignedFlags64, rfl::EnumToUpperCase>(
                SignedFlags64::low_bit | SignedFlags64::sign_bit)),
            "LOW_BIT|SIGN_BIT");
  const auto parsed_s64 =
      rfl::string_to_enum<SignedFlags64, true, rfl::EnumToUpperCase>(
          "LOW_BIT|SIGN_BIT");
  ASSERT_TRUE(parsed_s64.has_value()) << parsed_s64.error().what();
  EXPECT_EQ(*parsed_s64, SignedFlags64::low_bit | SignedFlags64::sign_bit);
}

}  // namespace test_enum_names
