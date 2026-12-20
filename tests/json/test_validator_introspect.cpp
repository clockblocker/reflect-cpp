#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <rfl/AllOf.hpp>
#include <rfl/AnyOf.hpp>
#include <rfl/CodePoints.hpp>
#include <rfl/OneOf.hpp>
#include <rfl/PatternValidator.hpp>
#include <rfl/Present.hpp>
#include <rfl/Size.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/introspect.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

namespace test_validator_introspect {

constexpr std::int64_t kLargeNeg = -5'000'000'000LL;
constexpr std::int64_t kLargePos = 5'000'000'000LL;
constexpr std::uint64_t kHugeUint = 18'000'000'000'000'000'000ULL;

using WideSigned =
    rfl::Validator<std::int64_t, rfl::Minimum<kLargeNeg>,
                   rfl::Maximum<kLargePos>, rfl::NotEqualTo<0LL>>;
using WideUnsigned =
    rfl::Validator<std::uint64_t, rfl::Minimum<1ULL>, rfl::Maximum<kHugeUint>>;
using UnitOpenClosed =
    rfl::Validator<double, rfl::ExclusiveMinimum<0.0>, rfl::Maximum<1.0>>;
using ExactMagic = rfl::Validator<std::int64_t, rfl::EqualTo<kLargePos>>;
using NestedSizeStr =
    rfl::Validator<std::string,
                   rfl::Size<rfl::AllOf<rfl::Minimum<1>, rfl::Maximum<64>>>>;
using ExactSizeArr =
    rfl::Validator<std::vector<int>, rfl::Size<rfl::EqualTo<4>>>;
using BoundedCodePoints =
    rfl::Validator<std::string,
                   rfl::CodePoints<rfl::AllOf<rfl::Minimum<2>, rfl::Maximum<16>>>>;
using IdentifierPattern =
    rfl::Validator<std::string,
                   rfl::PatternValidator<R"(^[a-z][a-z0-9_]*$)", "Identifier">>;
using CompositeBands = rfl::Validator<
    int,
    rfl::AnyOf<rfl::AllOf<rfl::Minimum<0>, rfl::Maximum<10>>,
               rfl::AllOf<rfl::Minimum<40>, rfl::Maximum<130>>>>;
using ExclusiveChoice =
    rfl::Validator<int, rfl::OneOf<rfl::Minimum<10>, rfl::Maximum<5>>>;
using SizeComposite =
    rfl::Validator<std::string,
                   rfl::Size<rfl::AnyOf<rfl::EqualTo<4>, rfl::EqualTo<8>>>>;

// Compile-time lossless public aliases directly on validator types.
static_assert(std::is_same_v<rfl::Minimum<kLargeNeg>::ValueType, std::int64_t>);
static_assert(rfl::Minimum<kLargeNeg>::value == kLargeNeg);
static_assert(std::is_same_v<rfl::Maximum<kHugeUint>::ValueType, std::uint64_t>);
static_assert(rfl::Maximum<kHugeUint>::value == kHugeUint);
static_assert(std::is_same_v<rfl::ExclusiveMinimum<0.5>::ValueType, double>);
static_assert(rfl::ExclusiveMinimum<0.5>::value == 0.5);
static_assert(rfl::ExclusiveMaximum<99>::value == 99);
static_assert(rfl::EqualTo<kLargePos>::value == kLargePos);
static_assert(rfl::NotEqualTo<-7>::value == -7);
static_assert(
    std::is_same_v<rfl::Size<rfl::Minimum<1>>::Validator, rfl::Minimum<1>>);
static_assert(std::is_same_v<rfl::CodePoints<rfl::Maximum<8>>::Validator,
                             rfl::Maximum<8>>);
static_assert(
    std::is_same_v<rfl::AllOf<rfl::Minimum<0>, rfl::Maximum<10>>::Constraints,
                   std::tuple<rfl::Minimum<0>, rfl::Maximum<10>>>);
static_assert(
    std::is_same_v<rfl::AnyOf<rfl::Minimum<0>, rfl::Maximum<10>>::Constraints,
                   std::tuple<rfl::Minimum<0>, rfl::Maximum<10>>>);
static_assert(
    std::is_same_v<rfl::OneOf<rfl::Minimum<0>, rfl::Maximum<10>>::Constraints,
                   std::tuple<rfl::Minimum<0>, rfl::Maximum<10>>>);
static_assert(
    rfl::PatternValidator<R"(^[a-z]+$)", "Lower">::pattern == R"(^[a-z]+$)");
static_assert(
    rfl::PatternValidator<R"(^[a-z]+$)", "Lower">::name == "Lower");
static_assert(std::is_same_v<WideSigned::ValueType, std::int64_t>);
static_assert(std::tuple_size_v<WideSigned::Constraints> == 3u);

struct LosslessDto {
  WideSigned signed_range = WideSigned(1);
  WideUnsigned unsigned_range = WideUnsigned(1);
  UnitOpenClosed ratio = UnitOpenClosed(0.5);
  ExactMagic magic = ExactMagic(kLargePos);
  rfl::Present<std::optional<NestedSizeStr>> label;
  ExactSizeArr fixed_vec = ExactSizeArr(std::vector<int>{1, 2, 3, 4});
  BoundedCodePoints utf8_title = BoundedCodePoints("hello");
  IdentifierPattern ident = IdentifierPattern("ok_1");
  CompositeBands age_band = CompositeBands(5);
  ExclusiveChoice xor_val = ExclusiveChoice(12);
  SizeComposite sized_any = SizeComposite("abcd");
};

TEST(json, lossless_validator_bounds_in_field_info_and_extract_constraints) {
  // Compile-time constexpr extraction preserves 64-bit signed, unsigned, and
  // double thresholds with zero narrowing to int.
  constexpr auto c_signed = rfl::extract_constraints<WideSigned>();
  static_assert(c_signed.value.minimum.has_value());
  static_assert(c_signed.value.minimum->is_signed());
  static_assert(c_signed.value.minimum->signed_val == kLargeNeg);
  static_assert(c_signed.value.maximum.has_value());
  static_assert(c_signed.value.maximum->signed_val == kLargePos);
  static_assert(c_signed.value.not_equal_to.has_value());
  static_assert(c_signed.value.not_equal_to->signed_val == 0);

  constexpr auto c_unsigned = rfl::extract_constraints<WideUnsigned>();
  static_assert(c_unsigned.value.minimum.has_value());
  static_assert(c_unsigned.value.minimum->is_unsigned());
  static_assert(c_unsigned.value.minimum->unsigned_val == 1ULL);
  static_assert(c_unsigned.value.maximum.has_value());
  static_assert(c_unsigned.value.maximum->is_unsigned());
  static_assert(c_unsigned.value.maximum->unsigned_val == kHugeUint);

  constexpr auto c_float = rfl::extract_constraints<UnitOpenClosed>();
  static_assert(c_float.value.exclusive_minimum.has_value());
  static_assert(c_float.value.exclusive_minimum->is_floating());
  static_assert(c_float.value.exclusive_minimum->floating_val == 0.0);
  static_assert(c_float.value.maximum.has_value());
  static_assert(c_float.value.maximum->is_floating());
  static_assert(c_float.value.maximum->floating_val == 1.0);

  // Verify non-templated rfl::FieldInfo carries extracted lossless constraints
  // during rfl::for_each_field traversal.
  int checked = 0;
  auto inspect_runtime = [&](const rfl::FieldInfo& _info) {
    if (_info.name == "signed_range") {
      ASSERT_TRUE(_info.constraints.value.minimum.has_value());
      EXPECT_EQ(_info.constraints.value.minimum->signed_val, kLargeNeg);
      ASSERT_TRUE(_info.constraints.value.maximum.has_value());
      EXPECT_EQ(_info.constraints.value.maximum->signed_val, kLargePos);
      ASSERT_TRUE(_info.constraints.value.not_equal_to.has_value());
      EXPECT_EQ(_info.constraints.value.not_equal_to->signed_val, 0);
      ++checked;
    } else if (_info.name == "unsigned_range") {
      ASSERT_TRUE(_info.constraints.value.maximum.has_value());
      EXPECT_TRUE(_info.constraints.value.maximum->is_unsigned());
      EXPECT_EQ(_info.constraints.value.maximum->unsigned_val, kHugeUint);
      ++checked;
    } else if (_info.name == "ratio") {
      ASSERT_TRUE(_info.constraints.value.exclusive_minimum.has_value());
      EXPECT_TRUE(_info.constraints.value.exclusive_minimum->is_floating());
      EXPECT_DOUBLE_EQ(_info.constraints.value.exclusive_minimum->floating_val,
                       0.0);
      ASSERT_TRUE(_info.constraints.value.maximum.has_value());
      EXPECT_DOUBLE_EQ(_info.constraints.value.maximum->floating_val, 1.0);
      ++checked;
    } else if (_info.name == "magic") {
      ASSERT_TRUE(_info.constraints.value.equal_to.has_value());
      EXPECT_EQ(_info.constraints.value.equal_to->signed_val, kLargePos);
      ++checked;
    } else if (_info.name == "label") {
      EXPECT_TRUE(_info.is_required());
      EXPECT_TRUE(_info.nullable);
      ASSERT_TRUE(_info.constraints.size.minimum.has_value());
      EXPECT_EQ(_info.constraints.size.minimum->signed_val, 1);
      ASSERT_TRUE(_info.constraints.size.maximum.has_value());
      EXPECT_EQ(_info.constraints.size.maximum->signed_val, 64);
      ++checked;
    } else if (_info.name == "fixed_vec") {
      ASSERT_TRUE(_info.constraints.size.equal_to.has_value());
      EXPECT_EQ(_info.constraints.size.equal_to->signed_val, 4);
      ++checked;
    } else if (_info.name == "utf8_title") {
      ASSERT_TRUE(_info.constraints.code_points.minimum.has_value());
      EXPECT_EQ(_info.constraints.code_points.minimum->signed_val, 2);
      ASSERT_TRUE(_info.constraints.code_points.maximum.has_value());
      EXPECT_EQ(_info.constraints.code_points.maximum->signed_val, 16);
      ++checked;
    } else if (_info.name == "ident") {
      EXPECT_EQ(_info.constraints.pattern, R"(^[a-z][a-z0-9_]*$)");
      EXPECT_EQ(_info.constraints.pattern_name, "Identifier");
      ++checked;
    } else if (_info.name == "age_band") {
      EXPECT_TRUE(_info.constraints.has_any_of);
      ++checked;
    } else if (_info.name == "xor_val") {
      EXPECT_TRUE(_info.constraints.has_one_of);
      ++checked;
    } else if (_info.name == "sized_any") {
      EXPECT_TRUE(_info.constraints.has_any_of);
      ++checked;
    }
  };

  rfl::for_each_field<LosslessDto>(
      [&](const auto& _fd) { inspect_runtime(_fd); });
  EXPECT_EQ(checked, 11);
}

TEST(json, describe_constraints_preserves_nested_composite_and_size_trees) {
  const auto bands = rfl::describe_constraints<CompositeBands>();
  ASSERT_TRUE(bands.has_value());
  EXPECT_EQ(bands->kind, rfl::ConstraintKind::AnyOf);
  ASSERT_EQ(bands->children.size(), 2u);
  EXPECT_EQ(bands->children[0].kind, rfl::ConstraintKind::AllOf);
  ASSERT_EQ(bands->children[0].children.size(), 2u);
  EXPECT_EQ(bands->children[0].children[0].kind, rfl::ConstraintKind::Minimum);
  EXPECT_EQ(bands->children[0].children[0].bound->signed_val, 0);
  EXPECT_EQ(bands->children[0].children[1].kind, rfl::ConstraintKind::Maximum);
  EXPECT_EQ(bands->children[0].children[1].bound->signed_val, 10);
  EXPECT_EQ(bands->children[1].children[0].bound->signed_val, 40);
  EXPECT_EQ(bands->children[1].children[1].bound->signed_val, 130);

  const auto xor_tree = rfl::describe_constraints<ExclusiveChoice>();
  ASSERT_TRUE(xor_tree.has_value());
  EXPECT_EQ(xor_tree->kind, rfl::ConstraintKind::OneOf);
  ASSERT_EQ(xor_tree->children.size(), 2u);

  const auto size_tree = rfl::describe_constraints<SizeComposite>();
  ASSERT_TRUE(size_tree.has_value());
  EXPECT_EQ(size_tree->kind, rfl::ConstraintKind::Size);
  ASSERT_EQ(size_tree->children.size(), 1u);
  EXPECT_EQ(size_tree->children[0].kind, rfl::ConstraintKind::AnyOf);
  ASSERT_EQ(size_tree->children[0].children.size(), 2u);
  EXPECT_EQ(size_tree->children[0].children[0].kind,
            rfl::ConstraintKind::EqualTo);
  EXPECT_EQ(size_tree->children[0].children[0].bound->signed_val, 4);
  EXPECT_EQ(size_tree->children[0].children[1].bound->signed_val, 8);

  EXPECT_FALSE(rfl::describe_constraints<int>().has_value());
}

TEST(json, to_schema_emits_lossless_64bit_validator_bounds) {
  struct LargeBoundsSchema {
    WideSigned s = WideSigned(1);
    WideUnsigned u = WideUnsigned(1);
  };
  const auto schema = rfl::json::to_schema<LargeBoundsSchema>();
  EXPECT_NE(schema.find("-5000000000"), std::string::npos) << schema;
  EXPECT_NE(schema.find("5000000000"), std::string::npos) << schema;
  EXPECT_NE(schema.find("18000000000000000000"), std::string::npos) << schema;

  // Backwards-compatibility: custom validators constructing
  // `ValidationType::Minimum{.value_ = rfl::Variant<double, int>(1)}` must
  // continue compiling without changes.
  const rfl::parsing::schema::ValidationType legacy_min{
      rfl::parsing::schema::ValidationType::Minimum{
          .value_ = rfl::Variant<double, int>(1),
      }};
  const auto* m =
      rfl::get_if<rfl::parsing::schema::ValidationType::Minimum>(
          &legacy_min.variant_);
  ASSERT_NE(m, nullptr);
  const auto extracted =
      m->value_.visit([](const auto _v) { return static_cast<std::int64_t>(_v); });
  EXPECT_EQ(extracted, 1);
}

}  // namespace test_validator_introspect
