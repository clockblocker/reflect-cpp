#include <gtest/gtest.h>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <rfl.hpp>
#include <rfl/Extend.hpp>
#include <rfl/Omit.hpp>
#include <rfl/Omittable.hpp>
#include <rfl/Partial.hpp>
#include <rfl/Pick.hpp>
#include <rfl/Present.hpp>
#include <rfl/Readonly.hpp>
#include <rfl/Required.hpp>
#include <rfl/as.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/schema/LegacyParserHook.hpp>
#include <rfl/replace.hpp>
#include <rfl/schema/make.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace test_p52_repair_regressions {

struct Msg {
  std::string text;
};

struct HasBigArr {
  std::array<int, 300> arr;
};

struct HasCArray {
  int a[3];
};

struct OuterWithCArray {
  HasCArray h;
};

struct Flag {
  bool enabled;
};

struct ExplicitBox {
  int v = 0;
  explicit ExplicitBox(const int _x = 0) : v(_x) {}
};

struct CopyOnlyFallback {
  std::string s;
  CopyOnlyFallback(const char* _p) : s(_p) {}
  CopyOnlyFallback(const CopyOnlyFallback&) = default;
  CopyOnlyFallback(CopyOnlyFallback&&) = delete;
};

struct ConversionTarget {
  std::optional<int> opt;
  rfl::Omittable<bool> om_bool;
  rfl::Omittable<std::optional<bool>> om_opt_bool;
  rfl::Present<bool> pr_bool;
  double dbl;
  std::string str;
  ExplicitBox box;
};

struct SimpleRec {
  int x;
};

struct SnakeRec {
  int my_count;
};

struct OuterWithSnakeRec {
  SnakeRec inner;
};

struct MoveOnlyVal {
  std::unique_ptr<int> ptr;

  explicit MoveOnlyVal(const int _v = 0) : ptr(std::make_unique<int>(_v)) {}
  MoveOnlyVal(const MoveOnlyVal&) = delete;
  MoveOnlyVal& operator=(const MoveOnlyVal&) = delete;
  MoveOnlyVal(MoveOnlyVal&&) noexcept = default;
  MoveOnlyVal& operator=(MoveOnlyVal&&) noexcept = default;
};

struct MoveOnlyJsonPair {
  std::unique_ptr<int> ptr;
  int drop;
};

struct NonAssignableAlias {
  std::string s;
  NonAssignableAlias(const char* _p) : s(_p) {}
  NonAssignableAlias(NonAssignableAlias&&) noexcept = default;
  NonAssignableAlias(const NonAssignableAlias&) = default;
  NonAssignableAlias& operator=(const char*) = delete;
  NonAssignableAlias& operator=(NonAssignableAlias&&) = default;
  NonAssignableAlias& operator=(const NonAssignableAlias&) = default;
};

struct NonMovableInPlace {
  int v = 0;
  NonMovableInPlace(const int _x) : v(_x) {}
  NonMovableInPlace(const NonMovableInPlace&) = delete;
  NonMovableInPlace(NonMovableInPlace&&) = delete;
  NonMovableInPlace& operator=(const NonMovableInPlace&) = delete;
  NonMovableInPlace& operator=(NonMovableInPlace&&) = delete;
};

struct DefaultValReadonlyHolder {
  rfl::DefaultVal<rfl::Readonly<SimpleRec>> ro{
      rfl::Readonly<SimpleRec>(SimpleRec{42})};
};

class ConstFieldView {
 public:
  struct RflReadonlyTag {};
  using NT = rfl::NamedTuple<rfl::Field<"x", const int>>;
  NT nt_{42};
  const NT& named_tuple() const noexcept { return nt_; }
};

struct MutRefView {
  struct RflReadonlyTag {};
  mutable rfl::NamedTuple<rfl::Field<"x", int>> nt_{7};
  auto& named_tuple() const noexcept { return nt_; }
};

struct CustomOmBox {
  int v = 0;
};

struct CustomPrBox {
  int v = 0;
};

}  // namespace test_p52_repair_regressions

// Non-template custom Base::to_schema specializations for SIMP-262(3) / P2-2(3).
template <class R, class W, class ProcessorsType>
struct rfl::parsing::Parser<R, W,
                            rfl::Omittable<test_p52_repair_regressions::CustomOmBox>,
                            ProcessorsType> {
  using InputVarType = typename R::InputVarType;

  static rfl::Result<rfl::Omittable<test_p52_repair_regressions::CustomOmBox>>
  read(const R& _r, const InputVarType& _var) {
    auto v = rfl::parsing::Parser<R, W, int, ProcessorsType>::read(_r, _var);
    if (!v) return rfl::error(std::move(v).error());
    return rfl::Omittable<test_p52_repair_regressions::CustomOmBox>(
        test_p52_repair_regressions::CustomOmBox{*v});
  }

  template <class P>
  static void write(
      const W& _w,
      const rfl::Omittable<test_p52_repair_regressions::CustomOmBox>& _o,
      const P& _parent) {
    if (_o.has_value()) {
      rfl::parsing::Parser<R, W, int, ProcessorsType>::write(_w, _o->v,
                                                             _parent);
    } else {
      Parent<W>::add_null(_w, _parent);
    }
  }

  static rfl::parsing::schema::Type to_schema(
      std::map<std::string, rfl::parsing::schema::Type>*) {
    return rfl::parsing::schema::Type{
        rfl::parsing::schema::Type::String{}};
  }
};

template <class R, class W, class ProcessorsType>
struct rfl::parsing::Parser<R, W,
                            rfl::Present<test_p52_repair_regressions::CustomPrBox>,
                            ProcessorsType> {
  using InputVarType = typename R::InputVarType;

  static rfl::Result<rfl::Present<test_p52_repair_regressions::CustomPrBox>>
  read(const R& _r, const InputVarType& _var) {
    auto v = rfl::parsing::Parser<R, W, int, ProcessorsType>::read(_r, _var);
    if (!v) return rfl::error(std::move(v).error());
    return rfl::Present<test_p52_repair_regressions::CustomPrBox>(
        test_p52_repair_regressions::CustomPrBox{*v});
  }

  template <class P>
  static void write(
      const W& _w,
      const rfl::Present<test_p52_repair_regressions::CustomPrBox>& _p,
      const P& _parent) {
    rfl::parsing::Parser<R, W, int, ProcessorsType>::write(_w, _p.value().v,
                                                           _parent);
  }

  static rfl::parsing::schema::Type to_schema(
      std::map<std::string, rfl::parsing::schema::Type>*) {
    return rfl::parsing::schema::Type{
        rfl::parsing::schema::Type::Boolean{}};
  }
};

namespace test_p52_repair_regressions {

// ============================================================================
// P1-1: ReadonlyNamedTuple aggregate ctor rejects C-arrays/string literals
//       and single-field exact aggregate values before dto_named_tuple_t<S>.
// ============================================================================

TEST(p52_repair, p1_1_readonly_c_arrays_long_literals_and_big_array_field) {
  static_assert(std::is_constructible_v<rfl::Readonly<Msg>, const char(&)[6]>);
  static_assert(
      std::is_constructible_v<rfl::Readonly<Msg>, const char(&)[261]>);
  static_assert(!std::is_constructible_v<rfl::Readonly<Msg>, const int(&)[2][3]>);
  static_assert(
      std::is_constructible_v<rfl::Readonly<HasBigArr>, std::array<int, 300>>);
  static_assert(
      std::is_constructible_v<rfl::Readonly<OuterWithCArray>, HasCArray>);

  const rfl::Readonly<Msg> r_short("hello");
  EXPECT_EQ(r_short.get<"text">(), "hello");

  constexpr char kLong260[261] =
      "01234567890123456789012345678901234567890123456789"
      "01234567890123456789012345678901234567890123456789"
      "01234567890123456789012345678901234567890123456789"
      "01234567890123456789012345678901234567890123456789"
      "01234567890123456789012345678901234567890123456789"
      "0123456789";
  const rfl::Readonly<Msg> r_long(kLong260);
  EXPECT_EQ(r_long.get<"text">().size(), 260U);

  std::array<int, 300> big{};
  big[0] = 11;
  big[299] = 299;
  const rfl::Readonly<HasBigArr> r_big(big);
  EXPECT_EQ(r_big.get<"arr">()[0], 11);
  EXPECT_EQ(r_big.get<"arr">()[299], 299);

  const rfl::Readonly<OuterWithCArray> r_ca(HasCArray{{3, 4, 5}});
  EXPECT_EQ(r_ca.get<"h">().a[2], 5);
}

// ============================================================================
// SIMP-256: Guard explicit bool presence conversions in dto_extract_field_at
//           while preserving legitimate conversions + rfl::readonly(&flag).
// ============================================================================

TEST(p52_repair, simp256_bool_guard_legitimate_conversions_and_readonly_ptr) {
  // Compile-time proof that all presence/nullable explicit-bool traps are
  // caught by is_forbidden_bool_conv_v.
  using rfl::internal::is_forbidden_bool_conv_v;
  static_assert(is_forbidden_bool_conv_v<bool, rfl::Omittable<bool>&&>);
  static_assert(is_forbidden_bool_conv_v<bool, const rfl::Omittable<bool>&>);
  static_assert(is_forbidden_bool_conv_v<bool, std::optional<bool>&&>);
  static_assert(is_forbidden_bool_conv_v<bool, const std::optional<bool>&>);
  static_assert(is_forbidden_bool_conv_v<bool, std::shared_ptr<int>&&>);
  static_assert(is_forbidden_bool_conv_v<bool, std::unique_ptr<int>&&>);
  static_assert(
      is_forbidden_bool_conv_v<std::optional<bool>, rfl::Omittable<bool>&&>);
  static_assert(is_forbidden_bool_conv_v<std::optional<bool>,
                                         rfl::Omittable<std::optional<bool>>&&>);
  static_assert(
      is_forbidden_bool_conv_v<rfl::Omittable<bool>, std::optional<bool>&&>);
  static_assert(
      is_forbidden_bool_conv_v<rfl::Present<bool>, rfl::Omittable<bool>&&>);
  static_assert(
      is_forbidden_bool_conv_v<rfl::Present<bool>, std::optional<bool>&&>);
  static_assert(
      is_forbidden_bool_conv_v<std::optional<bool>, std::optional<int*>&&>);
  static_assert(is_forbidden_bool_conv_v<rfl::Description<"d", bool>,
                                         rfl::Description<"d", int*>&&>);
  static_assert(
      is_forbidden_bool_conv_v<rfl::Description<"d", bool>,
                               rfl::Description<"d", std::optional<bool>>&&>);

  // Legitimate implicit & non-bool explicit conversions remain allowed.
  static_assert(!is_forbidden_bool_conv_v<rfl::Omittable<bool>, bool&&>);
  static_assert(!is_forbidden_bool_conv_v<rfl::Present<bool>, bool&&>);
  static_assert(!is_forbidden_bool_conv_v<rfl::Omittable<std::optional<bool>>,
                                          std::optional<bool>&&>);
  static_assert(!is_forbidden_bool_conv_v<ExplicitBox, int&&>);
  static_assert(!is_forbidden_bool_conv_v<std::string, std::string_view&&>);

  // SIMP-308(4): Omittable::value_or allows explicit non-boolean conversions
  // and copy-only payloads on both lvalue and rvalue Omittable.
  const rfl::Omittable<std::string> om_empty_str;
  EXPECT_EQ(om_empty_str.value_or(std::string_view{"fallback"}), "fallback");
  EXPECT_EQ(rfl::Omittable<std::string>{}.value_or(std::string_view{"rval"}),
            "rval");
  const rfl::Omittable<ExplicitBox> om_empty_box;
  EXPECT_EQ(om_empty_box.value_or(42).v, 42);
  EXPECT_EQ(rfl::Omittable<ExplicitBox>{}.value_or(77).v, 77);
  const CopyOnlyFallback co_seed("seed");
  const rfl::Omittable<CopyOnlyFallback> om_empty_co;
  EXPECT_EQ(om_empty_co.value_or(co_seed).s, "seed");
  EXPECT_EQ(rfl::Omittable<CopyOnlyFallback>{}.value_or("lit").s, "lit");

  const auto converted = rfl::as<ConversionTarget>(
      rfl::make_field<"opt">(7), rfl::make_field<"om_bool">(false),
      rfl::make_field<"om_opt_bool">(std::optional<bool>{false}),
      rfl::make_field<"pr_bool">(false), rfl::make_field<"dbl">(42),
      rfl::make_field<"str">(static_cast<const char*>("hello")),
      rfl::make_field<"box">(99));
  ASSERT_TRUE(converted.opt.has_value());
  EXPECT_EQ(*converted.opt, 7);
  ASSERT_TRUE(converted.om_bool.has_value());
  EXPECT_FALSE(*converted.om_bool);
  ASSERT_TRUE(converted.om_opt_bool.has_value());
  ASSERT_TRUE(converted.om_opt_bool->has_value());
  EXPECT_FALSE(**converted.om_opt_bool);
  EXPECT_FALSE(converted.pr_bool.value());
  EXPECT_DOUBLE_EQ(converted.dbl, 42.0);
  EXPECT_EQ(converted.str, "hello");
  EXPECT_EQ(converted.box.v, 99);

  // Pointer peeling in rfl::readonly(&flag) preserves false!
  Flag f{false};
  const auto ro_f = rfl::readonly(&f);
  EXPECT_FALSE(ro_f.get<"enabled">());
  Flag f_true{true};
  const auto ro_t = rfl::readonly(&f_true);
  EXPECT_TRUE(ro_t.get<"enabled">());
}

// ============================================================================
// SIMP-257 + P2-2: Alias-safe Omittable::operator=, Readonly::to_view() const&&,
//                  prvalue pointer to_readonly_view(&s), and Omittable/Present
//                  ctor/eq constraints.
// ============================================================================

TEST(p52_repair, simp257_alias_safe_assign_rvalue_to_view_and_ptr_view) {
  // 1. Aliasing assignment on engaged std::string (UAF-free under ASan).
  rfl::Omittable<std::string> s(std::in_place, 4096U, 'x');
  s = s->c_str() + 1;
  ASSERT_TRUE(s.has_value());
  EXPECT_EQ(s->size(), 4095U);

  rfl::Omittable<std::string> self(
      std::string("long-heap-allocated-string-for-self-assign-0123456789"));
  self = *self;
  ASSERT_TRUE(self.has_value());
  EXPECT_EQ(*self, "long-heap-allocated-string-for-self-assign-0123456789");

  // 2. Engaged non-assignable but move-constructible aliasing temp path.
  rfl::Omittable<NonAssignableAlias> na(
      std::in_place, "long-heap-allocated-non-assignable-string-0123456789");
  na = na->s.c_str() + 5;
  ASSERT_TRUE(na.has_value());
  EXPECT_EQ(na->s, "heap-allocated-non-assignable-string-0123456789");

  // 3. Immovable non-assignable type rejects operator= (SIMP-296) and
  //    constructs in place via emplace().
  static_assert(!std::is_assignable_v<rfl::Omittable<NonMovableInPlace>&, int>);
  rfl::Omittable<NonMovableInPlace> nm;
  nm.emplace(77);
  ASSERT_TRUE(nm.has_value());
  EXPECT_EQ(nm->v, 77);

  // 4. ReadonlyNamedTuple::to_view() deleted on rvalues, valid on lvalues.
  static_assert(
      ![]<class X>() {
        return requires(X&& x) { std::move(x).to_view(); };
      }.template operator()<rfl::Readonly<SimpleRec>>());
  const auto ro = rfl::readonly(SimpleRec{42});
  EXPECT_EQ(*ro.to_view().get<"x">(), 42);

  // 5. to_readonly_view accepts prvalue pointers (&s) while deleting rvalue S{}.
  static_assert(
      ![]<class X>() {
        return requires(X&& x) { rfl::to_readonly_view(std::move(x)); };
      }.template operator()<SimpleRec>());
  SimpleRec rec{42};
  const auto v = rfl::to_readonly_view(&rec);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(v.get<"x">())>, const int*>);
  EXPECT_EQ(v.get<"x">(), &rec.x);
  EXPECT_EQ(*v.get<"x">(), 42);

  // 6. Research P2-2(1,2,4): copy-ctor constraints, cross-instantiation guards,
  //    and constexpr emplace/reset.
  static_assert(
      !std::is_constructible_v<rfl::Omittable<MoveOnlyVal>, const MoveOnlyVal&>);
  static_assert(
      !std::is_constructible_v<rfl::Present<MoveOnlyVal>, const MoveOnlyVal&>);
  static_assert(
      !std::is_constructible_v<rfl::Omittable<bool>, rfl::Omittable<int>>);
  static_assert(
      ![]<class A, class B>() {
        return requires(A a, B b) { a == b; };
      }.template operator()<rfl::Omittable<int>, rfl::Omittable<long>>());
  static_assert(
      ![]<class A, class B>() {
        return requires(A a, B b) { a == b; };
      }.template operator()<rfl::Present<int>, rfl::Present<long>>());

  rfl::Omittable<rfl::Omittable<int>> nested_om{rfl::Omittable<int>{12}};
  EXPECT_TRUE(nested_om == rfl::Omittable<int>{12});
  nested_om = rfl::Omittable<int>{34};
  ASSERT_TRUE(nested_om.has_value());
  ASSERT_TRUE(nested_om->has_value());
  EXPECT_EQ(**nested_om, 34);

  static_assert([]() consteval {
    rfl::Omittable<int> o;
    o.emplace(10);
    if (!o.has_value() || *o != 10) return false;
    o = 20;
    if (*o != 20) return false;
    o.reset();
    return !o.has_value();
  }());
}

// ============================================================================
// SIMP-258: Duplicate-key preservation in omit / replace and fan-out-safe
//           move gating in replace / as.
// ============================================================================

TEST(p52_repair, simp258_duplicate_key_omit_replace_and_as_fanout_safety) {
  using DupNT = rfl::NamedTuple<rfl::Field<"dup", std::string>,
                                rfl::Field<"mid", int>,
                                rfl::Field<"dup", std::string>>;
  using HeteroDupNT = rfl::NamedTuple<rfl::Field<"dup", int>,
                                      rfl::Field<"mid", double>,
                                      rfl::Field<"dup", std::string>>;

  const std::string kFirst =
      "first-long-heap-allocated-string-value-0123456789abcdef";
  const std::string kSecond =
      "second-long-heap-allocated-string-value-0123456789abcdef";

  // 1. rfl::omit preserves BOTH duplicate-key slots by positional plan.
  {
    DupNT nt(kFirst, 1, kSecond);
    const auto om_mv = rfl::omit<"mid">(std::move(nt));
    EXPECT_EQ(rfl::get<0>(om_mv), kFirst);
    EXPECT_EQ(rfl::get<1>(om_mv), kSecond);

    const DupNT nt_lval(kFirst, 2, kSecond);
    const auto om_cp = rfl::omit<"mid">(nt_lval);
    EXPECT_EQ(rfl::get<0>(om_cp), kFirst);
    EXPECT_EQ(rfl::get<1>(om_cp), kSecond);

    HeteroDupNT hnt(10, 3.5, kSecond);
    const auto h_om = rfl::omit<"mid">(std::move(hnt));
    EXPECT_EQ(rfl::get<0>(h_om), 10);
    EXPECT_EQ(rfl::get<1>(h_om), kSecond);
  }

  // 2. rfl::replace preserves unreplaced duplicate keys positionally.
  {
    DupNT nt(kFirst, 1, kSecond);
    const auto rep = rfl::replace(std::move(nt), rfl::make_field<"mid">(99));
    EXPECT_EQ(rfl::get<0>(rep), kFirst);
    EXPECT_EQ(rfl::get<1>(rep), 99);
    EXPECT_EQ(rfl::get<2>(rep), kSecond);

    HeteroDupNT hnt(10, 3.5, kSecond);
    const auto h_rep =
        rfl::replace(std::move(hnt), rfl::make_field<"mid">(7.25));
    EXPECT_EQ(rfl::get<0>(h_rep), 10);
    EXPECT_DOUBLE_EQ(rfl::get<1>(h_rep), 7.25);
    EXPECT_EQ(rfl::get<2>(h_rep), kSecond);
  }

  // 3. rfl::replace with rvalue replacement fanning out to duplicate keys
  //    copies safely instead of double-moving.
  {
    const std::string kRep =
        "replacement-long-heap-allocated-string-0123456789abcdef";
    DupNT nt(kFirst, 1, kSecond);
    const auto rep =
        rfl::replace(std::move(nt), rfl::make_field<"dup">(std::string(kRep)));
    EXPECT_EQ(rfl::get<0>(rep), kRep);
    EXPECT_EQ(rfl::get<1>(rep), 1);
    EXPECT_EQ(rfl::get<2>(rep), kRep);
  }

  // 4. rfl::as<DupNT> with rvalue source fanning out to duplicate target keys
  //    copies safely instead of double-moving.
  {
    struct Src {
      std::string dup;
      int mid;
    };
    const std::string kSrc =
        "source-long-heap-allocated-string-copied-safely-0123456789";
    const auto built = rfl::as<DupNT>(Src{kSrc, 7});
    EXPECT_EQ(rfl::get<0>(built), kSrc);
    EXPECT_EQ(rfl::get<1>(built), 7);
    EXPECT_EQ(rfl::get<2>(built), kSrc);
  }

  // 5. Unique-slot MoveOnly values still move cleanly in omit / replace / as.
  {
    using UniqueMoveNT = rfl::NamedTuple<rfl::Field<"keep", MoveOnlyVal>,
                                         rfl::Field<"drop", int>>;
    UniqueMoveNT src(MoveOnlyVal(55), 1);
    const auto om = rfl::omit<"drop">(std::move(src));
    EXPECT_EQ(*rfl::get<"keep">(om).ptr, 55);

    UniqueMoveNT src2(MoveOnlyVal(66), 2);
    const auto rep =
        rfl::replace(std::move(src2), rfl::make_field<"drop">(99));
    EXPECT_EQ(*rfl::get<"keep">(rep).ptr, 66);
    EXPECT_EQ(rfl::get<"drop">(rep), 99);
  }
}

// ============================================================================
// SIMP-259 & SIMP-262(1,2,3): ParserReadonly to_schema / const Readonly /
//                             DefaultDispatch + structural view & const parser
//                             folds.
// ============================================================================

TEST(p52_repair, simp259_and_simp262_readonly_parser_schema_and_views) {
  using Ro = rfl::Readonly<SimpleRec>;
  using RoParser = rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                                        Ro, rfl::Processors<>>;
  using ConstRoParser =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer, const Ro,
                           rfl::Processors<>>;
  static_assert(std::is_same_v<typename RoParser::DefaultDispatch, RoParser>);
  static_assert(
      std::is_same_v<typename ConstRoParser::DefaultDispatch, ConstRoParser>);
  static_assert(!rfl::parsing::schema::detail::LegacyParserHook<
                rfl::json::Reader, rfl::json::Writer>::template is_custom<
                Ro, rfl::Processors<>>());

  // Direct Parser::to_schema for Readonly, Present<Readonly>, Omittable<Readonly>,
  // and const Readonly.
  std::map<std::string, rfl::parsing::schema::Type> defs;
  const auto t_ro = RoParser::to_schema(&defs);
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      t_ro.variant_));
  const auto& ref =
      rfl::get<rfl::parsing::schema::Type::Reference>(t_ro.variant_);
  ASSERT_NE(defs.find(ref.name_), defs.end());

  std::map<std::string, rfl::parsing::schema::Type> defs_pr;
  const auto t_pr =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           rfl::Present<Ro>,
                           rfl::Processors<>>::to_schema(&defs_pr);
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      t_pr.variant_));
  EXPECT_EQ(defs_pr.size(), 1U);

  std::map<std::string, rfl::parsing::schema::Type> defs_om;
  const auto t_om =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           rfl::Omittable<Ro>,
                           rfl::Processors<>>::to_schema(&defs_om);
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      t_om.variant_));

  std::map<std::string, rfl::parsing::schema::Type> defs_cro;
  const auto t_cro = ConstRoParser::to_schema(&defs_cro);
  ASSERT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Reference>(
      t_cro.variant_));

  // rfl::json::read<const rfl::Readonly<S>> compiles and parses cleanly.
  const auto parsed_const = rfl::json::read<const Ro>(R"({"x":42})");
  ASSERT_TRUE(parsed_const.has_value()) << parsed_const.error().what();
  EXPECT_EQ(parsed_const->get<"x">(), 42);
  EXPECT_EQ(rfl::json::write(*parsed_const), R"({"x":42})");

  const auto parsed_bad = rfl::json::read<const Ro>(R"({"x":"not-an-int"})");
  EXPECT_FALSE(parsed_bad.has_value());

  // Move-only Readonly JSON roundtrip.
  const auto parsed_mo =
      rfl::json::read<rfl::Readonly<MoveOnlyJsonPair>>(R"({"ptr":7,"drop":3})");
  ASSERT_TRUE(parsed_mo.has_value()) << parsed_mo.error().what();
  ASSERT_NE(parsed_mo->get<"ptr">(), nullptr);
  EXPECT_EQ(*parsed_mo->get<"ptr">(), 7);
  EXPECT_EQ(parsed_mo->get<"drop">(), 3);

  // DefaultVal<Readonly<S>> emits its default value in JSON Schema (enabled by
  // DefaultDispatch = Parser).
  const std::string dv_schema =
      rfl::json::to_schema<DefaultValReadonlyHolder>();
  EXPECT_NE(dv_schema.find(R"("default":{"x":42})"), std::string::npos)
      << dv_schema;

  // Readonly under NoFieldNames, SnakeCaseToCamelCase, and AddStructName.
  const auto ro_pos = rfl::json::read<Ro, rfl::NoFieldNames>("[99]");
  ASSERT_TRUE(ro_pos.has_value()) << ro_pos.error().what();
  EXPECT_EQ(ro_pos->get<"x">(), 99);
  EXPECT_EQ(rfl::json::write<rfl::NoFieldNames>(*ro_pos), "[99]");

  const auto ro_snake = rfl::readonly(OuterWithSnakeRec{SnakeRec{17}});
  const std::string snake_json =
      rfl::json::write<rfl::SnakeCaseToCamelCase>(ro_snake);
  EXPECT_EQ(snake_json, R"({"inner":{"myCount":17}})");
  const auto snake_back =
      rfl::json::read<rfl::Readonly<OuterWithSnakeRec>,
                      rfl::SnakeCaseToCamelCase>(snake_json);
  ASSERT_TRUE(snake_back.has_value()) << snake_back.error().what();
  EXPECT_EQ(snake_back->get<"inner">().my_count, 17);

  const std::string tagged_json =
      rfl::json::write<rfl::AddStructName<"type">>(ro_snake);
  EXPECT_NE(tagged_json.find(R"("type":"SnakeRec")"), std::string::npos)
      << tagged_json;

  // SIMP-262(1): MutRefView::named_tuple() const yields const int*.
  MutRefView mv;
  const auto mv_view = rfl::to_view(mv);
  static_assert(
      std::is_same_v<std::remove_cvref_t<decltype(mv_view.get<"x">())>,
                     const int*>);
  EXPECT_EQ(*mv_view.get<"x">(), 7);

  // SIMP-262(2): rfl::extend on custom HasReadonlyNamedTuple with const field.
  const auto ext_cf = rfl::extend(ConstFieldView{}, rfl::make_field<"y">(9));
  EXPECT_EQ(ext_cf.get<"x">(), 42);
  EXPECT_EQ(ext_cf.get<"y">(), 9);
  const auto ro_cf = rfl::readonly(ConstFieldView{});
  EXPECT_EQ(ro_cf.get<"x">(), 42);

  // SIMP-262(3) / P2-2(3): const Omittable / const Present wrapping a custom
  // non-template Base::to_schema specialization.
  std::map<std::string, rfl::parsing::schema::Type> defs_custom;
  const auto t_custom_om =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           const rfl::Omittable<CustomOmBox>,
                           rfl::Processors<>>::to_schema(&defs_custom);
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::String>(
      t_custom_om.variant_));

  const auto t_custom_pr =
      rfl::parsing::Parser<rfl::json::Reader, rfl::json::Writer,
                           const rfl::Present<CustomPrBox>,
                           rfl::Processors<>>::to_schema(&defs_custom);
  EXPECT_TRUE(rfl::holds_alternative<rfl::parsing::schema::Type::Boolean>(
      t_custom_pr.variant_));

  static_assert(
      rfl::parsing::schema::detail::LegacyParserHook<
          rfl::json::Reader, rfl::json::Writer>::template is_custom<
          const rfl::Omittable<CustomOmBox>, rfl::Processors<>>());
  static_assert(
      rfl::parsing::schema::detail::LegacyParserHook<
          rfl::json::Reader, rfl::json::Writer>::template is_custom<
          const rfl::Present<CustomPrBox>, rfl::Processors<>>());
}

}  // namespace test_p52_repair_regressions
