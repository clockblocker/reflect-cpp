#include <gtest/gtest.h>

#include <rfl.hpp>
#include <rfl/EnumNames.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/SchemaName.hpp>
#include <rfl/json.hpp>
#include <string>
#include <type_traits>

#include "partial_unbounded_ext_fixture.hpp"

namespace test_partial_unbounded_array_bound {

template <class T>
struct PartialMetaDto {
  T value = {};
  T local = {};
};

enum class PartialOverrideEnum { first_item, second_item };

template <class E>
inline constexpr bool is_partial_override_enum_v =
    std::is_same_v<E, PartialOverrideEnum>;

enum class NonStaticOverrideEnum { alpha, beta };
enum class IncompleteOverrideEnum { alpha, beta };

}  // namespace test_partial_unbounded_array_bound

template <class T>
struct rfl::Metadata<test_partial_unbounded_array_bound::PartialMetaDto<T>> {
  static constexpr rfl::FieldMeta fields[] = {
      {.name = "value",
       .description = "Partial unbounded fields[] description.",
       .rename = (sizeof(T) == 4U ? "word" : "wide")},
      {.name = "local", .skip_write = true},
  };
};

template <class E>
  requires test_partial_unbounded_array_bound::is_partial_override_enum_v<E>
struct rfl::EnumNames<E> {
  static constexpr rfl::EnumOverride<E> overrides[] = {
      {E::first_item, "first-override"},
  };
};

template <>
struct rfl::EnumNames<test_partial_unbounded_array_bound::NonStaticOverrideEnum> {
  rfl::EnumOverride<test_partial_unbounded_array_bound::NonStaticOverrideEnum>
      overrides[1] = {{test_partial_unbounded_array_bound::
                           NonStaticOverrideEnum::alpha,
                       "ignored"}};
};

template <>
struct rfl::EnumNames<
    test_partial_unbounded_array_bound::IncompleteOverrideEnum> {
  static const rfl::EnumOverride<
      test_partial_unbounded_array_bound::IncompleteOverrideEnum>
      overrides[];
};

namespace test_partial_unbounded_array_bound {

// Must deduce array bounds without any prior `fields[0]` / `overrides[0]`
// access on partial specializations (regression for Clang lazy instantiation).
static_assert(rfl::internal::HasFieldMetaVar<PartialMetaDto<int>>);
static_assert(rfl::internal::HasFieldMetaVar<PartialMetaDto<double>>);
static_assert(rfl::internal::HasEnumOverridesVar<PartialOverrideEnum>);

// Non-static and incomplete-array `overrides` must not satisfy
// HasEnumOverridesVar.
static_assert(!rfl::internal::HasEnumOverridesVar<NonStaticOverrideEnum>);
static_assert(!rfl::internal::HasEnumOverridesVar<IncompleteOverrideEnum>);

TEST(json, partial_unbounded_metadata_and_enum_names_array_bounds) {
  const auto int_json =
      rfl::json::write(PartialMetaDto<int>{.value = 42, .local = 99});
  EXPECT_EQ(int_json, R"({"word":42})");

  const auto int_parsed =
      rfl::json::read<PartialMetaDto<int>>(R"({"word":42,"local":7})");
  ASSERT_TRUE(int_parsed.has_value()) << int_parsed.error().what();
  EXPECT_EQ(int_parsed->value, 42);
  EXPECT_EQ(int_parsed->local, 7);

  const auto dbl_json =
      rfl::json::write(PartialMetaDto<double>{.value = 3.5, .local = 1.0});
  EXPECT_EQ(dbl_json, R"({"wide":3.5})");

  const auto schema = rfl::json::to_schema<PartialMetaDto<int>>();
  EXPECT_NE(schema.find(R"("word")"), std::string::npos) << schema;
  EXPECT_NE(schema.find("Partial unbounded fields[] description."),
            std::string::npos)
      << schema;

  EXPECT_EQ(rfl::json::write(PartialOverrideEnum::first_item),
            R"("first-override")");
  const auto parsed_enum =
      rfl::json::read<PartialOverrideEnum>(R"("first-override")");
  ASSERT_TRUE(parsed_enum.has_value()) << parsed_enum.error().what();
  EXPECT_EQ(*parsed_enum, PartialOverrideEnum::first_item);
  EXPECT_EQ(rfl::json::write(PartialOverrideEnum::second_item),
            R"("second_item")");
}

TEST(json, external_out_of_line_char_arrays_still_compile_and_link) {
  const auto schema = rfl::json::to_schema<ExternalCharArrayDto>();
  EXPECT_NE(schema.find("ExternalCharArrayNamed"), std::string::npos) << schema;
  EXPECT_NE(schema.find("Out-of-line external char array description."),
            std::string::npos)
      << schema;
}

}  // namespace test_partial_unbounded_array_bound
