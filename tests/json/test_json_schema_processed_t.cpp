#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>

namespace test_json_schema_processed_t {

struct EmptyDto {};

struct PlainDto {
  const int count;
  rfl::Rename<"wireName", std::string> original;
  std::array<int, 2> values;
  std::optional<int> opt_count = std::nullopt;
};

struct FlattenedDto {
  rfl::Flatten<PlainDto> base;
  std::string extra_note;
};

struct AnnotatedDto {
  rfl::Field<"count", int> count;
  rfl::Field<"label", std::string> label;
};

TEST(json, test_json_schema_processed_t) {
  const auto empty_schema =
      rfl::json::to_schema<EmptyDto, rfl::NoExtraFields>();
  EXPECT_NE(
      empty_schema.find(
          R"("properties":{},"required":[],"additionalProperties":false)"),
      std::string::npos)
      << empty_schema;

  const auto plain_schema =
      rfl::json::to_schema<PlainDto, rfl::NoExtraFields>();
  EXPECT_NE(plain_schema.find(R"("wireName":{"type":"string"})"),
            std::string::npos)
      << plain_schema;
  EXPECT_NE(plain_schema.find(
                R"("values":{"type":"array","items":{"type":"integer"},"minItems":2,"maxItems":2})"),
            std::string::npos)
      << plain_schema;

  const auto camel_schema =
      rfl::json::to_schema<PlainDto, rfl::SnakeCaseToCamelCase,
                           rfl::NoExtraFields>();
  EXPECT_NE(camel_schema.find(R"("wireName":{"type":"string"})"),
            std::string::npos)
      << camel_schema;
  EXPECT_NE(camel_schema.find(R"("optCount":)"), std::string::npos)
      << camel_schema;

  const auto flat_schema =
      rfl::json::to_schema<FlattenedDto, rfl::NoExtraFields>();
  EXPECT_NE(flat_schema.find(R"("wireName":)"), std::string::npos)
      << flat_schema;
  EXPECT_NE(flat_schema.find(R"("extra_note":)"), std::string::npos)
      << flat_schema;

  const auto ann_schema =
      rfl::json::to_schema<AnnotatedDto, rfl::NoExtraFields>();
  EXPECT_NE(ann_schema.find(R"("count":{"type":"integer"})"), std::string::npos)
      << ann_schema;
  EXPECT_NE(ann_schema.find(R"("label":{"type":"string"})"), std::string::npos)
      << ann_schema;
}

}  // namespace test_json_schema_processed_t
