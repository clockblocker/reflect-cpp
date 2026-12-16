#include <gtest/gtest.h>

#include <array>
#include <rfl.hpp>
#include <rfl/avro.hpp>
#include <rfl/avro/to_schema.hpp>
#include <string>

#include "write_and_read.hpp"

namespace test_avro_metadata {

struct InnerMeta {
  int retries = 3;
};

struct OuterMeta {
  std::string name;
  InnerMeta primary;
  InnerMeta secondary;
  bool legacy_flag = false;
};

}  // namespace test_avro_metadata

template <>
struct rfl::Metadata<test_avro_metadata::InnerMeta> {
  static constexpr std::string_view description = "Nested retry settings";
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "retries",
       .description = "Number of retry attempts",
       .deprecation_message = ""},
  }};
};

template <>
struct rfl::Metadata<test_avro_metadata::OuterMeta> {
  static constexpr std::string_view description = "Top-level configuration";
  static constexpr std::array<rfl::FieldMeta, 4> fields = {{
      {.name = "name",
       .description = "Application name",
       .deprecation_message = ""},
      {.name = "primary",
       .description = "Primary retry settings",
       .deprecation_message = ""},
      {.name = "secondary",
       .description = "Secondary retry settings",
       .deprecation_message = ""},
      {.name = "legacy_flag",
       .description = "Deprecated flag",
       .deprecation_message = "Use retries instead"},
  }};
};

namespace test_avro_metadata {

TEST(avro, test_metadata_schema_and_roundtrip) {
  // Struct-level Metadata<InnerMeta>::description wraps InnerMeta's definition
  // in Type::Description; Avro's is_named_type must unwrap it so InnerMeta
  // stays a valid named record (referenced by name on the second field).
  const auto schema = rfl::avro::to_schema<OuterMeta>();
  EXPECT_NE(schema.str().find(R"(InnerMeta")"), std::string::npos);
  EXPECT_NE(schema.str().find(R"(OuterMeta")"), std::string::npos);
  EXPECT_EQ(schema.str().find(R"("unnamed_)"), std::string::npos);

  const auto outer = OuterMeta{.name = "svc",
                               .primary = InnerMeta{.retries = 5},
                               .secondary = InnerMeta{.retries = 2},
                               .legacy_flag = true};
  write_and_read(outer);
}

}  // namespace test_avro_metadata
