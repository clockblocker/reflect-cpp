#include <gtest/gtest.h>

#include <array>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <rfl/parsing/wrap_error.hpp>
#include <set>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

namespace test_error_details {

using Path = std::vector<rfl::ErrorDetail::PathSegment>;

struct FileSpec {
  rfl::Validator<std::string, rfl::Size<rfl::Minimum<5>>> input_file;
  std::string output_file;
};

struct Request {
  std::string name;
  std::vector<FileSpec> files;
};

TEST(json, test_error_details_of_top_level_fields) {
  const auto result =
      rfl::json::read<FileSpec>(R"({"input_file":"abcd","unknown":1})");
  ASSERT_FALSE(result);

  EXPECT_EQ(result.error().what(), R"(Found 2 errors:
1) Failed to parse field 'input_file': Size validation failed: Value expected to be greater than or equal to 5, but got 4.
2) Field named 'output_file' not found.)");

  const auto expected = std::vector<rfl::ErrorDetail>(
      {{.path = {"input_file"},
        .message = "Size validation failed: Value expected to be greater "
                   "than or equal to 5, but got 4."},
       {.path = {"output_file"},
        .message = "Field named 'output_file' not found."}});
  EXPECT_EQ(result.error().details(), expected);
}

TEST(json, test_error_details_of_nested_fields) {
  const auto result = rfl::json::read<Request, rfl::SnakeCaseToCamelCase>(
      R"({"name":"job","files":[
        {"inputFile":"first.txt","outputFile":"first.out"},
        {"inputFile":"second.txt","outputFile":"second.out"},
        {"inputFile":"abc","outputFile":1}]})");
  ASSERT_FALSE(result);

  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 2);
  EXPECT_EQ(details[0].path, (Path{"files", size_t{2}, "inputFile"}));
  EXPECT_EQ(details[0].message,
            "Size validation failed: Value expected to be greater than or "
            "equal to 5, but got 3.");
  EXPECT_EQ(details[1].path, (Path{"files", size_t{2}, "outputFile"}));
  EXPECT_EQ(details[1].message, "Could not cast to string.");
}

TEST(json, test_error_details_of_root_error) {
  const auto result = rfl::json::read<Request>(R"({"name":"job";})");
  ASSERT_FALSE(result);

  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 1);
  EXPECT_TRUE(details[0].path.empty());
  EXPECT_EQ(details[0].message, result.error().what());
}

TEST(json, test_error_details_of_containers) {
  struct Containers {
    std::map<std::string, int> map;
    std::array<int, 2> array;
    std::tuple<int, std::string> tuple;
    std::set<int> set;
  };

  const auto result = rfl::json::read<Containers>(
      R"({"map":{"a":1,"b":"two"},"array":[1,"two"],"tuple":[1,2],
          "set":[1,1,"three"]})");
  ASSERT_FALSE(result);

  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 4);
  EXPECT_EQ(details[0].path, (Path{"map", "b"}));
  EXPECT_EQ(details[0].message, "Could not cast to int.");
  EXPECT_EQ(details[1].path, (Path{"array", size_t{1}}));
  EXPECT_EQ(details[1].message, "Could not cast to int.");
  EXPECT_EQ(details[2].path, (Path{"tuple", size_t{1}}));
  EXPECT_EQ(details[2].message, "Could not cast to string.");
  // The duplicate does not end up in the set, but it still counts as an
  // element of the input.
  EXPECT_EQ(details[3].path, (Path{"set", size_t{2}}));
}

TEST(json, test_error_details_of_extra_fields) {
  const auto result = rfl::json::read<FileSpec, rfl::NoExtraFields>(
      R"({"input_file":"input.txt","output_file":"output.txt","extra":1})");
  ASSERT_FALSE(result);

  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 1);
  EXPECT_EQ(details[0].path, (Path{"extra"}));
  EXPECT_EQ(details[0].message, "Value named 'extra' not used.");
}

TEST(json, test_error_details_with_fail_fast) {
  const auto result = rfl::json::read<Request, rfl::FailFast>(
      R"({"name":"job","files":[{"input_file":"abc"}]})");
  ASSERT_FALSE(result);

  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 1);
  EXPECT_EQ(details[0].path, (Path{"files", size_t{0}, "input_file"}));
}

TEST(json, test_error_details_with_default_if_missing) {
  struct WithDefaults {
    int count = 0;
    std::string label;
  };

  const auto result = rfl::json::read<WithDefaults, rfl::DefaultIfMissing>(
      R"({"count":"many"})");
  ASSERT_FALSE(result);

  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 1);
  EXPECT_EQ(details[0].path, (Path{"count"}));
  EXPECT_EQ(details[0].message, "Could not cast to int.");
}

struct Circle {
  rfl::Validator<int, rfl::Minimum<0>> radius;
};

struct Square {
  double width;
};

struct Drawing {
  rfl::TaggedUnion<"shape", Circle, Square> frame;
  std::vector<rfl::TaggedUnion<"shape", Circle, Square>> shapes;
  std::variant<int, std::string> id;
};

TEST(json, test_error_details_of_tagged_unions_and_variants) {
  const auto result = rfl::json::read<Drawing>(
      R"({"frame":{"shape":"Square"},
          "shapes":[{"shape":"Square","width":1.0},
                    {"shape":"Circle","radius":-1}],
          "id":1.5})");
  ASSERT_FALSE(result);

  const auto details = result.error().details();
  ASSERT_EQ(details.size(), 3) << result.error().what();

  // The tag selects the alternative, so failures inside it keep their
  // location.
  EXPECT_EQ(details[0].path, (Path{"frame", "width"}));
  EXPECT_EQ(details[0].message, "Field named 'width' not found.");
  EXPECT_EQ(details[1].path, (Path{"shapes", size_t{1}, "radius"}));
  EXPECT_EQ(details[1].message,
            "Value expected to be greater than or equal to 0, but got -1.");

  // For variants without a tag, the failures of the individual alternatives
  // are reported as a single failure of the variant.
  EXPECT_EQ(details[2].path, (Path{"id"}));
  EXPECT_TRUE(details[2].message.starts_with("Could not parse the variant."))
      << details[2].message;
}

TEST(json, test_error_details_of_field_variant_and_discriminator_failures) {
  using ShapeVariant =
      rfl::Variant<rfl::Field<"circle", Circle>, rfl::Field<"square", Square>>;

  // FieldVariantReader must preserve nested field path segments.
  const auto fv_res =
      rfl::json::read<ShapeVariant>(R"({"circle":{"radius":-5}})");
  ASSERT_FALSE(fv_res);
  ASSERT_EQ(fv_res.error().details().size(), 1u);
  EXPECT_EQ(fv_res.error().details()[0].path, (Path{"circle", "radius"}));

  // ParserTaggedUnion unknown discriminator must report discriminator path.
  const auto tu_unknown =
      rfl::json::read<rfl::TaggedUnion<"shape", Circle, Square>>(
          R"({"shape":"Triangle","radius":1})");
  ASSERT_FALSE(tu_unknown);
  ASSERT_EQ(tu_unknown.error().details().size(), 1u);
  EXPECT_EQ(tu_unknown.error().details()[0].path, (Path{"shape"}));

  // ParserTaggedUnion missing discriminator must report discriminator path.
  const auto tu_missing =
      rfl::json::read<rfl::TaggedUnion<"shape", Circle, Square>>(
          R"({"radius":1})");
  ASSERT_FALSE(tu_missing);
  ASSERT_EQ(tu_missing.error().details().size(), 1u);
  EXPECT_EQ(tu_missing.error().details()[0].path, (Path{"shape"}));
}

struct DeepLeaf {
  int first;
  std::string second;
};

struct DeepNode {
  int level_value;
  std::vector<DeepNode> children;
  std::optional<DeepLeaf> leaf;
};

TEST(json, test_error_details_deeply_nested_paths_and_idempotence) {
  constexpr size_t kDepth = 24;

  // Build a 24-level nested JSON where array indices alternate between 0 and 1
  // (by placing a valid dummy sibling before index 1) and errors occur at
  // intermediate levels (0, 12) as well as both fields of the deepest leaf.
  const std::string valid_dummy = R"({"level_value":0,"children":[]})";
  std::string json =
      R"({"level_value":99,"children":[],"leaf":{"first":"bad","second":42}})";
  for (size_t d = kDepth; d-- > 0;) {
    const std::string val = (d == 0 || d == 12) ? R"("not_an_int")" : "1";
    const bool use_index_one = (d % 2 == 1);
    std::string children =
        use_index_one ? ("[" + valid_dummy + "," + json + "]") : ("[" + json + "]");
    json = R"({"level_value":)" + val + R"(,"children":)" + children + "}";
  }

  const auto result = rfl::json::read<DeepNode>(json);
  ASSERT_FALSE(result);

  const rfl::Error& err = result.error();
  const auto details_first = err.details();
  const auto details_second = err.details();
  const auto details_third = err.details();
  EXPECT_EQ(details_first, details_second);
  EXPECT_EQ(details_first, details_third);

  const rfl::Error copied = err;
  EXPECT_EQ(copied.details(), details_first);
  rfl::Error movable = err;
  EXPECT_EQ(std::move(movable).details(), details_first);

  ASSERT_EQ(details_first.size(), 4u) << err.what();

  auto prefix_path = [](const size_t _depth) {
    Path p;
    for (size_t d = 0; d < _depth; ++d) {
      p.emplace_back(std::string("children"));
      p.emplace_back(size_t{d % 2 == 1 ? 1u : 0u});
    }
    return p;
  };

  Path p0 = prefix_path(0);
  p0.emplace_back(std::string("level_value"));
  EXPECT_EQ(details_first[0].path, p0);
  EXPECT_EQ(details_first[0].message, "Could not cast to int.");

  Path p12 = prefix_path(12);
  p12.emplace_back(std::string("level_value"));
  EXPECT_EQ(details_first[1].path, p12);
  EXPECT_EQ(details_first[1].message, "Could not cast to int.");

  Path p_first = prefix_path(kDepth);
  p_first.emplace_back(std::string("leaf"));
  p_first.emplace_back(std::string("first"));
  EXPECT_EQ(details_first[2].path, p_first);
  EXPECT_EQ(details_first[2].message, "Could not cast to int.");

  Path p_second = prefix_path(kDepth);
  p_second.emplace_back(std::string("leaf"));
  p_second.emplace_back(std::string("second"));
  EXPECT_EQ(details_first[3].path, p_second);
  EXPECT_EQ(details_first[3].message, "Could not cast to string.");
}

TEST(json, test_error_details_nested_field_variant_and_tagged_union) {
  using ShapeVariant =
      rfl::Variant<rfl::Field<"circle", Circle>, rfl::Field<"square", Square>>;
  using ShapeUnion = rfl::TaggedUnion<"shape", Circle, Square>;

  struct Scene {
    std::vector<ShapeVariant> variants;
    std::vector<ShapeUnion> tagged_unknown;
    std::vector<ShapeUnion> tagged_missing;
    std::vector<ShapeUnion> tagged_inner;
  };

  const auto res = rfl::json::read<Scene>(
      R"({"variants":[{"square":{"width":2.0}},{"circle":{"radius":-5}}],
          "tagged_unknown":[{"shape":"Square","width":1.0},
                            {"shape":"Triangle","radius":1}],
          "tagged_missing":[{"shape":"Square","width":1.0},
                            {"radius":1}],
          "tagged_inner":[{"shape":"Square","width":1.0},
                          {"shape":"Circle","radius":-3}]})");
  ASSERT_FALSE(res);

  const auto details = res.error().details();
  EXPECT_EQ(res.error().details(), details);

  ASSERT_EQ(details.size(), 4u) << res.error().what();
  EXPECT_EQ(details[0].path, (Path{"variants", size_t{1}, "circle", "radius"}));
  EXPECT_EQ(details[1].path, (Path{"tagged_unknown", size_t{1}, "shape"}));
  EXPECT_EQ(details[2].path, (Path{"tagged_missing", size_t{1}, "shape"}));
  EXPECT_EQ(details[3].path, (Path{"tagged_inner", size_t{1}, "radius"}));
}

struct DeepBatch {
  std::vector<DeepBatch> next;
  std::map<std::string, int> items;
};

TEST(json, test_error_details_many_errors_deep_aggregation) {
  constexpr size_t kDepth = 25;
  constexpr size_t kNumErrors = 64;

  std::string items_json = "{";
  for (size_t i = 0; i < kNumErrors; ++i) {
    if (i > 0) {
      items_json += ",";
    }
    const std::string key =
        (i < 10 ? "k0" : "k") + std::to_string(i);
    items_json += "\"" + key + "\":\"bad\"";
  }
  items_json += "}";

  std::string json = R"({"next":[],"items":)" + items_json + "}";
  for (size_t d = 0; d < kDepth; ++d) {
    json = R"({"next":[)" + json + R"(],"items":{}})";
  }

  const auto res = rfl::json::read<DeepBatch>(json);
  ASSERT_FALSE(res);

  const auto details = res.error().details();
  EXPECT_EQ(res.error().details(), details);
  ASSERT_EQ(details.size(), kNumErrors);

  Path expected_prefix;
  expected_prefix.reserve(2 * kDepth + 2);
  for (size_t d = 0; d < kDepth; ++d) {
    expected_prefix.emplace_back(std::string("next"));
    expected_prefix.emplace_back(size_t{0});
  }
  expected_prefix.emplace_back(std::string("items"));

  for (size_t i = 0; i < kNumErrors; ++i) {
    Path expected = expected_prefix;
    expected.emplace_back((i < 10 ? "k0" : "k") + std::to_string(i));
    EXPECT_EQ(details[i].path, expected);
    EXPECT_EQ(details[i].message, "Could not cast to int.");
  }
}

TEST(json, test_error_details_public_constructor_and_wrapping) {
  const rfl::Error direct(
      "custom",
      {rfl::ErrorDetail{.path = {"b", size_t{2}, "c"}, .message = "inner"}});
  const auto direct_details = direct.details();
  EXPECT_EQ(direct.details(), direct_details);
  ASSERT_EQ(direct_details.size(), 1u);
  EXPECT_EQ(direct_details[0].path, (Path{"b", size_t{2}, "c"}));
  EXPECT_EQ(direct_details[0].message, "inner");

  rfl::Error wrapped = rfl::parsing::wrap_field_error("a", rfl::Error(direct));
  wrapped = rfl::parsing::wrap_error("ctx: ", std::move(wrapped));
  const auto wrapped_copy_details = wrapped.details();
  EXPECT_EQ(wrapped.details(), wrapped_copy_details);
  ASSERT_EQ(wrapped_copy_details.size(), 1u);
  EXPECT_EQ(wrapped_copy_details[0].path, (Path{"a", "b", size_t{2}, "c"}));
  EXPECT_EQ(wrapped_copy_details[0].message, "inner");
  EXPECT_EQ(std::move(wrapped).details(), wrapped_copy_details);

  const rfl::Error empty_details("only message", {});
  const auto fallback = empty_details.details();
  ASSERT_EQ(fallback.size(), 1u);
  EXPECT_TRUE(fallback[0].path.empty());
  EXPECT_EQ(fallback[0].message, "only message");
}

}  // namespace test_error_details
