#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <string>
#include <vector>

namespace test_named_tuple_parser_isolation {

struct DefaultValEdgeScalars {
  rfl::DefaultVal<uint64_t> big_u64 =
      static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 42ULL;
  rfl::DefaultVal<char> tag_char = 'Z';
  rfl::DefaultVal<bool> flag = true;
  rfl::DefaultVal<float> ratio = 1.5f;
  rfl::DefaultVal<std::string> label = "hello";
  rfl::DefaultVal<std::vector<std::string>> tags =
      std::vector<std::string>{"a", "b"};
  rfl::DefaultVal<std::optional<int>> opt_set = 9;
  rfl::DefaultVal<std::optional<int>> opt_empty = std::nullopt;
  rfl::Rename<"renamedCount", rfl::DefaultVal<int>> renamed_count = 7;
};

struct AddStructNameWithDefault {
  rfl::DefaultVal<int> count = 7;
  std::string name = "ok";
};

TEST(json, test_add_struct_name_with_default_val_schema_and_read) {
  const auto asn_schema = rfl::json::to_schema<AddStructNameWithDefault,
                                               rfl::AddStructName<"type">>();
  EXPECT_NE(asn_schema.find("\"type\":{\"type\":\"string\",\"enum\":["
                            "\"AddStructNameWithDefault\"]}"),
            std::string::npos);
  EXPECT_NE(asn_schema.find("\"default\":7"), std::string::npos);

  const auto parsed =
      rfl::json::read<AddStructNameWithDefault, rfl::AddStructName<"type">>(
          R"({"type":"AddStructNameWithDefault","name":"hi"})")
          .value();
  EXPECT_EQ(parsed.count.get(), 7);
  EXPECT_EQ(parsed.name, "hi");
}

TEST(json, test_to_default_generic_edge_values) {
  const auto schema = rfl::json::to_schema<DefaultValEdgeScalars>();
  const auto root =
      rfl::json::read<rfl::Generic>(schema).value().to_object().value();
  const auto defs = root.get("$defs").value().to_object().value();
  ASSERT_EQ(defs.size(), 1u);
  const auto def_obj = defs.begin()->second.to_object().value();
  const auto props = def_obj.get("properties").value().to_object().value();
  const auto default_json = [&](const std::string& _field) {
    const auto f = props.get(_field).value().to_object().value();
    return rfl::json::write(f.get("default").value());
  };

  EXPECT_EQ(default_json("tag_char"), "90");
  EXPECT_EQ(default_json("flag"), "true");
  EXPECT_EQ(default_json("ratio"), "1.5");
  EXPECT_EQ(default_json("label"), "\"hello\"");
  EXPECT_EQ(default_json("tags"), "[\"a\",\"b\"]");
  EXPECT_EQ(default_json("opt_set"), "9");
  EXPECT_EQ(default_json("opt_empty"), "null");
  EXPECT_EQ(default_json("renamedCount"), "7");
  // uint64_t > INT64_MAX must match rfl::to_generic fallback:
  const auto expected_u64 = rfl::json::write(rfl::to_generic(
      static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 42ULL));
  EXPECT_EQ(default_json("big_u64"), expected_u64);
}

}  // namespace test_named_tuple_parser_isolation
