#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/internal/Array.hpp>
#include <rfl/internal/has_arrays.hpp>
#include <rfl/internal/has_fields.hpp>
#include <rfl/internal/has_flatten_fields.hpp>
#include <rfl/internal/is_empty.hpp>
#include <rfl/json.hpp>

namespace test_c_array_and_inheritance_traits {

struct WithCArrayPlain {
  int arr[3] = {1, 2, 3};
  int tail = 4;
};

struct WithCArrayField {
  rfl::Field<"arr", int[3]> arr;
};

struct EmptyBase {};

struct DerivedEmpty : EmptyBase {};

struct BasePlain {
  int x = 1;
};

struct DerivedPlain : BasePlain {};

struct BaseAnnotated {
  rfl::Field<"x", int> x = 1;
};

struct DerivedAnnotated : BaseAnnotated {};

TEST(json, test_c_array_and_inheritance_traits) {
  using rfl::internal::has_arrays;
  using rfl::internal::has_fields;
  using rfl::internal::has_flatten_fields;
  using rfl::internal::is_empty;

  static_assert(!has_fields<WithCArrayPlain>());
  static_assert(!is_empty<WithCArrayPlain>());
  static_assert(has_fields<WithCArrayField>());
  static_assert(!is_empty<WithCArrayField>());

  static_assert(!has_fields<DerivedEmpty>());
  static_assert(is_empty<DerivedEmpty>());
  static_assert(!has_fields<DerivedPlain>());
  static_assert(!is_empty<DerivedPlain>());
  static_assert(has_fields<DerivedAnnotated>());
  static_assert(!is_empty<DerivedAnnotated>());

  static_assert(
      has_arrays<rfl::Tuple<rfl::internal::Array<int[3]>*, int*>>());
  static_assert(
      !has_flatten_fields<rfl::Tuple<rfl::internal::Array<int[3]>*, int*>>());

  const auto c_arr_res =
      rfl::json::read<WithCArrayPlain>(R"({"arr":[7,8,9],"tail":10})");
  ASSERT_TRUE(c_arr_res.has_value()) << c_arr_res.error().what();
  EXPECT_EQ(c_arr_res.value().arr[0], 7);
  EXPECT_EQ(c_arr_res.value().arr[2], 9);
  EXPECT_EQ(c_arr_res.value().tail, 10);

  const auto derived_res = rfl::json::read<DerivedPlain>(R"({"x":42})");
  ASSERT_TRUE(derived_res.has_value()) << derived_res.error().what();
  EXPECT_EQ(derived_res.value().x, 42);
}

}  // namespace test_c_array_and_inheritance_traits
