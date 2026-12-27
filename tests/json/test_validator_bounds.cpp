#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <rfl/AllOf.hpp>
#include <rfl/AnyOf.hpp>
#include <rfl/CodePoints.hpp>
#include <rfl/OneOf.hpp>
#include <rfl/PatternValidator.hpp>
#include <rfl/Size.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

namespace test_validator_bounds {

constexpr std::int64_t kLargeNeg = -5'000'000'000LL;
constexpr std::int64_t kLargePos = 5'000'000'000LL;
constexpr std::int64_t kInt64Min = std::numeric_limits<std::int64_t>::min();
constexpr std::int64_t kInt64Max = std::numeric_limits<std::int64_t>::max();
constexpr std::uint64_t kHugeUint = 18'000'000'000'000'000'000ULL;
constexpr std::uint64_t kUint64Max = std::numeric_limits<std::uint64_t>::max();

using WideSigned =
    rfl::Validator<std::int64_t, rfl::Minimum<kLargeNeg>,
                   rfl::Maximum<kLargePos>, rfl::NotEqualTo<0LL>>;
using ExtremeSigned =
    rfl::Validator<std::int64_t, rfl::Minimum<kInt64Min>,
                   rfl::Maximum<kInt64Max>>;
using WideUnsigned =
    rfl::Validator<std::uint64_t, rfl::Minimum<1ULL>, rfl::Maximum<kHugeUint>>;
using ExtremeUnsigned =
    rfl::Validator<std::uint64_t, rfl::Minimum<0ULL>, rfl::Maximum<kUint64Max>>;
using ExclusiveSigned =
    rfl::Validator<std::int64_t, rfl::ExclusiveMinimum<kInt64Min>,
                   rfl::ExclusiveMaximum<kInt64Max>>;
using UnitOpenClosed =
    rfl::Validator<double, rfl::ExclusiveMinimum<0.0>, rfl::Maximum<1.0>>;
using ExactMagic = rfl::Validator<std::int64_t, rfl::EqualTo<kLargePos>>;
using ExactUintMax = rfl::Validator<std::uint64_t, rfl::EqualTo<kUint64Max>>;

// Compile-time lossless public aliases directly on validator types.
static_assert(std::is_same_v<rfl::Minimum<kLargeNeg>::ValueType, std::int64_t>);
static_assert(rfl::Minimum<kLargeNeg>::value == kLargeNeg);
static_assert(std::is_same_v<rfl::Minimum<kInt64Min>::ValueType, std::int64_t>);
static_assert(rfl::Minimum<kInt64Min>::value == kInt64Min);
static_assert(
    std::is_same_v<rfl::Maximum<kHugeUint>::ValueType, std::uint64_t>);
static_assert(rfl::Maximum<kHugeUint>::value == kHugeUint);
static_assert(
    std::is_same_v<rfl::Maximum<kUint64Max>::ValueType, std::uint64_t>);
static_assert(rfl::Maximum<kUint64Max>::value == kUint64Max);
static_assert(std::is_same_v<rfl::ExclusiveMinimum<0.5>::ValueType, double>);
static_assert(rfl::ExclusiveMinimum<0.5>::value == 0.5);
static_assert(rfl::ExclusiveMaximum<99>::value == 99);
static_assert(rfl::EqualTo<kLargePos>::value == kLargePos);
static_assert(rfl::EqualTo<kUint64Max>::value == kUint64Max);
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
static_assert(std::is_same_v<
              WideSigned::Constraints,
              std::tuple<rfl::Minimum<kLargeNeg>, rfl::Maximum<kLargePos>,
                         rfl::NotEqualTo<0LL>>>);

TEST(json, to_schema_emits_lossless_64bit_validator_bounds) {
  struct LargeBoundsSchema {
    WideSigned s = WideSigned(1);
    ExtremeSigned extreme_s = ExtremeSigned(0);
    WideUnsigned u = WideUnsigned(1);
    ExtremeUnsigned extreme_u = ExtremeUnsigned(0);
    ExclusiveSigned excl_s = ExclusiveSigned(0);
    UnitOpenClosed ratio = UnitOpenClosed(0.5);
    ExactMagic magic = ExactMagic(kLargePos);
    ExactUintMax exact_u = ExactUintMax(kUint64Max);
  };

  const auto schema = rfl::json::to_schema<LargeBoundsSchema>();
  EXPECT_NE(schema.find("-5000000000"), std::string::npos) << schema;
  EXPECT_NE(schema.find("5000000000"), std::string::npos) << schema;
  EXPECT_NE(schema.find("-9223372036854775808"), std::string::npos) << schema;
  EXPECT_NE(schema.find("9223372036854775807"), std::string::npos) << schema;
  EXPECT_NE(schema.find("18000000000000000000"), std::string::npos) << schema;
  EXPECT_NE(schema.find("18446744073709551615"), std::string::npos) << schema;

  // Verify the emitted JSON Schema is valid JSON and preserves exact 64-bit
  // signed and unsigned integer bounds without double rounding.
  struct ValidJsonObject {};
  const auto valid_json = rfl::json::read<ValidJsonObject>(schema);
  ASSERT_TRUE(valid_json.has_value()) << valid_json.error().what();
  struct SignedBoundsOnly {
    WideSigned s = WideSigned(1);
    ExtremeSigned extreme_s = ExtremeSigned(0);
    ExclusiveSigned excl_s = ExclusiveSigned(0);
    UnitOpenClosed ratio = UnitOpenClosed(0.5);
    ExactMagic magic = ExactMagic(kLargePos);
  };
  const auto reparsed =
      rfl::json::read<rfl::Generic>(rfl::json::to_schema<SignedBoundsOnly>());
  ASSERT_TRUE(reparsed.has_value()) << reparsed.error().what();
  // Verify exact uint64_t maximum round-trips without precision loss.
  struct MaxBoundObj {
    std::optional<std::uint64_t> maximum;
    std::optional<std::uint64_t> minimum;
  };
  struct ExactUintSchema {
    std::vector<MaxBoundObj> allOf;
  };
  const auto exact_u_schema = rfl::json::to_schema<ExactUintMax>();
  const auto parsed_exact_u = rfl::json::read<ExactUintSchema>(exact_u_schema);
  ASSERT_TRUE(parsed_exact_u.has_value()) << parsed_exact_u.error().what();
  ASSERT_EQ(parsed_exact_u->allOf.size(), 2u);
  EXPECT_EQ(parsed_exact_u->allOf[0].maximum, kUint64Max);
  EXPECT_EQ(parsed_exact_u->allOf[1].minimum, kUint64Max);
}

TEST(json, bound_value_preserves_legacy_variant_double_int_compatibility) {
  using VT = rfl::parsing::schema::ValidationType;

  // Backwards-compatibility: custom validators constructing
  // `ValidationType::Minimum{.value_ = rfl::Variant<double, int>(...)}` must
  // continue compiling without changes for both `int` and `double` alternatives.
  const VT legacy_int_min{VT::Minimum{
      .value_ = rfl::Variant<double, int>(1),
  }};
  const auto* mi = rfl::get_if<VT::Minimum>(&legacy_int_min.variant_);
  ASSERT_NE(mi, nullptr);
  const auto extracted_i = mi->value_.visit(
      [](const auto _v) { return static_cast<std::int64_t>(_v); });
  EXPECT_EQ(extracted_i, 1);

  const VT legacy_dbl_max{VT::Maximum{
      .value_ = rfl::Variant<double, int>(3.25),
  }};
  const auto* md = rfl::get_if<VT::Maximum>(&legacy_dbl_max.variant_);
  ASSERT_NE(md, nullptr);
  const auto extracted_d =
      md->value_.visit([](const auto _v) { return static_cast<double>(_v); });
  EXPECT_DOUBLE_EQ(extracted_d, 3.25);

  // Direct int, int64_t, uint64_t, double, and default construction.
  const auto expect_alt = [](const VT::BoundValue& _bv, auto _expected) {
    using ExpectedT = decltype(_expected);
    const auto* ptr = rfl::get_if<ExpectedT>(
        static_cast<const VT::BoundValue::Base*>(&_bv));
    ASSERT_NE(ptr, nullptr);
    if constexpr (std::is_same_v<ExpectedT, double>) {
      EXPECT_DOUBLE_EQ(*ptr, _expected);
    } else {
      EXPECT_EQ(*ptr, _expected);
    }
  };

  expect_alt(VT::BoundValue{}, std::int64_t{0});
  expect_alt(VT::BoundValue(42), std::int64_t{42});
  expect_alt(VT::BoundValue(kInt64Min), kInt64Min);
  expect_alt(VT::BoundValue(kUint64Max), kUint64Max);
  expect_alt(VT::BoundValue(1.5), 1.5);
}

TEST(json, runtime_64bit_validator_bounds_accept_and_reject) {
  EXPECT_TRUE(ExtremeSigned::from_value(kInt64Min).has_value());
  EXPECT_TRUE(ExtremeSigned::from_value(kInt64Max).has_value());
  EXPECT_TRUE(ExtremeUnsigned::from_value(0ULL).has_value());
  EXPECT_TRUE(ExtremeUnsigned::from_value(kUint64Max).has_value());

  EXPECT_FALSE(ExclusiveSigned::from_value(kInt64Min).has_value());
  EXPECT_FALSE(ExclusiveSigned::from_value(kInt64Max).has_value());
  EXPECT_TRUE(ExclusiveSigned::from_value(kInt64Min + 1).has_value());
  EXPECT_TRUE(ExclusiveSigned::from_value(kInt64Max - 1).has_value());

  EXPECT_TRUE(ExactUintMax::from_value(kUint64Max).has_value());
  EXPECT_FALSE(ExactUintMax::from_value(kUint64Max - 1ULL).has_value());
}

}  // namespace test_validator_bounds
