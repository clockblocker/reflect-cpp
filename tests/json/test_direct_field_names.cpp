#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <rfl.hpp>
#include <rfl/internal/DirectFieldNames.hpp>
#include <rfl/internal/transform_case.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/find_field_index.hpp>
#include <rfl/parsing/is_required.hpp>
#include <string>
#include <string_view>

namespace test_direct_field_names {

struct EmptyInner {};

struct FlatLeaf {
  int inner_one = 1;
  rfl::Rename<"explicit_name", int> inner_two = 2;
};

struct FlattenedParent {
  int first_field = 0;
  rfl::Flatten<EmptyInner> empty_sub{};
  rfl::Flatten<FlatLeaf> flat_sub{};
  std::string xml_content = "body";
  int _leading_under = 5;
};

struct TenFieldStruct {
  int zebra_field = 0;
  int alpha_field = 1;
  int middle_field = 2;
  int beta_field = 3;
  int gamma_field = 4;
  int delta_field = 5;
  int epsilon_field = 6;
  int zeta_field = 7;
  int eta_field = 8;
  int theta_field = 9;
};

struct LeadingUnderscoreCases {
  int _foo_bar = 1;
  int __double_lead = 2;
  int a__b = 3;
  int ___ = 4;
};

struct RawPtrToWrappers {
  rfl::Rename<"renamed_inner", int>* rename_ptr = nullptr;
  rfl::Flatten<FlatLeaf>* flatten_ptr = nullptr;
  int plain_val = 7;
};

TEST(direct_field_names, unified_transform_case_and_leading_underscore) {
  static_assert(
      rfl::internal::transform_snake_case<"foo_bar", false>().string_view() ==
      "fooBar");
  static_assert(
      rfl::internal::transform_snake_case<"foo_bar", true>().string_view() ==
      "FooBar");
  static_assert(
      rfl::internal::transform_snake_case<"_foo_bar", false>().string_view() ==
      "_FooBar");
  static_assert(
      rfl::internal::transform_snake_case<"_foo_bar", true>().string_view() ==
      "_FooBar");
  static_assert(
      rfl::internal::transform_snake_case<"___", false>().string_view() == "");
  static_assert(
      rfl::internal::transform_snake_case<"___", true>().string_view() == "");
  static_assert(
      rfl::internal::transform_snake_case<"a__b", false>().string_view() ==
      "aB");
  static_assert(
      rfl::internal::transform_snake_case<"a__b", true>().string_view() ==
      "AB");
  static_assert(
      rfl::internal::transform_camel_case<"camelCaseName">().string_view() ==
      "camel_case_name");
  static_assert(
      rfl::internal::transform_camel_case<"PascalCase">().string_view() ==
      "pascal_case");
  static_assert(
      rfl::internal::transform_snake_to_kebab<"my_opt_name">().string_view() ==
      "my-opt-name");
  static_assert(
      rfl::internal::to_all_caps<"hello_World">().string_view() ==
      "HELLO_WORLD");

  // End-to-end JSON round-trip with leading underscores under SnakeCaseToCamelCase.
  const LeadingUnderscoreCases orig{10, 20, 30, 40};
  const auto json = rfl::json::write<rfl::SnakeCaseToCamelCase>(orig);
  const auto parsed = rfl::json::read<LeadingUnderscoreCases,
                                      rfl::SnakeCaseToCamelCase>(json);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what();
  EXPECT_EQ(parsed->_foo_bar, 10);
  EXPECT_EQ(parsed->__double_lead, 20);
  EXPECT_EQ(parsed->a__b, 30);
  EXPECT_EQ(parsed->___, 40);
}

TEST(direct_field_names, flatten_rename_and_multi_op_pipeline) {
  using DefaultNames = rfl::internal::DirectFieldNames<FlattenedParent>;
  static_assert(DefaultNames::size_ == 5);
  EXPECT_EQ(DefaultNames::names_[0], "first_field");
  EXPECT_EQ(DefaultNames::names_[1], "inner_one");
  EXPECT_EQ(DefaultNames::names_[2], "explicit_name");
  EXPECT_EQ(DefaultNames::names_[3], "xml_content");
  EXPECT_EQ(DefaultNames::names_[4], "_leading_under");

  // All entries must be null-terminated in the compact static char buffer.
  for (const auto sv : DefaultNames::names_) {
    EXPECT_EQ(sv.data()[sv.size()], '\0');
  }

  using CamelCapsPipe = rfl::internal::direct_case_pipeline_t<
      rfl::Processors<rfl::SnakeCaseToCamelCase, rfl::ToAllCaps>>;
  using PipeNames =
      rfl::internal::DirectFieldNames<FlattenedParent, CamelCapsPipe>;
  static_assert(PipeNames::size_ == 5);
  EXPECT_EQ(PipeNames::names_[0], "FIRSTFIELD");
  EXPECT_EQ(PipeNames::names_[1], "INNERONE");
  // rfl::Rename is never case-transformed.
  EXPECT_EQ(PipeNames::names_[2], "explicit_name");
  // "xml_content" stops case-transform pipelines.
  EXPECT_EQ(PipeNames::names_[3], "xml_content");
  EXPECT_EQ(PipeNames::names_[4], "_LEADINGUNDER");

  for (std::size_t i = 0; i < PipeNames::size_; ++i) {
    EXPECT_EQ(rfl::parsing::find_in_table(PipeNames::lookup_.data(),
                                          PipeNames::lookup_.size(),
                                          PipeNames::names_[i]),
              static_cast<int>(i));
  }
  EXPECT_EQ(rfl::parsing::find_in_table(PipeNames::lookup_.data(),
                                        PipeNames::lookup_.size(), "missing"),
            -1);
}

TEST(direct_field_names, sorted_binary_search_lookup_and_find_in_table) {
  using Pipe = rfl::internal::direct_case_pipeline_t<
      rfl::Processors<rfl::SnakeCaseToKebabCase>>;
  using Names = rfl::internal::DirectFieldNames<TenFieldStruct, Pipe>;
  static_assert(Names::size_ == 10);

  for (std::size_t i = 0; i < Names::size_; ++i) {
    EXPECT_EQ(rfl::parsing::find_in_table(Names::lookup_.data(),
                                          Names::lookup_.size(),
                                          Names::names_[i]),
              static_cast<int>(i));
  }
  EXPECT_EQ(rfl::parsing::find_in_table(Names::lookup_.data(),
                                        Names::lookup_.size(), "000_before"),
            -1);
  EXPECT_EQ(rfl::parsing::find_in_table(Names::lookup_.data(),
                                        Names::lookup_.size(), "zzz_after"),
            -1);
  EXPECT_EQ(rfl::parsing::find_in_table(Names::lookup_.data(),
                                        Names::lookup_.size(), "beta-other"),
            -1);

  // Direct boundary checks on find_in_table (0, 8 linear, 9 binary search).
  EXPECT_EQ(rfl::parsing::find_in_table(nullptr, 0, "a"), -1);

  constexpr std::array<rfl::parsing::FieldNameEntry, 8> linear_tbl = {{
      {"h", 0}, {"g", 1}, {"f", 2}, {"e", 3},
      {"d", 4}, {"c", 5}, {"b", 6}, {"a", 7},
  }};
  EXPECT_EQ(rfl::parsing::find_in_table(linear_tbl.data(), linear_tbl.size(),
                                        "a"),
            7);
  EXPECT_EQ(rfl::parsing::find_in_table(linear_tbl.data(), linear_tbl.size(),
                                        "z"),
            -1);

  constexpr std::array<rfl::parsing::FieldNameEntry, 9> sorted_tbl = {{
      {"a", 4}, {"b", 8}, {"c", 1}, {"d", 7}, {"e", 0},
      {"f", 6}, {"g", 2}, {"h", 5}, {"i", 3},
  }};
  EXPECT_EQ(rfl::parsing::find_in_table(sorted_tbl.data(), sorted_tbl.size(),
                                        "e"),
            0);
  EXPECT_EQ(rfl::parsing::find_in_table(sorted_tbl.data(), sorted_tbl.size(),
                                        "i"),
            3);
  EXPECT_EQ(rfl::parsing::find_in_table(sorted_tbl.data(), sorted_tbl.size(),
                                        "j"),
            -1);
}

TEST(direct_field_names, is_required_and_field_names_raw_pointer_fix) {
  using OptRename = rfl::Rename<"opt", std::optional<int>>;
  using ReqRename = rfl::Rename<"req", int>;
  using OptPos = rfl::Positional<std::optional<int>>;
  using OptShort = rfl::Short<"s", std::optional<int>>;

  // Value & single-pointer (view slot) semantics match.
  static_assert(!rfl::parsing::is_required<OptRename, false>());
  static_assert(rfl::parsing::is_required<ReqRename, false>());
  static_assert(!rfl::parsing::is_required<OptRename*, false>());
  static_assert(rfl::parsing::is_required<ReqRename*, false>());
  static_assert(!rfl::parsing::is_required<OptPos*, false>());
  static_assert(!rfl::parsing::is_required<OptShort*, false>());

  // View slot for a raw-pointer-to-wrapper field has type `Wrapper**`:
  // after stripping the view pointer, `Type` is `Wrapper*` (a raw pointer),
  // which must NOT be unwrapped as a Rename/Positional/Short wrapper.
  static_assert(rfl::parsing::is_required<OptRename**, false>());
  static_assert(rfl::parsing::is_required<OptPos**, false>());
  static_assert(rfl::parsing::is_required<OptShort**, false>());

  // Raw pointers to Rename/Flatten must use C++ member names, not unwrap.
  using RawNames = rfl::internal::DirectFieldNames<RawPtrToWrappers>;
  static_assert(RawNames::size_ == 3);
  EXPECT_EQ(RawNames::names_[0], "rename_ptr");
  EXPECT_EQ(RawNames::names_[1], "flatten_ptr");
  EXPECT_EQ(RawNames::names_[2], "plain_val");

  // NamedTuple / AllowRawPtrs path agrees on field names.
  const RawPtrToWrappers raw{};
  const auto json = rfl::json::write<rfl::AllowRawPtrs>(raw);
  EXPECT_EQ(json, R"({"rename_ptr":null,"flatten_ptr":null,"plain_val":7})");
}

}  // namespace test_direct_field_names
