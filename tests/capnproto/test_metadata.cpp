#include <gtest/gtest.h>

#include <array>
#include <map>
#include <rfl.hpp>
#include <rfl/capnproto.hpp>
#include <rfl/capnproto/to_schema.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_capnproto_metadata {

struct InnerMeta {
  int retries = 3;
};

struct DescribedColor {
  using ReflectionType = rfl::Literal<"red", "green", "blue">;

  DescribedColor() = default;
  DescribedColor(const ReflectionType& _value) : value_(_value) {}

  const ReflectionType& reflection() const { return value_; }

 private:
  ReflectionType value_ = ReflectionType::make<"red">();
};

struct OuterMeta {
  std::string name;
  InnerMeta inner;
  std::map<std::string, DescribedColor> colors;
  bool legacy_flag = false;
};

}  // namespace test_capnproto_metadata

template <>
struct rfl::Metadata<test_capnproto_metadata::InnerMeta> {
  static constexpr std::string_view description = "Nested retry settings";
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "retries",
       .description = "Number of retry attempts",
       .deprecation_message = ""},
  }};
};

template <>
struct rfl::Metadata<test_capnproto_metadata::DescribedColor> {
  static constexpr std::string_view description = "Primary color";
};

template <>
struct rfl::Metadata<test_capnproto_metadata::OuterMeta> {
  static constexpr std::string_view description = "Top-level configuration";
  static constexpr std::array<rfl::FieldMeta, 4> fields = {{
      {.name = "name", .description = "Application name", .deprecation_message = ""},
      {.name = "inner", .description = "Nested settings", .deprecation_message = ""},
      {.name = "colors", .description = "Color map", .deprecation_message = ""},
      {.name = "legacy_flag",
       .description = "Deprecated flag",
       .deprecation_message = "Use retries instead"},
  }};
};

namespace test_capnproto_metadata {

TEST(capnproto, test_metadata_schema_and_roundtrip) {
  // Exercises both capnproto::is_named_type (InnerMeta wrapped in
  // Type::Description) and capnproto::is_literal_type (DescribedColor map
  // values whose definition is Type::Description wrapping Type::Literal).
  const auto schema = rfl::capnproto::to_schema<OuterMeta>();
  EXPECT_NE(schema.str().find("InnerMeta"), std::string::npos);
  EXPECT_NE(schema.str().find("ScalarMap"), std::string::npos);

  const auto outer = OuterMeta{
      .name = "svc",
      .inner = InnerMeta{.retries = 5},
      .colors = {{"primary",
                  DescribedColor(
                      DescribedColor::ReflectionType::make<"blue">())}},
      .legacy_flag = true};
  write_and_read(outer);
}

}  // namespace test_capnproto_metadata
