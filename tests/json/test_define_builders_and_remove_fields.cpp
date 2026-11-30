#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

namespace test_define_builders_and_remove_fields {

template <int I>
struct AltType {
  int v = I;
};

TEST(json, test_remove_fields_edge_cases_and_wide_scale) {
  using FullNT =
      rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"b", double>,
                      rfl::Field<"c", std::string>, rfl::Field<"d", bool>>;

  static_assert(std::is_same_v<rfl::remove_fields_t<FullNT>, FullNT>);
  static_assert(
      std::is_same_v<rfl::remove_fields_t<FullNT, "nonexistent">, FullNT>);
  static_assert(
      std::is_same_v<
          rfl::remove_fields_t<FullNT, "a", "c", "a", "missing">,
          rfl::NamedTuple<rfl::Field<"b", double>, rfl::Field<"d", bool>>>);
  static_assert(
      std::is_same_v<rfl::remove_fields_t<FullNT, "a", "b", "c", "d">,
                     rfl::NamedTuple<>>);
  static_assert(
      std::is_same_v<rfl::remove_fields_t<rfl::NamedTuple<>, "a">,
                     rfl::NamedTuple<>>);
  static_assert(
      std::is_same_v<rfl::remove_fields_t<const rfl::NamedTuple<>&, "a">,
                     rfl::NamedTuple<>>);
  static_assert(
      std::is_same_v<
          rfl::remove_fields_t<const FullNT&, "b", "d">,
          rfl::NamedTuple<rfl::Field<"a", int>, rfl::Field<"c", std::string>>>);
  static_assert(
      std::is_same_v<
          rfl::remove_fields_t<FullNT&&, "a", "d">,
          rfl::NamedTuple<rfl::Field<"b", double>,
                          rfl::Field<"c", std::string>>>);

  FullNT full(10, 2.5, std::string("hi"), true);
  rfl::remove_fields_t<FullNT, "a", "c"> filtered(full);
  EXPECT_DOUBLE_EQ(filtered.get<"b">(), 2.5);
  EXPECT_TRUE(filtered.get<"d">());

  using NT32 = rfl::define_named_tuple_t<
      rfl::Field<"f00", int>, rfl::Field<"f01", int>, rfl::Field<"f02", int>,
      rfl::Field<"f03", int>, rfl::Field<"f04", int>, rfl::Field<"f05", int>,
      rfl::Field<"f06", int>, rfl::Field<"f07", int>, rfl::Field<"f08", int>,
      rfl::Field<"f09", int>, rfl::Field<"f10", int>, rfl::Field<"f11", int>,
      rfl::Field<"f12", int>, rfl::Field<"f13", int>, rfl::Field<"f14", int>,
      rfl::Field<"f15", int>, rfl::Field<"f16", int>, rfl::Field<"f17", int>,
      rfl::Field<"f18", int>, rfl::Field<"f19", int>, rfl::Field<"f20", int>,
      rfl::Field<"f21", int>, rfl::Field<"f22", int>, rfl::Field<"f23", int>,
      rfl::Field<"f24", int>, rfl::Field<"f25", int>, rfl::Field<"f26", int>,
      rfl::Field<"f27", int>, rfl::Field<"f28", int>, rfl::Field<"f29", int>,
      rfl::Field<"f30", int>, rfl::Field<"f31", int>>;

  using Odd16 = rfl::remove_fields_t<
      NT32, "f00", "f02", "f04", "f06", "f08", "f10", "f12", "f14", "f16",
      "f18", "f20", "f22", "f24", "f26", "f28", "f30">;
  using ExpectedOdd16 = rfl::NamedTuple<
      rfl::Field<"f01", int>, rfl::Field<"f03", int>, rfl::Field<"f05", int>,
      rfl::Field<"f07", int>, rfl::Field<"f09", int>, rfl::Field<"f11", int>,
      rfl::Field<"f13", int>, rfl::Field<"f15", int>, rfl::Field<"f17", int>,
      rfl::Field<"f19", int>, rfl::Field<"f21", int>, rfl::Field<"f23", int>,
      rfl::Field<"f25", int>, rfl::Field<"f27", int>, rfl::Field<"f29", int>,
      rfl::Field<"f31", int>>;
  static_assert(std::is_same_v<Odd16, ExpectedOdd16>);
}

TEST(json, test_define_builders_balanced_and_fast_paths) {
  // define_named_tuple_t: empty, single, pair, all-plain fast path, and mixed
  // 4-way balanced merge.
  static_assert(
      std::is_same_v<rfl::define_named_tuple_t<>, rfl::NamedTuple<>>);
  static_assert(
      std::is_same_v<rfl::define_named_tuple_t<rfl::NamedTuple<>>,
                     rfl::NamedTuple<>>);
  static_assert(
      std::is_same_v<rfl::define_named_tuple_t<rfl::Field<"x", int>>,
                     rfl::NamedTuple<rfl::Field<"x", int>>>);

  using NT16A = rfl::define_named_tuple_t<
      rfl::Field<"f00", int>, rfl::Field<"f01", int>, rfl::Field<"f02", int>,
      rfl::Field<"f03", int>, rfl::Field<"f04", int>, rfl::Field<"f05", int>,
      rfl::Field<"f06", int>, rfl::Field<"f07", int>, rfl::Field<"f08", int>,
      rfl::Field<"f09", int>, rfl::Field<"f10", int>, rfl::Field<"f11", int>,
      rfl::Field<"f12", int>, rfl::Field<"f13", int>, rfl::Field<"f14", int>,
      rfl::Field<"f15", int>>;
  using NT16B = rfl::define_named_tuple_t<
      rfl::Field<"f16", int>, rfl::Field<"f17", int>, rfl::Field<"f18", int>,
      rfl::Field<"f19", int>, rfl::Field<"f20", int>, rfl::Field<"f21", int>,
      rfl::Field<"f22", int>, rfl::Field<"f23", int>, rfl::Field<"f24", int>,
      rfl::Field<"f25", int>, rfl::Field<"f26", int>, rfl::Field<"f27", int>,
      rfl::Field<"f28", int>, rfl::Field<"f29", int>, rfl::Field<"f30", int>,
      rfl::Field<"f31", int>>;
  using NT32Mixed = rfl::define_named_tuple_t<
      NT16A, rfl::NamedTuple<>,
      rfl::NamedTuple<rfl::Field<"f16", int>, rfl::Field<"f17", int>>,
      rfl::Field<"f18", int>, rfl::Field<"f19", int>,
      rfl::NamedTuple<rfl::Field<"f20", int>, rfl::Field<"f21", int>,
                      rfl::Field<"f22", int>, rfl::Field<"f23", int>>,
      rfl::NamedTuple<rfl::Field<"f24", int>, rfl::Field<"f25", int>,
                      rfl::Field<"f26", int>, rfl::Field<"f27", int>>,
      rfl::Field<"f28", int>, rfl::Field<"f29", int>, rfl::Field<"f30", int>,
      rfl::Field<"f31", int>>;
  static_assert(NT32Mixed::size() == 32);
  static_assert(
      std::is_same_v<NT32Mixed, rfl::define_named_tuple_t<NT16A, NT16B>>);

  // define_literal_t: empty, 32 single-tag fast path, mixed multi-tag, and
  // duplicates.
  static_assert(std::is_same_v<rfl::define_literal_t<>, rfl::Literal<>>);
  using Lit32 = rfl::define_literal_t<
      rfl::Literal<"l00">, rfl::Literal<"l01">, rfl::Literal<"l02">,
      rfl::Literal<"l03">, rfl::Literal<"l04">, rfl::Literal<"l05">,
      rfl::Literal<"l06">, rfl::Literal<"l07">, rfl::Literal<"l08">,
      rfl::Literal<"l09">, rfl::Literal<"l10">, rfl::Literal<"l11">,
      rfl::Literal<"l12">, rfl::Literal<"l13">, rfl::Literal<"l14">,
      rfl::Literal<"l15">, rfl::Literal<"l16">, rfl::Literal<"l17">,
      rfl::Literal<"l18">, rfl::Literal<"l19">, rfl::Literal<"l20">,
      rfl::Literal<"l21">, rfl::Literal<"l22">, rfl::Literal<"l23">,
      rfl::Literal<"l24">, rfl::Literal<"l25">, rfl::Literal<"l26">,
      rfl::Literal<"l27">, rfl::Literal<"l28">, rfl::Literal<"l29">,
      rfl::Literal<"l30">, rfl::Literal<"l31">>;
  static_assert(Lit32::size() == 32);
  static_assert(Lit32::value_of<"l00">() == 0);
  static_assert(Lit32::value_of<"l31">() == 31);

  using LitMixed = rfl::define_literal_t<
      rfl::Literal<"a", "b">, rfl::Literal<>, rfl::Literal<"c">,
      rfl::Literal<"d", "e", "f">, rfl::Literal<"b", "g">>;
  static_assert(std::is_same_v<
                LitMixed, rfl::Literal<"a", "b", "c", "d", "e", "f", "b", "g">>);

  // define_variant_t: 32 plain types, mixed variants, duplicates, and nested
  // variants (unwrapped only one level).
  using VarPlain = rfl::define_variant_t<
      AltType<0>, AltType<1>, AltType<2>, AltType<3>, AltType<4>, AltType<5>,
      AltType<6>, AltType<7>, AltType<8>, AltType<9>, AltType<10>, AltType<11>,
      AltType<12>, AltType<13>, AltType<14>, AltType<15>, AltType<16>,
      AltType<17>, AltType<18>, AltType<19>, AltType<20>, AltType<21>,
      AltType<22>, AltType<23>, AltType<24>, AltType<25>, AltType<26>,
      AltType<27>, AltType<28>, AltType<29>, AltType<30>, AltType<31>>;
  static_assert(std::variant_size_v<VarPlain> == 32);

  using VarMixed = rfl::define_variant_t<
      std::variant<AltType<0>, AltType<1>>, AltType<2>,
      std::variant<AltType<3>, AltType<4>, AltType<5>>,
      std::variant<AltType<1>>, std::variant<std::variant<AltType<6>>>,
      AltType<7>>;
  static_assert(
      std::is_same_v<VarMixed,
                     std::variant<AltType<0>, AltType<1>, AltType<2>,
                                  AltType<3>, AltType<4>, AltType<5>,
                                  AltType<1>, std::variant<AltType<6>>,
                                  AltType<7>>>);

  // define_tagged_union_t: mixed TaggedUnion + NamedTuple and 32 NamedTuples
  // fast path.
  using TN0 = rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"t0">>>;
  using TN1 = rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"t1">>>;
  using TN2 = rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"t2">>>;
  using TN3 = rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"t3">>>;
  using TN4 = rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"t4">>>;
  using TN5 = rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"t5">>>;
  using TU_A = rfl::TaggedUnion<"tag", TN0, TN1>;
  using TU_B = rfl::TaggedUnion<"tag", TN3, TN4>;
  using TU_Merged = rfl::define_tagged_union_t<"tag", TU_A, TN2, TU_B, TN5>;
  static_assert(
      std::is_same_v<TU_Merged,
                     rfl::TaggedUnion<"tag", TN0, TN1, TN2, TN3, TN4, TN5>>);

  using TU32 = rfl::define_tagged_union_t<
      "tag",
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u00">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u01">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u02">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u03">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u04">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u05">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u06">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u07">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u08">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u09">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u10">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u11">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u12">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u13">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u14">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u15">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u16">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u17">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u18">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u19">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u20">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u21">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u22">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u23">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u24">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u25">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u26">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u27">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u28">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u29">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u30">>>,
      rfl::NamedTuple<rfl::Field<"tag", rfl::Literal<"u31">>>>;
  static_assert(rfl::possible_tags_t<TU32>::size() == 32);

  // Runtime JSON sanity check on a merged tagged union.
  const TU_Merged val = TN2(rfl::Literal<"t2">());
  const auto js = rfl::json::write(val);
  EXPECT_EQ(js, R"({"tag":"t2"})");
  const auto parsed = rfl::json::read<TU_Merged>(js);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed.value().variant().index(), 2U);
}

}  // namespace test_define_builders_and_remove_fields
