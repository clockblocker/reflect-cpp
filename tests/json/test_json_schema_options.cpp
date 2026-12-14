#include <gtest/gtest.h>

#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_json_schema_options {

struct WebSearchArgs {
  rfl::Description<"Search query.", std::string> query;
  rfl::Description<"Max results.",
                   std::optional<rfl::Validator<int, rfl::Minimum<1>>>>
      max_results;
  rfl::Description<"Search category.",
                   std::optional<rfl::Literal<"web", "news">>>
      search_type;
};

struct AllOptionalArgs {
  std::optional<std::string> filter;
  std::optional<int> limit;
};

struct Child {
  int value;
};

struct Parent {
  std::string name;
  Child child;
};

struct TreeNode {
  std::string label;
  std::vector<TreeNode> children;
};

TEST(json, test_schema_options_default_matches_legacy) {
  EXPECT_EQ(rfl::json::to_schema<WebSearchArgs>(),
            rfl::json::to_schema<WebSearchArgs>(rfl::json::SchemaOptions{}));
  EXPECT_EQ(rfl::json::to_schema<WebSearchArgs>(YYJSON_WRITE_PRETTY, "note"),
            rfl::json::to_schema<WebSearchArgs>(
                rfl::json::SchemaOptions{.flag = YYJSON_WRITE_PRETTY,
                                         .comment = "note"}));
}

TEST(json, test_schema_options_flat_tool_schema) {
  const auto schema = rfl::json::to_schema<WebSearchArgs, rfl::NoExtraFields>(
      rfl::json::SchemaOptions::flat());

  const std::string expected =
      R"({"type":"object","properties":{"query":{"type":"string","description":"Search query."},"max_results":{"description":"Max results.","minimum":1,"type":"integer"},"search_type":{"type":"string","description":"Search category.","enum":["web","news"]}},"required":["query"],"additionalProperties":false})";
  EXPECT_EQ(schema, expected);
}

TEST(json, test_schema_options_omit_empty_required) {
  const auto schema = rfl::json::to_schema<AllOptionalArgs>(
      rfl::json::SchemaOptions::flat());

  const std::string expected =
      R"({"type":"object","properties":{"filter":{"type":"string"},"limit":{"type":"integer"}}})";
  EXPECT_EQ(schema, expected);
}

TEST(json, test_schema_options_inline_root_preserves_root_description) {
  using DescribedTool =
      rfl::Description<"Searches live web results.", WebSearchArgs>;
  const auto schema = rfl::json::to_schema<DescribedTool>(
      rfl::json::SchemaOptions::flat());

  EXPECT_NE(
      schema.find(
          R"({"type":"object","description":"Searches live web results.","properties":)"),
      std::string::npos);
  EXPECT_EQ(schema.find("$ref"), std::string::npos);
  EXPECT_EQ(schema.find("$defs"), std::string::npos);
  EXPECT_EQ(schema.find("$schema"), std::string::npos);
}

TEST(json, test_schema_options_inline_root_keeps_nested_and_recursive_defs) {
  // Nested non-recursive: Parent inlined & dropped from $defs; Child stays in $defs.
  const auto nested =
      rfl::json::to_schema<Parent>(rfl::json::SchemaOptions::flat());
  EXPECT_NE(nested.find(R"({"type":"object","properties":)"),
            std::string::npos);
  EXPECT_EQ(nested.find("test_json_schema_options__Parent"), std::string::npos);
  EXPECT_NE(nested.find(R"("$defs":{"test_json_schema_options__Child":)"),
            std::string::npos);

  // Self-recursive: TreeNode inlined at root AND kept in $defs so $ref resolves.
  const auto recursive =
      rfl::json::to_schema<TreeNode>(rfl::json::SchemaOptions::flat());
  EXPECT_NE(recursive.find(R"({"type":"object","properties":{"label":)"),
            std::string::npos);
  EXPECT_NE(
      recursive.find(R"("$ref":"#/$defs/test_json_schema_options__TreeNode")"),
      std::string::npos);
  EXPECT_NE(recursive.find(R"("$defs":{"test_json_schema_options__TreeNode":)"),
            std::string::npos);
}

TEST(json, test_schema_options_individual_flags) {
  // Braced designated-initializer syntax works without naming SchemaOptions.
  const auto no_schema =
      rfl::json::to_schema<AllOptionalArgs>({.omit_schema_keyword = true});
  EXPECT_EQ(no_schema.find("$schema"), std::string::npos);
  EXPECT_NE(no_schema.find("$ref"), std::string::npos);
  EXPECT_NE(no_schema.find("$defs"), std::string::npos);
  EXPECT_NE(no_schema.find(R"("anyOf":[{"type":"string"},{"type":"null"}])"),
            std::string::npos);
  EXPECT_NE(no_schema.find(R"("required":[])"), std::string::npos);

  // unwrap_optionals alone keeps $schema/$ref/$defs while unwrapping optional fields.
  const auto unwrapped =
      rfl::json::to_schema<AllOptionalArgs>({.unwrap_optionals = true});
  EXPECT_NE(unwrapped.find("$schema"), std::string::npos);
  EXPECT_EQ(unwrapped.find("anyOf"), std::string::npos);
  EXPECT_NE(unwrapped.find(R"("filter":{"type":"string"})"), std::string::npos);
  EXPECT_NE(unwrapped.find(R"("required":[])"), std::string::npos);
}

}  // namespace test_json_schema_options
