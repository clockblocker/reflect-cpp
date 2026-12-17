#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <rfl.hpp>
#include <rfl/Metadata.hpp>
#include <rfl/json.hpp>
#include <string>
#include <string_view>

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

struct MetaWireServerConfig {
  int maxClients = 16;
  bool keepAlive = true;
};

}  // namespace test_json_schema_processed_t

template <>
struct rfl::Metadata<test_json_schema_processed_t::MetaWireServerConfig> {
  static constexpr std::array<rfl::FieldMeta, 1> fields = {{
      {.name = "maxClients",
       .description = "Maximum concurrent clients",
       .rename = "max_clients"},
  }};
};

namespace test_json_schema_processed_t {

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

  // Regression test for #368 + #366 composition: JSON write/read, schema, and
  // projected DTOs must all honor Metadata<T>::fields renames (never falling
  // back to the raw C++ member name "maxClients").
  const MetaWireServerConfig cfg{.maxClients = 32, .keepAlive = false};
  const auto written = rfl::json::write(cfg);
  EXPECT_EQ(written, R"({"max_clients":32,"keepAlive":false})");
  const auto parsed = rfl::json::read<MetaWireServerConfig>(written);
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->maxClients, 32);
  EXPECT_EQ(parsed->keepAlive, false);

  const auto meta_schema =
      rfl::json::to_schema<MetaWireServerConfig, rfl::NoExtraFields>();
  EXPECT_NE(meta_schema.find(R"("max_clients":{)"), std::string::npos)
      << meta_schema;
  EXPECT_EQ(meta_schema.find(R"("maxClients")"), std::string::npos)
      << meta_schema;

  using PickedServer = rfl::Pick<MetaWireServerConfig, "max_clients">;
  const auto picked = rfl::pick<"max_clients">(cfg);
  EXPECT_EQ(rfl::json::write(picked), R"({"max_clients":32})");
  const auto picked_schema = rfl::json::to_schema<PickedServer>();
  EXPECT_NE(picked_schema.find(R"("max_clients":{"type":"integer"})"),
            std::string::npos)
      << picked_schema;
}

}  // namespace test_json_schema_processed_t
