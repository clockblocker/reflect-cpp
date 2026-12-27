#include <gtest/gtest.h>

#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <variant>
#include <vector>

namespace test_json_schema_options {

enum class SearchMode { fast, thorough };

struct SearchFilter {
  rfl::Description<"Include archived records", std::optional<bool>>
      include_archived = std::nullopt;
  std::string language = "en";
};

struct OpaqueAny {
  int dummy = 0;
};

}  // namespace test_json_schema_options

template <>
struct rfl::SchemaOverride<test_json_schema_options::OpaqueAny> {
  static constexpr bool enabled = true;
  static rfl::parsing::schema::Type to_schema(
      std::map<std::string, rfl::parsing::schema::Type>*) {
    return rfl::parsing::schema::Type{rfl::parsing::schema::Type::Any{}};
  }
};

namespace test_json_schema_options {

struct McpSearchArgs {
  rfl::Description<"Search query text", std::string> query;
  rfl::Description<"Maximum result count",
                   std::optional<rfl::Validator<int, rfl::Minimum<1>>>>
      max_results = std::nullopt;
  std::optional<SearchMode> mode = std::nullopt;
  std::optional<SearchFilter> filter = std::nullopt;
  rfl::Description<"Extra opaque arguments", std::optional<OpaqueAny>>
      extra = std::nullopt;
};

struct EmptyToolArgs {};

struct Point {
  double x;
  double y;
};

struct Segment {
  Point start;
  Point end;
};

struct OpenAiNested {
  std::string label;
  std::optional<int> weight = std::nullopt;
};

struct OpenAiPayload {
  rfl::Description<"User prompt", std::string> prompt;
  rfl::Description<"Optional limit",
                   std::optional<rfl::Validator<int, rfl::Minimum<1>>>>
      limit = std::nullopt;
  std::optional<SearchMode> mode = std::nullopt;
  std::optional<OpenAiNested> nested = std::nullopt;
  rfl::DefaultVal<std::string> locale = std::string("en-US");
  std::optional<std::variant<int, std::string>> union_val = std::nullopt;
  std::optional<std::optional<int>> double_opt = std::nullopt;
};

struct TreeNode {
  int id;
  rfl::Description<"Left child", std::optional<rfl::Box<TreeNode>>> left =
      std::nullopt;
  rfl::Description<"Parent pointer", rfl::Box<TreeNode>> parent;
};

struct MutualB;

struct MutualA {
  int a_val;
  std::optional<rfl::Box<MutualB>> b = std::nullopt;
};

struct MutualB {
  std::string b_val;
  std::optional<rfl::Box<MutualA>> a = std::nullopt;
};

struct DefaultNested {
  rfl::DefaultVal<Point> origin = Point{1.0, 2.0};
};

TEST(json, test_schema_options_default_matches_legacy) {
  const auto legacy = rfl::json::to_schema<McpSearchArgs, rfl::NoExtraFields>();
  const auto via_opts =
      rfl::json::to_schema<McpSearchArgs, rfl::NoExtraFields>(
          rfl::json::SchemaOptions{});
  EXPECT_EQ(via_opts, legacy);

  const auto legacy_pretty = rfl::json::to_schema<McpSearchArgs>(
      rfl::json::pretty, "schema-comment");
  rfl::json::SchemaOptions opts;
  opts.write_flags = rfl::json::pretty;
  opts.comment = "schema-comment";
  EXPECT_EQ(rfl::json::to_schema<McpSearchArgs>(opts), legacy_pretty);
}

TEST(json, test_schema_options_mcp_preset) {
  const auto schema_str =
      rfl::json::to_schema<McpSearchArgs, rfl::NoExtraFields>(
          rfl::json::SchemaOptions::mcp());

  const auto parsed = rfl::json::read<rfl::Generic>(schema_str);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what() << "\n"
                                  << schema_str;
  const auto root = parsed->to_object().value();

  // Flat root object, no $schema, no $defs, no $ref.
  EXPECT_FALSE(root.get("$schema").has_value());
  EXPECT_FALSE(root.get("$defs").has_value());
  EXPECT_FALSE(root.get("$ref").has_value());
  EXPECT_EQ(root.get("type").value().to_string().value(), "object");
  EXPECT_EQ(root.get("additionalProperties").value().to_bool().value(), false);

  // Only non-optional `query` is required.
  const auto req = root.get("required").value().to_array().value();
  ASSERT_EQ(req.size(), 1u);
  EXPECT_EQ(req[0].to_string().value(), "query");

  const auto props = root.get("properties").value().to_object().value();

  // Optional validated integer is unwrapped directly with description +
  // minimum (no anyOf wrapper).
  const auto max_res = props.get("max_results").value().to_object().value();
  EXPECT_FALSE(max_res.get("anyOf").has_value());
  EXPECT_EQ(max_res.get("type").value().to_string().value(), "integer");
  EXPECT_EQ(max_res.get("minimum").value().to_int().value(), 1);
  EXPECT_EQ(max_res.get("description").value().to_string().value(),
            "Maximum result count");

  // Optional enum is unwrapped directly.
  const auto mode = props.get("mode").value().to_object().value();
  EXPECT_FALSE(mode.get("anyOf").has_value());
  EXPECT_EQ(mode.get("type").value().to_string().value(), "string");
  ASSERT_EQ(mode.get("enum").value().to_array().value().size(), 2u);

  // Optional nested struct is unwrapped AND inlined cleanly.
  const auto filter = props.get("filter").value().to_object().value();
  EXPECT_FALSE(filter.get("$ref").has_value());
  EXPECT_FALSE(filter.get("anyOf").has_value());
  EXPECT_EQ(filter.get("type").value().to_string().value(), "object");
  EXPECT_EQ(filter.get("additionalProperties").value().to_bool().value(),
            false);
  const auto filter_props =
      filter.get("properties").value().to_object().value();
  const auto inc_arch =
      filter_props.get("include_archived").value().to_object().value();
  EXPECT_EQ(inc_arch.get("type").value().to_string().value(), "boolean");
  EXPECT_EQ(inc_arch.get("description").value().to_string().value(),
            "Include archived records");

  // Optional Type::Any unwraps to unconstrained schema with description.
  const auto extra = props.get("extra").value().to_object().value();
  EXPECT_FALSE(extra.get("anyOf").has_value());
  EXPECT_FALSE(extra.get("type").has_value());
  EXPECT_EQ(extra.get("description").value().to_string().value(),
            "Extra opaque arguments");

  // Empty MCP tool struct omits empty `required` while keeping `properties:{}`.
  const auto empty_schema =
      rfl::json::to_schema<EmptyToolArgs, rfl::NoExtraFields>(
          rfl::json::SchemaOptions::mcp());
  EXPECT_EQ(empty_schema,
            R"({"type":"object","properties":{},"additionalProperties":false})");
}

TEST(json, test_schema_options_openai_strict_preset) {
  const auto schema_str =
      rfl::json::to_schema<OpenAiPayload>(
          rfl::json::SchemaOptions::openai_strict());

  const auto parsed = rfl::json::read<rfl::Generic>(schema_str);
  ASSERT_TRUE(parsed.has_value()) << parsed.error().what() << "\n"
                                  << schema_str;
  const auto root = parsed->to_object().value();

  EXPECT_FALSE(root.get("$schema").has_value());
  EXPECT_FALSE(root.get("$defs").has_value());
  EXPECT_FALSE(root.get("$ref").has_value());
  EXPECT_EQ(root.get("type").value().to_string().value(), "object");
  // additionalProperties: false forced even without rfl::NoExtraFields.
  EXPECT_EQ(root.get("additionalProperties").value().to_bool().value(), false);

  // Every property (including optional & DefaultVal) is in `required`.
  const auto req = root.get("required").value().to_array().value();
  EXPECT_EQ(req.size(), 7u);

  const auto props = root.get("properties").value().to_object().value();

  // Optional validated integer uses nullable type array + keeps minimum + desc.
  const auto limit = props.get("limit").value().to_object().value();
  EXPECT_FALSE(limit.get("anyOf").has_value());
  const auto limit_types = limit.get("type").value().to_array().value();
  ASSERT_EQ(limit_types.size(), 2u);
  EXPECT_EQ(limit_types[0].to_string().value(), "integer");
  EXPECT_EQ(limit_types[1].to_string().value(), "null");
  EXPECT_EQ(limit.get("minimum").value().to_int().value(), 1);
  EXPECT_EQ(limit.get("description").value().to_string().value(),
            "Optional limit");

  // Optional enum MUST fall back to anyOf (not `type: ["string", "null"]` with
  // an enum that excludes null).
  const auto mode = props.get("mode").value().to_object().value();
  EXPECT_FALSE(mode.get("type").has_value());
  const auto mode_any = mode.get("anyOf").value().to_array().value();
  ASSERT_EQ(mode_any.size(), 2u);
  EXPECT_EQ(mode_any[0].to_object().value().get("type").value().to_string().value(),
            "string");
  EXPECT_EQ(mode_any[1].to_object().value().get("type").value().to_string().value(),
            "null");

  // Optional nested struct is inlined with type: ["object", "null"],
  // additionalProperties: false, and all nested properties required.
  const auto nested = props.get("nested").value().to_object().value();
  const auto nested_types = nested.get("type").value().to_array().value();
  ASSERT_EQ(nested_types.size(), 2u);
  EXPECT_EQ(nested_types[0].to_string().value(), "object");
  EXPECT_EQ(nested_types[1].to_string().value(), "null");
  EXPECT_EQ(nested.get("additionalProperties").value().to_bool().value(),
            false);
  EXPECT_EQ(nested.get("required").value().to_array().value().size(), 2u);
  const auto weight = nested.get("properties")
                          .value()
                          .to_object()
                          .value()
                          .get("weight")
                          .value()
                          .to_object()
                          .value();
  const auto weight_types = weight.get("type").value().to_array().value();
  ASSERT_EQ(weight_types.size(), 2u);
  EXPECT_EQ(weight_types[0].to_string().value(), "integer");
  EXPECT_EQ(weight_types[1].to_string().value(), "null");

  // Optional variant flattens null into anyOf.
  const auto u = props.get("union_val").value().to_object().value();
  const auto u_any = u.get("anyOf").value().to_array().value();
  ASSERT_EQ(u_any.size(), 3u);
  EXPECT_EQ(u_any[2].to_object().value().get("type").value().to_string().value(),
            "null");

  // Double optional does not duplicate "null" in type array.
  const auto dopt = props.get("double_opt").value().to_object().value();
  const auto dopt_types = dopt.get("type").value().to_array().value();
  ASSERT_EQ(dopt_types.size(), 2u);
  EXPECT_EQ(dopt_types[0].to_string().value(), "integer");
  EXPECT_EQ(dopt_types[1].to_string().value(), "null");

  // Empty struct under OpenAI strict keeps required:[] and
  // additionalProperties:false.
  EXPECT_EQ(
      rfl::json::to_schema<EmptyToolArgs>(
          rfl::json::SchemaOptions::openai_strict()),
      R"({"type":"object","properties":{},"required":[],"additionalProperties":false})");
}

TEST(json, test_schema_options_inline_root_vs_acyclic_dag) {
  // InlineDefs::root inlines root Segment while keeping $defs/Point.
  rfl::json::SchemaOptions root_opts;
  root_opts.omit_schema_keyword = true;
  root_opts.omit_empty_defs = true;
  root_opts.inline_defs = rfl::json::InlineDefs::root;

  const auto root_only = rfl::json::to_schema<
      rfl::Description<"A line segment", Segment>>(root_opts);
  const auto parsed_root = rfl::json::read<rfl::Generic>(root_only);
  ASSERT_TRUE(parsed_root.has_value()) << root_only;
  const auto r_obj = parsed_root->to_object().value();
  EXPECT_EQ(r_obj.get("type").value().to_string().value(), "object");
  EXPECT_EQ(r_obj.get("description").value().to_string().value(),
            "A line segment");
  const auto defs = r_obj.get("$defs").value().to_object().value();
  // Only Point is retained (Segment was inlined and not recursively referenced).
  EXPECT_EQ(defs.size(), 1u);
  EXPECT_TRUE(defs.get("test_json_schema_options__Point").has_value());

  // InlineDefs::all_acyclic inlines shared Point at both start and end and
  // omits $defs completely.
  const auto flat =
      rfl::json::to_schema<Segment>(rfl::json::SchemaOptions::mcp());
  EXPECT_EQ(flat.find("$defs"), std::string::npos);
  EXPECT_EQ(flat.find("$ref"), std::string::npos);

  // DefaultVal on an inlined struct preserves `"default"` on the inlined object.
  const auto def_flat =
      rfl::json::to_schema<DefaultNested>(rfl::json::SchemaOptions::mcp());
  EXPECT_EQ(def_flat.find("$defs"), std::string::npos);
  EXPECT_NE(def_flat.find(R"("default":{"x":1.0,"y":2.0})"), std::string::npos)
      << def_flat;
}

TEST(json, test_schema_options_recursive_and_mutual_cycles) {
  // Self-recursive TreeNode under MCP preset: root inlined, cycle kept in $defs.
  const auto mcp_tree =
      rfl::json::to_schema<TreeNode>(rfl::json::SchemaOptions::mcp());
  const auto parsed_mcp = rfl::json::read<rfl::Generic>(mcp_tree);
  ASSERT_TRUE(parsed_mcp.has_value()) << mcp_tree;
  const auto m_obj = parsed_mcp->to_object().value();
  EXPECT_EQ(m_obj.get("type").value().to_string().value(), "object");
  const auto m_defs = m_obj.get("$defs").value().to_object().value();
  EXPECT_TRUE(m_defs.get("test_json_schema_options__TreeNode").has_value());

  // Self-recursive TreeNode under OpenAI strict: annotated recursive $ref is
  // wrapped in anyOf so $ref has zero sibling keywords!
  const auto oai_tree =
      rfl::json::to_schema<TreeNode>(rfl::json::SchemaOptions::openai_strict());
  const auto parsed_oai = rfl::json::read<rfl::Generic>(oai_tree);
  ASSERT_TRUE(parsed_oai.has_value()) << oai_tree;
  const auto o_obj = parsed_oai->to_object().value();
  const auto o_props = o_obj.get("properties").value().to_object().value();
  const auto parent = o_props.get("parent").value().to_object().value();
  EXPECT_FALSE(parent.get("$ref").has_value());
  EXPECT_EQ(parent.get("description").value().to_string().value(),
            "Parent pointer");
  const auto parent_any = parent.get("anyOf").value().to_array().value();
  ASSERT_EQ(parent_any.size(), 1u);
  EXPECT_EQ(parent_any[0]
                .to_object()
                .value()
                .get("$ref")
                .value()
                .to_string()
                .value(),
            "#/$defs/test_json_schema_options__TreeNode");

  // Mutually recursive MutualA <-> MutualB terminates cleanly and resolves refs.
  const auto mutual_str =
      rfl::json::to_schema<MutualA>(rfl::json::SchemaOptions::mcp());
  const auto parsed_mutual = rfl::json::read<rfl::Generic>(mutual_str);
  ASSERT_TRUE(parsed_mutual.has_value()) << mutual_str;
  const auto mut_obj = parsed_mutual->to_object().value();
  EXPECT_EQ(mut_obj.get("type").value().to_string().value(), "object");
  const auto mut_defs = mut_obj.get("$defs").value().to_object().value();
  EXPECT_TRUE(mut_defs.get("test_json_schema_options__MutualA").has_value());
  EXPECT_FALSE(mut_defs.get("test_json_schema_options__MutualB").has_value());
}

}  // namespace test_json_schema_options
