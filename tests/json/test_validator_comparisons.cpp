#include <gtest/gtest.h>

#include <compare>
#include <concepts>
#include <optional>
#include <rfl.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Present.hpp>
#include <rfl/Size.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <rfl/json.hpp>
#include <rfl/json/Raw.hpp>
#include <string>

namespace test_validator_comparisons {

struct JsonObjectConstraint {
  static rfl::Result<rfl::json::Raw> validate(rfl::json::Raw _raw) noexcept {
    const auto& s = _raw.str();
    if (s.size() < 2 || s.front() != '{' || s.back() != '}') {
      return rfl::error("Expected a JSON object.");
    }
    return _raw;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }
};

struct NoCompare {
  int x = 0;
};

struct DeletedSpaceship {
  rfl::json::Raw raw;
  bool operator==(const DeletedSpaceship&) const = default;
  auto operator<=>(const DeletedSpaceship&) const = delete;
};

struct WeakOrdered {
  int bucket = 0;
  bool operator==(const WeakOrdered& _other) const noexcept {
    return bucket == _other.bucket;
  }
  std::weak_ordering operator<=>(const WeakOrdered& _other) const noexcept {
    return bucket <=> _other.bucket;
  }
};

struct AlwaysValid {
  template <class T>
  static rfl::Result<T> validate(T _v) noexcept {
    return _v;
  }

  template <class T>
  static rfl::parsing::schema::ValidationType to_schema() {
    return rfl::parsing::schema::ValidationType{
        rfl::parsing::schema::ValidationType::AllOf{}};
  }
};

using ValidatedRawObject = rfl::Validator<rfl::json::Raw, JsonObjectConstraint>;
using PresentOptionalRawObject =
    rfl::Present<std::optional<ValidatedRawObject>>;
using OmittableOptionalRawObject =
    rfl::Omittable<std::optional<ValidatedRawObject>>;

using ValidatedNoCompare = rfl::Validator<NoCompare, AlwaysValid>;
using ValidatedDeletedSpaceship = rfl::Validator<DeletedSpaceship, AlwaysValid>;
using ValidatedWeak = rfl::Validator<WeakOrdered, AlwaysValid>;
using NonNegativeInt = rfl::Validator<int, rfl::Minimum<0>>;
using UnitDouble =
    rfl::Validator<double, rfl::Minimum<0.0>, rfl::Maximum<1.0>>;
using NonEmptyString = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;

// Non-orderable Raw inside Validator / Present<optional<Validator>> must not
// claim three-way comparability or cause a hard error when concepts probe it.
static_assert(std::equality_comparable<ValidatedRawObject>);
static_assert(!std::three_way_comparable<ValidatedRawObject>);
static_assert(!std::three_way_comparable_with<ValidatedRawObject,
                                              rfl::json::Raw>);
static_assert(std::equality_comparable<PresentOptionalRawObject>);
static_assert(!std::three_way_comparable<PresentOptionalRawObject>);
static_assert(std::equality_comparable<OmittableOptionalRawObject>);
static_assert(!std::three_way_comparable<OmittableOptionalRawObject>);

// Non-equality-comparable and deleted-spaceship types probe cleanly.
static_assert(!std::equality_comparable<ValidatedNoCompare>);
static_assert(!std::three_way_comparable<ValidatedNoCompare>);
static_assert(
    !std::equality_comparable<rfl::Present<std::optional<ValidatedNoCompare>>>);
static_assert(!std::three_way_comparable<
              rfl::Present<std::optional<ValidatedNoCompare>>>);
static_assert(std::equality_comparable<ValidatedDeletedSpaceship>);
static_assert(!std::three_way_comparable<ValidatedDeletedSpaceship>);
static_assert(!std::three_way_comparable<
              rfl::Present<std::optional<ValidatedDeletedSpaceship>>>);

// Valid comparisons are preserved.
static_assert(std::three_way_comparable<NonNegativeInt>);
static_assert(std::three_way_comparable_with<NonNegativeInt, int>);
static_assert(std::three_way_comparable<rfl::Present<std::optional<NonNegativeInt>>>);
static_assert(std::three_way_comparable<UnitDouble>);
static_assert(std::three_way_comparable_with<UnitDouble, double>);
static_assert(std::three_way_comparable<NonEmptyString>);
static_assert(std::three_way_comparable_with<NonEmptyString, std::string>);
static_assert(std::three_way_comparable<ValidatedWeak>);
static_assert(std::three_way_comparable_with<ValidatedWeak, WeakOrdered>);

struct RawPayloadDto {
  PresentOptionalRawObject settings;
  OmittableOptionalRawObject extra;
};

TEST(json, validator_raw_inside_present_optional_roundtrip_and_equality) {
  const auto valid_obj = rfl::json::read<RawPayloadDto>(
      R"({"settings":{"a":1},"extra":{"b":2}})");
  ASSERT_TRUE(valid_obj.has_value()) << valid_obj.error().what();
  ASSERT_TRUE(valid_obj->settings.value().has_value());
  EXPECT_EQ(valid_obj->settings.value()->value().str(), R"({"a":1})");
  ASSERT_TRUE(valid_obj->extra.has_value());
  ASSERT_TRUE(valid_obj->extra.value().has_value());
  EXPECT_EQ(valid_obj->extra.value()->value().str(), R"({"b":2})");

  // Explicit null is accepted for Present<std::optional<...>>.
  const auto null_obj = rfl::json::read<RawPayloadDto>(R"({"settings":null})");
  ASSERT_TRUE(null_obj.has_value()) << null_obj.error().what();
  EXPECT_FALSE(null_obj->settings.value().has_value());
  EXPECT_FALSE(null_obj->extra.has_value());
  EXPECT_EQ(rfl::json::write(*null_obj), R"({"settings":null})");

  // Missing Present key fails.
  const auto missing = rfl::json::read<RawPayloadDto>(R"({})");
  EXPECT_FALSE(missing.has_value());

  // Non-object fails JsonObjectConstraint.
  const auto bad = rfl::json::read<RawPayloadDto>(R"({"settings":123})");
  EXPECT_FALSE(bad.has_value());

  // Equality works on Present<std::optional<Validator<Raw, C>>>.
  PresentOptionalRawObject a{
      ValidatedRawObject{rfl::json::Raw::from_trusted_string(R"({"k":1})")}};
  PresentOptionalRawObject b{
      ValidatedRawObject{rfl::json::Raw::from_trusted_string(R"({"k":1})")}};
  PresentOptionalRawObject c{std::nullopt};
  EXPECT_TRUE(a == b);
  EXPECT_FALSE(a == c);
}

TEST(json, validator_preserves_valid_comparisons) {
  const NonNegativeInt a(10);
  const NonNegativeInt b(20);
  EXPECT_TRUE(a == NonNegativeInt(10));
  EXPECT_TRUE(a != b);
  EXPECT_TRUE(a < b);
  EXPECT_TRUE(b > a);
  EXPECT_TRUE(a <= b);
  EXPECT_TRUE(b >= a);
  EXPECT_EQ(a <=> b, std::strong_ordering::less);
  EXPECT_EQ(a <=> 10, std::strong_ordering::equal);
  EXPECT_TRUE(a < 15);
  EXPECT_TRUE(5 < a);

  const rfl::Present<std::optional<NonNegativeInt>> pa(a);
  const rfl::Present<std::optional<NonNegativeInt>> pb(b);
  EXPECT_TRUE(pa < pb);

  const UnitDouble d1(0.25);
  const UnitDouble d2(0.75);
  EXPECT_EQ(d1 <=> d2, std::partial_ordering::less);
  EXPECT_EQ(d1 <=> 0.25, std::partial_ordering::equivalent);

  const NonEmptyString s1("alpha");
  const NonEmptyString s2("beta");
  EXPECT_TRUE(s1 < s2);
  EXPECT_TRUE(s1 < std::string("gamma"));

  const ValidatedWeak w1(WeakOrdered{1});
  const ValidatedWeak w2(WeakOrdered{2});
  EXPECT_EQ(w1 <=> w2, std::weak_ordering::less);
  EXPECT_EQ(w1 <=> WeakOrdered{1}, std::weak_ordering::equivalent);
}

}  // namespace test_validator_comparisons
