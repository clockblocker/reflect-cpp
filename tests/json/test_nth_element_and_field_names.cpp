#include <gtest/gtest.h>

#include <cstddef>
#include <memory>
#include <rfl.hpp>
#include <rfl/internal/no_duplicate_field_names.hpp>
#include <rfl/internal/nth_element.hpp>
#include <rfl/internal/nth_element_t.hpp>
#include <rfl/json.hpp>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>

namespace test_nth_element_and_field_names {

struct Incomplete;

struct Empty {};

struct InnerRenamed {
  rfl::Rename<"renamedInner", int> inner_a = 1;
  std::string inner_b = "hi";
};

struct WithRenameAndFlatten {
  rfl::Rename<"firstName", std::string> first_name = "Ada";
  rfl::Flatten<InnerRenamed> flat{};
  rfl::Flatten<Empty> empty_flat{};
  const int constant_val = 7;
};

struct Wide64 {
  int f63 = 63, f62 = 62, f61 = 61, f60 = 60;
  int f59 = 59, f58 = 58, f57 = 57, f56 = 56;
  int f55 = 55, f54 = 54, f53 = 53, f52 = 52;
  int f51 = 51, f50 = 50, f49 = 49, f48 = 48;
  int f47 = 47, f46 = 46, f45 = 45, f44 = 44;
  int f43 = 43, f42 = 42, f41 = 41, f40 = 40;
  int f39 = 39, f38 = 38, f37 = 37, f36 = 36;
  int f35 = 35, f34 = 34, f33 = 33, f32 = 32;
  int f31 = 31, f30 = 30, f29 = 29, f28 = 28;
  int f27 = 27, f26 = 26, f25 = 25, f24 = 24;
  int f23 = 23, f22 = 22, f21 = 21, f20 = 20;
  int f19 = 19, f18 = 18, f17 = 17, f16 = 16;
  int f15 = 15, f14 = 14, f13 = 13, f12 = 12;
  int f11 = 11, f10 = 10, f09 = 9, f08 = 8;
  int f07 = 7, f06 = 6, f05 = 5, f04 = 4;
  int f03 = 3, f02 = 2, f01 = 1, f00 = 0;
};

template <class T>
struct LiteralToFieldTuple;

template <rfl::internal::StringLiteral... _names>
struct LiteralToFieldTuple<rfl::Literal<_names...>> {
  using Type = rfl::Tuple<rfl::Field<_names, int>...>;
};

template <class Lit>
using LiteralToFieldTupleT = typename LiteralToFieldTuple<Lit>::Type;

template <std::size_t... _is>
consteval std::size_t sum_nth_element_t_pack(std::index_sequence<_is...>) {
  return (std::size_t{0} + ... +
          rfl::internal::nth_element_t<
              static_cast<int>(_is),
              std::integral_constant<std::size_t, _is>...>::value);
}

template <std::size_t... _is>
consteval std::size_t sum_nth_element_values(std::index_sequence<_is...>) {
  return (std::size_t{0} + ... +
          rfl::internal::nth_element<static_cast<int>(_is)>(_is...));
}

TEST(json, test_nth_element_t_edge_cases_and_wide_pack) {
  using rfl::internal::nth_element_t;

  // Duplicate types in the same pack must never be ambiguous.
  static_assert(std::is_same_v<nth_element_t<0, int, int, double, int>, int>);
  static_assert(std::is_same_v<nth_element_t<1, int, int, double, int>, int>);
  static_assert(
      std::is_same_v<nth_element_t<2, int, int, double, int>, double>);
  static_assert(std::is_same_v<nth_element_t<3, int, int, double, int>, int>);

  // cv-qualified, references, pointers, C arrays, void, functions, incomplete.
  static_assert(
      std::is_same_v<nth_element_t<0, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     const int>);
  static_assert(
      std::is_same_v<nth_element_t<1, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     int&>);
  static_assert(
      std::is_same_v<nth_element_t<2, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     const int&>);
  static_assert(
      std::is_same_v<nth_element_t<3, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     int&&>);
  static_assert(
      std::is_same_v<nth_element_t<4, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     int*>);
  static_assert(
      std::is_same_v<nth_element_t<5, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     int[3]>);
  static_assert(
      std::is_same_v<nth_element_t<6, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     int[]>);
  static_assert(
      std::is_same_v<nth_element_t<7, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     void>);
  static_assert(
      std::is_same_v<nth_element_t<8, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     void()>);
  static_assert(
      std::is_same_v<nth_element_t<9, const int, int&, const int&, int&&,
                                   int*, int[3], int[], void, void(),
                                   Incomplete>,
                     Incomplete>);

  // Wide pack (N = 64) indexed across all positions.
  static_assert(sum_nth_element_t_pack(std::make_index_sequence<64>{}) ==
                64 * 63 / 2);

  SUCCEED();
}

TEST(json, test_nth_element_value_return_and_wide_pack) {
  using rfl::internal::nth_element;

  // Duplicate types in constexpr context.
  static_assert(nth_element<0>(10, 20, 30, 40) == 10);
  static_assert(nth_element<2>(10, 20, 30, 40) == 30);
  static_assert(nth_element<3>(10, 20, 30, 40) == 40);

  // Wide pack (N = 64) indexed across all positions at compile time.
  static_assert(sum_nth_element_values(std::make_index_sequence<64>{}) ==
                64 * 63 / 2);

  // Returns by decayed value (prvalue), never a potentially dangling reference.
  int lval = 1;
  const int clval = 2;
  int arr[3] = {10, 20, 30};

  static_assert(
      !std::is_reference_v<decltype(nth_element<0>(std::string("hi"), 2))>);
  static_assert(
      std::is_same_v<decltype(nth_element<0>(std::string("hi"), 2)),
                     std::string>);
  static_assert(!std::is_reference_v<decltype(nth_element<0>(lval, 2))>);
  static_assert(std::is_same_v<decltype(nth_element<0>(lval, clval, 3, arr)),
                               int>);
  static_assert(std::is_same_v<decltype(nth_element<1>(lval, clval, 3, arr)),
                               int>);
  static_assert(std::is_same_v<decltype(nth_element<2>(lval, clval, 3, arr)),
                               int>);
  static_assert(std::is_same_v<decltype(nth_element<3>(lval, clval, 3, arr)),
                               int*>);

  // Safe temporary lifetime extension when binding const auto& to the result.
  const auto& x = nth_element<0>(std::string("hi"), 2);
  EXPECT_EQ(x, "hi");

  EXPECT_EQ(nth_element<0>(lval, clval, 3, arr), 1);
  EXPECT_EQ(nth_element<1>(lval, clval, 3, arr), 2);
  EXPECT_EQ(nth_element<2>(lval, clval, 3, arr), 3);
  EXPECT_EQ(nth_element<3>(lval, clval, 3, arr), arr);

  // Move-only rvalue works and only the selected argument is moved/copied;
  // non-selected move-only lvalues are neither copied nor moved.
  auto non_selected_move_only = std::make_unique<int>(7);
  auto moved =
      nth_element<1>(non_selected_move_only, std::make_unique<int>(99), clval);
  ASSERT_NE(moved, nullptr);
  EXPECT_EQ(*moved, 99);
  ASSERT_NE(non_selected_move_only, nullptr);
  EXPECT_EQ(*non_selected_move_only, 7);

  // Non-selected copyable lvalues are not copied, and selected lvalues are
  // copied cleanly without noexcept termination.
  struct CopyCounter {
    int* copies;
    int value;
    CopyCounter(int* c, int v) : copies(c), value(v) {}
    CopyCounter(const CopyCounter& o) : copies(o.copies), value(o.value) {
      ++(*copies);
    }
    CopyCounter(CopyCounter&& o) noexcept : copies(o.copies), value(o.value) {}
  };
  int copy_count = 0;
  CopyCounter c0(&copy_count, 10);
  CopyCounter c1(&copy_count, 20);
  const auto chosen = nth_element<1>(c0, c1, clval);
  EXPECT_EQ(chosen.value, 20);
  EXPECT_EQ(copy_count, 1);
}

TEST(json, test_get_field_names_wide_rename_flatten_and_empty) {
  // Empty struct.
  using EmptyNames = rfl::field_names_t<Empty>;
  static_assert(EmptyNames::size() == 0);

  // Rename + Flatten (including empty flattened struct) + const member.
  using CombinedNames = rfl::field_names_t<WithRenameAndFlatten>;
  static_assert(CombinedNames::size() == 4);
  static_assert(CombinedNames::name_of<0>().name_view() == "firstName");
  static_assert(CombinedNames::name_of<1>().name_view() == "renamedInner");
  static_assert(CombinedNames::name_of<2>().name_view() == "inner_b");
  static_assert(CombinedNames::name_of<3>().name_view() == "constant_val");
  static_assert(!CombinedNames::has_duplicates());

  // Pointer and cvref types.
  static_assert(
      std::is_same_v<rfl::field_names_t<WithRenameAndFlatten*>, CombinedNames>);
  static_assert(std::is_same_v<rfl::field_names_t<const WithRenameAndFlatten&>,
                               CombinedNames>);

  // Local struct.
  struct LocalStruct {
    int alpha;
    double beta;
  };
  using LocalNames = rfl::field_names_t<LocalStruct>;
  static_assert(LocalNames::size() == 2);
  static_assert(LocalNames::name_of<0>().name_view() == "alpha");
  static_assert(LocalNames::name_of<1>().name_view() == "beta");

  // Wide 64-field struct.
  using WideNames = rfl::field_names_t<Wide64>;
  static_assert(WideNames::size() == 64);
  static_assert(WideNames::name_of<0>().name_view() == "f63");
  static_assert(WideNames::name_of<31>().name_view() == "f32");
  static_assert(WideNames::name_of<63>().name_view() == "f00");
  static_assert(!WideNames::has_duplicates());

#ifndef REFLECTCPP_USE_CPP26_REFLECTION
  // Verify backward-compatible get_ith_field_from_fake_object helper inside a
  // consteval context so fake-object pointers are never emitted at runtime
  // (avoiding an ODR-use link error on the undefined fake object at -O0).
  static_assert([]() consteval {
    constexpr auto p0 =
        rfl::internal::cpp20::get_ith_field_from_fake_object<Wide64, 0>();
    constexpr auto p63 =
        rfl::internal::cpp20::get_ith_field_from_fake_object<Wide64, 63>();
    static_assert(std::is_same_v<decltype(p0), const int* const>);
    static_assert(std::is_same_v<decltype(p63), const int* const>);
    return p0 != p63;
  }());
#endif

  // Runtime JSON round-trip on wide 64-field struct.
  Wide64 original{};
  original.f63 = 1001;
  original.f00 = 2002;
  const auto json_str = rfl::json::write(original);
  const auto parsed = rfl::json::read<Wide64>(json_str);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed.value().f63, 1001);
  EXPECT_EQ(parsed.value().f32, 32);
  EXPECT_EQ(parsed.value().f00, 2002);
}

TEST(json, test_no_duplicate_field_names_adversarial_wide) {
  using rfl::internal::no_duplicate_field_names;

  // Empty, single, std::tuple, and cvref-qualified tuple.
  static_assert(no_duplicate_field_names<rfl::Tuple<>>());
  static_assert(no_duplicate_field_names<std::tuple<>>());
  static_assert(no_duplicate_field_names<rfl::Tuple<rfl::Field<"a", int>>>());
  static_assert(no_duplicate_field_names<std::tuple<rfl::Field<"a", int>>>());
  static_assert(
      no_duplicate_field_names<const rfl::Tuple<rfl::Field<"b", int>,
                                                rfl::Field<"a", int>>&>());
  static_assert(
      !no_duplicate_field_names<std::tuple<rfl::Field<"b", int>,
                                           rfl::Field<"a", int>,
                                           rfl::Field<"b", double>>>());

  // 64-field reverse-sorted (strictly decreasing).
  using Reverse64Unique = rfl::Literal<
      "f63", "f62", "f61", "f60", "f59", "f58", "f57", "f56", "f55", "f54",
      "f53", "f52", "f51", "f50", "f49", "f48", "f47", "f46", "f45", "f44",
      "f43", "f42", "f41", "f40", "f39", "f38", "f37", "f36", "f35", "f34",
      "f33", "f32", "f31", "f30", "f29", "f28", "f27", "f26", "f25", "f24",
      "f23", "f22", "f21", "f20", "f19", "f18", "f17", "f16", "f15", "f14",
      "f13", "f12", "f11", "f10", "f09", "f08", "f07", "f06", "f05", "f04",
      "f03", "f02", "f01", "f00">;
  static_assert(
      no_duplicate_field_names<LiteralToFieldTupleT<Reverse64Unique>>());

  // 64-field alternating even/odd (adversarial for Shellsort gap /= 2).
  using Alternating64Unique = rfl::Literal<
      "f00", "f32", "f01", "f33", "f02", "f34", "f03", "f35", "f04", "f36",
      "f05", "f37", "f06", "f38", "f07", "f39", "f08", "f40", "f09", "f41",
      "f10", "f42", "f11", "f43", "f12", "f44", "f13", "f45", "f14", "f46",
      "f15", "f47", "f16", "f48", "f17", "f49", "f18", "f50", "f19", "f51",
      "f20", "f52", "f21", "f53", "f22", "f54", "f23", "f55", "f24", "f56",
      "f25", "f57", "f26", "f58", "f27", "f59", "f28", "f60", "f29", "f61",
      "f30", "f62", "f31", "f63">;
  static_assert(
      no_duplicate_field_names<LiteralToFieldTupleT<Alternating64Unique>>());

  // Duplicate at first and last positions.
  using DupFirstLast64 = rfl::Literal<
      "f00", "f62", "f61", "f60", "f59", "f58", "f57", "f56", "f55", "f54",
      "f53", "f52", "f51", "f50", "f49", "f48", "f47", "f46", "f45", "f44",
      "f43", "f42", "f41", "f40", "f39", "f38", "f37", "f36", "f35", "f34",
      "f33", "f32", "f31", "f30", "f29", "f28", "f27", "f26", "f25", "f24",
      "f23", "f22", "f21", "f20", "f19", "f18", "f17", "f16", "f15", "f14",
      "f13", "f12", "f11", "f10", "f09", "f08", "f07", "f06", "f05", "f04",
      "f03", "f02", "f01", "f00">;
  static_assert(
      !no_duplicate_field_names<LiteralToFieldTupleT<DupFirstLast64>>());

  // Duplicate in the middle of alternating 64-field pack.
  using DupMid64 = rfl::Literal<
      "f00", "f32", "f01", "f33", "f02", "f34", "f03", "f35", "f04", "f36",
      "f05", "f37", "f06", "f38", "f07", "f39", "f08", "f40", "f09", "f41",
      "f10", "f42", "f11", "f43", "f12", "f44", "f13", "f45", "f14", "f46",
      "f15", "f47", "f16", "f48", "f17", "f49", "f18", "f50", "f19", "f51",
      "f20", "f52", "f21", "f53", "f22", "f54", "f23", "f55", "f24", "f56",
      "f25", "f57", "f26", "f58", "f27", "f59", "f28", "f60", "f29", "f17",
      "f30", "f62", "f31", "f63">;
  static_assert(!no_duplicate_field_names<LiteralToFieldTupleT<DupMid64>>());

  SUCCEED();
}

}  // namespace test_nth_element_and_field_names
