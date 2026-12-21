#include <gtest/gtest.h>

#include <compare>
#include <concepts>
#include <optional>
#include <rfl.hpp>
#include <rfl/Size.hpp>
#include <rfl/Validator.hpp>
#include <rfl/comparisons.hpp>
#include <string>
#include <vector>

namespace test_validator_comparisons {

struct NoCompare {
  int x = 0;
};

struct NonBoolEq {
  struct Tag {};
  int x = 0;
  Tag operator==(const NonBoolEq&) const noexcept { return {}; }
};

struct EqOnly {
  int x = 0;
  bool operator==(const EqOnly& _other) const noexcept {
    return x == _other.x;
  }
};

struct DeletedSpaceship {
  int x = 0;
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

using ValidatedNoCompare = rfl::Validator<NoCompare, AlwaysValid>;
using ValidatedNonBoolEq = rfl::Validator<NonBoolEq, AlwaysValid>;
using ValidatedEqOnly = rfl::Validator<EqOnly, AlwaysValid>;
using ValidatedDeletedSpaceship = rfl::Validator<DeletedSpaceship, AlwaysValid>;
using ValidatedWeak = rfl::Validator<WeakOrdered, AlwaysValid>;
using NonNegativeInt = rfl::Validator<int, rfl::Minimum<0>>;
using UnitDouble =
    rfl::Validator<double, rfl::Minimum<0.0>, rfl::Maximum<1.0>>;
using NonEmptyString = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;

template <class A, class B>
concept HasEq = requires(const A& _a, const B& _b) { _a == _b; };

template <class A, class B>
concept HasSpaceship = requires(const A& _a, const B& _b) { _a <=> _b; };

// Non-comparable types must not satisfy equality or ordering concepts, even
// inside std::optional / std::vector concept probes.
static_assert(!HasEq<ValidatedNoCompare, ValidatedNoCompare>);
static_assert(!HasSpaceship<ValidatedNoCompare, ValidatedNoCompare>);
static_assert(!HasSpaceship<ValidatedNoCompare, NoCompare>);
static_assert(!std::equality_comparable<ValidatedNoCompare>);
static_assert(!std::three_way_comparable<ValidatedNoCompare>);
static_assert(!std::three_way_comparable_with<ValidatedNoCompare, NoCompare>);
static_assert(!std::equality_comparable<std::optional<ValidatedNoCompare>>);
static_assert(!std::three_way_comparable<std::optional<ValidatedNoCompare>>);
static_assert(!std::three_way_comparable<std::vector<ValidatedNoCompare>>);

// Underlying operator== whose return type is not convertible to bool must not
// enable Validator::operator==.
static_assert(!HasEq<ValidatedNonBoolEq, ValidatedNonBoolEq>);
static_assert(!std::equality_comparable<ValidatedNonBoolEq>);
static_assert(!std::three_way_comparable<ValidatedNonBoolEq>);

// Equality-only and deleted-spaceship types are equality-comparable but not
// three-way comparable; std::optional / std::vector probes must not hard-error.
static_assert(std::equality_comparable<ValidatedEqOnly>);
static_assert(!HasSpaceship<ValidatedEqOnly, ValidatedEqOnly>);
static_assert(!HasSpaceship<ValidatedEqOnly, EqOnly>);
static_assert(!std::three_way_comparable<ValidatedEqOnly>);
static_assert(!std::three_way_comparable_with<ValidatedEqOnly, EqOnly>);
static_assert(std::equality_comparable<std::optional<ValidatedEqOnly>>);
static_assert(!std::three_way_comparable<std::optional<ValidatedEqOnly>>);
static_assert(std::equality_comparable<std::vector<ValidatedEqOnly>>);
static_assert(!std::three_way_comparable<std::vector<ValidatedEqOnly>>);

static_assert(std::equality_comparable<ValidatedDeletedSpaceship>);
static_assert(!HasSpaceship<ValidatedDeletedSpaceship,
                            ValidatedDeletedSpaceship>);
static_assert(!HasSpaceship<ValidatedDeletedSpaceship, DeletedSpaceship>);
static_assert(!std::three_way_comparable<ValidatedDeletedSpaceship>);
static_assert(
    !std::three_way_comparable_with<ValidatedDeletedSpaceship, DeletedSpaceship>);
static_assert(
    std::equality_comparable<std::optional<ValidatedDeletedSpaceship>>);
static_assert(
    !std::three_way_comparable<std::optional<ValidatedDeletedSpaceship>>);

// Ordered types retain full equality and three-way comparability.
static_assert(std::three_way_comparable<NonNegativeInt>);
static_assert(std::three_way_comparable_with<NonNegativeInt, int>);
static_assert(std::three_way_comparable<std::optional<NonNegativeInt>>);
static_assert(std::three_way_comparable<UnitDouble>);
static_assert(std::three_way_comparable_with<UnitDouble, double>);
static_assert(std::three_way_comparable<NonEmptyString>);
static_assert(std::three_way_comparable_with<NonEmptyString, std::string>);
static_assert(std::three_way_comparable<ValidatedWeak>);
static_assert(std::three_way_comparable_with<ValidatedWeak, WeakOrdered>);
static_assert(std::three_way_comparable<std::optional<ValidatedWeak>>);

TEST(generic, validator_equality_only_and_deleted_spaceship_compare_cleanly) {
  const ValidatedEqOnly e1(EqOnly{10});
  const ValidatedEqOnly e2(EqOnly{10});
  const ValidatedEqOnly e3(EqOnly{20});
  EXPECT_TRUE(e1 == e2);
  EXPECT_FALSE(e1 != e2);
  EXPECT_TRUE(e1 != e3);

  const std::optional<ValidatedEqOnly> opt1 = e1;
  const std::optional<ValidatedEqOnly> opt2 = e2;
  const std::optional<ValidatedEqOnly> opt3 = e3;
  EXPECT_TRUE(opt1 == opt2);
  EXPECT_TRUE(opt1 != opt3);
  EXPECT_TRUE(opt1 != std::nullopt);

  const ValidatedDeletedSpaceship d1(DeletedSpaceship{5});
  const ValidatedDeletedSpaceship d2(DeletedSpaceship{5});
  const ValidatedDeletedSpaceship d3(DeletedSpaceship{9});
  EXPECT_TRUE(d1 == d2);
  EXPECT_TRUE(d1 != d3);
  EXPECT_TRUE(std::optional<ValidatedDeletedSpaceship>(d1) ==
              std::optional<ValidatedDeletedSpaceship>(d2));
  EXPECT_TRUE(std::optional<ValidatedDeletedSpaceship>(d1) !=
              std::optional<ValidatedDeletedSpaceship>(d3));
}

TEST(generic, validator_ordered_comparisons_preserved) {
  const NonNegativeInt a(1);
  const NonNegativeInt b(5);
  EXPECT_TRUE(a < b);
  EXPECT_TRUE(a <= b);
  EXPECT_TRUE(b > a);
  EXPECT_TRUE(b >= a);
  EXPECT_TRUE(a == NonNegativeInt(1));
  EXPECT_TRUE(a != b);
  EXPECT_TRUE((a <=> b) == std::strong_ordering::less);
  EXPECT_TRUE((a <=> 1) == std::strong_ordering::equal);
  EXPECT_TRUE(a < 5);
  EXPECT_TRUE(0 < a);
  EXPECT_TRUE(std::optional<NonNegativeInt>(a) <
              std::optional<NonNegativeInt>(b));

  const UnitDouble u1(0.25);
  const UnitDouble u2(0.75);
  EXPECT_TRUE(u1 < u2);
  EXPECT_TRUE((u1 <=> 0.25) == std::partial_ordering::equivalent);
  EXPECT_TRUE(u2 > 0.5);

  const NonEmptyString s1(std::string("alpha"));
  const NonEmptyString s2(std::string("beta"));
  EXPECT_TRUE(s1 < s2);
  EXPECT_TRUE((s1 <=> std::string("alpha")) == std::strong_ordering::equal);

  const ValidatedWeak w1(WeakOrdered{1});
  const ValidatedWeak w2(WeakOrdered{2});
  EXPECT_TRUE(w1 < w2);
  EXPECT_TRUE((w1 <=> w2) == std::weak_ordering::less);
  EXPECT_TRUE((w1 <=> WeakOrdered{1}) == std::weak_ordering::equivalent);
  EXPECT_TRUE(w2 > WeakOrdered{1});
}

struct WrapperPayload {
  ValidatedNoCompare nc;
  ValidatedEqOnly eq;
  ValidatedDeletedSpaceship ds;
  NonNegativeInt n;
};

TEST(generic, validator_non_comparable_fields_generic_roundtrip) {
  const WrapperPayload orig{
      .nc = ValidatedNoCompare(NoCompare{7}),
      .eq = ValidatedEqOnly(EqOnly{11}),
      .ds = ValidatedDeletedSpaceship(DeletedSpaceship{13}),
      .n = NonNegativeInt(42),
  };
  const auto gen = rfl::to_generic(orig);
  const auto decoded = rfl::from_generic<WrapperPayload>(gen);
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  EXPECT_EQ(decoded->nc->x, 7);
  EXPECT_EQ(decoded->eq, orig.eq);
  EXPECT_EQ(decoded->ds, orig.ds);
  EXPECT_EQ(decoded->n, orig.n);
}

}  // namespace test_validator_comparisons
