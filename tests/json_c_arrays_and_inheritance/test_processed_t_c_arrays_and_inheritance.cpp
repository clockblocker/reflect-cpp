#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>
#include <utility>

namespace test_processed_t_c_arrays_and_inheritance {

template <class T>
using ref_ptr_named_tuple_t =
    decltype(rfl::internal::to_ptr_named_tuple<T>(std::declval<T>()));

template <class T, class... Ps>
using ref_processed_t = typename rfl::internal::remove_ptrs_nt<
    decltype(rfl::Processors<Ps...>::template process<
             T, ref_ptr_named_tuple_t<T>>(
        std::declval<ref_ptr_named_tuple_t<T>>()))>::NamedTupleType;

template <class T>
constexpr bool ptr_matches_v =
    std::is_same_v<rfl::internal::ptr_named_tuple_t<T>,
                   ref_ptr_named_tuple_t<T>>;

template <class T, class... Ps>
constexpr bool processed_matches_v =
    std::is_same_v<rfl::internal::processed_t<T, rfl::Processors<Ps...>>,
                   ref_processed_t<T, Ps...>> &&
    std::is_same_v<rfl::named_tuple_t<T, Ps...>, ref_processed_t<T, Ps...>>;

struct EmptyBase {};
struct EmptyDerived : EmptyBase {};

struct DerivedFromEmpty : EmptyBase {
  int first_val;
  std::string second_val;
};

struct BaseData {
  int base_x;
  std::string base_y;
};

struct EmptyDerivedFromData : BaseData {};

struct WithCArrays {
  int flat[3];
  const std::string grid[2][2];
};

static_assert(ptr_matches_v<EmptyDerived>);
static_assert(ptr_matches_v<DerivedFromEmpty>);
static_assert(ptr_matches_v<EmptyDerivedFromData>);
static_assert(ptr_matches_v<WithCArrays>);
static_assert(ptr_matches_v<const WithCArrays>);

static_assert(processed_matches_v<EmptyDerived, rfl::NoExtraFields>);
static_assert(processed_matches_v<DerivedFromEmpty, rfl::NoExtraFields>);
static_assert(
    processed_matches_v<DerivedFromEmpty, rfl::SnakeCaseToCamelCase>);
static_assert(processed_matches_v<EmptyDerivedFromData, rfl::NoExtraFields>);
static_assert(
    processed_matches_v<EmptyDerivedFromData, rfl::SnakeCaseToCamelCase>);
static_assert(processed_matches_v<WithCArrays>);
static_assert(processed_matches_v<const WithCArrays, rfl::NoExtraFields>);
static_assert(processed_matches_v<WithCArrays, rfl::SnakeCaseToCamelCase>);

static_assert(
    std::is_same_v<
        rfl::tuple_element_t<
            0, typename rfl::named_tuple_t<WithCArrays>::Fields>,
        rfl::Field<"flat", rfl::internal::Array<int[3]>>>);
static_assert(
    std::is_same_v<
        rfl::tuple_element_t<
            1, typename rfl::named_tuple_t<WithCArrays>::Fields>,
        rfl::Field<"grid", rfl::internal::Array<std::string[2][2]>>>);

TEST(json, test_processed_t_c_arrays_and_inheritance) {
  const auto arr_schema =
      rfl::json::to_schema<WithCArrays, rfl::NoExtraFields>();
  EXPECT_NE(
      arr_schema.find(
          R"("flat":{"type":"array","items":{"type":"integer"},"minItems":3,"maxItems":3})"),
      std::string::npos)
      << arr_schema;

  const auto inh_schema =
      rfl::json::to_schema<DerivedFromEmpty, rfl::SnakeCaseToCamelCase,
                           rfl::NoExtraFields>();
  EXPECT_NE(inh_schema.find(R"("firstVal":{"type":"integer"})"),
            std::string::npos)
      << inh_schema;
  EXPECT_NE(inh_schema.find(R"("secondVal":{"type":"string"})"),
            std::string::npos)
      << inh_schema;
}

}  // namespace test_processed_t_c_arrays_and_inheritance
