#include <gtest/gtest.h>

#include <compare>
#include <concepts>
#include <limits>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Present.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/Variant.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_dto_constrained_comparisons {

struct NonComp {
  int x = 0;
};

struct NonBoolEq {
  struct NotBool {};
  int x = 0;
  NotBool operator==(const NonBoolEq&) const { return {}; }
};

struct EqOnly {
  int x = 0;
  bool operator==(const EqOnly& _o) const noexcept { return x == _o.x; }
};

struct DelSpaceship {
  int x = 0;
  bool operator==(const DelSpaceship& _o) const noexcept = default;
  auto operator<=>(const DelSpaceship&) const = delete;
};

struct DelAllSpaceship {
  int x = 0;
  auto operator<=>(const DelAllSpaceship&) const = delete;
};

struct WeirdSpaceship {
  int x = 0;
  int operator<=>(const WeirdSpaceship&) const { return 0; }
};

struct VariantHolder {
  std::string name;
  std::optional<rfl::Variant<bool, std::string>> payload;
};

struct SimpleHolder {
  std::string name;
  int count = 0;
};

// GCC 13 regression guard: instantiating Omittable/Present holding a
// std::map<std::string, NonComp> (where libstdc++'s std::map::operator== is
// unconstrained) must NOT eagerly instantiate std::map::operator== on class
// instantiation.
struct MapOfNonCompDto {
  int rid = 0;
  rfl::Omittable<std::map<std::string, NonComp>> omitted_items;
  rfl::Present<std::map<std::string, NonComp>> present_items;
};

// ---------------------------------------------------------------------------
// 1. Negative comparison concept checks (Omittable, Present, Readonly)
// ---------------------------------------------------------------------------

static_assert(!std::equality_comparable<rfl::Omittable<NonComp>>);
static_assert(!std::three_way_comparable<rfl::Omittable<NonComp>>);
static_assert(!std::equality_comparable<rfl::Omittable<NonBoolEq>>);
static_assert(!std::three_way_comparable<rfl::Omittable<NonBoolEq>>);
static_assert(std::equality_comparable<rfl::Omittable<EqOnly>>);
static_assert(!std::three_way_comparable<rfl::Omittable<EqOnly>>);
static_assert(std::equality_comparable<rfl::Omittable<DelSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Omittable<DelSpaceship>>);
static_assert(!std::equality_comparable<rfl::Omittable<DelAllSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Omittable<DelAllSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Omittable<WeirdSpaceship>>);
static_assert(
    !std::equality_comparable<rfl::Omittable<rfl::Variant<bool, std::string>>>);
static_assert(!std::three_way_comparable<
              rfl::Omittable<rfl::Variant<bool, std::string>>>);
static_assert(
    !std::three_way_comparable<rfl::Omittable<std::map<std::string, NonComp>>>);

static_assert(!std::equality_comparable<rfl::Present<NonComp>>);
static_assert(!std::three_way_comparable<rfl::Present<NonComp>>);
static_assert(!std::equality_comparable<rfl::Present<NonBoolEq>>);
static_assert(!std::three_way_comparable<rfl::Present<NonBoolEq>>);
static_assert(std::equality_comparable<rfl::Present<EqOnly>>);
static_assert(!std::three_way_comparable<rfl::Present<EqOnly>>);
static_assert(std::equality_comparable<rfl::Present<DelSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Present<DelSpaceship>>);
static_assert(!std::equality_comparable<rfl::Present<DelAllSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Present<DelAllSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Present<WeirdSpaceship>>);
static_assert(
    !std::equality_comparable<rfl::Present<rfl::Variant<bool, std::string>>>);
static_assert(
    !std::three_way_comparable<rfl::Present<rfl::Variant<bool, std::string>>>);
static_assert(
    !std::three_way_comparable<rfl::Present<std::map<std::string, NonComp>>>);

using RoNonComp = rfl::Readonly<rfl::NamedTuple<rfl::Field<"v", NonComp>>>;
using RoNonBoolEq = rfl::Readonly<rfl::NamedTuple<rfl::Field<"v", NonBoolEq>>>;
using RoEqOnly = rfl::Readonly<rfl::NamedTuple<rfl::Field<"v", EqOnly>>>;
using RoDelSpaceship =
    rfl::Readonly<rfl::NamedTuple<rfl::Field<"v", DelSpaceship>>>;
using RoDelAllSpaceship =
    rfl::Readonly<rfl::NamedTuple<rfl::Field<"v", DelAllSpaceship>>>;
using RoWeirdSpaceship =
    rfl::Readonly<rfl::NamedTuple<rfl::Field<"v", WeirdSpaceship>>>;
using RoVariant = rfl::Readonly<VariantHolder>;
using RoSimple = rfl::Readonly<SimpleHolder>;

static_assert(!std::equality_comparable<RoNonComp>);
static_assert(!std::three_way_comparable<RoNonComp>);
static_assert(!std::equality_comparable<RoNonBoolEq>);
static_assert(!std::three_way_comparable<RoNonBoolEq>);
static_assert(std::equality_comparable<RoEqOnly>);
static_assert(!std::three_way_comparable<RoEqOnly>);
static_assert(std::equality_comparable<RoDelSpaceship>);
static_assert(!std::three_way_comparable<RoDelSpaceship>);
static_assert(!std::equality_comparable<RoDelAllSpaceship>);
static_assert(!std::three_way_comparable<RoDelAllSpaceship>);
static_assert(!std::three_way_comparable<RoWeirdSpaceship>);
static_assert(!std::equality_comparable<RoVariant>);
static_assert(!std::three_way_comparable<RoVariant>);

// ---------------------------------------------------------------------------
// 2. Positive comparable controls
// ---------------------------------------------------------------------------

static_assert(std::equality_comparable<rfl::Omittable<int>>);
static_assert(std::three_way_comparable<rfl::Omittable<int>>);
static_assert(std::equality_comparable<rfl::Present<std::string>>);
static_assert(std::three_way_comparable<rfl::Present<std::string>>);
static_assert(std::equality_comparable<RoSimple>);
static_assert(std::three_way_comparable<RoSimple>);

// ---------------------------------------------------------------------------
// 3. Runtime tests
// ---------------------------------------------------------------------------

TEST(json, omittable_and_present_with_non_comparable_map_serialize_cleanly) {
  MapOfNonCompDto dto;
  dto.rid = 7;
  dto.omitted_items.emplace()["a"] = NonComp{.x = 1};
  dto.present_items.value()["b"] = NonComp{.x = 2};

  const std::string wire = rfl::json::write(dto);
  EXPECT_EQ(
      wire,
      R"({"rid":7,"omitted_items":{"a":{"x":1}},"present_items":{"b":{"x":2}}})");

  const auto back = rfl::json::read<MapOfNonCompDto>(wire);
  ASSERT_TRUE(back.has_value()) << back.error().what();
  EXPECT_EQ(back->rid, 7);
  ASSERT_TRUE(back->omitted_items.has_value());
  EXPECT_EQ(back->omitted_items->at("a").x, 1);
  EXPECT_EQ(back->present_items.value().at("b").x, 2);

  // Readonly<VariantHolder> also serializes cleanly without requiring ==/<=>.
  const RoVariant ro(VariantHolder{
      .name = "tv",
      .payload = rfl::Variant<bool, std::string>(std::string("/data/tv")),
  });
  EXPECT_EQ(rfl::json::write(ro), R"({"name":"tv","payload":"/data/tv"})");
}

TEST(json, positive_comparable_omittable_present_and_readonly) {
  // Omittable<int>
  rfl::Omittable<int> o_empty;
  rfl::Omittable<int> o_one(1);
  rfl::Omittable<int> o_two(2);
  EXPECT_EQ(o_empty, rfl::Omittable<int>{});
  EXPECT_NE(o_empty, o_one);
  EXPECT_LT(o_empty, o_one);
  EXPECT_LT(o_one, o_two);
  EXPECT_EQ(o_one <=> o_two, std::strong_ordering::less);

  // Present<std::string>
  rfl::Present<std::string> p_a("alpha");
  rfl::Present<std::string> p_b("beta");
  EXPECT_EQ(p_a, rfl::Present<std::string>("alpha"));
  EXPECT_NE(p_a, p_b);
  EXPECT_LT(p_a, p_b);
  EXPECT_EQ(p_a <=> p_b, std::strong_ordering::less);

  // EqOnly works for == and != on Omittable, Present, and Readonly.
  EXPECT_TRUE(rfl::Omittable<EqOnly>(EqOnly{3}) ==
              rfl::Omittable<EqOnly>(EqOnly{3}));
  EXPECT_TRUE(rfl::Omittable<EqOnly>(EqOnly{3}) !=
              rfl::Omittable<EqOnly>(EqOnly{4}));
  EXPECT_TRUE(rfl::Present<EqOnly>(EqOnly{3}) ==
              rfl::Present<EqOnly>(EqOnly{3}));
  EXPECT_TRUE(RoEqOnly(EqOnly{3}) == RoEqOnly(EqOnly{3}));
  EXPECT_TRUE(RoEqOnly(EqOnly{3}) != RoEqOnly(EqOnly{4}));

  // Readonly<SimpleHolder>
  const RoSimple r1(SimpleHolder{.name = "a", .count = 1});
  const RoSimple r2(SimpleHolder{.name = "a", .count = 2});
  EXPECT_EQ(r1, RoSimple(SimpleHolder{.name = "a", .count = 1}));
  EXPECT_NE(r1, r2);
  EXPECT_LT(r1, r2);
  EXPECT_EQ(r1 <=> r2, std::strong_ordering::less);

  // Partial ordering with double NaN propagates cleanly.
  const rfl::Omittable<double> d_nan(std::numeric_limits<double>::quiet_NaN());
  const rfl::Omittable<double> d_one(1.0);
  EXPECT_EQ(d_nan <=> d_one, std::partial_ordering::unordered);
}

}  // namespace test_dto_constrained_comparisons
