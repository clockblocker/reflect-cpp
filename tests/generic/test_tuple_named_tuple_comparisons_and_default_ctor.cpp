#include <gtest/gtest.h>

#include <compare>
#include <concepts>
#include <limits>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/Variant.hpp>
#include <rfl/json.hpp>
#include <stdexcept>
#include <string>
#include <type_traits>

namespace test_tuple_named_tuple_comparisons_and_default_ctor {

struct NoDefault {
  int v;
  explicit NoDefault(int _v) : v(_v) {}
};

struct NonMovableDefault {
  int v = 77;
  NonMovableDefault() = default;
  NonMovableDefault(const NonMovableDefault&) = delete;
  NonMovableDefault(NonMovableDefault&&) = delete;
  NonMovableDefault& operator=(const NonMovableDefault&) = delete;
  NonMovableDefault& operator=(NonMovableDefault&&) = delete;
};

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

using VariantField = std::optional<rfl::Variant<bool, std::string>>;
using VariantPatch =
    rfl::NamedTuple<rfl::Field<"name", std::optional<std::string>>,
                    rfl::Field<"download_path", VariantField>>;

using SimplePatch =
    rfl::NamedTuple<rfl::Field<"name", std::optional<std::string>>,
                    rfl::Field<"count", std::optional<int>>>;

struct VariantMapEnvelope {
  int rid = 0;
  std::optional<std::map<std::string, VariantPatch>> categories;
};

// ---------------------------------------------------------------------------
// 1. Default construction constraints (Field, Tuple, NamedTuple)
// ---------------------------------------------------------------------------

static_assert(std::default_initializable<rfl::Field<"a", int>>);
static_assert(std::is_default_constructible_v<rfl::Field<"a", std::string>>);
static_assert(!std::is_default_constructible_v<rfl::Field<"a", NoDefault>>);
static_assert(!std::default_initializable<rfl::Field<"a", NoDefault>>);

static_assert(std::default_initializable<rfl::Tuple<>>);
static_assert(std::default_initializable<rfl::Tuple<int, std::string>>);
static_assert(
    std::is_default_constructible_v<rfl::Tuple<NonMovableDefault, int>>);
static_assert(!std::is_default_constructible_v<rfl::Tuple<NoDefault>>);
static_assert(!std::is_default_constructible_v<rfl::Tuple<int, NoDefault>>);
static_assert(!std::default_initializable<rfl::Tuple<int, NoDefault>>);

static_assert(std::default_initializable<rfl::NamedTuple<>>);
static_assert(
    std::default_initializable<
        rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", std::string>>>);
static_assert(std::default_initializable<VariantPatch>);
static_assert(std::default_initializable<SimplePatch>);
static_assert(
    !std::is_default_constructible_v<
        rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", NoDefault>>>);
static_assert(
    !std::default_initializable<
        rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", NoDefault>>>);

// ---------------------------------------------------------------------------
// 2. Negative comparison concept checks (clean SFINAE false, zero hard error)
// ---------------------------------------------------------------------------

static_assert(!std::equality_comparable<rfl::Tuple<NonComp>>);
static_assert(!std::three_way_comparable<rfl::Tuple<NonComp>>);
static_assert(!std::equality_comparable<rfl::Tuple<int, NonComp>>);
static_assert(!std::three_way_comparable<rfl::Tuple<int, NonComp>>);
static_assert(
    !std::equality_comparable<rfl::NamedTuple<rfl::Field<"x", NonComp>>>);
static_assert(
    !std::three_way_comparable<rfl::NamedTuple<rfl::Field<"x", NonComp>>>);

static_assert(!std::equality_comparable<rfl::Tuple<NonBoolEq>>);
static_assert(!std::three_way_comparable<rfl::Tuple<NonBoolEq>>);
static_assert(
    !std::equality_comparable<rfl::NamedTuple<rfl::Field<"x", NonBoolEq>>>);
static_assert(
    !std::three_way_comparable<rfl::NamedTuple<rfl::Field<"x", NonBoolEq>>>);

static_assert(std::equality_comparable<rfl::Tuple<EqOnly>>);
static_assert(!std::three_way_comparable<rfl::Tuple<EqOnly>>);
static_assert(
    std::equality_comparable<rfl::NamedTuple<rfl::Field<"x", EqOnly>>>);
static_assert(
    !std::three_way_comparable<rfl::NamedTuple<rfl::Field<"x", EqOnly>>>);

static_assert(std::equality_comparable<rfl::Tuple<DelSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Tuple<DelSpaceship>>);
static_assert(
    std::equality_comparable<rfl::NamedTuple<rfl::Field<"x", DelSpaceship>>>);
static_assert(
    !std::three_way_comparable<rfl::NamedTuple<rfl::Field<"x", DelSpaceship>>>);

static_assert(!std::equality_comparable<rfl::Tuple<DelAllSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Tuple<DelAllSpaceship>>);
static_assert(!std::three_way_comparable<rfl::Tuple<WeirdSpaceship>>);
static_assert(!std::three_way_comparable<
              rfl::NamedTuple<rfl::Field<"x", WeirdSpaceship>>>);

// Mismatched-arity Tuples must cleanly fail concepts (no pack-length error).
static_assert(
    !std::equality_comparable_with<rfl::Tuple<int>, rfl::Tuple<int, int>>);
static_assert(
    !std::three_way_comparable_with<rfl::Tuple<int>, rfl::Tuple<int, int>>);

// Variant-bearing Tuple & NamedTuple cleanly disable == and <=>.
static_assert(!std::equality_comparable<
              rfl::Tuple<rfl::Variant<bool, std::string>>>);
static_assert(!std::three_way_comparable<
              rfl::Tuple<rfl::Variant<bool, std::string>>>);
static_assert(!std::equality_comparable<VariantPatch>);
static_assert(!std::three_way_comparable<VariantPatch>);
static_assert(
    !std::three_way_comparable<std::map<std::string, VariantPatch>>);
static_assert(!std::three_way_comparable<
              std::optional<std::map<std::string, VariantPatch>>>);

// ---------------------------------------------------------------------------
// 3. Positive comparable controls
// ---------------------------------------------------------------------------

static_assert(std::equality_comparable<rfl::Tuple<>>);
static_assert(std::three_way_comparable<rfl::Tuple<>>);
static_assert(std::equality_comparable<rfl::NamedTuple<>>);
static_assert(std::three_way_comparable<rfl::NamedTuple<>>);
static_assert(std::equality_comparable<rfl::Tuple<int, std::string>>);
static_assert(std::three_way_comparable<rfl::Tuple<int, std::string>>);
static_assert(
    std::equality_comparable<
        rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", std::string>>>);
static_assert(
    std::three_way_comparable<
        rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", std::string>>>);
static_assert(std::equality_comparable<SimplePatch>);
static_assert(std::three_way_comparable<SimplePatch>);
static_assert(std::equality_comparable<
              std::optional<std::map<std::string, SimplePatch>>>);
static_assert(std::three_way_comparable<
              std::optional<std::map<std::string, SimplePatch>>>);

// ---------------------------------------------------------------------------
// 4. Runtime tests
// ---------------------------------------------------------------------------

TEST(generic, field_tuple_and_named_tuple_default_construction) {
  rfl::Field<"a", int> f_int{};
  EXPECT_EQ(f_int.value(), 0);
  rfl::Field<"s", std::string> f_str{};
  EXPECT_TRUE(f_str.value().empty());

  rfl::Tuple<int, std::string> t{};
  EXPECT_EQ(rfl::get<0>(t), 0);
  EXPECT_EQ(rfl::get<1>(t), "");

  rfl::Tuple<NonMovableDefault, int> nm{};
  EXPECT_EQ(rfl::get<0>(nm).v, 77);
  EXPECT_EQ(rfl::get<1>(nm), 0);

  rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", std::string>> nt{};
  EXPECT_EQ(nt.get<"a">(), 0);
  EXPECT_EQ(nt.get<"b">(), "");
}

#if defined(__cpp_exceptions) || defined(_CPPUNWIND)
namespace {
int g_live_tracked = 0;
int g_fail_after = -1;

struct CountingDefault {
  CountingDefault() {
    if (g_fail_after == 0) {
      throw std::runtime_error("default ctor failed");
    }
    if (g_fail_after > 0) {
      --g_fail_after;
    }
    ++g_live_tracked;
  }
  CountingDefault(const CountingDefault&) { ++g_live_tracked; }
  CountingDefault(CountingDefault&&) noexcept { ++g_live_tracked; }
  ~CountingDefault() { --g_live_tracked; }
};
}  // namespace

TEST(generic, tuple_default_ctor_exception_rollback) {
  for (int fail_at = 0; fail_at < 3; ++fail_at) {
    g_live_tracked = 0;
    g_fail_after = fail_at;
    EXPECT_THROW(
        (rfl::Tuple<CountingDefault, CountingDefault, CountingDefault>{}),
        std::runtime_error);
    EXPECT_EQ(g_live_tracked, 0) << "leak when failing at index " << fail_at;
  }
  g_fail_after = -1;
}
#endif

TEST(generic, named_tuple_sparse_optional_assignment_and_variant_map_json) {
  VariantPatch patch{};
  EXPECT_FALSE(patch.get<"name">().has_value());
  EXPECT_FALSE(patch.get<"download_path">().has_value());
  EXPECT_EQ(rfl::json::write(patch), "{}");

  patch.get<"name">() = "movies";
  EXPECT_TRUE(patch.get<"name">().has_value());
  EXPECT_EQ(*patch.get<"name">(), "movies");
  EXPECT_FALSE(patch.get<"download_path">().has_value());
  EXPECT_EQ(rfl::json::write(patch), R"({"name":"movies"})");

  VariantMapEnvelope env;
  env.rid = 42;
  auto& cats = env.categories.emplace();
  cats["movies"].get<"name">() = "movies";
  cats["tv"].get<"download_path">() =
      rfl::Variant<bool, std::string>(std::string("/data/tv"));

  const std::string wire = rfl::json::write(env);
  EXPECT_EQ(
      wire,
      R"({"rid":42,"categories":{"movies":{"name":"movies"},"tv":{"download_path":"/data/tv"}}})");

  const auto decoded = rfl::json::read<VariantMapEnvelope>(wire);
  ASSERT_TRUE(decoded.has_value()) << decoded.error().what();
  EXPECT_EQ(decoded->rid, 42);
  ASSERT_TRUE(decoded->categories.has_value());
  EXPECT_EQ(*decoded->categories->at("movies").get<"name">(), "movies");
  EXPECT_EQ(
      rfl::get<std::string>(*decoded->categories->at("tv").get<"download_path">()),
      "/data/tv");
}

TEST(generic, positive_comparable_tuple_named_tuple_and_eq_only) {
  rfl::NamedTuple<rfl::Field<"x", EqOnly>> e1(EqOnly{1});
  rfl::NamedTuple<rfl::Field<"x", EqOnly>> e2(EqOnly{1});
  rfl::NamedTuple<rfl::Field<"x", EqOnly>> e3(EqOnly{2});
  EXPECT_TRUE(e1 == e2);
  EXPECT_TRUE(e1 != e3);

  EXPECT_TRUE(rfl::Tuple<>{} == rfl::Tuple<>{});
  EXPECT_EQ(rfl::Tuple<>{} <=> rfl::Tuple<>{}, std::strong_ordering::equal);
  EXPECT_TRUE(rfl::NamedTuple<>{} == rfl::NamedTuple<>{});
  EXPECT_EQ(rfl::NamedTuple<>{} <=> rfl::NamedTuple<>{},
            std::strong_ordering::equal);

  SimplePatch p1{};
  SimplePatch p2{};
  EXPECT_EQ(p1, p2);
  EXPECT_EQ(p1 <=> p2, std::strong_ordering::equivalent);

  p1.get<"name">() = "alpha";
  p2.get<"name">() = "beta";
  EXPECT_NE(p1, p2);
  EXPECT_LT(p1, p2);
  EXPECT_EQ(p1 <=> p2, std::strong_ordering::less);
  EXPECT_EQ(p2 <=> p1, std::strong_ordering::greater);

  std::optional<std::map<std::string, SimplePatch>> m1;
  std::optional<std::map<std::string, SimplePatch>> m2;
  EXPECT_EQ(m1, m2);
  EXPECT_EQ(m1 <=> m2, std::strong_ordering::equivalent);

  m1.emplace()["k"] = p1;
  m2.emplace()["k"] = p2;
  EXPECT_NE(m1, m2);
  EXPECT_LT(m1, m2);
  EXPECT_EQ(m1 <=> m2, std::strong_ordering::less);

  rfl::NamedTuple<rfl::Field<"v", double>> d_nan(
      std::numeric_limits<double>::quiet_NaN());
  rfl::NamedTuple<rfl::Field<"v", double>> d_one(1.0);
  EXPECT_EQ(d_nan <=> d_one, std::partial_ordering::unordered);
}

}  // namespace test_tuple_named_tuple_comparisons_and_default_ctor
